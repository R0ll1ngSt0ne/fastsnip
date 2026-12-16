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
    hasCloneSource_ = false;
    hasCloneOffset_ = false;
}

void CanvasToolController::clearSelectionAndTransientState() {
    selectedAnnId_.reset();
    draggingSelected_ = false;
    activeHandle_ = HandleKind::None;
    continuousStrokeUndoPushed_ = false;
    isDrawing_ = false;
    hasDraftAnn_ = false;
    draftAnn_ = {};
    eraseUndoPushed_ = false;
    eraseStrokeActive_ = false;
    regionSel_.clear();
}

void CanvasToolController::clearForFrameSwitch(int imgW, int imgH) noexcept {
    selectedAnnId_.reset();
    draggingSelected_ = false;
    activeHandle_ = HandleKind::None;
    continuousStrokeUndoPushed_ = false;
    isDrawing_ = false;
    hasDraftAnn_ = false;
    draftAnn_ = {};
    eraseUndoPushed_ = false;
    eraseStrokeActive_ = false;
    regionSel_.clampToBounds(imgW, imgH);
}

std::optional<AnnotationKind> CanvasToolController::selectedAnnotationKind(const CaptureDocument& doc) const noexcept {
    if (doc.empty() || !selectedAnnId_.has_value()) return std::nullopt;
    if (const auto* a = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
        return a->kind;
    }
    return std::nullopt;
}

bool CanvasToolController::usesPixelateSlider(const CaptureDocument& doc) const noexcept {
    if (activeTool_ == ToolKind::Pixelate) return true;
    if (activeTool_ == ToolKind::Select) {
        return selectedAnnotationKind(doc) == AnnotationKind::Pixelate;
    }
    return false;
}

bool CanvasToolController::usesTextSizing(const CaptureDocument& doc) const noexcept {
    if (activeTool_ == ToolKind::Text || editingTextId_.has_value()) return true;
    if (activeTool_ == ToolKind::Select) {
        return selectedAnnotationKind(doc) == AnnotationKind::Text;
    }
    return false;
}

bool CanvasToolController::hasAdjustableControlSize(const CaptureDocument& doc) const noexcept {
    if (usesPixelateSlider(doc) || usesTextSizing(doc)) return true;
    switch (activeTool_) {
        case ToolKind::Pen:
        case ToolKind::Highlighter:
        case ToolKind::Arrow:
        case ToolKind::Line:
        case ToolKind::Rect:
        case ToolKind::Ellipse:
        case ToolKind::StepBadge:
        case ToolKind::CloneStamp:
        case ToolKind::EraseAnnotation:
        case ToolKind::ErasePixel:
        case ToolKind::EraseWholeObject:
            return true;
        case ToolKind::Select: {
            const auto kind = selectedAnnotationKind(doc);
            return kind.has_value() && *kind != AnnotationKind::PixelErase && *kind != AnnotationKind::TransformedRegion;
        }
        default:
            return false;
    }
}

bool CanvasToolController::usesCircularCursor() const noexcept {
    return activeTool_ == ToolKind::Pen ||
           activeTool_ == ToolKind::Highlighter ||
           activeTool_ == ToolKind::CloneStamp ||
           activeTool_ == ToolKind::EraseAnnotation ||
           activeTool_ == ToolKind::EraseWholeObject ||
           activeTool_ == ToolKind::ErasePixel;
}

size_t CanvasToolController::sizeSlotForTool(ToolKind tool) noexcept {
    switch (tool) {
        case ToolKind::Pen: return 0;
        case ToolKind::Highlighter: return 1;
        case ToolKind::Arrow: return 2;
        case ToolKind::Line: return 3;
        case ToolKind::Rect: return 4;
        case ToolKind::Ellipse: return 5;
        case ToolKind::StepBadge: return 6;
        case ToolKind::CloneStamp: return 7;
        case ToolKind::EraseAnnotation:
        case ToolKind::ErasePixel:
        case ToolKind::EraseWholeObject: return 8;
        default: return 9;
    }
}

float CanvasToolController::strokeWidthForTool(ToolKind tool) const noexcept {
    return toolSizes_[sizeSlotForTool(tool)];
}

