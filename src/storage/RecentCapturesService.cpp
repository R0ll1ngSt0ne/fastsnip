#include "storage/RecentCapturesService.h"

#include "model/AutoSaveConfig.h"
#include "render/D2DContext.h"
#include "storage/ImageFileLoader.h"
#include "storage/LayeredDocumentIO.h"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <fstream>

namespace fastsnip {

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kThumbCacheMagic = 0x544E5346u; // 'FSNT'
constexpr int kMaxThumbW = 144;
constexpr int kMaxThumbH = 90;

struct ThumbHeader {
    uint32_t magic;
    int32_t width;
    int32_t height;
};

int64_t fileTimeToTicks(fs::file_time_type ft) noexcept {
    return ft.time_since_epoch().count();
}

int64_t fileTimeToEpochSec(fs::file_time_type ft) noexcept {
    using namespace std::chrono;
    const auto approxSys = system_clock::now() + duration_cast<system_clock::duration>(ft - fs::file_time_type::clock::now());
    return duration_cast<seconds>(approxSys.time_since_epoch()).count();
}

std::wstring lowerExt(const fs::path& p) {
    std::wstring ext = p.extension().wstring();
    for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
    return ext;
}

bool isSupportedImageExt(const std::wstring& ext) {
    return ImageFileLoader::isSupportedViewerExtension(ext);
}

std::wstring extractDisplayTime(const std::wstring& name) {
    // FastSnip format: YYYY-MM-DD_HH-MM-SS_...
    if (name.size() >= 19 && AutoSaveConfig::isFastSnipEntryName(name)) {
        return name.substr(11, 2) + L":" + name.substr(14, 2) + L":" + name.substr(17, 2);
    }
    return name.size() > 14 ? name.substr(0, 14) : name;
}

std::wstring extractBadge(const std::wstring& name, bool isDir) {
    const std::wstring ext = lowerExt(fs::path(name));
    if (isDir) {
        const size_t pos = name.find(L"_burst_");
        if (pos != std::wstring::npos) {
            return name.substr(pos + 7);
        }
        return L"BURST";
    }
    if (ext == L".fsnip") {
        const size_t pos = name.find(L"_burst_");
        if (pos != std::wstring::npos) {
            const size_t dot = name.rfind(L'.');
            if (dot > pos + 7) return name.substr(pos + 7, dot - (pos + 7));
        }
        return L"LAYER";
    }
    if (name.find(L"_sheet.") != std::wstring::npos) return L"SHEET";
    if (name.find(L"_edited") != std::wstring::npos) return L"EDIT";
    if (ext == L".gif") return L"GIF";
    return L"";
}

fs::path resolveRepresentativeImage(const fs::path& entryPath, bool isDir) {
    if (!isDir) return entryPath;
    std::error_code ec;
    fs::path best;
    for (const auto& f : fs::directory_iterator(entryPath, fs::directory_options::skip_permission_denied, ec)) {
        if (!f.is_regular_file(ec)) continue;
        if (!isSupportedImageExt(lowerExt(f.path()))) continue;
        if (best.empty() || f.path().filename().wstring() < best.filename().wstring()) {
            best = f.path();
        }
    }
    return best;
}

} // namespace

RecentCapturesService::~RecentCapturesService() {
    shutdown();
}

std::wstring RecentCapturesService::defaultCacheDirectory() {
    PWSTR localAppData = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        dir = std::wstring(localAppData) + L"\\FastSnip\\thumb_cache";
        CoTaskMemFree(localAppData);
    } else {
        dir = (fs::temp_directory_path() / L"FastSnipThumbCache").wstring();
    }
    return dir;
}

uint64_t RecentCapturesService::computeCacheHash(const std::wstring& path, uint64_t sizeBytes, int64_t mtimeTicks) noexcept {
    // 64-bit FNV-1a hash combining path, size, and modification timestamp
    uint64_t h = 14695981039346656037ULL;
    for (wchar_t ch : path) {
        h ^= static_cast<uint64_t>(ch);
        h *= 1099511628211ULL;
    }
    h ^= sizeBytes;
    h *= 1099511628211ULL;
    h ^= static_cast<uint64_t>(mtimeTicks);
    h *= 1099511628211ULL;
    return h;
}

