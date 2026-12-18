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

FolderGalleryScanResult FolderGalleryService::scanDirectoryForFile(const std::wstring& filePath) {
    FolderGalleryScanResult res;
    res.targetPath = filePath;
    if (filePath.empty()) return res;

    const fs::path target(filePath);
    if (!target.has_parent_path()) return res;

    const fs::path parent = target.parent_path();
    std::wstring dirPrefix = parent.wstring();
    if (dirPrefix.empty()) return res;
    res.folderPath = dirPrefix;
    if (dirPrefix.back() != L'\\' && dirPrefix.back() != L'/') {
        dirPrefix.push_back(L'\\');
    }

    const std::wstring targetNameLower = [&]() {
        std::wstring n = target.filename().wstring();
        for (auto& ch : n) ch = static_cast<wchar_t>(std::towlower(ch));
        return n;
    }();

    struct NamedEntry {
        std::wstring name;
        std::wstring fullPath;
    };
    std::vector<NamedEntry> entries;

    const std::wstring pattern = dirPrefix + L"*";
    WIN32_FIND_DATAW ffd{};
    HANDLE hFind = FindFirstFileExW(
        pattern.c_str(),
        FindExInfoBasic,
        &ffd,
        FindExSearchNameMatch,
        nullptr,
        FIND_FIRST_EX_LARGE_FETCH);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
            const wchar_t* dot = wcsrchr(ffd.cFileName, L'.');
            if (!dot) continue;
            std::wstring ext(dot);
            for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
            if (ImageFileLoader::isSupportedViewerExtension(ext)) {
                std::wstring name(ffd.cFileName);
                std::wstring full = dirPrefix + name;
                entries.push_back({std::move(name), std::move(full)});
            }
        } while (FindNextFileW(hFind, &ffd));
        FindClose(hFind);
    }

    // Pre-extracted filename strings make natural Explorer sorting allocation-free in O(N log N).
    std::sort(entries.begin(), entries.end(), [](const NamedEntry& a, const NamedEntry& b) {
        return naturalLess(a.name, b.name);
    });

    res.files.reserve(entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        if (!res.found) {
            std::wstring curLower = entries[i].name;
            for (auto& ch : curLower) ch = static_cast<wchar_t>(std::towlower(ch));
            if (curLower == targetNameLower) {
                res.currentIndex = i;
                res.found = true;
            }
        }
        res.files.push_back(std::move(entries[i].fullPath));
    }
    if (!res.found) {
        res.files.clear();
        res.folderPath.clear();
    }
    return res;
}

void FolderGalleryService::prunePrefetchCache() {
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
}

bool FolderGalleryService::trySelectInCachedFolder(const std::wstring& filePath) {
    if (filePath.empty() || files_.empty()) return false;
    const fs::path target(filePath);
    if (!target.has_parent_path()) return false;

    const std::wstring parentKey = normalizeKey(target.parent_path().wstring());
    if (parentKey != folderKey_) return false;

    const auto it = indexByKey_.find(normalizeKey(filePath));
    if (it == indexByKey_.end()) return false;

    currentIndex_ = it->second;
    prunePrefetchCache();
    return true;
}

bool FolderGalleryService::applyScanResult(FolderGalleryScanResult scan) {
    if (!scan.found || scan.files.empty()) {
        clear();
        return false;
    }
    folderPath_ = std::move(scan.folderPath);
    folderKey_ = normalizeKey(folderPath_);
    files_ = std::move(scan.files);
    currentIndex_ = std::min(scan.currentIndex, files_.size() - 1);

    indexByKey_.clear();
    indexByKey_.reserve(files_.size());
    for (size_t i = 0; i < files_.size(); ++i) {
        indexByKey_[normalizeKey(files_[i])] = i;
    }
    prunePrefetchCache();
    return true;
}

bool FolderGalleryService::setCurrentFile(const std::wstring& filePath) {
    if (filePath.empty()) {
        clear();
        return false;
    }
    if (trySelectInCachedFolder(filePath)) {
        return true;
    }
    return applyScanResult(scanDirectoryForFile(filePath));
}

void FolderGalleryService::clear() {
    folderPath_.clear();
    folderKey_.clear();
    files_.clear();
    indexByKey_.clear();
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
