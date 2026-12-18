#pragma once

#include "capture/CapturedFrame.h"
#include "pdf/PdfDocument.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace fastsnip {

struct PdfRenderedSurface {
    uint64_t id = 0;
    int pageIndex = 0;
    int fullW = 0;
    int fullH = 0;
    int tileX = 0;
    int tileY = 0;
    FrameBuffer buffer;
};

struct PdfTileRequest {
    int pageIndex = 0;
    int fullW = 0;
    int fullH = 0;
    int tileCol = 0;
    int tileRow = 0;
    int tileX = 0;
    int tileY = 0;
    int tileW = 0;
    int tileH = 0;
    int quarterTurns = 0;
    bool invertColors = false;
};

struct PdfSearchSnapshot {
    uint64_t generation = 0;
    std::wstring query;
    bool inProgress = false;
    int pagesScanned = 0;
    int totalPages = 0;
    std::vector<PdfSearchMatch> matches;
};

// Two-tier progressive asynchronous PDF render cache + background document search worker.
//   - Tier A (Fast Preview): capped <= 900 px edge (~3-8 ms) to eliminate blank flashes while scrolling
//   - Tier B (Sharp Tiles): 512x512 physical-pixel tiles at exact viewport zoom
//   - Sidebar Thumbnails: lazy 136 px wide thumbnails for visible sidebar rows only
//   - Zero idle threads: worker thread exists strictly between attach() and stop().
class PdfTileCache {
public:
    static constexpr int kTileSizePx = 512;
    static constexpr int kPreviewMaxEdgePx = 900;
    static constexpr int kThumbTargetWidthPx = 136;

    PdfTileCache() = default;
    ~PdfTileCache();

    PdfTileCache(const PdfTileCache&) = delete;
    PdfTileCache& operator=(const PdfTileCache&) = delete;

    void attach(
        const PdfDocument* doc,
        std::function<void()> onSurfaceReady,
        std::function<void()> onSearchUpdated);
    void stop();
    void clearCaches();

    // Non-blocking lookups (called on UI thread during paint; O(1), zero PDFium calls).
    std::shared_ptr<const PdfRenderedSurface> findPreview(int pageIndex, int quarterTurns, bool invertColors);
    std::shared_ptr<const PdfRenderedSurface> findTile(
        int pageIndex,
        int fullW,
        int fullH,
        int tileCol,
        int tileRow,
        int quarterTurns,
        bool invertColors);
    std::shared_ptr<const PdfRenderedSurface> findThumbnail(int pageIndex, int quarterTurns, bool invertColors);

    // Replaces the current prioritized visible work queue (dropping stale off-screen requests).
    void setVisibleWork(
        std::vector<int> visiblePreviewPages,
        std::vector<PdfTileRequest> visibleTiles,
        std::vector<int> prefetchPreviewPages,
        int quarterTurns,
        bool invertColors);

    void setVisibleThumbnails(std::vector<int> thumbPages, int quarterTurns, bool invertColors);

    // Asynchronous document-wide search (preemptible, never blocks UI or visible rendering).
    uint64_t startSearch(const std::wstring& query, bool matchCase, bool wholeWord, int startPage = 0);
    void cancelSearch();
    PdfSearchSnapshot searchSnapshot() const;

    // Helper for computing exact tile grid for a page rect intersecting a viewport.
    static std::vector<PdfTileRequest> computeVisibleTilesForPage(
        int pageIndex,
        int fullPagePxW,
        int fullPagePxH,
        int visLeftPx,
        int visTopPx,
        int visRightPx,
        int visBottomPx,
        int quarterTurns,
        bool invertColors);

private:
    struct PreviewKey {
        int pageIndex = 0;
        int quarterTurns = 0;
        bool invertColors = false;
        bool operator==(const PreviewKey& o) const noexcept {
            return pageIndex == o.pageIndex && quarterTurns == o.quarterTurns && invertColors == o.invertColors;
        }
    };
    struct PreviewKeyHash {
        size_t operator()(const PreviewKey& k) const noexcept {
            return (static_cast<size_t>(k.pageIndex) * 1315423911u) ^
                   (static_cast<size_t>(k.quarterTurns) << 2) ^
                   (k.invertColors ? 1u : 0u);
        }
    };

