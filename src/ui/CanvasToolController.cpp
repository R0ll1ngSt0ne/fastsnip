#include "ui/CanvasToolController.h"

#include <algorithm>
#include <cmath>

namespace fastsnip {

void CanvasToolController::resetForNewDocument() {
    clearSelectionAndTransientState();
    editingTextId_.reset();
    hasCropBox_ = false;
    draggingCrop_ = false;
    draggingSplitTear_ = false;
}

void CanvasToolController::clearSelectionAndTransientState() {
    selectedAnnId_.reset();
    draggingSelected_ = false;
    isDrawing_ = false;
    eraseUndoPushed_ = false;
}

void CanvasToolController::setActiveTool(CaptureDocument& doc, ToolKind tool, ToolEventOutcome& out) {
    auto commitOut = commitTextEdit(doc);
    out.stopCaretTimer = out.stopCaretTimer || commitOut.stopCaretTimer;
    if (tool != ToolKind::Crop) {
        hasCropBox_ = false;
        draggingCrop_ = false;
    }
    if (tool != ToolKind::Tear) {
        draggingSplitTear_ = false;
    }
    if (tool != ToolKind::Select) {
        selectedAnnId_.reset();
    }
    activeTool_ = tool;
    out.needsRepaint = true;
}

void CanvasToolController::setColor(CaptureDocument& doc, ColorRGBA color) {
    activeColor_ = color;
    if (doc.empty()) return;
    if (editingTextId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*editingTextId_)) a->color = activeColor_;
    } else if (selectedAnnId_.has_value()) {
        doc.pushUndoSingleFrame(doc.activeIndex());
        if (auto* a = doc.activeFrame().findAnnotation(*selectedAnnId_)) a->color = activeColor_;
    }
}

void CanvasToolController::toggleTextBold(CaptureDocument& doc) {
    textBold_ = !textBold_;
    if (!doc.empty() && editingTextId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*editingTextId_)) a->bold = textBold_;
    }
}

void CanvasToolController::toggleTextBackdrop(CaptureDocument& doc) {
    textBackdrop_ = !textBackdrop_;
    if (!doc.empty() && editingTextId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*editingTextId_)) a->textBackdrop = textBackdrop_;
    }
}

void CanvasToolController::adjustTextSize(CaptureDocument& doc, float delta) {
    textFontSize_ = std::clamp(textFontSize_ + delta, 10.0f, 72.0f);
    if (!doc.empty() && editingTextId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*editingTextId_)) a->fontSize = textFontSize_;
    }
}

void CanvasToolController::toggleErasePixelsMode() noexcept {
    erasePixelsMode_ = !erasePixelsMode_;
    activeTool_ = erasePixelsMode_ ? ToolKind::ErasePixel : ToolKind::EraseAnnotation;
}

ToolEventOutcome CanvasToolController::commitTextEdit(CaptureDocument& doc) {
    ToolEventOutcome out;
    if (!editingTextId_.has_value() || doc.empty()) return out;
    if (auto* ann = doc.activeFrame().findAnnotation(*editingTextId_)) {
        if (ann->text.empty()) {
            doc.activeFrame().removeAnnotation(*editingTextId_);
        }
    }
    editingTextId_.reset();
    out.stopCaretTimer = true;
    out.needsRepaint = true;
    return out;
}

ToolEventOutcome CanvasToolController::applyPendingCrop(CaptureDocument& doc) {
    ToolEventOutcome out;
    if (doc.empty() || !hasCropBox_ || pendingCrop_.isEmpty()) return out;
    if (doc.cropActiveOrAll(pendingCrop_, applyAllFrames_)) {
        hasCropBox_ = false;
        out.invalidateBitmap = true;
        out.zoomFitRequested = true;
        out.titleChanged = true;
        out.needsRepaint = true;
        out.toastMessage = (applyAllFrames_ && doc.frameCount() > 1) ? L"Cropped all frames!" : L"Cropped!";
    }
    return out;
}

