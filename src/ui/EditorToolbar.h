#pragma once

#include "model/Annotation.h"
#include "model/TearEffect.h"
#include "render/D2DContext.h"
#include "ui/EditorTheme.h"

#include <d2d1.h>
#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

enum class ToolbarActionKind {
    SelectTool,
    Undo,
    Redo,
    Copy,
    Save,
    CopyContactSheet,
    SaveAllPng,
    SaveGif,
    SelectColor,
    PickCustomColor,
    SelectStrokeWidth,
    ToggleFilled,
    ToggleTextBold,
    ToggleTextBackdrop,
    TextSizeDown,
    TextSizeUp,
    ToggleEraseMode,
    CropApply,
    CropCancel,
    ToggleApplyAllFrames,
    TearToggleTop,
    TearToggleBottom,
    TearToggleLeft,
    TearToggleRight,
    TearToggleAll,
    TearClear,
    TearToggleShadow,
    TearRandomizeSeed,
    TearDepthDown,
    TearDepthUp,
    ZoomOut,
    Zoom100,
    ZoomIn,
    ZoomFit,
    TogglePixelGrid,
};

struct ToolbarAction {
    ToolbarActionKind kind;
    ToolKind tool = ToolKind::Select;
    ColorRGBA color{};
    float strokeWidth = 4.0f;
};

struct ToolbarState {
    ToolKind activeTool = ToolKind::Arrow;
    ColorRGBA activeColor = EditorPalette::kSwatches[0];
    float strokeWidth = 4.0f;
    bool shapeFilled = false;
    float textFontSize = 22.0f;
    bool textBold = true;
    bool textBackdrop = true;
    bool erasePixelsMode = false;
    bool applyAllFrames = true;
    TearBorderConfig tearBorder{};
    bool canUndo = false;
    bool canRedo = false;
    bool isMultiFrame = false;
    bool hasPendingCrop = false;
    float zoom = 1.0f;
    bool showPixelGrid = true;
};

class EditorToolbar {
public:
    static constexpr float kPrimaryH = 44.0f;
    static constexpr float kSubH = 36.0f;
    static constexpr float kTotalH = kPrimaryH + kSubH;

    explicit EditorToolbar(D2DContext& d2d);

    void layout(float windowWidth, const ToolbarState& state);
    void render(ID2D1RenderTarget* rt, const ToolbarState& state) const;
    void renderTooltip(ID2D1RenderTarget* rt, float windowWidth) const;

    bool onMouseMove(float x, float y);
    void onMouseLeave();
    std::optional<ToolbarAction> onClick(float x, float y) const;

private:
    struct ButtonItem {
        D2D1_RECT_F rect{};
        ToolbarAction action{};
        std::optional<IconId> icon;
        std::wstring label;
        std::wstring tooltip;
        bool active = false;
        bool enabled = true;
        bool primary = false;
        bool isSwatch = false;
        ColorRGBA swatchColor{};
    };

    D2DContext& d2d_;
    float width_ = 0.0f;
    std::vector<ButtonItem> items_;
    int hoverIndex_ = -1;
};

} // namespace fastsnip
