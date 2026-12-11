#include "storage/AutoSaveCleaner.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <vector>

namespace fastsnip {

namespace fs = std::filesystem;

namespace {

struct ManagedEntry {
    fs::path path;
    bool isDirectory = false;
    int64_t modifiedEpochSec = 0;
    uint64_t sizeBytes = 0;
};

int64_t fileTimeToEpochSeconds(fs::file_time_type ft) noexcept {
    using namespace std::chrono;
    const auto sysNow = system_clock::now();
    const auto fileNow = fs::file_time_type::clock::now();
    const auto approxSys = sysNow + duration_cast<system_clock::duration>(ft - fileNow);
    return duration_cast<seconds>(approxSys.time_since_epoch()).count();
}

uint64_t computePathSize(const fs::path& p, bool isDir) {
    std::error_code ec;
    if (!isDir) {
        const auto sz = fs::file_size(p, ec);
        return ec ? 0u : static_cast<uint64_t>(sz);
    }
    uint64_t total = 0;
    for (const auto& entry : fs::recursive_directory_iterator(p, fs::directory_options::skip_permission_denied, ec)) {
        if (entry.is_regular_file(ec)) {
            const auto sz = entry.file_size(ec);
            if (!ec) total += static_cast<uint64_t>(sz);
        }
    }
    return total;
}

void collectFromDirectory(const fs::path& dir, std::vector<ManagedEntry>& out) {
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
        const std::wstring name = entry.path().filename().wstring();
        const bool isDir = entry.is_directory(ec);
        if (ec) continue;

        if (isDir && AutoSaveConfig::isDailyDateFolderName(name)) {
            collectFromDirectory(entry.path(), out);
            continue;
        }
        if (!AutoSaveConfig::isFastSnipEntryName(name)) {
            continue;
        }

        const auto mtime = entry.last_write_time(ec);
        const int64_t epoch = ec ? 0 : fileTimeToEpochSeconds(mtime);
        const uint64_t sz = computePathSize(entry.path(), isDir);
        out.push_back({entry.path(), isDir, epoch, sz});
    }
}

void pruneEmptyDailyFolders(const fs::path& root) {
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
        if (!entry.is_directory(ec)) continue;
        const std::wstring name = entry.path().filename().wstring();
        if (!AutoSaveConfig::isDailyDateFolderName(name)) continue;
        if (fs::is_empty(entry.path(), ec) && !ec) {
            fs::remove(entry.path(), ec);
        }
    }
}

} // namespace

int64_t AutoSaveCleaner::currentEpochSeconds() noexcept {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

FolderUsageStats AutoSaveCleaner::inspect(const AutoSaveConfig& config) {
    FolderUsageStats stats;
    if (config.folderPath.empty()) return stats;

    const fs::path root(config.folderPath);
    std::error_code ec;
    if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) {
        return stats;
    }

    std::vector<ManagedEntry> entries;
    collectFromDirectory(root, entries);
    stats.captureCount = static_cast<int>(entries.size());
    for (const auto& e : entries) {
        stats.totalBytes += e.sizeBytes;
    }
    return stats;
}

CleanupSummary AutoSaveCleaner::run(const AutoSaveConfig& config, int64_t nowEpochSec) {
    CleanupSummary summary;
    if (config.folderPath.empty()) return summary;

    const fs::path root(config.folderPath);
    std::error_code ec;
    if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) {
        return summary;
    }

    if (nowEpochSec <= 0) {
        nowEpochSec = currentEpochSeconds();
    }

    std::vector<ManagedEntry> entries;
    collectFromDirectory(root, entries);

    // Oldest entries first so retention cuts deterministically drop the oldest captures
    std::sort(entries.begin(), entries.end(), [](const ManagedEntry& a, const ManagedEntry& b) {
        if (a.modifiedEpochSec != b.modifiedEpochSec) return a.modifiedEpochSec < b.modifiedEpochSec;
        return a.path.filename().wstring() < b.path.filename().wstring();
    });

    uint64_t totalBytes = 0;
    for (const auto& e : entries) totalBytes += e.sizeBytes;

    std::vector<bool> markedDelete(entries.size(), false);
    int remainingCount = static_cast<int>(entries.size());
    uint64_t remainingBytes = totalBytes;

    // 1. Age limit
    if (config.maxAgeDays > 0) {
        const int64_t cutoff = nowEpochSec - static_cast<int64_t>(config.maxAgeDays) * 86400LL;
        for (size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].modifiedEpochSec > 0 && entries[i].modifiedEpochSec < cutoff) {
                markedDelete[i] = true;
                --remainingCount;
                remainingBytes -= entries[i].sizeBytes;
            }
        }
    }

    // 2. Capture count limit
    if (config.maxCaptures > 0 && remainingCount > config.maxCaptures) {
        for (size_t i = 0; i < entries.size() && remainingCount > config.maxCaptures; ++i) {
            if (!markedDelete[i]) {
                markedDelete[i] = true;
                --remainingCount;
                remainingBytes -= entries[i].sizeBytes;
            }
        }
    }

    // 3. Total folder size limit (always preserve at least the single newest capture if count > 1)
    if (config.maxFolderSizeMB > 0) {
        const uint64_t maxBytes = static_cast<uint64_t>(config.maxFolderSizeMB) * 1024ULL * 1024ULL;
        for (size_t i = 0; i < entries.size() && remainingBytes > maxBytes && remainingCount > 1; ++i) {
            if (!markedDelete[i]) {
                markedDelete[i] = true;
                --remainingCount;
                remainingBytes -= entries[i].sizeBytes;
            }
        }
    }

    // Execute deletions safely
    for (size_t i = 0; i < entries.size(); ++i) {
        if (!markedDelete[i]) continue;
        std::error_code delEc;
        if (entries[i].isDirectory) {
            fs::remove_all(entries[i].path, delEc);
        } else {
            fs::remove(entries[i].path, delEc);
        }
        if (!delEc) {
            ++summary.removedItems;
            summary.freedBytes += entries[i].sizeBytes;
        }
    }

    if (summary.removedItems > 0) {
        pruneEmptyDailyFolders(root);
    }

    summary.remainingItems = std::max(0, static_cast<int>(entries.size()) - summary.removedItems);
    summary.remainingBytes = (totalBytes >= summary.freedBytes) ? (totalBytes - summary.freedBytes) : 0;
    return summary;
}

} // namespace fastsnip
