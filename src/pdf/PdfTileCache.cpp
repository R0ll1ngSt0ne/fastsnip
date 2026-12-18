#include "pdf/PdfTileCache.h"

#include <algorithm>
#include <cmath>

namespace fastsnip {

PdfTileCache::~PdfTileCache() {
    stop();
}

void PdfTileCache::attach(
    const PdfDocument* doc,
    std::function<void()> onSurfaceReady,
    std::function<void()> onSearchUpdated) {
    stop();

    if (!doc || !doc->isOpen()) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        doc_ = doc;
        onSurfaceReady_ = std::move(onSurfaceReady);
        onSearchUpdated_ = std::move(onSearchUpdated);
        stopRequested_ = false;
        previewCache_.clear();
        tileCache_.clear();
        thumbCache_.clear();
        pendingPreviews_.clear();
        pendingTiles_.clear();
        pendingPrefetch_.clear();
        pendingThumbs_.clear();
        searchActive_ = false;
        searchMatches_.clear();
        searchPagesScanned_ = 0;
        ++searchGeneration_;
    }
    worker_ = std::thread([this]() { workerLoop(); });
}

void PdfTileCache::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopRequested_ = true;
        searchActive_ = false;
        ++searchGeneration_;
    }
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
    std::lock_guard<std::mutex> lock(mutex_);
    doc_ = nullptr;
    onSurfaceReady_ = nullptr;
    onSearchUpdated_ = nullptr;
    pendingPreviews_.clear();
    pendingTiles_.clear();
    pendingPrefetch_.clear();
    pendingThumbs_.clear();
    previewCache_.clear();
    tileCache_.clear();
    thumbCache_.clear();
    searchMatches_.clear();
    searchQuery_.clear();
    searchPagesScanned_ = 0;
}

void PdfTileCache::clearCaches() {
    std::lock_guard<std::mutex> lock(mutex_);
    previewCache_.clear();
    tileCache_.clear();
    thumbCache_.clear();
}

std::shared_ptr<const PdfRenderedSurface> PdfTileCache::findPreview(
    int pageIndex,
    int quarterTurns,
    bool invertColors) {
    std::lock_guard<std::mutex> lock(mutex_);
    return previewCache_.get({pageIndex, quarterTurns, invertColors});
}

std::shared_ptr<const PdfRenderedSurface> PdfTileCache::findTile(
    int pageIndex,
    int fullW,
    int fullH,
    int tileCol,
    int tileRow,
    int quarterTurns,
    bool invertColors) {
    std::lock_guard<std::mutex> lock(mutex_);
    return tileCache_.get({pageIndex, fullW, fullH, tileCol, tileRow, quarterTurns, invertColors});
}

std::shared_ptr<const PdfRenderedSurface> PdfTileCache::findThumbnail(
    int pageIndex,
    int quarterTurns,
    bool invertColors) {
    std::lock_guard<std::mutex> lock(mutex_);
    return thumbCache_.get({pageIndex, quarterTurns, invertColors});
}

void PdfTileCache::setVisibleWork(
    std::vector<int> visiblePreviewPages,
    std::vector<PdfTileRequest> visibleTiles,
    std::vector<int> prefetchPreviewPages,
    int quarterTurns,
    bool invertColors) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pendingPreviews_ = std::move(visiblePreviewPages);
        pendingTiles_ = std::move(visibleTiles);
        pendingPrefetch_ = std::move(prefetchPreviewPages);
        pendingQuarterTurns_ = quarterTurns;
        pendingInvertColors_ = invertColors;
    }
    cv_.notify_one();
}

void PdfTileCache::setVisibleThumbnails(std::vector<int> thumbPages, int quarterTurns, bool invertColors) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pendingThumbs_ = std::move(thumbPages);
        pendingThumbTurns_ = quarterTurns;
        pendingThumbInvert_ = invertColors;
    }
    cv_.notify_one();
}

uint64_t PdfTileCache::startSearch(
    const std::wstring& query,
    bool matchCase,
    bool wholeWord,
    int startPage) {
    uint64_t gen = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        gen = ++searchGeneration_;
        searchQuery_ = query;
        searchMatchCase_ = matchCase;
        searchWholeWord_ = wholeWord;
        searchMatches_.clear();
        searchPagesScanned_ = 0;
        const int count = doc_ ? doc_->pageCount() : 0;
        searchStartPage_ = (count > 0) ? std::clamp(startPage, 0, count - 1) : 0;
        searchActive_ = (!query.empty() && count > 0);
    }
    cv_.notify_one();
    return gen;
}

