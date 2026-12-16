#pragma once

#include "model/CaptureDocument.h"
#include "ui/EditorTheme.h"
#include "ui/ImageRegionSelection.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace fastsnip {

enum class EraserMode : int {
    SelectiveDrawing = 0, // Circular brush attaches non-destructive dynamic masks to any touched vector layer
    ImagePixels = 1,      // Circular brush carves transparent holes in the base screenshot pixels
    WholeObject = 2,      // Removes entire touched annotation object
};

struct ToolEventOutcome {
    bool needsRepaint = false;
    bool capturePointer = false;
    bool releasePointer = false;
    bool startCaretTimer = false;
    bool stopCaretTimer = false;
    bool invalidateBitmap = false;
    bool titleChanged = false;
    bool zoomFitRequested = false;
    CanvasExpansion canvasExpansion{};
    std::wstring toastMessage;
};

class CanvasToolController {
public:
    CanvasToolController() = default;

    void resetForNewDocument();
    void clearSelectionAndTransientState();
    void clearForFrameSwitch(int imgW, int imgH) noexcept;

    ToolKind activeTool() const noexcept { return activeTool_; }
    ColorRGBA activeColor() const noexcept { return activeColor_; }
    float strokeWidth() const noexcept;
    float strokeWidthForTool(ToolKind tool) const noexcept;
    bool shapeFilled() const noexcept { return shapeFilled_; }
    float textFontSize() const noexcept { return textFontSize_; }
    bool textBold() const noexcept { return textBold_; }
    bool textBackdrop() const noexcept { return textBackdrop_; }
    int pixelateBlockSize() const noexcept { return pixelateBlockSize_; }
    EraserMode eraserMode() const noexcept { return eraserMode_; }
    float cloneSoftness() const noexcept { return cloneSoftness_; }
    bool hasCloneSource() const noexcept { return hasCloneSource_; }
    std::optional<Vec2> cloneSourcePreviewPoint(Vec2 cursorImg) const noexcept;
    void cycleCloneSoftness() noexcept;
    void clearCloneSource() noexcept { hasCloneSource_ = false; hasCloneOffset_ = false; }
    bool applyAllFrames() const noexcept { return applyAllFrames_; }

    std::optional<AnnotationKind> selectedAnnotationKind(const CaptureDocument& doc) const noexcept;
    bool usesPixelateSlider(const CaptureDocument& doc) const noexcept;
    bool usesTextSizing(const CaptureDocument& doc) const noexcept;
    bool hasAdjustableControlSize(const CaptureDocument& doc) const noexcept;

    // True for tools that render an Adobe-style circular brush/eraser cursor on the canvas.
    bool usesCircularCursor() const noexcept;
    // Exact diameter in image pixels matching what drawing/erasing actually paints.
    float effectiveBrushDiameter() const noexcept;

    void setActiveTool(CaptureDocument& doc, ToolKind tool, ToolEventOutcome& out);
    void setColor(CaptureDocument& doc, ColorRGBA color);
    ToolEventOutcome setStrokeWidth(CaptureDocument& doc, float w, bool recordUndo = true);
    void setPixelateBlockSize(CaptureDocument& doc, int blockPx, bool recordUndo = true);
    void beginContinuousStrokeEdit(CaptureDocument& doc);
    void endContinuousStrokeEdit() noexcept { continuousStrokeUndoPushed_ = false; }
    bool isHoveringControlHandle(const CaptureDocument& doc, Vec2 imgPt, float zoom) const noexcept;
    bool isHoveringAnnotation(const CaptureDocument& doc, Vec2 imgPt, float zoom) const noexcept;
    RegionDragMode hitTestRegionSelection(Vec2 imgPt, float zoom) const noexcept;
    bool hasRegionSelection() const noexcept { return regionSel_.hasSelection(); }
    bool isDraggingRegionSelection() const noexcept { return regionSel_.isDragging(); }
    const PixelRect& regionSelection() const noexcept { return regionSel_.rect(); }
    void clearRegionSelection() noexcept { regionSel_.clear(); }
    ToolEventOutcome selectAllImage(CaptureDocument& doc);
    ToolEventOutcome cropToRegionSelection(CaptureDocument& doc);
    void toggleFilled(CaptureDocument& doc);
    void toggleTextBold(CaptureDocument& doc);
    void toggleTextBackdrop(CaptureDocument& doc);
    ToolEventOutcome adjustTextSize(CaptureDocument& doc, float delta);
    void cycleEraserMode() noexcept;
    void toggleApplyAllFrames() noexcept { applyAllFrames_ = !applyAllFrames_; }