void RecentCapturesService::start(std::wstring customCacheDir) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_) return;
    cacheDir_ = customCacheDir.empty() ? defaultCacheDirectory() : std::move(customCacheDir);
    std::error_code ec;
    fs::create_directories(cacheDir_, ec);
    stopping_ = false;
    running_ = true;
    worker_ = std::thread([this]() { workerLoop(); });
}

void RecentCapturesService::shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) return;
        stopping_ = true;
        requests_.clear();
    }
    refreshGeneration_.fetch_add(1, std::memory_order_release);
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
    std::lock_guard<std::mutex> lock(mutex_);
    running_ = false;
    stopping_ = false;
}

void RecentCapturesService::refreshAsync(
    const std::wstring& rootFolder,
    int maxItems,
    std::function<void(std::vector<RecentCaptureEntry>, bool)> onUpdated) {
    const uint64_t gen = refreshGeneration_.fetch_add(1, std::memory_order_acq_rel) + 1;
    Request req;
    req.kind = Request::Kind::Refresh;
    req.path = rootFolder;
    req.maxItems = std::clamp(maxItems, 1, 60);
    req.generation = gen;
    req.onUpdated = std::move(onUpdated);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_ || stopping_) return;
        // Coalesce stale pending refresh requests so rapid captures never pile up SMB scans
        requests_.erase(
            std::remove_if(requests_.begin(), requests_.end(),
                           [](const Request& r) { return r.kind == Request::Kind::Refresh; }),
            requests_.end());
        requests_.push_back(std::move(req));
    }
    cv_.notify_one();
}

void RecentCapturesService::loadCaptureAsync(
    const std::wstring& entryPath,
    bool isDirectory,
    std::function<void(CaptureDocument, std::wstring)> onLoaded,
    bool isExternalViewer) {
    Request req;
    req.kind = Request::Kind::LoadCapture;
    req.path = entryPath;
    req.isDirectory = isDirectory;
    req.isExternalViewer = isExternalViewer;
    req.onLoaded = std::move(onLoaded);

    urgentLoadSeq_.fetch_add(1, std::memory_order_acq_rel);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_ || stopping_) return;
        // Cancel stale pending prefetches and prioritize user click loads ahead of background scans
        requests_.erase(
            std::remove_if(requests_.begin(), requests_.end(),
                           [](const Request& r) { return r.kind == Request::Kind::PrefetchCapture; }),
            requests_.end());
        requests_.push_front(std::move(req));
    }
    cv_.notify_one();
}

void RecentCapturesService::scanGalleryAsync(
    const std::wstring& filePath,
    std::function<void(FolderGalleryScanResult)> onScanned) {
    if (filePath.empty()) return;
    Request req;
    req.kind = Request::Kind::ScanGallery;
    req.path = filePath;
    req.onGalleryScanned = std::move(onScanned);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_ || stopping_) return;
        // Coalesce stale gallery scans when rapidly switching folders
        requests_.erase(
            std::remove_if(requests_.begin(), requests_.end(),
                           [](const Request& r) { return r.kind == Request::Kind::ScanGallery; }),
            requests_.end());
        requests_.push_back(std::move(req));
    }
    cv_.notify_one();
}

void RecentCapturesService::prefetchCaptureAsync(
    const std::wstring& entryPath,
    std::function<void(CaptureDocument, std::wstring)> onPrefetched) {
    if (entryPath.empty()) return;
    Request req;
    req.kind = Request::Kind::PrefetchCapture;
    req.path = entryPath;
    req.isDirectory = false;
    req.isExternalViewer = true;
    req.onLoaded = std::move(onPrefetched);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_ || stopping_) return;
        // Bound queued prefetches to at most 2 (next + prev)
        size_t queuedPrefetches = 0;
        for (const auto& r : requests_) {
            if (r.kind == Request::Kind::PrefetchCapture) {
                if (_wcsicmp(r.path.c_str(), entryPath.c_str()) == 0) return;
                ++queuedPrefetches;
            }
        }
        if (queuedPrefetches >= 2) return;
        requests_.push_back(std::move(req));
    }
    cv_.notify_one();
}

void RecentCapturesService::deleteCaptureAsync(
    const std::wstring& entryPath,
    std::function<void(bool, std::wstring)> onDeleted) {
    Request req;
    req.kind = Request::Kind::DeleteCapture;
    req.path = entryPath;
    req.onDeleted = std::move(onDeleted);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_ || stopping_) return;
        requests_.push_front(std::move(req));
    }
    cv_.notify_one();
}

