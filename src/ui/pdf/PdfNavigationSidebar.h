#pragma once

#include "pdf/PdfDocument.h"
#include "pdf/PdfTileCache.h"
#include "render/D2DContext.h"
#include "ui/EditorTheme.h"

#include <d2d1.h>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

enum class PdfSidebarTab : int {
    Thumbnails = 0,
    Bookmarks = 1,
};

enum class PdfSidebarActionKind {
    None = 0,
    JumpToPage,
    OpenUri,
    CloseSidebar,
};

struct PdfSidebarAction {
    PdfSidebarActionKind kind = PdfSidebarActionKind::None;
    int pageIndex = 0;
    bool hasY = false;
    float destY = 0.0f;
    std::wstring uri;
};

// Collapsible Light/Dark/System-themed left navigation panel for PdfReaderWindow:
//   - Tab 1: Virtualized Page Thumbnails (renders only visible rows on demand)
//   - Tab 2: Interactive collapsible PDF Outline / Bookmarks tree
class PdfNavigationSidebar {
public:
    static constexpr float kWidth = 232.0f;

    explicit PdfNavigationSidebar(D2DContext& d2d);

    void setDocument(const PdfDocument* doc);
    void clear();

    PdfSidebarTab activeTab() const noexcept { return activeTab_; }
    void setActiveTab(PdfSidebarTab tab) noexcept;
    void ensurePageVisibleInThumbs(int pageIndex, D2D1_RECT_F bounds);

    // Returns 0-based page indices whose thumbnails are currently visible in the sidebar viewport.
    std::vector<int> visibleThumbnailPages(D2D1_RECT_F bounds) const;

    using BitmapLookupFn = std::function<ID2D1Bitmap*(const std::shared_ptr<const PdfRenderedSurface>&)>;

    void render(
        ID2D1RenderTarget* rt,
        D2D1_RECT_F bounds,
        int activePageIndex,
        int quarterTurns,
        bool invertColors,
        PdfTileCache& tileCache,
        const BitmapLookupFn& bitmapForSurface);
    void renderTooltip(ID2D1RenderTarget* rt, D2D1_RECT_F bounds, float windowWidth) const;

    bool onMouseMove(float x, float y, D2D1_RECT_F bounds);
    void onMouseLeave();
    bool onMouseDown(float x, float y, D2D1_RECT_F bounds, PdfSidebarAction& outAction);
    bool onMouseWheel(int delta, float x, float y, D2D1_RECT_F bounds);

private:
    static constexpr float kHeaderH = 38.0f;
    static constexpr float kThumbCardH = 196.0f;
    static constexpr float kThumbGap = 10.0f;
    static constexpr float kBookmarkRowH = 28.0f;

    struct VisibleBookmarkRow {
        int bookmarkIndex = 0;
        int depth = 0;
        bool hasChildren = false;
        bool expanded = false;
    };

    void rebuildVisibleBookmarks();
    D2D1_RECT_F contentRect(D2D1_RECT_F bounds) const noexcept;
    D2D1_RECT_F tabButtonRect(D2D1_RECT_F bounds, int tabIndex) const noexcept;
    D2D1_RECT_F closeButtonRect(D2D1_RECT_F bounds) const noexcept;
    float maxScrollForActiveTab(D2D1_RECT_F bounds) const noexcept;
    void clampScroll(D2D1_RECT_F bounds) noexcept;

    static bool ptInRect(D2D1_RECT_F r, float x, float y) noexcept {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    D2DContext& d2d_;
    const PdfDocument* doc_ = nullptr;
    PdfSidebarTab activeTab_ = PdfSidebarTab::Thumbnails;

    float thumbScrollY_ = 0.0f;
    float bookmarkScrollY_ = 0.0f;
    int hoverThumbPage_ = -1;
    int hoverBookmarkRow_ = -1;
    int hoverTab_ = -1;
    bool hoverClose_ = false;

    std::vector<bool> bookmarkExpanded_;
    std::vector<VisibleBookmarkRow> visibleBookmarks_;
};

} // namespace fastsnip
