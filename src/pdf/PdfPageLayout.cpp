#include "pdf/PdfPageLayout.h"

#include <algorithm>
#include <cmath>

namespace fastsnip {

namespace {

int normTurns(int t) noexcept {
    int r = t % 4;
    if (r < 0) r += 4;
    return r;
}

} // namespace

void PdfPageLayout::setPages(const std::vector<PdfPageMetrics>& pages) {
    rawPages_ = pages;
    singlePageIndex_ = 0;
    scrollX_ = 0.0f;
    scrollY_ = 0.0f;
    boxes_.clear();
    contentWidth_ = 0.0f;
    contentHeight_ = 0.0f;
}

void PdfPageLayout::clear() {
    rawPages_.clear();
    boxes_.clear();
    singlePageIndex_ = 0;
    scrollX_ = 0.0f;
    scrollY_ = 0.0f;
    contentWidth_ = 0.0f;
    contentHeight_ = 0.0f;
}

std::pair<float, float> PdfPageLayout::rotatedPageSizePts(int pageIndex) const noexcept {
    if (pageIndex < 0 || pageIndex >= pageCount()) return {612.0f, 792.0f};
    const auto& p = rawPages_[static_cast<size_t>(pageIndex)];
    const int rot = normTurns(quarterTurns_);
    if (rot == 1 || rot == 3) {
        return {p.heightPts, p.widthPts};
    }
    return {p.widthPts, p.heightPts};
}

std::pair<float, float> PdfPageLayout::pageDisplaySizeDip(int pageIndex) const noexcept {
    const auto [wPts, hPts] = rotatedPageSizePts(pageIndex);
    const float scale = kPointsToDip * effectiveZoom_;
    return {wPts * scale, hPts * scale};
}

float PdfPageLayout::computeEffectiveZoom(float viewportW, float viewportH) const noexcept {
    if (rawPages_.empty() || viewportW <= 32.0f || viewportH <= 32.0f) {
        return std::clamp(customZoom_, kMinZoom, kMaxZoom);
    }
    if (zoomMode_ == PdfZoomMode::Custom) {
        return std::clamp(customZoom_, kMinZoom, kMaxZoom);
    }

    const int refIdx = std::clamp(
        viewMode_ == PdfViewMode::SinglePage ? singlePageIndex_ : currentPageIndex(viewportH),
        0,
        pageCount() - 1);
    const float availW = std::max(80.0f, viewportW - 2.0f * kOuterPadDip);
    const float availH = std::max(80.0f, viewportH - 2.0f * kOuterPadDip);

    float refW = 0.0f;
    float refH = 0.0f;
    if (viewMode_ == PdfViewMode::TwoPageFacing && pageCount() > 1) {
        // Facing spreads pair (0,1), (2,3), ...
        const int leftIdx = (refIdx / 2) * 2;
        const int rightIdx = leftIdx + 1;
        const auto [lw, lh] = rotatedPageSizePts(leftIdx);
        refW = lw * kPointsToDip;
        refH = lh * kPointsToDip;
        if (rightIdx < pageCount()) {
            const auto [rw, rh] = rotatedPageSizePts(rightIdx);
            refW += rw * kPointsToDip + kFacingGapDip;
            refH = std::max(refH, rh * kPointsToDip);
        }
    } else {
        const auto [pw, ph] = rotatedPageSizePts(refIdx);
        refW = pw * kPointsToDip;
        refH = ph * kPointsToDip;
    }

    if (refW <= 1.0f || refH <= 1.0f) return 1.0f;

    float z = 1.0f;
    if (zoomMode_ == PdfZoomMode::FitWidth) {
        z = availW / refW;
    } else {
        z = std::min(availW / refW, availH / refH);
    }
    return std::clamp(z, kMinZoom, kMaxZoom);
}

void PdfPageLayout::rebuild(float viewportW, float viewportH) {
    boxes_.clear();
    contentWidth_ = 0.0f;
    contentHeight_ = 0.0f;
    if (rawPages_.empty()) {
        scrollX_ = 0.0f;
        scrollY_ = 0.0f;
        return;
    }

    effectiveZoom_ = computeEffectiveZoom(viewportW, viewportH);
    const float scale = kPointsToDip * effectiveZoom_;

    if (viewMode_ == PdfViewMode::SinglePage) {
        singlePageIndex_ = std::clamp(singlePageIndex_, 0, pageCount() - 1);
        const auto [wPts, hPts] = rotatedPageSizePts(singlePageIndex_);
        const float w = wPts * scale;
        const float h = hPts * scale;
        boxes_.resize(static_cast<size_t>(pageCount()));
        for (int i = 0; i < pageCount(); ++i) {
            const auto [pw, ph] = rotatedPageSizePts(i);
            boxes_[static_cast<size_t>(i)] = {i, kOuterPadDip, kOuterPadDip, pw * scale, ph * scale};
        }
        contentWidth_ = w + 2.0f * kOuterPadDip;
        contentHeight_ = h + 2.0f * kOuterPadDip;
        clampScroll(viewportW, viewportH);
        return;
    }

    boxes_.resize(static_cast<size_t>(pageCount()));

    if (viewMode_ == PdfViewMode::ContinuousScroll) {
        float maxW = 0.0f;
        for (int i = 0; i < pageCount(); ++i) {
            const auto [wPts, hPts] = rotatedPageSizePts(i);
            maxW = std::max(maxW, wPts * scale);
        }
        contentWidth_ = maxW + 2.0f * kOuterPadDip;
        float y = kOuterPadDip;
        for (int i = 0; i < pageCount(); ++i) {
            const auto [wPts, hPts] = rotatedPageSizePts(i);
            const float w = wPts * scale;
            const float h = hPts * scale;
            const float x = (contentWidth_ - w) * 0.5f;
            boxes_[static_cast<size_t>(i)] = {i, x, y, w, h};
            y += h + kPageGapDip;
        }
        contentHeight_ = std::max(0.0f, y - kPageGapDip + kOuterPadDip);
    } else {
        // Two-page facing spread: pairs (0,1), (2,3), ...
        float maxRowW = 0.0f;
        for (int i = 0; i < pageCount(); i += 2) {
            const auto [lw, lh] = rotatedPageSizePts(i);
            float rowW = lw * scale;
            if (i + 1 < pageCount()) {
                const auto [rw, rh] = rotatedPageSizePts(i + 1);
                rowW += kFacingGapDip + rw * scale;
            }
            maxRowW = std::max(maxRowW, rowW);
        }
        contentWidth_ = maxRowW + 2.0f * kOuterPadDip;
        float y = kOuterPadDip;
        for (int i = 0; i < pageCount(); i += 2) {
            const auto [lwPts, lhPts] = rotatedPageSizePts(i);
            const float lw = lwPts * scale;
            const float lh = lhPts * scale;
            if (i + 1 < pageCount()) {
                const auto [rwPts, rhPts] = rotatedPageSizePts(i + 1);
                const float rw = rwPts * scale;
                const float rh = rhPts * scale;
                const float rowW = lw + kFacingGapDip + rw;
                const float rowH = std::max(lh, rh);
                const float startX = (contentWidth_ - rowW) * 0.5f;
                boxes_[static_cast<size_t>(i)] = {i, startX, y + (rowH - lh) * 0.5f, lw, lh};
                boxes_[static_cast<size_t>(i + 1)] = {i + 1, startX + lw + kFacingGapDip, y + (rowH - rh) * 0.5f, rw, rh};
                y += rowH + kPageGapDip;
            } else {
                const float x = (contentWidth_ - lw) * 0.5f;
                boxes_[static_cast<size_t>(i)] = {i, x, y, lw, lh};
                y += lh + kPageGapDip;
            }
        }
        contentHeight_ = std::max(0.0f, y - kPageGapDip + kOuterPadDip);
    }

    clampScroll(viewportW, viewportH);
}

void PdfPageLayout::setViewMode(PdfViewMode mode, float viewportW, float viewportH) {
    if (viewMode_ == mode) return;
    const int anchorPage = currentPageIndex(viewportH);
    viewMode_ = mode;
    singlePageIndex_ = std::clamp(anchorPage, 0, std::max(0, pageCount() - 1));
    rebuild(viewportW, viewportH);
    jumpToPage(anchorPage, viewportW, viewportH, 0.0f);
}

void PdfPageLayout::setZoomMode(PdfZoomMode mode, float viewportW, float viewportH) {
    const int anchorPage = currentPageIndex(viewportH);
    float yFrac = 0.0f;
    if (auto rc = pageRectInViewport(anchorPage, viewportW, viewportH)) {
        const float h = rc->bottom - rc->top;
        if (h > 1.0f) {
            yFrac = std::clamp((0.0f - rc->top) / h, 0.0f, 1.0f);
        }
    }
    zoomMode_ = mode;
    rebuild(viewportW, viewportH);
    jumpToPage(anchorPage, viewportW, viewportH, yFrac);
}

void PdfPageLayout::setCustomZoom(float zoom, float viewportW, float viewportH) {
    setZoomAroundPoint(zoom, viewportW * 0.5f, viewportH * 0.5f, viewportW, viewportH);
}

void PdfPageLayout::setZoomAroundPoint(float newZoom, float viewX, float viewY, float viewportW, float viewportH) {
    const float clamped = std::clamp(newZoom, kMinZoom, kMaxZoom);
    if (rawPages_.empty()) {
        zoomMode_ = PdfZoomMode::Custom;
        customZoom_ = clamped;
        effectiveZoom_ = clamped;
        return;
    }

    // Remember the normalized anchor point on the page under (viewX, viewY) (or current center page).
    int anchorPage = currentPageIndex(viewportH);
    float normX = 0.5f;
    float normY = 0.0f;
    if (auto hit = hitTest(viewX, viewY, viewportW, viewportH)) {
        anchorPage = hit->pageIndex;
        normX = hit->pageW > 1.0f ? (hit->localX / hit->pageW) : 0.5f;
        normY = hit->pageH > 1.0f ? (hit->localY / hit->pageH) : 0.0f;
    } else if (auto rc = pageRectInViewport(anchorPage, viewportW, viewportH)) {
        const float w = rc->right - rc->left;
        const float h = rc->bottom - rc->top;
        normX = w > 1.0f ? (viewX - rc->left) / w : 0.5f;
        normY = h > 1.0f ? (viewY - rc->top) / h : 0.0f;
    }

    zoomMode_ = PdfZoomMode::Custom;
    customZoom_ = clamped;
    rebuild(viewportW, viewportH);

    if (anchorPage >= 0 && anchorPage < static_cast<int>(boxes_.size())) {
        const auto& b = boxes_[static_cast<size_t>(anchorPage)];
        const float targetContentX = b.x + normX * b.width;
        const float targetContentY = b.y + normY * b.height;
        const float offX = horizontalCenterOffset(viewportW);
        const float offY = verticalCenterOffset(viewportH);
        scrollX_ = targetContentX + offX - viewX;
        scrollY_ = targetContentY + offY - viewY;
        clampScroll(viewportW, viewportH);
    }
}

void PdfPageLayout::setQuarterTurns(int turns, float viewportW, float viewportH) {
    const int normalized = normTurns(turns);
    if (quarterTurns_ == normalized) return;
    const int anchorPage = currentPageIndex(viewportH);
    quarterTurns_ = normalized;
    rebuild(viewportW, viewportH);
    jumpToPage(anchorPage, viewportW, viewportH, 0.0f);
}

void PdfPageLayout::rotateBy(int deltaTurns, float viewportW, float viewportH) {
    setQuarterTurns(quarterTurns_ + deltaTurns, viewportW, viewportH);
}

float PdfPageLayout::horizontalCenterOffset(float viewportW) const noexcept {
    return (contentWidth_ < viewportW) ? (viewportW - contentWidth_) * 0.5f : 0.0f;
}

float PdfPageLayout::verticalCenterOffset(float viewportH) const noexcept {
    return (contentHeight_ < viewportH) ? (viewportH - contentHeight_) * 0.5f : 0.0f;
}

float PdfPageLayout::maxScrollX(float viewportW) const noexcept {
    return std::max(0.0f, contentWidth_ - viewportW);
}

float PdfPageLayout::maxScrollY(float viewportH) const noexcept {
    return std::max(0.0f, contentHeight_ - viewportH);
}

void PdfPageLayout::clampScroll(float viewportW, float viewportH) {
    scrollX_ = std::clamp(scrollX_, 0.0f, maxScrollX(viewportW));
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScrollY(viewportH));
}