ToolEventOutcome CanvasToolController::cancelPendingCrop() {
    ToolEventOutcome out;
    hasCropBox_ = false;
    draggingCrop_ = false;
    out.needsRepaint = true;
    return out;
}

ToolEventOutcome CanvasToolController::deleteSelected(CaptureDocument& doc) {
    ToolEventOutcome out;
    if (!selectedAnnId_.has_value() || doc.empty()) return out;
    doc.pushUndoSingleFrame(doc.activeIndex());
    doc.activeFrame().removeAnnotation(*selectedAnnId_);
    selectedAnnId_.reset();
    out.needsRepaint = true;
    return out;
}

bool CanvasToolController::handleEscape(CaptureDocument& doc, ToolEventOutcome& out) {
    if (editingTextId_.has_value()) {
        out = commitTextEdit(doc);
        return true;
    }
    if (hasCropBox_) {
        out = cancelPendingCrop();
        return true;
    }
    if (selectedAnnId_.has_value()) {
        selectedAnnId_.reset();
        out.needsRepaint = true;
        return true;
    }
    return false;
}

ToolEventOutcome CanvasToolController::onPointerDown(CaptureDocument& doc, Vec2 imgPt, float zoom) {
    ToolEventOutcome out;
    if (doc.empty()) return out;

    if (editingTextId_.has_value()) {
        out = commitTextEdit(doc);
    }

    if (activeTool_ == ToolKind::Select) {
        const auto hit = doc.activeFrame().hitTestTopAnnotation(imgPt, 7.0f / std::max(0.25f, zoom));
        selectedAnnId_ = hit;
        if (hit.has_value()) {
            doc.pushUndoSingleFrame(doc.activeIndex());
            draggingSelected_ = true;
            dragLastImg_ = imgPt;
            out.capturePointer = true;
        }
        out.needsRepaint = true;
        return out;
    }

    if (activeTool_ == ToolKind::Text) {
        doc.pushUndoSingleFrame(doc.activeIndex());
        Annotation ann;
        ann.kind = AnnotationKind::Text;
        ann.color = activeColor_;
        ann.start = imgPt;
        ann.fontSize = textFontSize_;
        ann.bold = textBold_;
        ann.textBackdrop = textBackdrop_;
        editingTextId_ = doc.activeFrame().addAnnotation(std::move(ann));
        caretVisible_ = true;
        out.startCaretTimer = true;
        out.needsRepaint = true;
        return out;
    }

    if (activeTool_ == ToolKind::StepBadge) {
        doc.pushUndoSingleFrame(doc.activeIndex());
        Annotation ann;
        ann.kind = AnnotationKind::StepBadge;
        ann.color = activeColor_;
        ann.strokeWidth = strokeWidth_;
        ann.start = imgPt;
        doc.activeFrame().addAnnotation(std::move(ann));
        out.needsRepaint = true;
        return out;
    }

    if (activeTool_ == ToolKind::Crop) {
        draggingCrop_ = true;
        hasCropBox_ = true;
        cropAnchorImg_ = imgPt;
        pendingCrop_ = {static_cast<int>(imgPt.x), static_cast<int>(imgPt.y), 0, 0};
        out.capturePointer = true;
        out.needsRepaint = true;
        return out;
    }

    if (activeTool_ == ToolKind::Tear) {
        draggingSplitTear_ = true;
        tearDragStart_ = imgPt;
        tearDragCurr_ = imgPt;
        out.capturePointer = true;
        out.needsRepaint = true;
        return out;
    }

    if (activeTool_ == ToolKind::EraseAnnotation) {
        isDrawing_ = true;
        eraseUndoPushed_ = false;
        out.capturePointer = true;
        const float rad = std::max(8.0f, strokeWidth_);
        if (doc.activeFrame().hitTestTopAnnotation(imgPt, rad)) {
            doc.pushUndoSingleFrame(doc.activeIndex());
            eraseUndoPushed_ = true;
            doc.activeFrame().eraseAnnotationsAt(imgPt, rad);
            out.needsRepaint = true;
        }
        return out;
    }

    // Standard drawing tools
    isDrawing_ = true;
    draftAnn_ = {};
    draftAnn_.color = activeColor_;
    draftAnn_.strokeWidth = activeTool_ == ToolKind::ErasePixel ? std::max(14.0f, strokeWidth_ * 2.5f) : strokeWidth_;
    draftAnn_.filled = shapeFilled_;
    draftAnn_.start = imgPt;
    draftAnn_.end = imgPt;

    switch (activeTool_) {
        case ToolKind::Pen: draftAnn_.kind = AnnotationKind::Pen; draftAnn_.points.push_back(imgPt); break;
        case ToolKind::Highlighter: draftAnn_.kind = AnnotationKind::Highlighter; draftAnn_.points.push_back(imgPt); break;
        case ToolKind::Arrow: draftAnn_.kind = AnnotationKind::Arrow; break;
        case ToolKind::Line: draftAnn_.kind = AnnotationKind::Line; break;
        case ToolKind::Rect: draftAnn_.kind = AnnotationKind::Rect; break;
        case ToolKind::Ellipse: draftAnn_.kind = AnnotationKind::Ellipse; break;
        case ToolKind::Pixelate: draftAnn_.kind = AnnotationKind::Pixelate; break;
        case ToolKind::ErasePixel: draftAnn_.kind = AnnotationKind::PixelErase; draftAnn_.points.push_back(imgPt); break;
        default:
            isDrawing_ = false;
            return out;
    }
    out.capturePointer = true;
    out.needsRepaint = true;
    return out;
}