void PdfTileCache::cancelSearch() {
    std::lock_guard<std::mutex> lock(mutex_);
    ++searchGeneration_;
    searchActive_ = false;
    searchQuery_.clear();
    searchMatches_.clear();
    searchPagesScanned_ = 0;
}

PdfSearchSnapshot PdfTileCache::searchSnapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    PdfSearchSnapshot snap{};
    snap.generation = searchGeneration_;
    snap.query = searchQuery_;
    snap.inProgress = searchActive_;
    snap.pagesScanned = searchPagesScanned_;
    snap.totalPages = doc_ ? doc_->pageCount() : 0;
    snap.matches = searchMatches_;
    return snap;
}

std::vector<PdfTileRequest> PdfTileCache::computeVisibleTilesForPage(
    int pageIndex,
    int fullPagePxW,
    int fullPagePxH,
    int visLeftPx,
    int visTopPx,
    int visRightPx,
    int visBottomPx,
    int quarterTurns,
    bool invertColors) {
    std::vector<PdfTileRequest> out;
    if (fullPagePxW <= 0 || fullPagePxH <= 0) return out;

    const int left = std::clamp(visLeftPx, 0, fullPagePxW);
    const int top = std::clamp(visTopPx, 0, fullPagePxH);
    const int right = std::clamp(visRightPx, 0, fullPagePxW);
    const int bottom = std::clamp(visBottomPx, 0, fullPagePxH);
    if (right <= left || bottom <= top) return out;

    const int colStart = left / kTileSizePx;
    const int colEnd = (right - 1) / kTileSizePx;
    const int rowStart = top / kTileSizePx;
    const int rowEnd = (bottom - 1) / kTileSizePx;

    for (int r = rowStart; r <= rowEnd; ++r) {
        const int ty = r * kTileSizePx;
        const int th = std::min(kTileSizePx, fullPagePxH - ty);
        if (th <= 0) continue;
        for (int c = colStart; c <= colEnd; ++c) {
            const int tx = c * kTileSizePx;
            const int tw = std::min(kTileSizePx, fullPagePxW - tx);
            if (tw <= 0) continue;
            PdfTileRequest req{};
            req.pageIndex = pageIndex;
            req.fullW = fullPagePxW;
            req.fullH = fullPagePxH;
            req.tileCol = c;
            req.tileRow = r;
            req.tileX = tx;
            req.tileY = ty;
            req.tileW = tw;
            req.tileH = th;
            req.quarterTurns = quarterTurns;
            req.invertColors = invertColors;
            out.push_back(req);
        }
    }
    return out;
}

std::pair<int, int> PdfTileCache::computePreviewPixelSize(
    const PdfPageMetrics& m,
    int quarterTurns,
    int maxEdge) noexcept {
    const int rot = ((quarterTurns % 4) + 4) % 4;
    const float wPts = (rot == 1 || rot == 3) ? m.heightPts : m.widthPts;
    const float hPts = (rot == 1 || rot == 3) ? m.widthPts : m.heightPts;
    if (wPts <= 1.0f || hPts <= 1.0f) return {maxEdge, maxEdge};
    const float scale = static_cast<float>(maxEdge) / std::max(wPts, hPts);
    const int pw = std::max(16, static_cast<int>(std::lround(wPts * scale)));
    const int ph = std::max(16, static_cast<int>(std::lround(hPts * scale)));
    return {pw, ph};
}

std::pair<int, int> PdfTileCache::computeThumbPixelSize(
    const PdfPageMetrics& m,
    int quarterTurns,
    int targetW) noexcept {
    const int rot = ((quarterTurns % 4) + 4) % 4;
    const float wPts = (rot == 1 || rot == 3) ? m.heightPts : m.widthPts;
    const float hPts = (rot == 1 || rot == 3) ? m.widthPts : m.heightPts;
    if (wPts <= 1.0f || hPts <= 1.0f) return {targetW, targetW};
    const float aspect = hPts / wPts;
    int tw = targetW;
    int th = std::max(16, static_cast<int>(std::lround(static_cast<float>(targetW) * aspect)));
    if (th > 220) {
        th = 220;
        tw = std::max(16, static_cast<int>(std::lround(static_cast<float>(th) / aspect)));
    }
    return {tw, th};
}