void PdfPageLayout::scrollBy(float dx, float dy, float viewportW, float viewportH) {
    scrollX_ += dx;
    scrollY_ += dy;
    clampScroll(viewportW, viewportH);
}

void PdfPageLayout::setScroll(float sx, float sy, float viewportW, float viewportH) {
    scrollX_ = sx;
    scrollY_ = sy;
    clampScroll(viewportW, viewportH);
}

void PdfPageLayout::jumpToPage(int pageIndex, float viewportW, float viewportH, float yFractionFromTop) {
    if (rawPages_.empty()) return;
    const int target = std::clamp(pageIndex, 0, pageCount() - 1);
    const float frac = std::clamp(yFractionFromTop, 0.0f, 1.0f);

    if (viewMode_ == PdfViewMode::SinglePage) {
        singlePageIndex_ = target;
        rebuild(viewportW, viewportH);
        const auto& b = boxes_[static_cast<size_t>(target)];
        scrollX_ = 0.0f;
        scrollY_ = std::max(0.0f, b.y + frac * b.height - kOuterPadDip);
        clampScroll(viewportW, viewportH);
        return;
    }

    if (boxes_.size() != rawPages_.size()) {
        rebuild(viewportW, viewportH);
    }
    const auto& b = boxes_[static_cast<size_t>(target)];
    scrollY_ = std::max(0.0f, b.y + frac * b.height - kOuterPadDip * 0.6f);
    clampScroll(viewportW, viewportH);
}

