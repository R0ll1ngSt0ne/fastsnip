#pragma once

#include "model/CaptureDocument.h"

#include <cstddef>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fastsnip {

// Manages natural Explorer-sorted sibling image lists for fast Left/Right gallery navigation
// and a bounded 2-slot prefetch cache (previous + next image) for zero-latency browsing.
class FolderGalleryService {
public:
    FolderGalleryService() = default;

    // Scans the parent directory of `filePath` (if changed) and positions the cursor on `filePath`.
    // Returns true if `filePath` is part of a browsable folder.
    bool setCurrentFile(const std::wstring& filePath);
    void clear();

    bool hasGallery() const noexcept { return files_.size() > 1; }
    size_t count() const noexcept { return files_.size(); }
    size_t currentIndex() const noexcept { return currentIndex_; }
    const std::wstring& currentFolder() const noexcept { return folderPath_; }
    const std::vector<std::wstring>& files() const noexcept { return files_; }

    std::optional<std::wstring> previousPath() const;
    std::optional<std::wstring> nextPath() const;
    std::optional<std::wstring> firstPath() const;
    std::optional<std::wstring> lastPath() const;

    // Paths that should be prefetched asynchronously (next, then previous).
    std::vector<std::wstring> prefetchTargets() const;

    // Thread-safe bounded prefetch cache (stores at most 2 neighbor documents).
    void storePrefetched(const std::wstring& filePath, CaptureDocument doc);
    std::optional<CaptureDocument> takePrefetched(const std::wstring& filePath);
    bool isPrefetched(const std::wstring& filePath) const;
    void clearPrefetchCache();

    // Human-readable position indicator (e.g. L"3 / 18") or empty when <= 1 image.
    std::wstring positionLabel() const;

    // Natural Windows Explorer filename sort helper (img2.png before img10.png).
    static bool naturalLess(const std::wstring& a, const std::wstring& b) noexcept;

private:
    static std::wstring normalizeKey(const std::wstring& path);

    std::wstring folderPath_;
    std::vector<std::wstring> files_;
    size_t currentIndex_ = 0;

    mutable std::mutex cacheMutex_;
    std::unordered_map<std::wstring, CaptureDocument> prefetchCache_;
};

} // namespace fastsnip
