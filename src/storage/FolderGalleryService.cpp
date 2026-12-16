#include "storage/FolderGalleryService.h"

#include "storage/ImageFileLoader.h"

#include <windows.h>
#include <shlwapi.h>
#include <algorithm>
#include <cwctype>
#include <filesystem>

namespace fastsnip {

namespace fs = std::filesystem;

std::wstring FolderGalleryService::normalizeKey(const std::wstring& path) {
    std::wstring k = fs::path(path).lexically_normal().wstring();
    for (auto& ch : k) ch = static_cast<wchar_t>(std::towlower(ch));
    return k;
}

bool FolderGalleryService::naturalLess(const std::wstring& a, const std::wstring& b) noexcept {
    return StrCmpLogicalW(a.c_str(), b.c_str()) < 0;
}

bool FolderGalleryService::setCurrentFile(const std::wstring& filePath) {
    if (filePath.empty()) {
        clear();
        return false;
    }

    std::error_code ec;
    const fs::path target(filePath);
    if (!target.has_parent_path()) {
        clear();
        return false;
    }

    const fs::path parent = target.parent_path();
    const std::wstring parentKey = normalizeKey(parent.wstring());
    const std::wstring targetKey = normalizeKey(filePath);

    // Rescan directory if switching folders or target isn't in the cached list
    bool needScan = (normalizeKey(folderPath_) != parentKey) || files_.empty();
    if (!needScan) {
        bool found = false;
        for (size_t i = 0; i < files_.size(); ++i) {
            if (normalizeKey(files_[i]) == targetKey) {
                currentIndex_ = i;
                found = true;
                break;
            }
        }
        if (!found) needScan = true;
    }

    if (needScan) {
        files_.clear();
        folderPath_ = parent.wstring();
        currentIndex_ = 0;

        if (fs::exists(parent, ec) && fs::is_directory(parent, ec)) {
            for (const auto& entry : fs::directory_iterator(parent, fs::directory_options::skip_permission_denied, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                std::wstring ext = entry.path().extension().wstring();
                for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
                if (ImageFileLoader::isSupportedViewerExtension(ext)) {
                    files_.push_back(entry.path().wstring());
                }
            }
        }

        std::sort(files_.begin(), files_.end(), [](const std::wstring& a, const std::wstring& b) {
            return naturalLess(fs::path(a).filename().wstring(), fs::path(b).filename().wstring());
        });

        bool found = false;
        for (size_t i = 0; i < files_.size(); ++i) {
            if (normalizeKey(files_[i]) == targetKey) {
                currentIndex_ = i;
                found = true;
                break;
            }
        }
        if (!found) {
            files_.clear();
            folderPath_.clear();
            clearPrefetchCache();
            return false;
        }
    }

    // Evict prefetch entries that are no longer immediate neighbors
    const auto keepTargets = prefetchTargets();
    std::lock_guard<std::mutex> lock(cacheMutex_);
    for (auto it = prefetchCache_.begin(); it != prefetchCache_.end();) {
        bool keep = false;
        for (const auto& t : keepTargets) {
            if (normalizeKey(t) == it->first) {
                keep = true;
                break;
            }
        }
        if (!keep) it = prefetchCache_.erase(it);
        else ++it;
    }

    return !files_.empty();
}

void FolderGalleryService::clear() {
    folderPath_.clear();
    files_.clear();
    currentIndex_ = 0;
    clearPrefetchCache();
}

std::optional<std::wstring> FolderGalleryService::previousPath() const {
    if (files_.size() <= 1) return std::nullopt;
    const size_t prev = (currentIndex_ + files_.size() - 1) % files_.size();
    return files_[prev];
}

std::optional<std::wstring> FolderGalleryService::nextPath() const {
    if (files_.size() <= 1) return std::nullopt;
    const size_t next = (currentIndex_ + 1) % files_.size();
    return files_[next];
}

std::optional<std::wstring> FolderGalleryService::firstPath() const {
    if (files_.size() <= 1 || currentIndex_ == 0) return std::nullopt;
    return files_.front();
}

std::optional<std::wstring> FolderGalleryService::lastPath() const {
    if (files_.size() <= 1 || currentIndex_ + 1 >= files_.size()) return std::nullopt;
    return files_.back();
}

std::vector<std::wstring> FolderGalleryService::prefetchTargets() const {
    std::vector<std::wstring> out;
    if (auto n = nextPath()) out.push_back(*n);
    if (auto p = previousPath()) {
        if (out.empty() || normalizeKey(out[0]) != normalizeKey(*p)) {
            out.push_back(*p);
        }
    }
    return out;
}

void FolderGalleryService::storePrefetched(const std::wstring& filePath, CaptureDocument doc) {
    if (filePath.empty() || doc.empty()) return;
    std::lock_guard<std::mutex> lock(cacheMutex_);
    if (prefetchCache_.size() >= 2) {
        prefetchCache_.erase(prefetchCache_.begin());
    }
    prefetchCache_[normalizeKey(filePath)] = std::move(doc);
}

std::optional<CaptureDocument> FolderGalleryService::takePrefetched(const std::wstring& filePath) {
    if (filePath.empty()) return std::nullopt;
    std::lock_guard<std::mutex> lock(cacheMutex_);
    const auto it = prefetchCache_.find(normalizeKey(filePath));
    if (it == prefetchCache_.end()) return std::nullopt;
    CaptureDocument doc = std::move(it->second);
    prefetchCache_.erase(it);
    return doc;
}

bool FolderGalleryService::isPrefetched(const std::wstring& filePath) const {
    if (filePath.empty()) return false;
    std::lock_guard<std::mutex> lock(cacheMutex_);
    return prefetchCache_.find(normalizeKey(filePath)) != prefetchCache_.end();
}

void FolderGalleryService::clearPrefetchCache() {
    std::lock_guard<std::mutex> lock(cacheMutex_);
    prefetchCache_.clear();
}

std::wstring FolderGalleryService::positionLabel() const {
    if (files_.size() <= 1) return {};
    return std::to_wstring(currentIndex_ + 1) + L" / " + std::to_wstring(files_.size());
}

} // namespace fastsnip