float CanvasToolController::strokeWidth() const noexcept {
    if (activeTool_ == ToolKind::Select && selectedAnnId_.has_value()) {
        return selectedStrokeWidth_;
    }
    return toolSizes_[sizeSlotForTool(activeTool_)];
}

float CanvasToolController::effectiveBrushDiameter() const noexcept {
    const float w = strokeWidth();
    switch (activeTool_) {
        case ToolKind::Highlighter:
            return std::max(16.0f, w * 3.5f);
        case ToolKind::CloneStamp:
        case ToolKind::EraseAnnotation:
        case ToolKind::EraseWholeObject:
        case ToolKind::ErasePixel:
            return std::max(10.0f, w * 2.5f);
        case ToolKind::StepBadge:
            return std::max(14.0f, w * 2.6f) * 2.0f;
        default:
            return std::max(2.0f, w);
    }
}

std::optional<Vec2> CanvasToolController::cloneSourcePreviewPoint(Vec2 cursorImg) const noexcept {
    if (activeTool_ != ToolKind::CloneStamp || !hasCloneSource_) return std::nullopt;
    if (hasCloneOffset_) return cursorImg + cloneActiveOffset_;
    return cloneAnchorImg_;
}

void CanvasToolController::cycleCloneSoftness() noexcept {
    if (cloneSoftness_ <= 0.12f) cloneSoftness_ = 0.35f;
    else if (cloneSoftness_ < 0.60f) cloneSoftness_ = 0.75f;
    else cloneSoftness_ = 0.05f;
}

void CanvasToolController::expandCanvasIfNeeded(CaptureDocument& doc, ToolEventOutcome& out) {
    if (doc.empty()) return;
    const CanvasExpansion exp = doc.activeFrame().expandCanvasToFitAnnotations(8);
    if (exp.expanded()) {
        out.canvasExpansion.padLeft += exp.padLeft;
        out.canvasExpansion.padTop += exp.padTop;
        out.canvasExpansion.padRight += exp.padRight;
        out.canvasExpansion.padBottom += exp.padBottom;
        out.invalidateBitmap = true;
        out.titleChanged = true;
        out.needsRepaint = true;
    }
}

void CanvasToolController::mergeOutcome(ToolEventOutcome& dst, const ToolEventOutcome& src) {
    dst.needsRepaint = dst.needsRepaint || src.needsRepaint;
    dst.capturePointer = dst.capturePointer || src.capturePointer;
    dst.releasePointer = dst.releasePointer || src.releasePointer;
    dst.startCaretTimer = dst.startCaretTimer || src.startCaretTimer;
    dst.stopCaretTimer = dst.stopCaretTimer || src.stopCaretTimer;
    dst.invalidateBitmap = dst.invalidateBitmap || src.invalidateBitmap;
    dst.titleChanged = dst.titleChanged || src.titleChanged;
    dst.zoomFitRequested = dst.zoomFitRequested || src.zoomFitRequested;
    dst.canvasExpansion.padLeft += src.canvasExpansion.padLeft;
    dst.canvasExpansion.padTop += src.canvasExpansion.padTop;
    dst.canvasExpansion.padRight += src.canvasExpansion.padRight;
    dst.canvasExpansion.padBottom += src.canvasExpansion.padBottom;
    if (!src.toastMessage.empty()) dst.toastMessage = src.toastMessage;
}

ToolKind CanvasToolController::toolForEraserMode(EraserMode mode) const noexcept {
    switch (mode) {
        case EraserMode::ImagePixels: return ToolKind::ErasePixel;
        case EraserMode::WholeObject: return ToolKind::EraseWholeObject;
        default: return ToolKind::EraseAnnotation;
    }
}