    struct TileKey {
        int pageIndex = 0;
        int fullW = 0;
        int fullH = 0;
        int tileCol = 0;
        int tileRow = 0;
        int quarterTurns = 0;
        bool invertColors = false;
        bool operator==(const TileKey& o) const noexcept {
            return pageIndex == o.pageIndex && fullW == o.fullW && fullH == o.fullH &&
                   tileCol == o.tileCol && tileRow == o.tileRow &&
                   quarterTurns == o.quarterTurns && invertColors == o.invertColors;
        }
    };
    struct TileKeyHash {
        size_t operator()(const TileKey& k) const noexcept {
            size_t h = static_cast<size_t>(k.pageIndex) * 2654435761u;
            h ^= static_cast<size_t>(k.fullW) * 40503u;
            h ^= static_cast<size_t>(k.fullH) * 12289u;
            h ^= (static_cast<size_t>(k.tileCol) << 16) ^ static_cast<size_t>(k.tileRow);
            h ^= (static_cast<size_t>(k.quarterTurns) << 2) ^ (k.invertColors ? 1u : 0u);
            return h;
        }
    };

    template <typename Key, typename Hash>
    class LruSurfaceMap {
    public:
        explicit LruSurfaceMap(size_t maxEntries, size_t maxBytes)
            : maxEntries_(maxEntries), maxBytes_(maxBytes) {}

        std::shared_ptr<const PdfRenderedSurface> get(const Key& key) {
            auto it = index_.find(key);
            if (it == index_.end()) return nullptr;
            list_.splice(list_.begin(), list_, it->second);
            return it->second->surface;
        }

        bool contains(const Key& key) const {
            return index_.find(key) != index_.end();
        }

        void put(const Key& key, std::shared_ptr<const PdfRenderedSurface> surface) {
            const size_t bytes = surface ? surface->buffer.pixels.size() : 0;
            auto it = index_.find(key);
            if (it != index_.end()) {
                totalBytes_ -= it->second->bytes;
                it->second->surface = std::move(surface);
                it->second->bytes = bytes;
                totalBytes_ += bytes;
                list_.splice(list_.begin(), list_, it->second);
            } else {
                list_.push_front({key, std::move(surface), bytes});
                index_[key] = list_.begin();
                totalBytes_ += bytes;
            }
            evictIfNeeded();
        }

        void clear() {
            list_.clear();
            index_.clear();
            totalBytes_ = 0;
        }

    private:
        struct Node {
            Key key;
            std::shared_ptr<const PdfRenderedSurface> surface;
            size_t bytes = 0;
        };

        void evictIfNeeded() {
            while (!list_.empty() && (list_.size() > maxEntries_ || totalBytes_ > maxBytes_)) {
                const auto& back = list_.back();
                totalBytes_ = (totalBytes_ >= back.bytes) ? (totalBytes_ - back.bytes) : 0;
                index_.erase(back.key);
                list_.pop_back();
            }
        }

        size_t maxEntries_;
        size_t maxBytes_;
        size_t totalBytes_ = 0;
        std::list<Node> list_;
        std::unordered_map<Key, typename std::list<Node>::iterator, Hash> index_;
    };

    void workerLoop();
    static std::pair<int, int> computePreviewPixelSize(const PdfPageMetrics& m, int quarterTurns, int maxEdge) noexcept;
    static std::pair<int, int> computeThumbPixelSize(const PdfPageMetrics& m, int quarterTurns, int targetW) noexcept;

    const PdfDocument* doc_ = nullptr;
    std::function<void()> onSurfaceReady_;
    std::function<void()> onSearchUpdated_;

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    bool stopRequested_ = false;
    std::atomic<uint64_t> nextSurfaceId_{1};

    // Pending work queues (replaced wholesale on viewport change).
    std::vector<int> pendingPreviews_;
    std::vector<PdfTileRequest> pendingTiles_;
    std::vector<int> pendingPrefetch_;
    int pendingQuarterTurns_ = 0;
    bool pendingInvertColors_ = false;

    std::vector<int> pendingThumbs_;
    int pendingThumbTurns_ = 0;
    bool pendingThumbInvert_ = false;

    // LRU CPU pixel caches.
    LruSurfaceMap<PreviewKey, PreviewKeyHash> previewCache_{28, 72u * 1024u * 1024u};
    LruSurfaceMap<TileKey, TileKeyHash> tileCache_{140, 144u * 1024u * 1024u};
    LruSurfaceMap<PreviewKey, PreviewKeyHash> thumbCache_{160, 24u * 1024u * 1024u};

    // Incremental search state.
    uint64_t searchGeneration_ = 0;
    std::wstring searchQuery_;
    bool searchMatchCase_ = false;
    bool searchWholeWord_ = false;
    bool searchActive_ = false;
    int searchStartPage_ = 0;
    int searchPagesScanned_ = 0;
    std::vector<PdfSearchMatch> searchMatches_;
};

} // namespace fastsnip