void PdfPageLayout::stepPage(int delta, float viewportW, float viewportH) {
    if (rawPages_.empty() || delta == 0) return;
    const int cur = currentPageIndex(viewportH);
    const int step = (viewMode_ == PdfViewMode::TwoPageFacing) ? (delta * 2) : delta;
    jumpToPage(cur + step, viewportW, viewportH, 0.0f);
}

void PdfPageLayout::scrollRectIntoView(
    int pageIndex,
    float localLeft,
    float localTop,
    float localRight,
    float localBottom,
    float viewportW,
    float viewportH) {
    if (pageIndex < 0 || pageIndex >= pageCount()) return;
    if (viewMode_ == PdfViewMode::SinglePage && singlePageIndex_ != pageIndex) {
        singlePageIndex_ = pageIndex;
        rebuild(viewportW, viewportH);
    }
    if (boxes_.size() != rawPages_.size()) return;

    const auto& b = boxes_[static_cast<size_t>(pageIndex)];
    const float margin = 48.0f;
    const float docTop = b.y + localTop;
    const float docBottom = b.y + localBottom;
    const float docLeft = b.x + localLeft;
    const float docRight = b.x + localRight;

    const float viewTop = scrollY_;
    const float viewBottom = scrollY_ + viewportH;
    if (docTop < viewTop + margin || docBottom > viewBottom - margin) {
        const float midY = (docTop + docBottom) * 0.5f;
        scrollY_ = midY - viewportH * 0.35f;
    }

    const float viewLeft = scrollX_;
    const float viewRight = scrollX_ + viewportW;
    if (docLeft < viewLeft + margin || docRight > viewRight - margin) {
        const float midX = (docLeft + docRight) * 0.5f;
        scrollX_ = midX - viewportW * 0.5f;
    }
    clampScroll(viewportW, viewportH);
}