void CanvasToolController::setActiveTool(CaptureDocument& doc, ToolKind tool, ToolEventOutcome& out) {
    mergeOutcome(out, commitTextEdit(doc));
    if (tool != ToolKind::Crop) {
        hasCropBox_ = false;
        draggingCrop_ = false;
    }
    if (tool != ToolKind::Tear) {
        draggingSplitTear_ = false;
    }
    if (tool != ToolKind::Select) {
        selectedAnnId_.reset();
        regionSel_.clear();
    }
    if (tool == ToolKind::EraseAnnotation) eraserMode_ = EraserMode::SelectiveDrawing;
    else if (tool == ToolKind::ErasePixel) eraserMode_ = EraserMode::ImagePixels;
    else if (tool == ToolKind::EraseWholeObject) eraserMode_ = EraserMode::WholeObject;

    activeTool_ = tool;
    out.needsRepaint = true;
}

void CanvasToolController::setColor(CaptureDocument& doc, ColorRGBA color) {
    activeColor_ = color;
    if (doc.empty()) return;
    if (editingTextId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*editingTextId_)) {
            a->color = activeColor_;
            doc.activeFrame().bumpRevision();
        }
    } else if (selectedAnnId_.has_value()) {
        doc.pushUndoSingleFrame(doc.activeIndex());
        if (auto* a = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
            a->color = activeColor_;
            doc.activeFrame().bumpRevision();
        }
    }
}

ToolEventOutcome CanvasToolController::setStrokeWidth(CaptureDocument& doc, float w, bool recordUndo) {
    ToolEventOutcome out;
    const float clamped = std::clamp(w, 1.0f, 64.0f);
    if (activeTool_ == ToolKind::Select && selectedAnnId_.has_value() && !doc.empty()) {
        selectedStrokeWidth_ = clamped;
        if (auto* a = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
            if (recordUndo && !continuousStrokeUndoPushed_) {
                doc.pushUndoSingleFrame(doc.activeIndex());
                a = doc.activeFrame().findAnnotation(*selectedAnnId_);
            }
            if (a) {
                a->strokeWidth = clamped;
                doc.activeFrame().bumpRevision();
                expandCanvasIfNeeded(doc, out);
            }
        }
    } else {
        toolSizes_[sizeSlotForTool(activeTool_)] = clamped;
    }
    out.needsRepaint = true;
    return out;
}

void CanvasToolController::setPixelateBlockSize(CaptureDocument& doc, int blockPx, bool recordUndo) {
    pixelateBlockSize_ = std::clamp(blockPx, 4, 48);
    if (!doc.empty() && selectedAnnId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
            if (a->kind == AnnotationKind::Pixelate) {
                if (recordUndo && !continuousStrokeUndoPushed_) {
                    doc.pushUndoSingleFrame(doc.activeIndex());
                    a = doc.activeFrame().findAnnotation(*selectedAnnId_);
                }
                if (a) {
                    a->pixelateBlockSize = pixelateBlockSize_;
                    doc.activeFrame().bumpRevision();
                }
            }
        }
    }
}

void CanvasToolController::beginContinuousStrokeEdit(CaptureDocument& doc) {
    if (!doc.empty() && selectedAnnId_.has_value() && !continuousStrokeUndoPushed_) {
        doc.pushUndoSingleFrame(doc.activeIndex());
        continuousStrokeUndoPushed_ = true;
    }
}

bool CanvasToolController::isHoveringControlHandle(const CaptureDocument& doc, Vec2 imgPt, float zoom) const noexcept {
    if (activeTool_ != ToolKind::Select || doc.empty() || !selectedAnnId_.has_value()) return false;
    const Annotation* sel = doc.activeFrame().findAnnotation(*selectedAnnId_);
    if (!sel) return false;
    return sel->hitTestHandle(imgPt, 9.5f / std::max(0.25f, zoom)) != HandleKind::None;
}

bool CanvasToolController::isHoveringAnnotation(const CaptureDocument& doc, Vec2 imgPt, float zoom) const noexcept {
    if (activeTool_ != ToolKind::Select || doc.empty()) return false;
    return doc.activeFrame().hitTestTopAnnotation(imgPt, 7.0f / std::max(0.25f, zoom)).has_value();
}

RegionDragMode CanvasToolController::hitTestRegionSelection(Vec2 imgPt, float zoom) const noexcept {
    if (activeTool_ != ToolKind::Select) return RegionDragMode::None;
    return regionSel_.hitTest(imgPt, zoom);
}