bool RecentCapturesService::recycleCaptureItem(const std::wstring& path) {
    if (path.empty()) return false;
    std::error_code ec;
    fs::path p(path);
    if (!fs::exists(p, ec)) return false;

    std::wstring preferred = p.make_preferred().wstring();
    // Double-null-terminated string required by SHFileOperationW
    std::wstring doubleNull = preferred;
    doubleNull.push_back(L'\0');
    doubleNull.push_back(L'\0');

    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = doubleNull.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    const int rc = SHFileOperationW(&op);
    return (rc == 0 && !op.fAnyOperationsAborted && !fs::exists(p, ec));
}

void RecentCapturesService::waitForIdle() {
    std::unique_lock<std::mutex> lock(mutex_);
    idleCv_.wait(lock, [this]() { return requests_.empty() && !busy_; });
}

bool RecentCapturesService::readThumbFromLocalCache(const std::wstring& cacheFile, FrameBuffer& outThumb) {
    std::ifstream ifs(cacheFile, std::ios::binary);
    if (!ifs) return false;

    ThumbHeader hdr{};
    ifs.read(reinterpret_cast<char*>(&hdr), sizeof(hdr));
    if (!ifs || hdr.magic != kThumbCacheMagic || hdr.width <= 0 || hdr.height <= 0 ||
        hdr.width > 512 || hdr.height > 512) {
        return false;
    }

    outThumb.allocate(hdr.width, hdr.height);
    ifs.read(reinterpret_cast<char*>(outThumb.pixels.data()), static_cast<std::streamsize>(outThumb.pixels.size()));
    return ifs.good() || (ifs.gcount() == static_cast<std::streamsize>(outThumb.pixels.size()));
}

void RecentCapturesService::writeThumbToLocalCache(const std::wstring& cacheFile, const FrameBuffer& thumb) {
    if (!thumb.isValid()) return;
    const std::wstring tmpPath = cacheFile + L".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs) return;
        ThumbHeader hdr{kThumbCacheMagic, thumb.width, thumb.height};
        ofs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
        ofs.write(reinterpret_cast<const char*>(thumb.pixels.data()), static_cast<std::streamsize>(thumb.pixels.size()));
    }
    std::error_code ec;
    fs::rename(tmpPath, cacheFile, ec);
    if (ec) fs::remove(tmpPath, ec);
}

void RecentCapturesService::pruneLocalCache(const std::wstring& cacheDir, size_t maxCachedFiles) {
    std::error_code ec;
    std::vector<std::pair<fs::file_time_type, fs::path>> files;
    for (const auto& e : fs::directory_iterator(cacheDir, fs::directory_options::skip_permission_denied, ec)) {
        if (!e.is_regular_file(ec)) continue;
        files.emplace_back(e.last_write_time(ec), e.path());
    }
    if (files.size() <= maxCachedFiles) return;
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const size_t toRemove = files.size() - maxCachedFiles;
    for (size_t i = 0; i < toRemove; ++i) {
        fs::remove(files[i].second, ec);
    }
}