    bool isDrawing() const noexcept { return isDrawing_; }
    const Annotation* activeDraft() const noexcept { return (isDrawing_ && hasDraftAnn_) ? &draftAnn_ : nullptr; }
    std::optional<uint64_t> selectedAnnotationId() const noexcept { return selectedAnnId_; }
    std::optional<uint64_t> editingTextId() const noexcept { return editingTextId_; }
    bool caretVisible() const noexcept { return caretVisible_; }
    void toggleCaretBlink() noexcept { caretVisible_ = !caretVisible_; }

    bool hasCropBox() const noexcept { return hasCropBox_; }
    const PixelRect& pendingCrop() const noexcept { return pendingCrop_; }
    bool draggingSplitTear() const noexcept { return draggingSplitTear_; }
    Vec2 tearDragStart() const noexcept { return tearDragStart_; }
    Vec2 tearDragCurr() const noexcept { return tearDragCurr_; }

    ToolEventOutcome onPointerDown(CaptureDocument& doc, Vec2 imgPt, float zoom, bool shiftHeld = false, bool altHeld = false);
    ToolEventOutcome onPointerMove(CaptureDocument& doc, Vec2 imgPt, bool shiftHeld);
    ToolEventOutcome onPointerUp(CaptureDocument& doc, uint32_t tickSeed);
    ToolEventOutcome onTextChar(CaptureDocument& doc, wchar_t ch, bool ctrlHeld);
    ToolEventOutcome commitTextEdit(CaptureDocument& doc);
    ToolEventOutcome applyPendingCrop(CaptureDocument& doc);
    ToolEventOutcome cancelPendingCrop();
    ToolEventOutcome deleteSelected(CaptureDocument& doc);
    bool selectAnnotationById(CaptureDocument& doc, uint64_t id);
    bool handleEscape(CaptureDocument& doc, ToolEventOutcome& out);

private:
    static constexpr size_t kToolSizeSlotCount = 10;
    static size_t sizeSlotForTool(ToolKind tool) noexcept;
    ToolKind toolForEraserMode(EraserMode mode) const noexcept;
    static void expandCanvasIfNeeded(CaptureDocument& doc, ToolEventOutcome& out);
    static void mergeOutcome(ToolEventOutcome& dst, const ToolEventOutcome& src);

    ToolKind activeTool_ = ToolKind::Arrow;
    ColorRGBA activeColor_ = EditorPalette::kSwatches[0];
    // Independent per-tool stroke/brush sizes:
    // [0:Pen, 1:Highlighter, 2:Arrow, 3:Line, 4:Rect, 5:Ellipse, 6:StepBadge, 7:CloneStamp, 8:Eraser, 9:Fallback]
    std::array<float, kToolSizeSlotCount> toolSizes_{
        4.0f, 6.0f, 4.0f, 4.0f, 4.0f, 4.0f, 5.0f, 10.0f, 8.0f, 4.0f
    };
    float selectedStrokeWidth_ = 4.0f;
    bool shapeFilled_ = false;
    float textFontSize_ = 22.0f;
    bool textBold_ = true;
    bool textBackdrop_ = true;
    int pixelateBlockSize_ = 12;
    EraserMode eraserMode_ = EraserMode::SelectiveDrawing;
    float cloneSoftness_ = 0.35f;
    bool hasCloneSource_ = false;
    bool hasCloneOffset_ = false;
    Vec2 cloneAnchorImg_{};
    Vec2 cloneActiveOffset_{};
    bool applyAllFrames_ = true;

    bool isDrawing_ = false;
    bool hasDraftAnn_ = false;
    bool eraseUndoPushed_ = false;
    bool eraseStrokeActive_ = false;
    Vec2 lastEraseImgPt_{};

    Annotation draftAnn_{};
    std::optional<uint64_t> selectedAnnId_;
    bool draggingSelected_ = false;
    HandleKind activeHandle_ = HandleKind::None;
    Annotation reshapeOrigAnn_{};
    Vec2 dragLastImg_{};
    bool continuousStrokeUndoPushed_ = false;

    std::optional<uint64_t> editingTextId_;
    bool caretVisible_ = true;

    bool hasCropBox_ = false;
    bool draggingCrop_ = false;
    Vec2 cropAnchorImg_{};
    PixelRect pendingCrop_{};
    ImageRegionSelection regionSel_{};

    bool draggingSplitTear_ = false;
    Vec2 tearDragStart_{};
    Vec2 tearDragCurr_{};
};

} // namespace fastsnip