ToolEventOutcome CanvasToolController::selectAllImage(CaptureDocument& doc) {
    ToolEventOutcome out;
    if (doc.empty()) return out;
    setActiveTool(doc, ToolKind::Select, out);
    selectedAnnId_.reset();
    regionSel_.selectAll(doc.activeFrame().displayWidth(), doc.activeFrame().displayHeight());
    out.needsRepaint = true;
    return out;
}

ToolEventOutcome CanvasToolController::cropToRegionSelection(CaptureDocument& doc) {
    ToolEventOutcome out;
    if (doc.empty() || !regionSel_.hasSelection()) return out;
    if (doc.cropActiveOrAll(regionSel_.rect(), applyAllFrames_)) {
        regionSel_.clear();
        selectedAnnId_.reset();
        out.invalidateBitmap = true;
        out.zoomFitRequested = true;
        out.titleChanged = true;
        out.needsRepaint = true;
        out.toastMessage = (applyAllFrames_ && doc.frameCount() > 1)
                               ? L"Cropped all frames to selection!"
                               : L"Cropped to selection!";
    }
    return out;
}

void CanvasToolController::toggleFilled(CaptureDocument& doc) {
    shapeFilled_ = !shapeFilled_;
    if (!doc.empty() && selectedAnnId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
            if (a->kind == AnnotationKind::Rect || a->kind == AnnotationKind::Ellipse) {
                doc.pushUndoSingleFrame(doc.activeIndex());
                if (auto* fresh = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
                    fresh->filled = shapeFilled_;
                    doc.activeFrame().bumpRevision();
                }
            }
        }
    }
}

void CanvasToolController::toggleTextBold(CaptureDocument& doc) {
    textBold_ = !textBold_;
    if (doc.empty()) return;
    if (editingTextId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*editingTextId_)) {
            a->bold = textBold_;
            doc.activeFrame().bumpRevision();
        }
    } else if (selectedAnnId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
            if (a->kind == AnnotationKind::Text) {
                doc.pushUndoSingleFrame(doc.activeIndex());
                if (auto* fresh = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
                    fresh->bold = textBold_;
                    doc.activeFrame().bumpRevision();
                }
            }
        }
    }
}

void CanvasToolController::toggleTextBackdrop(CaptureDocument& doc) {
    textBackdrop_ = !textBackdrop_;
    if (doc.empty()) return;
    if (editingTextId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*editingTextId_)) {
            a->textBackdrop = textBackdrop_;
            doc.activeFrame().bumpRevision();
        }
    } else if (selectedAnnId_.has_value()) {
        if (auto* a = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
            if (a->kind == AnnotationKind::Text) {
                doc.pushUndoSingleFrame(doc.activeIndex());
                if (auto* fresh = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
                    fresh->textBackdrop = textBackdrop_;
                    doc.activeFrame().bumpRevision();
                }
            }
        }
    }
}

ToolEventOutcome CanvasToolController::adjustTextSize(CaptureDocument& doc, float delta) {
    ToolEventOutcome out;
    textFontSize_ = std::clamp(textFontSize_ + delta, 10.0f, 72.0f);
    if (!doc.empty()) {
        if (editingTextId_.has_value()) {
            if (auto* a = doc.activeFrame().findAnnotation(*editingTextId_)) {
                a->fontSize = textFontSize_;
                doc.activeFrame().bumpRevision();
                expandCanvasIfNeeded(doc, out);
            }
        } else if (selectedAnnId_.has_value()) {
            if (auto* a = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
                if (a->kind == AnnotationKind::Text) {
                    doc.pushUndoSingleFrame(doc.activeIndex());
                    if (auto* fresh = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
                        fresh->fontSize = textFontSize_;
                        doc.activeFrame().bumpRevision();
                        expandCanvasIfNeeded(doc, out);
                    }
                }
            }
        }
    }
    out.needsRepaint = true;
    return out;
}

void CanvasToolController::cycleEraserMode() noexcept {
    eraserMode_ = static_cast<EraserMode>((static_cast<int>(eraserMode_) + 1) % 3);
    activeTool_ = toolForEraserMode(eraserMode_);
}

