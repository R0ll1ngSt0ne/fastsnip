#pragma once

#include "pdf/PdfPageLayout.h"
#include "render/D2DContext.h"
#include "ui/EditorTheme.h"

#include <d2d1.h>
#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

enum class PdfChromeActionKind {
    None = 0,
    ToggleSidebar,
    OpenPdf,
    NavBack,
    NavForward,
    PrevPage,
    NextPage,
    GoToPage,
    ZoomOut,
    Zoom100,
    ZoomIn,
    FitWidth,
    FitPage,
    CycleViewMode,
    RotateCCW,
    RotateCW,
    ToggleDarkPaper,
    ToggleSearch,
    PrintPdf,
    DocumentInfo,
    ToggleFullscreen,
    OpenSettings,
    SnipPageToEditor,
};

struct PdfChromeState {
    bool hasDocument = false;
    bool sidebarOpen = false;
    bool searchOpen = false;
    bool darkPaper = false;
    bool isFullscreen = false;
    bool canNavBack = false;
    bool canNavForward = false;
    int currentPage1Based = 1;
    int totalPages = 0;
    float zoom = 1.0f;
    PdfViewMode viewMode = PdfViewMode::ContinuousScroll;
    PdfZoomMode zoomMode = PdfZoomMode::FitWidth;
};

// Sleek Light/Dark/System-themed Direct2D top bar (42 px) and minimal fullscreen floating pill
// for PdfReaderWindow, with crisp geometric vector icons and hover tooltips.
class PdfReaderChrome {
public:
    static constexpr float kTopBarH = 42.0f;

    explicit PdfReaderChrome(D2DContext& d2d);

    void layout(float windowW, float windowH, const PdfChromeState& state);
    void render(ID2D1RenderTarget* rt, float windowW, float windowH, const PdfChromeState& state) const;
    void renderTooltip(ID2D1RenderTarget* rt, float windowW) const;

    bool onMouseMove(float x, float y);
    void onMouseLeave();
    std::optional<PdfChromeActionKind> onMouseDown(float x, float y) const;
    bool isPointOverChrome(float x, float y) const noexcept;

    // Inspection helpers for tests
    bool hasAction(PdfChromeActionKind kind) const noexcept;
    D2D1_RECT_F rectForAction(PdfChromeActionKind kind) const noexcept;

private:
    struct BtnItem {
        D2D1_RECT_F rect{};
        PdfChromeActionKind action = PdfChromeActionKind::None;
        std::optional<IconId> icon;
        std::wstring label;
        std::wstring tooltip;
        bool enabled = true;
        bool active = false;
        bool primary = false;
    };

    static bool ptInRect(D2D1_RECT_F r, float x, float y) noexcept {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    D2DContext& d2d_;
    D2D1_RECT_F barRect_{};
    bool isFullscreenPill_ = false;
    std::vector<BtnItem> items_;
    std::vector<float> dividerXs_;
    int hoverIdx_ = -1;
};

} // namespace fastsnip
