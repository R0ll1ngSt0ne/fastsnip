#pragma once

#include "render/D2DContext.h"
#include "ui/EditorTheme.h"

#include <d2d1.h>
#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

enum class ViewerBarActionKind {
    None = 0,
    PrevImage,
    NextImage,
    ZoomOut,
    Zoom100,
    ZoomIn,
    ZoomFit,
    RotateCCW,
    RotateCW,
    CopyImage,
    PrintImage,
    ImageInfo,
    ToggleFullscreen,
    EnterEditMode,
};

struct ViewerBarState {
    bool hasDocument = false;
    bool hasGallery = false;
    bool isMultiFrame = false;
    bool isFullscreen = false;
    float zoom = 1.0f;
    std::wstring positionLabel; // e.g. L"255 / 1389" or L"Frame 1 / 12"
};

// Lightweight Light/Dark/System-themed floating Photo Viewer HUD:
//   - Centered translucent bottom control pill (Prev/Next, counter, Zoom, Rotate, Info, Print, Fullscreen, Edit)
//   - Subtle left/right edge chevron buttons for effortless mouse photo flipping when browsing a folder.
class ViewerOverlayBar {
public:
    static constexpr float kReservedBottomH = 66.0f;

    explicit ViewerOverlayBar(D2DContext& d2d);

    void layout(D2D1_RECT_F viewport, const ViewerBarState& state);
    void render(ID2D1RenderTarget* rt, const ViewerBarState& state) const;
    void renderTooltip(ID2D1RenderTarget* rt, float windowWidth) const;

    bool onMouseMove(float x, float y);
    void onMouseLeave();
    std::optional<ViewerBarActionKind> onMouseDown(float x, float y) const;
    bool isPointOverControls(float x, float y) const noexcept;

    // Inspection helpers for unit tests
    D2D1_RECT_F barRect() const noexcept { return barRect_; }
    bool hasAction(ViewerBarActionKind kind) const noexcept;
    D2D1_RECT_F rectForAction(ViewerBarActionKind kind) const noexcept;

private:
    struct ButtonItem {
        D2D1_RECT_F rect{};
        ViewerBarActionKind action = ViewerBarActionKind::None;
        std::optional<IconId> icon;
        std::wstring label;
        std::wstring tooltip;
        bool enabled = true;
        bool primary = false;
        bool active = false;
        bool isEdgeChevron = false;
    };

    static bool containsPt(D2D1_RECT_F r, float x, float y) noexcept {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    D2DContext& d2d_;
    D2D1_RECT_F viewport_{};
    D2D1_RECT_F barRect_{};
    D2D1_RECT_F positionRect_{};
    std::wstring positionText_;
    std::vector<ButtonItem> items_;
    int hoverIndex_ = -1;
};

} // namespace fastsnip