ToolEventOutcome CanvasToolController::onPointerMove(CaptureDocument& doc, Vec2 imgPt, bool shiftHeld) {
    ToolEventOutcome out;
    if (doc.empty()) return out;

    if (draggingSelected_ && selectedAnnId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
            a->translate(imgPt - dragLastImg_);
            doc.activeFrame().bumpRevision();
        }
        dragLastImg_ = imgPt;
        out.needsRepaint = true;
        return out;
    }

    if (draggingCrop_) {
        const auto& img = doc.activeFrame().image();
        pendingCrop_ = PixelRect::fromPoints(
                           static_cast<int>(std::round(cropAnchorImg_.x)),
                           static_cast<int>(std::round(cropAnchorImg_.y)),
                           static_cast<int>(std::round(imgPt.x)),
                           static_cast<int>(std::round(imgPt.y)))
                           .clampedTo(img.width, img.height);
        out.needsRepaint = true;
        return out;
    }

    if (draggingSplitTear_) {
        tearDragCurr_ = imgPt;
        out.needsRepaint = true;
        return out;
    }

    if (isDrawing_) {
        if (activeTool_ == ToolKind::EraseAnnotation) {
            const float rad = std::max(8.0f, strokeWidth_);
            if (doc.activeFrame().hitTestTopAnnotation(imgPt, rad)) {
                if (!eraseUndoPushed_) {
                    doc.pushUndoSingleFrame(doc.activeIndex());
                    eraseUndoPushed_ = true;
                }
                doc.activeFrame().eraseAnnotationsAt(imgPt, rad);
            }
            out.needsRepaint = true;
            return out;
        }
        if (draftAnn_.kind == AnnotationKind::Pen ||
            draftAnn_.kind == AnnotationKind::Highlighter ||
            draftAnn_.kind == AnnotationKind::PixelErase) {
            if (draftAnn_.points.empty() || (imgPt - draftAnn_.points.back()).length() >= 1.5f) {
                draftAnn_.points.push_back(imgPt);
            }
        } else if (draftAnn_.kind == AnnotationKind::Arrow || draftAnn_.kind == AnnotationKind::Line) {
            draftAnn_.end = shiftHeld ? snapAngle45(draftAnn_.start, imgPt) : imgPt;
        } else if (draftAnn_.kind == AnnotationKind::Rect || draftAnn_.kind == AnnotationKind::Ellipse) {
            draftAnn_.end = shiftHeld ? constrainSquare(draftAnn_.start, imgPt) : imgPt;
        } else {
            draftAnn_.end = imgPt;
        }
        out.needsRepaint = true;
    }
    return out;
}