ToolEventOutcome CanvasToolController::commitTextEdit(CaptureDocument& doc) {
    ToolEventOutcome out;
    if (!editingTextId_.has_value() || doc.empty()) return out;
    if (auto* ann = doc.activeFrame().findAnnotation(*editingTextId_)) {
        if (ann->text.empty()) {
            doc.activeFrame().removeAnnotation(*editingTextId_);
        } else {
            expandCanvasIfNeeded(doc, out);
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

bool CanvasToolController::selectAnnotationById(CaptureDocument& doc, uint64_t id) {
    if (doc.empty()) return false;
    const Annotation* ann = doc.activeFrame().findAnnotation(id);
    if (!ann) return false;
    ToolEventOutcome dummy;
    setActiveTool(doc, ToolKind::Select, dummy);
    selectedAnnId_ = id;
    regionSel_.clear();
    activeColor_ = ann->color;
    selectedStrokeWidth_ = ann->strokeWidth;
    shapeFilled_ = ann->filled;
    textFontSize_ = ann->fontSize;
    textBold_ = ann->bold;
    textBackdrop_ = ann->textBackdrop;
    pixelateBlockSize_ = ann->pixelateBlockSize;
    return true;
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
    if (regionSel_.hasSelection()) {
        regionSel_.clear();
        out.needsRepaint = true;
        return true;
    }
    if (selectedAnnId_.has_value()) {
        selectedAnnId_.reset();
        out.needsRepaint = true;
        return true;
    }
    return false;
}

ToolEventOutcome CanvasToolController::onPointerDown(CaptureDocument& doc, Vec2 imgPt, float zoom, bool shiftHeld, bool altHeld) {
    ToolEventOutcome out;
    if (doc.empty()) return out;

    if (editingTextId_.has_value()) {
        out = commitTextEdit(doc);
        // If committing text expanded the canvas left/top, shift imgPt into the new coordinate space
        imgPt.x += static_cast<float>(out.canvasExpansion.padLeft);
        imgPt.y += static_cast<float>(out.canvasExpansion.padTop);
    }

    if (activeTool_ == ToolKind::CloneStamp) {
        if (altHeld) {
            cloneAnchorImg_ = imgPt;
            hasCloneSource_ = true;
            hasCloneOffset_ = false;
            out.needsRepaint = true;
            out.toastMessage = L"Clone source set — drag to paint";
            return out;
        }
        if (!hasCloneSource_) {
            out.needsRepaint = true;
            out.toastMessage = L"Alt+Click first to pick a clone source point";
            return out;
        }
        if (!hasCloneOffset_) {
            cloneActiveOffset_ = cloneAnchorImg_ - imgPt;
            hasCloneOffset_ = true;
        }
        isDrawing_ = true;
        hasDraftAnn_ = true;
        draftAnn_ = {};
        draftAnn_.kind = AnnotationKind::CloneStamp;
        draftAnn_.strokeWidth = effectiveBrushDiameter();
        draftAnn_.cloneSourceOffset = cloneActiveOffset_;
        draftAnn_.cloneSoftness = cloneSoftness_;
        draftAnn_.start = imgPt;
        draftAnn_.end = imgPt;
        draftAnn_.points.push_back(imgPt);
        out.capturePointer = true;
        out.needsRepaint = true;
        return out;
    }

    if (activeTool_ == ToolKind::Select) {
        const int dispW = doc.activeFrame().displayWidth();
        const int dispH = doc.activeFrame().displayHeight();

        // First check draggable endpoint/corner handles on currently selected annotation
        if (!shiftHeld && selectedAnnId_.has_value()) {
            if (const auto* sel = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
                const HandleKind h = sel->hitTestHandle(imgPt, 9.5f / std::max(0.25f, zoom));
                if (h != HandleKind::None) {
                    doc.pushUndoSingleFrame(doc.activeIndex());
                    if (const auto* fresh = doc.activeFrame().findAnnotation(*selectedAnnId_)) {
                        reshapeOrigAnn_ = *fresh;
                    }
                    activeHandle_ = h;
                    draggingSelected_ = true;
                    dragLastImg_ = imgPt;
                    out.capturePointer = true;
                    out.needsRepaint = true;
                    return out;
                }
            }
        }

        // Next check resize/move on an existing image region selection
        if (!shiftHeld && regionSel_.hasSelection() && regionSel_.beginEditExisting(imgPt, zoom)) {
            out.capturePointer = true;
            out.needsRepaint = true;
            return out;
        }

        // Otherwise check annotations unless Shift forces a marquee region selection over annotations
        const auto hit = shiftHeld
                             ? std::optional<uint64_t>{}
                             : doc.activeFrame().hitTestTopAnnotation(imgPt, 7.0f / std::max(0.25f, zoom));
        selectedAnnId_ = hit;
        activeHandle_ = HandleKind::None;
        if (hit.has_value()) {
            regionSel_.clear();
            doc.pushUndoSingleFrame(doc.activeIndex());
            if (const auto* sel = doc.activeFrame().findAnnotation(*hit)) {
                activeColor_ = sel->color;
                selectedStrokeWidth_ = sel->strokeWidth;
                shapeFilled_ = sel->filled;
                textFontSize_ = sel->fontSize;
                textBold_ = sel->bold;
                textBackdrop_ = sel->textBackdrop;
                pixelateBlockSize_ = sel->pixelateBlockSize;
            }
            activeHandle_ = HandleKind::Move;
            draggingSelected_ = true;
            dragLastImg_ = imgPt;
            out.capturePointer = true;
        } else {
            regionSel_.beginCreate(imgPt, dispW, dispH);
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
        expandCanvasIfNeeded(doc, out);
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
        ann.strokeWidth = strokeWidth();
        ann.start = imgPt;
        doc.activeFrame().addAnnotation(std::move(ann));
        expandCanvasIfNeeded(doc, out);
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

    if (activeTool_ == ToolKind::EraseAnnotation || activeTool_ == ToolKind::EraseWholeObject) {
        isDrawing_ = true;
        hasDraftAnn_ = false;
        draftAnn_ = {};
        eraseUndoPushed_ = false;
        eraseStrokeActive_ = false;
        lastEraseImgPt_ = imgPt;
        out.capturePointer = true;
        const float rad = effectiveBrushDiameter() * 0.5f;
        if (doc.activeFrame().hitTestTopAnnotation(imgPt, rad)) {
            doc.pushUndoSingleFrame(doc.activeIndex());
            eraseUndoPushed_ = true;
            if (activeTool_ == ToolKind::EraseWholeObject) {
                doc.activeFrame().eraseAnnotationsAt(imgPt, rad);
            } else {
                doc.activeFrame().eraseDrawingSegment(imgPt, imgPt, rad, false);
                eraseStrokeActive_ = true;
            }
            out.needsRepaint = true;
        }
        return out;
    }

    // Standard drawing tools + Image Pixel Eraser
    isDrawing_ = true;
    hasDraftAnn_ = true;
    draftAnn_ = {};
    draftAnn_.color = activeColor_;
    draftAnn_.strokeWidth = (activeTool_ == ToolKind::ErasePixel) ? effectiveBrushDiameter() : strokeWidth();
    draftAnn_.filled = shapeFilled_;
    draftAnn_.pixelateBlockSize = pixelateBlockSize_;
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
            hasDraftAnn_ = false;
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
            if (activeHandle_ == HandleKind::Move || activeHandle_ == HandleKind::None) {
                a->translate(imgPt - dragLastImg_);
            } else {
                a->reshapeFrom(reshapeOrigAnn_, activeHandle_, imgPt, shiftHeld);
            }
            doc.activeFrame().bumpRevision();
        }
        dragLastImg_ = imgPt;
        out.needsRepaint = true;
        return out;
    }

    if (regionSel_.isDragging()) {
        if (regionSel_.updateDrag(imgPt, doc.activeFrame().displayWidth(), doc.activeFrame().displayHeight(), shiftHeld)) {
            out.needsRepaint = true;
        }
        return out;
    }

    if (draggingCrop_) {
        pendingCrop_ = PixelRect::fromPoints(
                           static_cast<int>(std::round(cropAnchorImg_.x)),
                           static_cast<int>(std::round(cropAnchorImg_.y)),
                           static_cast<int>(std::round(imgPt.x)),
                           static_cast<int>(std::round(imgPt.y)))
                           .clampedTo(doc.activeFrame().displayWidth(), doc.activeFrame().displayHeight());
        out.needsRepaint = true;
        return out;
    }

    if (draggingSplitTear_) {
        tearDragCurr_ = imgPt;
        out.needsRepaint = true;
        return out;
    }

    if (isDrawing_) {
        if (activeTool_ == ToolKind::EraseAnnotation || activeTool_ == ToolKind::EraseWholeObject) {
            const float rad = effectiveBrushDiameter() * 0.5f;
            if (!eraseUndoPushed_) {
                const float sweepLen = (imgPt - lastEraseImgPt_).length();
                const int steps = std::max(1, static_cast<int>(std::ceil(sweepLen / std::max(2.0f, rad * 0.5f))));
                bool hitAny = false;
                for (int s = 0; s <= steps; ++s) {
                    const float t = static_cast<float>(s) / static_cast<float>(steps);
                    const Vec2 c{lastEraseImgPt_.x + (imgPt.x - lastEraseImgPt_.x) * t,
                                 lastEraseImgPt_.y + (imgPt.y - lastEraseImgPt_.y) * t};
                    if (doc.activeFrame().hitTestTopAnnotation(c, rad)) {
                        hitAny = true;
                        break;
                    }
                }
                if (hitAny) {
                    doc.pushUndoSingleFrame(doc.activeIndex());
                    eraseUndoPushed_ = true;
                }
            }
            if (eraseUndoPushed_) {
                if (activeTool_ == ToolKind::EraseWholeObject) {
                    doc.activeFrame().eraseAnnotationsAt(imgPt, rad);
                } else {
                    doc.activeFrame().eraseDrawingSegment(lastEraseImgPt_, imgPt, rad, eraseStrokeActive_);
                    eraseStrokeActive_ = true;
                }
            }
            lastEraseImgPt_ = imgPt;
            out.needsRepaint = true;
            return out;
        }
        if (draftAnn_.kind == AnnotationKind::Pen ||
            draftAnn_.kind == AnnotationKind::Highlighter ||
            draftAnn_.kind == AnnotationKind::PixelErase ||
            draftAnn_.kind == AnnotationKind::CloneStamp) {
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
        activeHandle_ = HandleKind::None;
        expandCanvasIfNeeded(doc, out);
        out.releasePointer = true;
        out.needsRepaint = true;
        return out;
    }
    if (regionSel_.isDragging()) {
        regionSel_.endDrag();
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
        const bool hadDraft = hasDraftAnn_;
        hasDraftAnn_ = false;
        eraseStrokeActive_ = false;
        out.releasePointer = true;
        out.needsRepaint = true;
        if (hadDraft && !doc.empty() && activeTool_ != ToolKind::EraseAnnotation && activeTool_ != ToolKind::EraseWholeObject) {
            const bool valid =
                draftAnn_.kind == AnnotationKind::Pen ||
                draftAnn_.kind == AnnotationKind::Highlighter ||
                draftAnn_.kind == AnnotationKind::PixelErase ||
                draftAnn_.kind == AnnotationKind::CloneStamp ||
                (draftAnn_.end - draftAnn_.start).length() >= 3.0f;
            if (valid) {
                doc.pushUndoSingleFrame(doc.activeIndex());
                doc.activeFrame().addAnnotation(std::move(draftAnn_));
                if (activeTool_ == ToolKind::ErasePixel) {
                    out.invalidateBitmap = true;
                } else if (activeTool_ != ToolKind::CloneStamp) {
                    expandCanvasIfNeeded(doc, out);
                }
            }
        }
        draftAnn_ = {};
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
    expandCanvasIfNeeded(doc, out);
    out.needsRepaint = true;
    return out;
}

} // namespace fastsnip
