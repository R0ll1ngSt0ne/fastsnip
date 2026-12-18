#pragma once

#include "capture/CapturedFrame.h"
#include "model/CaptureDocument.h"
#include "storage/FolderGalleryService.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fastsnip {

struct RecentCaptureEntry {
    std::wstring path;         // Full path to PNG, GIF, or burst directory
    std::wstring displayTime;  // Short readable timestamp (e.g. "14:22:05")
    std::wstring badge;        // e.g. "18f", "GIF", "EDITED", or empty
    bool isDirectory = false;
    int64_t modifiedEpochSec = 0;
    uint64_t fileSizeBytes = 0;
    FrameBuffer thumbnail;     // Premultiplied BGRA thumbnail (max 144x90), empty until cached/decoded
};

// Fully asynchronous recent-captures scanner, local SSD thumbnail cache
// (%LOCALAPPDATA%\FastSnip\thumb_cache), and async full-capture loader.
// Designed for high-latency SMB/network shares so the Editor NEVER blocks.
class RecentCapturesService {
public:
    RecentCapturesService() = default;
    ~RecentCapturesService();

    RecentCapturesService(const RecentCapturesService&) = delete;
    RecentCapturesService& operator=(const RecentCapturesService&) = delete;

    void start(std::wstring customCacheDir = L"");
    void shutdown();

    // Triggers an asynchronous scan + cached thumbnail load of `rootFolder` (up to `maxItems`).
    // Streams updates via `onUpdated(entries, stillScanning)` on the worker thread.
    void refreshAsync(
        const std::wstring& rootFolder,
        int maxItems,
        std::function<void(std::vector<RecentCaptureEntry>, bool)> onUpdated);

    // Asynchronously decodes a single PNG, JPG, GIF, WebP, TIFF, ICO, .fsnip, or burst folder.
    void loadCaptureAsync(
        const std::wstring& entryPath,
        bool isDirectory,
        std::function<void(CaptureDocument, std::wstring)> onLoaded,
        bool isExternalViewer = false);

    // Low-priority background prefetch for adjacent folder gallery images (zero extra threads).
    void prefetchCaptureAsync(
        const std::wstring& entryPath,
        std::function<void(CaptureDocument, std::wstring)> onPrefetched);

    // Asynchronous folder gallery scan (reuses existing worker thread so opening an image
    // NEVER blocks the UI thread even in 50,000-file or network folders).
    void scanGalleryAsync(
        const std::wstring& filePath,
        std::function<void(FolderGalleryScanResult)> onScanned);

    // Asynchronously moves a single capture file or burst folder to the Windows Recycle Bin
    // without ever blocking the UI thread (even on slow SMB shares).
    void deleteCaptureAsync(
        const std::wstring& entryPath,
        std::function<void(bool, std::wstring)> onDeleted);

    void waitForIdle();

    static bool recycleCaptureItem(const std::wstring& path);
    static std::wstring defaultCacheDirectory();
    static uint64_t computeCacheHash(const std::wstring& path, uint64_t sizeBytes, int64_t mtimeTicks) noexcept;

private:
    struct Request {
        enum class Kind { Refresh, LoadCapture, PrefetchCapture, ScanGallery, DeleteCapture } kind = Kind::Refresh;
        std::wstring path;
        bool isDirectory = false;
        bool isExternalViewer = false;
        int maxItems = 24;
        uint64_t generation = 0;
        std::function<void(std::vector<RecentCaptureEntry>, bool)> onUpdated;
        std::function<void(CaptureDocument, std::wstring)> onLoaded;
        std::function<void(FolderGalleryScanResult)> onGalleryScanned;
        std::function<void(bool, std::wstring)> onDeleted;
    };

    void workerLoop();
    static bool readThumbFromLocalCache(const std::wstring& cacheFile, FrameBuffer& outThumb);
    static void writeThumbToLocalCache(const std::wstring& cacheFile, const FrameBuffer& thumb);
    static void pruneLocalCache(const std::wstring& cacheDir, size_t maxCachedFiles);

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable idleCv_;
    std::deque<Request> requests_;
    std::wstring cacheDir_;
    bool running_ = false;
    bool stopping_ = false;
    bool busy_ = false;
    std::atomic<uint64_t> refreshGeneration_{0};
    std::atomic<uint64_t> urgentLoadSeq_{0};
    std::thread worker_;
};

} // namespace fastsnip