void RecentCapturesService::workerLoop() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    D2DContext d2d;
    d2d.initialize();
    IWICImagingFactory* wic = d2d.wicFactory();

    for (;;) {
        Request req;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return !requests_.empty() || stopping_; });
            if (requests_.empty() && stopping_) break;
            req = std::move(requests_.front());
            requests_.pop_front();
            busy_ = true;
        }

        if (req.kind == Request::Kind::LoadCapture || req.kind == Request::Kind::PrefetchCapture) {
            CaptureDocument doc;
            if (!req.isDirectory && lowerExt(fs::path(req.path)) == L".fsnip") {
                if (LayeredDocumentIO::load(d2d, req.path, doc)) {
                    doc.mutableMetadata().isExternalViewerFile = req.isExternalViewer;
                }
            } else if (req.isDirectory) {
                std::vector<FrameBuffer> frames;
                std::error_code ec;
                std::vector<fs::path> imgFiles;
                for (const auto& f : fs::directory_iterator(req.path, fs::directory_options::skip_permission_denied, ec)) {
                    if (f.is_regular_file(ec) && ImageFileLoader::isSupportedImageExtension(lowerExt(f.path()))) {
                        imgFiles.push_back(f.path());
                    }
                }
                std::sort(imgFiles.begin(), imgFiles.end());
                for (const auto& fp : imgFiles) {
                    CaptureDocument one;
                    if (ImageFileLoader::loadImageFile(wic, fp.wstring(), one, req.isExternalViewer) && !one.empty()) {
                        frames.push_back(one.frameAt(0).image());
                    }
                }
                if (!frames.empty()) {
                    doc.loadFrames(std::move(frames), frames.size() > 1 ? 15 : 30);
                    doc.mutableMetadata().filePath = req.path;
                    doc.mutableMetadata().formatName = L"PNG Sequence Folder";
                    doc.mutableMetadata().isExternalViewerFile = req.isExternalViewer;
                }
            } else {
                ImageFileLoader::loadImageFile(wic, req.path, doc, req.isExternalViewer);
            }
            if (req.onLoaded && !stopping_) {
                req.onLoaded(std::move(doc), req.path);
            }
        } else if (req.kind == Request::Kind::ScanGallery) {
            FolderGalleryScanResult scan = FolderGalleryService::scanDirectoryForFile(req.path);
            if (req.onGalleryScanned && !stopping_) {
                req.onGalleryScanned(std::move(scan));
            }
        } else if (req.kind == Request::Kind::DeleteCapture) {
            const bool ok = recycleCaptureItem(req.path);
            if (req.onDeleted && !stopping_) {
                req.onDeleted(ok, req.path);
            }
        } else if (req.kind == Request::Kind::Refresh) {
            const uint64_t loadSeqAtStart = urgentLoadSeq_.load(std::memory_order_acquire);
            auto isSuperseded = [&]() {
                return stopping_ ||
                       (refreshGeneration_.load(std::memory_order_acquire) != req.generation) ||
                       (urgentLoadSeq_.load(std::memory_order_acquire) != loadSeqAtStart);
            };

            struct RawCandidate {
                fs::path path;
                bool isDir = false;
                int64_t mtimeTicks = 0;
                int64_t epochSec = 0;
                uint64_t sizeBytes = 0;
            };

            std::vector<RawCandidate> candidates;
            std::error_code ec;
            const fs::path root(req.path);
            if (!req.path.empty() && fs::exists(root, ec) && fs::is_directory(root, ec)) {
                auto scanDir = [&](const fs::path& dir, bool descendDaily) {
                    std::vector<fs::path> dailyDirs;
                    for (const auto& e : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
                        if (isSuperseded()) return;
                        const std::wstring name = e.path().filename().wstring();
                        const bool isDir = e.is_directory(ec);
                        if (ec) continue;
                        if (isDir) {
                            if (descendDaily && AutoSaveConfig::isDailyDateFolderName(name)) {
                                dailyDirs.push_back(e.path());
                            } else if (AutoSaveConfig::isFastSnipEntryName(name)) {
                                const auto ft = e.last_write_time(ec);
                                candidates.push_back({e.path(), true, fileTimeToTicks(ft), fileTimeToEpochSec(ft), 0});
                            }
                        } else if (isSupportedImageExt(lowerExt(e.path()))) {
                            const auto ft = e.last_write_time(ec);
                            const auto sz = e.file_size(ec);
                            candidates.push_back({e.path(), false, fileTimeToTicks(ft), fileTimeToEpochSec(ft), ec ? 0u : static_cast<uint64_t>(sz)});
                        }
                    }
                    // Scan newest daily folders first so we hit recent captures immediately even on huge network shares
                    std::sort(dailyDirs.begin(), dailyDirs.end(), std::greater<fs::path>());
                    int scannedDaily = 0;
                    for (const auto& dd : dailyDirs) {
                        if (isSuperseded() || scannedDaily >= 7) break;
                        ++scannedDaily;
                        for (const auto& e : fs::directory_iterator(dd, fs::directory_options::skip_permission_denied, ec)) {
                            if (isSuperseded()) break;
                            const std::wstring name = e.path().filename().wstring();
                            const bool isDir = e.is_directory(ec);
                            if (ec) continue;
                            if (isDir && AutoSaveConfig::isFastSnipEntryName(name)) {
                                const auto ft = e.last_write_time(ec);
                                candidates.push_back({e.path(), true, fileTimeToTicks(ft), fileTimeToEpochSec(ft), 0});
                            } else if (!isDir && isSupportedImageExt(lowerExt(e.path()))) {
                                const auto ft = e.last_write_time(ec);
                                const auto sz = e.file_size(ec);
                                candidates.push_back({e.path(), false, fileTimeToTicks(ft), fileTimeToEpochSec(ft), ec ? 0u : static_cast<uint64_t>(sz)});
                            }
                        }
                    }
                };
                scanDir(root, true);
            }

            if (!isSuperseded()) {
                std::sort(candidates.begin(), candidates.end(), [](const RawCandidate& a, const RawCandidate& b) {
                    if (a.mtimeTicks != b.mtimeTicks) return a.mtimeTicks > b.mtimeTicks;
                    return a.path.filename().wstring() > b.path.filename().wstring();
                });
                if (static_cast<int>(candidates.size()) > req.maxItems) {
                    candidates.resize(static_cast<size_t>(req.maxItems));
                }

                std::vector<RecentCaptureEntry> entries;
                entries.reserve(candidates.size());
                std::vector<size_t> misses;

                // Pass 1: Instant local SSD cache lookup (zero remote file opens!)
                for (size_t i = 0; i < candidates.size(); ++i) {
                    const auto& c = candidates[i];
                    RecentCaptureEntry item;
                    item.path = c.path.wstring();
                    const std::wstring fname = c.path.filename().wstring();
                    item.displayTime = extractDisplayTime(fname);
                    item.badge = extractBadge(fname, c.isDir);
                    item.isDirectory = c.isDir;
                    item.modifiedEpochSec = c.epochSec;
                    item.fileSizeBytes = c.sizeBytes;

                    const uint64_t key = computeCacheHash(item.path, c.sizeBytes, c.mtimeTicks);
                    const std::wstring cacheFile = cacheDir_ + L"\\" + std::to_wstring(key) + L".bgra";
                    if (!readThumbFromLocalCache(cacheFile, item.thumbnail)) {
                        misses.push_back(i);
                    }
                    entries.push_back(std::move(item));
                }

                // Pass 1: Publish immediately if all thumbnails hit local cache, or publish skeleton while loading misses
                if (misses.empty()) {
                    if (req.onUpdated && !isSuperseded()) {
                        req.onUpdated(entries, false);
                    }
                } else {
                    if (req.onUpdated && !isSuperseded()) {
                        req.onUpdated(entries, true);
                    }

                    // Pass 2: Decode only cache misses lazily in the background and save to local SSD cache
                    bool wroteAny = false;
                    for (size_t idx : misses) {
                        if (isSuperseded()) break;
                        const auto& c = candidates[idx];
                        bool gotThumb = false;
                        if (!c.isDir && lowerExt(c.path) == L".fsnip") {
                            int frameCnt = 0;
                            if (LayeredDocumentIO::readEmbeddedThumbnail(c.path.wstring(), entries[idx].thumbnail, &frameCnt)) {
                                gotThumb = true;
                                if (frameCnt > 1 && entries[idx].badge == L"LAYER") {
                                    entries[idx].badge = std::to_wstring(frameCnt) + L"f";
                                }
                            }
                        } else {
                            const fs::path repImg = resolveRepresentativeImage(c.path, c.isDir);
                            if (ImageFileLoader::loadThumbnailPremul(wic, repImg.wstring(), kMaxThumbW, kMaxThumbH, entries[idx].thumbnail)) {
                                gotThumb = true;
                            }
                        }
                        if (gotThumb) {
                            const uint64_t key = computeCacheHash(entries[idx].path, c.sizeBytes, c.mtimeTicks);
                            writeThumbToLocalCache(cacheDir_ + L"\\" + std::to_wstring(key) + L".bgra", entries[idx].thumbnail);
                            wroteAny = true;
                            if (req.onUpdated && !isSuperseded()) {
                                req.onUpdated(entries, true);
                            }
                        }
                    }
                    if (wroteAny) {
                        pruneLocalCache(cacheDir_, 120);
                    }
                    if (req.onUpdated && !isSuperseded()) {
                        req.onUpdated(entries, false);
                    }
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            busy_ = false;
            if (requests_.empty()) {
                idleCv_.notify_all();
            }
        }
    }

    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }
}

} // namespace fastsnip