void PdfTileCache::workerLoop() {
    while (true) {
        enum class TaskKind { None, Preview, Tile, Thumb, Search, Prefetch };
        TaskKind kind = TaskKind::None;

        int pageIdx = -1;
        int turns = 0;
        bool invert = false;
        PdfTileRequest tileReq{};
        uint64_t searchGen = 0;
        std::wstring query;
        bool matchCase = false;
        bool wholeWord = false;
        const PdfDocument* doc = nullptr;
        std::function<void()> surfaceCb;
        std::function<void()> searchCb;

        {
            std::unique_lock<std::mutex> lock(mutex_);
            auto pickWork = [&]() -> bool {
                if (stopRequested_ || !doc_) return true;

                // Priority 1: visible Tier-A previews (kills blank flashes on fast scroll).
                while (!pendingPreviews_.empty()) {
                    const int p = pendingPreviews_.front();
                    pendingPreviews_.erase(pendingPreviews_.begin());
                    if (!previewCache_.contains({p, pendingQuarterTurns_, pendingInvertColors_})) {
                        kind = TaskKind::Preview;
                        pageIdx = p;
                        turns = pendingQuarterTurns_;
                        invert = pendingInvertColors_;
                        return true;
                    }
                }

                // Priority 2: visible Tier-B sharp viewport tiles.
                while (!pendingTiles_.empty()) {
                    const PdfTileRequest req = pendingTiles_.front();
                    pendingTiles_.erase(pendingTiles_.begin());
                    const TileKey tk{req.pageIndex, req.fullW, req.fullH, req.tileCol, req.tileRow, req.quarterTurns, req.invertColors};
                    if (!tileCache_.contains(tk)) {
                        kind = TaskKind::Tile;
                        tileReq = req;
                        return true;
                    }
                }

                // Priority 3: visible sidebar thumbnails.
                while (!pendingThumbs_.empty()) {
                    const int p = pendingThumbs_.front();
                    pendingThumbs_.erase(pendingThumbs_.begin());
                    if (!thumbCache_.contains({p, pendingThumbTurns_, pendingThumbInvert_})) {
                        kind = TaskKind::Thumb;
                        pageIdx = p;
                        turns = pendingThumbTurns_;
                        invert = pendingThumbInvert_;
                        return true;
                    }
                }

                // Priority 4: 1 page of incremental document search (always yields to new visible renders).
                if (searchActive_ && doc_->pageCount() > 0 && searchPagesScanned_ < doc_->pageCount()) {
                    kind = TaskKind::Search;
                    pageIdx = (searchStartPage_ + searchPagesScanned_) % doc_->pageCount();
                    searchGen = searchGeneration_;
                    query = searchQuery_;
                    matchCase = searchMatchCase_;
                    wholeWord = searchWholeWord_;
                    return true;
                }

                // Priority 5: 1-ahead / 1-behind Tier-A page prefetch.
                while (!pendingPrefetch_.empty()) {
                    const int p = pendingPrefetch_.front();
                    pendingPrefetch_.erase(pendingPrefetch_.begin());
                    if (!previewCache_.contains({p, pendingQuarterTurns_, pendingInvertColors_})) {
                        kind = TaskKind::Prefetch;
                        pageIdx = p;
                        turns = pendingQuarterTurns_;
                        invert = pendingInvertColors_;
                        return true;
                    }
                }
                return false;
            };

            cv_.wait(lock, pickWork);
            if (stopRequested_ || !doc_) break;
            doc = doc_;
            surfaceCb = onSurfaceReady_;
            searchCb = onSearchUpdated_;
        }

        if (kind == TaskKind::Preview || kind == TaskKind::Prefetch) {
            const auto metrics = doc->pageMetrics(pageIdx);
            const auto [pw, ph] = computePreviewPixelSize(metrics, turns, kPreviewMaxEdgePx);
            PdfRenderOptions opts{};
            opts.quarterTurns = turns;
            opts.invertColors = invert;
            opts.lcdText = false; // Previews scale dynamically; grayscale AA scales cleaner.
            FrameBuffer fb = doc->renderFullPage(pageIdx, pw, ph, opts);
            if (fb.isValid()) {
                auto surf = std::make_shared<PdfRenderedSurface>();
                surf->id = nextSurfaceId_.fetch_add(1, std::memory_order_relaxed);
                surf->pageIndex = pageIdx;
                surf->fullW = pw;
                surf->fullH = ph;
                surf->buffer = std::move(fb);
                bool shouldNotify = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (!stopRequested_) {
                        previewCache_.put({pageIdx, turns, invert}, std::move(surf));
                        shouldNotify = (kind == TaskKind::Preview);
                    }
                }
                if (shouldNotify && surfaceCb) surfaceCb();
            }
        } else if (kind == TaskKind::Tile) {
            PdfRenderOptions opts{};
            opts.quarterTurns = tileReq.quarterTurns;
            opts.invertColors = tileReq.invertColors;
            opts.lcdText = !tileReq.invertColors;
            FrameBuffer fb = doc->renderPageTile(
                tileReq.pageIndex,
                tileReq.fullW,
                tileReq.fullH,
                tileReq.tileX,
                tileReq.tileY,
                tileReq.tileW,
                tileReq.tileH,
                opts);
            if (fb.isValid()) {
                auto surf = std::make_shared<PdfRenderedSurface>();
                surf->id = nextSurfaceId_.fetch_add(1, std::memory_order_relaxed);
                surf->pageIndex = tileReq.pageIndex;
                surf->fullW = tileReq.fullW;
                surf->fullH = tileReq.fullH;
                surf->tileX = tileReq.tileX;
                surf->tileY = tileReq.tileY;
                surf->buffer = std::move(fb);
                bool shouldNotify = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (!stopRequested_) {
                        const TileKey tk{
                            tileReq.pageIndex, tileReq.fullW, tileReq.fullH,
                            tileReq.tileCol, tileReq.tileRow,
                            tileReq.quarterTurns, tileReq.invertColors};
                        tileCache_.put(tk, std::move(surf));
                        shouldNotify = true;
                    }
                }
                if (shouldNotify && surfaceCb) surfaceCb();
            }
        } else if (kind == TaskKind::Thumb) {
            const auto metrics = doc->pageMetrics(pageIdx);
            const auto [tw, th] = computeThumbPixelSize(metrics, turns, kThumbTargetWidthPx);
            PdfRenderOptions opts{};
            opts.quarterTurns = turns;
            opts.invertColors = invert;
            opts.lcdText = false;
            FrameBuffer fb = doc->renderFullPage(pageIdx, tw, th, opts);
            if (fb.isValid()) {
                auto surf = std::make_shared<PdfRenderedSurface>();
                surf->id = nextSurfaceId_.fetch_add(1, std::memory_order_relaxed);
                surf->pageIndex = pageIdx;
                surf->fullW = tw;
                surf->fullH = th;
                surf->buffer = std::move(fb);
                bool shouldNotify = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (!stopRequested_) {
                        thumbCache_.put({pageIdx, turns, invert}, std::move(surf));
                        shouldNotify = true;
                    }
                }
                if (shouldNotify && surfaceCb) surfaceCb();
            }
        } else if (kind == TaskKind::Search) {
            std::vector<PdfSearchMatch> pageHits = doc->searchPage(pageIdx, query, matchCase, wholeWord);
            bool notify = false;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!stopRequested_ && searchActive_ && searchGeneration_ == searchGen) {
                    if (!pageHits.empty()) {
                        for (auto& h : pageHits) {
                            searchMatches_.push_back(std::move(h));
                        }
                        // Keep matches ordered by (pageIndex, charIndex) for natural Prev/Next stepping.
                        std::stable_sort(searchMatches_.begin(), searchMatches_.end(),
                                         [](const PdfSearchMatch& a, const PdfSearchMatch& b) {
                                             if (a.pageIndex != b.pageIndex) return a.pageIndex < b.pageIndex;
                                             return a.charIndex < b.charIndex;
                                         });
                        notify = true;
                    }
                    ++searchPagesScanned_;
                    if (searchPagesScanned_ >= doc->pageCount()) {
                        searchActive_ = false;
                        notify = true;
                    } else if ((searchPagesScanned_ % 8) == 0) {
                        notify = true;
                    }
                }
            }
            if (notify && searchCb) searchCb();
        }
    }
}

} // namespace fastsnip
