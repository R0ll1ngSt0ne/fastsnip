#pragma once

#include "pdf/PdfDocument.h"

#include <d2d1.h>
#include <optional>
#include <utility>
#include <vector>

namespace fastsnip {

enum class PdfViewMode : int {
    ContinuousScroll = 0,
    SinglePage = 1,
    TwoPageFacing = 2,
};

enum class PdfZoomMode : int {
    FitWidth = 0,
    FitPage = 1,
    Custom = 2,
};

struct PdfPageBox {
    int pageIndex = 0;
    float x = 0.0f;      // Virtual canvas X (DIPs)
    float y = 0.0f;      // Virtual canvas Y (DIPs)
    float width = 0.0f;  // Rendered page width (DIPs)
    float height = 0.0f; // Rendered page height (DIPs)
};

struct PdfPageHit {
    int pageIndex = 0;
    float localX = 0.0f; // DIPs from page top-left
    float localY = 0.0f; // DIPs from page top-left
    float pageW = 0.0f;  // Page display width in DIPs
    float pageH = 0.0f;  // Page display height in DIPs
};

// Pure, UI-free virtual document layout and camera math engine supporting:
//   - Continuous vertical scroll, Single-Page, and Two-Page Facing (book spread) modes
//   - Heterogeneous page sizes and 90-degree rotations
//   - O(log N) visible-page culling for multi-thousand-page PDFs
//   - Cursor-anchored zoom and bidirectional viewport <-> page coordinate mapping
class PdfPageLayout {
public:
    static constexpr float kPointsToDip = 96.0f / 72.0f; // 1.333333 DIPs per PDF point at 100%
    static constexpr float kMinZoom = 0.25f;
    static constexpr float kMaxZoom = 8.0f;
    static constexpr float kPageGapDip = 18.0f;
    static constexpr float kFacingGapDip = 14.0f;
    static constexpr float kOuterPadDip = 22.0f;

    void setPages(const std::vector<PdfPageMetrics>& pages);
    void clear();

    int pageCount() const noexcept { return static_cast<int>(rawPages_.size()); }
    bool empty() const noexcept { return rawPages_.empty(); }

    PdfViewMode viewMode() const noexcept { return viewMode_; }
    PdfZoomMode zoomMode() const noexcept { return zoomMode_; }
    float zoom() const noexcept { return effectiveZoom_; }
    int quarterTurns() const noexcept { return quarterTurns_; }
    float scrollX() const noexcept { return scrollX_; }
    float scrollY() const noexcept { return scrollY_; }
    float contentWidth() const noexcept { return contentWidth_; }
    float contentHeight() const noexcept { return contentHeight_; }
    int singlePageIndex() const noexcept { return singlePageIndex_; }

    void setViewMode(PdfViewMode mode, float viewportW, float viewportH);
    void setZoomMode(PdfZoomMode mode, float viewportW, float viewportH);
    void setCustomZoom(float zoom, float viewportW, float viewportH);
    void setZoomAroundPoint(float newZoom, float viewX, float viewY, float viewportW, float viewportH);
    void setQuarterTurns(int turns, float viewportW, float viewportH);
    void rotateBy(int deltaTurns, float viewportW, float viewportH);

    void rebuild(float viewportW, float viewportH);
    void scrollBy(float dx, float dy, float viewportW, float viewportH);
    void setScroll(float sx, float sy, float viewportW, float viewportH);
    void clampScroll(float viewportW, float viewportH);

    // Navigates to a page; `yFractionFromTop` in [0..1] scrolls directly to a bookmark/match vertical band.
    void jumpToPage(int pageIndex, float viewportW, float viewportH, float yFractionFromTop = 0.0f);
    void stepPage(int delta, float viewportW, float viewportH);

    // Ensures a page-local DIP rectangle (e.g. a Ctrl+F search hit) is smoothly brought into view.
    void scrollRectIntoView(int pageIndex, float localLeft, float localTop, float localRight, float localBottom, float viewportW, float viewportH);

    // Primary active page currently centered in the viewport.
    int currentPageIndex(float viewportH) const noexcept;

    // Fast O(log N) visible page indices intersecting [0..viewportW] x [0..viewportH] (plus optional marginDip).
    std::vector<int> visiblePageIndices(float viewportW, float viewportH, float verticalMarginDip = 0.0f) const;

    // Returns the page's bounding rectangle in viewport-local DIPs (accounting for scroll and centering).
    std::optional<D2D1_RECT_F> pageRectInViewport(int pageIndex, float viewportW, float viewportH) const noexcept;

    // Hit-tests a viewport-local DIP coordinate against displayed pages.
    std::optional<PdfPageHit> hitTest(float viewX, float viewY, float viewportW, float viewportH) const noexcept;

    // Computes rotated page size in DIPs at the current effective zoom.
    std::pair<float, float> pageDisplaySizeDip(int pageIndex) const noexcept;
    std::pair<float, float> rotatedPageSizePts(int pageIndex) const noexcept;

    // Scrollbar range helpers.
    float maxScrollX(float viewportW) const noexcept;
    float maxScrollY(float viewportH) const noexcept;

private:
    float computeEffectiveZoom(float viewportW, float viewportH) const noexcept;
    float horizontalCenterOffset(float viewportW) const noexcept;
    float verticalCenterOffset(float viewportH) const noexcept;

    std::vector<PdfPageMetrics> rawPages_;
    std::vector<PdfPageBox> boxes_;

    PdfViewMode viewMode_ = PdfViewMode::ContinuousScroll;
    PdfZoomMode zoomMode_ = PdfZoomMode::FitWidth;
    float customZoom_ = 1.0f;
    float effectiveZoom_ = 1.0f;
    int quarterTurns_ = 0;

    int singlePageIndex_ = 0;
    float scrollX_ = 0.0f;
    float scrollY_ = 0.0f;
    float contentWidth_ = 0.0f;
    float contentHeight_ = 0.0f;
};

} // namespace fastsnip
