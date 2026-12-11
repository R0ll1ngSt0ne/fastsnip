#pragma once

#include "model/CaptureDocument.h"
#include "ui/EditorTheme.h"

#include <cstdint>
#include <optional>
#include <string>

namespace fastsnip {

struct ToolEventOutcome {
    bool needsRepaint = false;
    bool capturePointer = false;
    bool releasePointer = false;
    bool startCaretTimer = false;
    bool stopCaretTimer = false;
    bool invalidateBitmap = false;
    bool titleChanged = false;
    bool zoomFitRequested = false;
    std::wstring toastMessage;
};

class CanvasToolController {
public:
    CanvasToolController() = default;

    void resetForNewDocument();
    void clearSelectionAndTransientState();

    // Tool configuration getters/setters
    ToolKind activeTool() const noexcept { return activeTool_; }
    ColorRGBA activeColor() const noexcept { return activeColor_; }
    float strokeWidth() const noexcept { return strokeWidth_; }
    bool shapeFilled() const noexcept { return shapeFilled_; }
    float textFontSize() const noexcept { return textFontSize_; }
    bool textBold() const noexcept { return textBold_; }
    bool textBackdrop() const noexcept { return textBackdrop_; }
    bool erasePixelsMode() const noexcept { return erasePixelsMode_; }
    bool applyAllFrames() const noexcept { return applyAllFrames_; }

    void setActiveTool(CaptureDocument& doc, ToolKind tool, ToolEventOutcome& out);
    void setColor(CaptureDocument& doc, ColorRGBA color);
    void setStrokeWidth(float w) noexcept { strokeWidth_ = std::clamp(w, 1.0f, 36.0f); }
    void toggleFilled() noexcept { shapeFilled_ = !shapeFilled_; }
    void toggleTextBold(CaptureDocument& doc);
    void toggleTextBackdrop(CaptureDocument& doc);
    void adjustTextSize(CaptureDocument& doc, float delta);
    void toggleErasePixelsMode() noexcept;
    void toggleApplyAllFrames() noexcept { applyAllFrames_ = !applyAllFrames_; }

    // Transient drawing / overlay state for renderer
    bool isDrawing() const noexcept { return isDrawing_; }
    const Annotation* activeDraft() const noexcept { return isDrawing_ ? &draftAnn_ : nullptr; }
    std::optional<uint64_t> selectedAnnotationId() const noexcept { return selectedAnnId_; }
    std::optional<uint64_t> editingTextId() const noexcept { return editingTextId_; }
    bool caretVisible() const noexcept { return caretVisible_; }
    void toggleCaretBlink() noexcept { caretVisible_ = !caretVisible_; }

    bool hasCropBox() const noexcept { return hasCropBox_; }
    const PixelRect& pendingCrop() const noexcept { return pendingCrop_; }
    bool draggingSplitTear() const noexcept { return draggingSplitTear_; }
    Vec2 tearDragStart() const noexcept { return tearDragStart_; }
    Vec2 tearDragCurr() const noexcept { return tearDragCurr_; }

    // Actions
    ToolEventOutcome onPointerDown(CaptureDocument& doc, Vec2 imgPt, float zoom);
    ToolEventOutcome onPointerMove(CaptureDocument& doc, Vec2 imgPt, bool shiftHeld);
    ToolEventOutcome onPointerUp(CaptureDocument& doc, uint32_t tickSeed);
    ToolEventOutcome onTextChar(CaptureDocument& doc, wchar_t ch, bool ctrlHeld);
    ToolEventOutcome commitTextEdit(CaptureDocument& doc);
    ToolEventOutcome applyPendingCrop(CaptureDocument& doc);
    ToolEventOutcome cancelPendingCrop();
    ToolEventOutcome deleteSelected(CaptureDocument& doc);
    bool handleEscape(CaptureDocument& doc, ToolEventOutcome& out);

private:
    ToolKind activeTool_ = ToolKind::Arrow;
    ColorRGBA activeColor_ = EditorPalette::kSwatches[0];
    float strokeWidth_ = 4.0f;
    bool shapeFilled_ = false;
    float textFontSize_ = 22.0f;
    bool textBold_ = true;
    bool textBackdrop_ = true;
    bool erasePixelsMode_ = false;
    bool applyAllFrames_ = true;

    bool isDrawing_ = false;
    bool eraseUndoPushed_ = false;
    Annotation draftAnn_{};
    std::optional<uint64_t> selectedAnnId_;
    bool draggingSelected_ = false;
    Vec2 dragLastImg_{};

    std::optional<uint64_t> editingTextId_;
    bool caretVisible_ = true;

    bool hasCropBox_ = false;
    bool draggingCrop_ = false;
    Vec2 cropAnchorImg_{};
    PixelRect pendingCrop_{};

    bool draggingSplitTear_ = false;
    Vec2 tearDragStart_{};
    Vec2 tearDragCurr_{};
};

} // namespace fastsnip