ToolEventOutcome CanvasToolController::onPointerUp(CaptureDocument& doc, uint32_t tickSeed) {
    ToolEventOutcome out;
    if (draggingSelected_) {
        draggingSelected_ = false;
        out.releasePointer = true;
        out.needsRepaint = true;
        return out;
    }
    if (draggingCrop_) {
        draggingCrop_ = false;
        out.releasePointer = true;
        if (pendingCrop_.width < 4 || pendingCrop_.height < 4) hasCropBox_ = false;
        out.needsRepaint = true;
        return out;
    }
    if (draggingSplitTear_) {
        draggingSplitTear_ = false;
        out.releasePointer = true;
        out.needsRepaint = true;
        const float dx = std::abs(tearDragCurr_.x - tearDragStart_.x);
        const float dy = std::abs(tearDragCurr_.y - tearDragStart_.y);
        if (!doc.empty() && std::max(dx, dy) >= 12.0f) {
            SplitTearCut cut;
            cut.axis = (dy >= dx) ? TearAxis::Horizontal : TearAxis::Vertical;
            cut.startPos = (cut.axis == TearAxis::Horizontal) ? tearDragStart_.y : tearDragStart_.x;
            cut.endPos = (cut.axis == TearAxis::Horizontal) ? tearDragCurr_.y : tearDragCurr_.x;
            cut.toothDepth = doc.activeFrame().tearBorder().toothDepth;
            cut.seed = doc.activeFrame().tearBorder().seed ^ tickSeed;
            if (doc.applySplitTearActiveOrAll(cut, applyAllFrames_)) {
                out.invalidateBitmap = true;
                out.titleChanged = true;
                out.toastMessage = (applyAllFrames_ && doc.frameCount() > 1)
                                       ? L"Applied jagged split-tear across all frames!"
                                       : L"Applied jagged split-tear!";
            }
        }
        return out;
    }
    if (isDrawing_) {
        isDrawing_ = false;
        out.releasePointer = true;
        out.needsRepaint = true;
        if (!doc.empty() && activeTool_ != ToolKind::EraseAnnotation) {
            const bool valid =
                draftAnn_.kind == AnnotationKind::Pen ||
                draftAnn_.kind == AnnotationKind::Highlighter ||
                draftAnn_.kind == AnnotationKind::PixelErase ||
                (draftAnn_.end - draftAnn_.start).length() >= 3.0f;
            if (valid) {
                doc.pushUndoSingleFrame(doc.activeIndex());
                doc.activeFrame().addAnnotation(std::move(draftAnn_));
                if (activeTool_ == ToolKind::ErasePixel) out.invalidateBitmap = true;
            }
        }
    }
    return out;
}

ToolEventOutcome CanvasToolController::onTextChar(CaptureDocument& doc, wchar_t ch, bool ctrlHeld) {
    ToolEventOutcome out;
    if (!editingTextId_.has_value() || doc.empty()) return out;
    auto* ann = doc.activeFrame().findAnnotation(*editingTextId_);
    if (!ann) return out;

    if (ch == L'\b') {
        if (!ann->text.empty()) ann->text.pop_back();
    } else if (ch == L'\r') {
        if (ctrlHeld) {
            return commitTextEdit(doc);
        }
        ann->text.push_back(L'\n');
    } else if (ch >= 32) {
        ann->text.push_back(ch);
    }
    caretVisible_ = true;
    doc.activeFrame().bumpRevision();
    out.needsRepaint = true;
    return out;
}

} // namespace fastsnip