int PdfPageLayout::currentPageIndex(float viewportH) const noexcept {
    if (boxes_.empty()) return 0;
    if (viewMode_ == PdfViewMode::SinglePage) {
        return std::clamp(singlePageIndex_, 0, pageCount() - 1);
    }

    const float centerY = scrollY_ + viewportH * 0.42f;
    // Binary search for the first page whose bottom >= centerY (boxes are monotonically ordered in y by row).
    int lo = 0;
    int hi = static_cast<int>(boxes_.size()) - 1;
    while (lo < hi) {
        const int mid = lo + (hi - lo) / 2;
        if (boxes_[static_cast<size_t>(mid)].y + boxes_[static_cast<size_t>(mid)].height + kPageGapDip * 0.5f < centerY) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return std::clamp(lo, 0, pageCount() - 1);
}

std::vector<int> PdfPageLayout::visiblePageIndices(
    float /*viewportW*/,
    float viewportH,
    float verticalMarginDip) const {
    std::vector<int> out;
    if (boxes_.empty()) return out;

    if (viewMode_ == PdfViewMode::SinglePage) {
        out.push_back(std::clamp(singlePageIndex_, 0, pageCount() - 1));
        return out;
    }

    const float offY = verticalCenterOffset(viewportH);
    const float minY = scrollY_ - offY - verticalMarginDip;
    const float maxY = scrollY_ - offY + viewportH + verticalMarginDip;

    // Binary search first index whose bottom >= minY (step back 1 for TwoPageFacing odd/even row height diff).
    int lo = 0;
    int hi = static_cast<int>(boxes_.size());
    while (lo < hi) {
        const int mid = lo + (hi - lo) / 2;
        if (boxes_[static_cast<size_t>(mid)].y + boxes_[static_cast<size_t>(mid)].height < minY) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    int start = std::max(0, lo - 1);
    for (int i = start; i < static_cast<int>(boxes_.size()); ++i) {
        const auto& b = boxes_[static_cast<size_t>(i)];
        if (b.y > maxY) {
            // In TwoPageFacing, the next paired page could have a slightly smaller y if shorter; check +1 before stopping.
            if (viewMode_ == PdfViewMode::TwoPageFacing && (i % 2 == 0) && (i + 1) < static_cast<int>(boxes_.size())) {
                const auto& nb = boxes_[static_cast<size_t>(i + 1)];
                if (nb.y <= maxY && nb.y + nb.height >= minY) {
                    continue;
                }
            }
            break;
        }
        if (b.y + b.height >= minY) {
            out.push_back(i);
        }
    }
    return out;
}

std::optional<D2D1_RECT_F> PdfPageLayout::pageRectInViewport(
    int pageIndex,
    float viewportW,
    float viewportH) const noexcept {
    if (pageIndex < 0 || pageIndex >= static_cast<int>(boxes_.size())) return std::nullopt;
    if (viewMode_ == PdfViewMode::SinglePage && pageIndex != singlePageIndex_) return std::nullopt;

    const auto& b = boxes_[static_cast<size_t>(pageIndex)];
    const float left = b.x + horizontalCenterOffset(viewportW) - scrollX_;
    const float top = b.y + verticalCenterOffset(viewportH) - scrollY_;
    return D2D1::RectF(left, top, left + b.width, top + b.height);
}

std::optional<PdfPageHit> PdfPageLayout::hitTest(
    float viewX,
    float viewY,
    float viewportW,
    float viewportH) const noexcept {
    if (boxes_.empty()) return std::nullopt;

    const auto visible = visiblePageIndices(viewportW, viewportH, 0.0f);
    for (int idx : visible) {
        auto rc = pageRectInViewport(idx, viewportW, viewportH);
        if (!rc) continue;
        if (viewX >= rc->left && viewX <= rc->right && viewY >= rc->top && viewY <= rc->bottom) {
            return PdfPageHit{
                idx,
                viewX - rc->left,
                viewY - rc->top,
                rc->right - rc->left,
                rc->bottom - rc->top,
            };
        }
    }
    return std::nullopt;
}

} // namespace fastsnip
