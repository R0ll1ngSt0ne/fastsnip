#pragma once

#include "model/Annotation.h"
#include "model/TearEffect.h"
#include "model/ToolbarConfig.h"
#include "render/D2DContext.h"
#include "ui/CanvasToolController.h"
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
    ToggleRecents,
    ToggleLayers,
    OpenSettings,
    SelectColor,
    PickCustomColor,
    SelectStrokeWidth,
    SelectPixelateBlockSize,
    ToggleFilled,
    ToggleTextBold,
    ToggleTextBackdrop,
    TextSizeDown,
    TextSizeUp,
    CycleEraseMode,
    CycleCloneSoftness,
    CropApply,
    CropCancel,
    CropToSelection,
    ClearSelection,
    StartFreeTransform,
    TransformApply,
    TransformCancel,
    TransformToggleCutMode,
    TransformToggleLockAspect,
    TransformRotateMinus90,
    TransformRotateZero,
    TransformRotatePlus90,
    TransformReset,
    TransformWholeImage,
    ResizeImage,
    RotateCW,
    RotateCCW,
    FlipHorizontal,
    FlipVertical,
    ResetTransforms,
    PasteImage,
    Print,
    ImageInfo,
    ToggleFullscreen,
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
    int pixelateBlockSize = 12;
};

struct ToolbarState {
    ToolKind activeTool = ToolKind::Arrow;
    std::optional<AnnotationKind> selectedAnnotationKind;
    ColorRGBA activeColor = EditorPalette::kSwatches[0];
    float strokeWidth = 4.0f;
    float effectiveDiameter = 4.0f;
    int pixelateBlockSize = 12;
    bool shapeFilled = false;
    float textFontSize = 22.0f;
    bool textBold = true;
    bool textBackdrop = true;
    EraserMode eraserMode = EraserMode::SelectiveDrawing;
    float cloneSoftness = 0.35f;
    bool hasCloneSource = false;
    bool applyAllFrames = true;
    TearBorderConfig tearBorder{};
    bool canUndo = false;
    bool canRedo = false;
    bool isMultiFrame = false;
    bool hasPendingCrop = false;
    bool hasRegionSelection = false;
    PixelRect regionSelection{};
    bool recentsOpen = true;
    bool layersOpen = false;
    float zoom = 1.0f;
    bool showPixelGrid = true;
    ToolbarConfig config{};
    bool hasDocument = true;
    bool hasImageTransform = false;
    bool canPasteImage = false;
    bool isFullscreen = false;
    bool freeTransformActive = false;
    bool freeTransformCutMode = true;
    bool freeTransformLockAspect = false;
    float freeTransformAngleDeg = 0.0f;
};

class EditorToolbar {
public:
    static constexpr float kPrimaryH = 44.0f;
    static constexpr float kSubH = 36.0f;
    static constexpr float kTotalH = kPrimaryH + kSubH;

    explicit EditorToolbar(D2DContext& d2d);

    void setTopOffset(float y) noexcept { topOffset_ = y; }
    float topOffset() const noexcept { return topOffset_; }
    float bottomY() const noexcept { return topOffset_ + kTotalH; }

    void layout(float windowWidth, const ToolbarState& state);
    void render(ID2D1RenderTarget* rt, const ToolbarState& state) const;
    void renderTooltip(ID2D1RenderTarget* rt, float windowWidth) const;

    bool onMouseMove(float x, float y, std::optional<ToolbarAction>& outDraggedAction);
    void onMouseLeave();
    std::optional<ToolbarAction> onMouseDown(float x, float y);
    void onMouseUp();
    bool isDraggingSlider() const noexcept { return draggingSlider_; }

    // Right-click hit test on Row 1: returns ToolbarSlot of clicked button (ToolbarSlot::None on empty Row 1 space),
    // or std::nullopt if (x, y) is outside Row 1.
    std::optional<ToolbarSlot> hitTestPrimarySlot(float x, float y) const noexcept;

    // Inspection helpers for contextual UI regression tests
    bool hasColorSwatches() const noexcept;
    bool hasSizeSlider() const noexcept { return sliderMode_ != SliderMode::None; }
    bool hasPixelateSlider() const noexcept { return sliderMode_ == SliderMode::PixelateBlock; }
    bool hasButtonAction(ToolbarActionKind kind) const noexcept;
    D2D1_RECT_F rectForAction(ToolbarActionKind kind) const noexcept;
    bool isButtonEnabled(ToolbarActionKind kind) const noexcept;
    bool hasToolButton(ToolKind tool) const noexcept;
    bool isToolButtonEnabled(ToolKind tool) const noexcept;
    std::wstring tooltipForSwatchIndex(size_t idx) const;
    bool customColorButtonHasIcon() const noexcept;

private:
    enum class SliderMode { None, StrokeWidth, PixelateBlock };

    struct ButtonItem {
        D2D1_RECT_F rect{};
        ToolbarAction action{};
        ToolbarSlot slot = ToolbarSlot::None;
        std::optional<IconId> icon;
        float iconSize = IconSize::kToolbar;
        std::wstring label;
        std::wstring tooltip;
        bool active = false;
        bool enabled = true;
        bool primary = false;
        bool isSwatch = false;
        ColorRGBA swatchColor{};
    };

    float strokeWidthFromSliderX(float x) const noexcept;
    int pixelateBlockFromSliderX(float x) const noexcept;
    ToolbarAction makeSliderAction(float x) const noexcept;

    D2DContext& d2d_;
    float topOffset_ = 0.0f;
    float width_ = 0.0f;
    std::vector<ButtonItem> items_;
    std::vector<float> dividerXs_;
    int hoverIndex_ = -1;

    // Contextual continuous size slider (Stroke/Brush/Eraser 1..64 px OR Pixelate Block 4..48 px)
    SliderMode sliderMode_ = SliderMode::None;
    D2D1_RECT_F sliderRect_{};
    std::wstring sliderTooltip_;
    bool draggingSlider_ = false;
    bool sliderHovered_ = false;

    // Optional inline readout / hint on Row 2 (e.g., Text pt readout or Select-mode hint)
    std::wstring inlineReadoutText_;
    D2D1_RECT_F inlineReadoutRect_{};
    bool inlineReadoutMuted_ = false;
};

} // namespace fastsnip
