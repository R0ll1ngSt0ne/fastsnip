#include "ui/EditorCommandController.h"

#include "render/PrintService.h"
#include "storage/LayeredDocumentIO.h"
#include "ui/EditorDialogs.h"
#include "ui/EditorFeatureDialogs.h"
#include "ui/PrintPreviewDialog.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>

namespace fastsnip {

namespace {
bool hasFsnipExt(const std::wstring& path) {
    std::wstring ext = std::filesystem::path(path).extension().wstring();
    for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
    return ext == L".fsnip";
}

bool hasWritableRasterExt(const std::wstring& path) {
    std::wstring ext = std::filesystem::path(path).extension().wstring();
    for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
    return ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".bmp" || ext == L".tif" || ext == L".tiff";
}
} // namespace

EditorCommandController::EditorCommandController(D2DContext& d2d)
    : d2d_(d2d), exporter_(d2d) {}

uint64_t EditorCommandController::computeRevisionSignature(const CaptureDocument& doc) noexcept {
    uint64_t sig = static_cast<uint64_t>(doc.frameCount()) * 1315423911ULL;
    for (size_t i = 0; i < doc.frameCount(); ++i) {
        sig ^= (doc.frameAt(i).revision() + 0x9E3779B97F4A7C15ULL + (sig << 6) + (sig >> 2));
    }
    return sig;
}

void EditorCommandController::handleToolbarAction(IEditorCommandHost& host, const ToolbarAction& action) {
    if (action.kind == ToolbarActionKind::ToggleRecents) {
        host.toggleRecentsPanel();
        return;
    }
    if (action.kind == ToolbarActionKind::ToggleLayers) {
        host.toggleLayersPanel();
        return;
    }
    if (action.kind == ToolbarActionKind::OpenSettings) {
        host.openSettingsDialog();
        return;
    }
    if (action.kind == ToolbarActionKind::ToggleFullscreen) {
        host.toggleFullscreen();
        return;
    }
    if (action.kind == ToolbarActionKind::PasteImage) {
        pasteImageFromClipboard(host);
        return;
    }

    auto& doc = host.document();
    auto& tools = host.tools();
    if (doc.empty()) {
        if (action.kind == ToolbarActionKind::Undo) host.tryUndoDocumentSwap();
        else if (action.kind == ToolbarActionKind::Redo) host.tryRedoDocumentSwap();
        return;
    }

    ToolEventOutcome out;
    switch (action.kind) {
        case ToolbarActionKind::SelectTool:
            if (action.tool == ToolKind::Transform) {
                host.startFreeTransform(false);
                return;
            }
            host.commitActiveFreeTransformIfNeeded();
            tools.setActiveTool(doc, action.tool, out);
            host.applyToolOutcome(out);
            return;
        case ToolbarActionKind::StartFreeTransform:
            host.startFreeTransform(false);
            return;
        case ToolbarActionKind::TransformApply:
        case ToolbarActionKind::TransformCancel:
        case ToolbarActionKind::TransformToggleCutMode:
        case ToolbarActionKind::TransformToggleLockAspect:
        case ToolbarActionKind::TransformRotateMinus90:
        case ToolbarActionKind::TransformRotateZero:
        case ToolbarActionKind::TransformRotatePlus90:
        case ToolbarActionKind::TransformReset:
        case ToolbarActionKind::TransformWholeImage:
            host.handleFreeTransformToolbarAction(action.kind);
            return;
        case ToolbarActionKind::ResizeImage: promptAndResizeImage(host); return;
        case ToolbarActionKind::RotateCW: rotateImage(host, 1); return;
        case ToolbarActionKind::RotateCCW: rotateImage(host, 3); return;
        case ToolbarActionKind::FlipHorizontal: flipImage(host, true); return;
        case ToolbarActionKind::FlipVertical: flipImage(host, false); return;
        case ToolbarActionKind::ResetTransforms: resetImageTransforms(host); return;
        case ToolbarActionKind::Print: printCurrentFrame(host); return;
        case ToolbarActionKind::ImageInfo: showImageInfo(host); return;
        case ToolbarActionKind::Undo:
            if (host.cancelActiveFreeTransform()) return;
            host.applyToolOutcome(tools.commitTextEdit(doc));
            if (doc.undo()) {
                tools.clearSelectionAndTransientState();
                host.invalidateCanvasCache();
                host.refreshWindowTitle();
                host.triggerRepaint();
            } else {
                host.tryUndoDocumentSwap();
            }
            return;
        case ToolbarActionKind::Redo:
            host.applyToolOutcome(tools.commitTextEdit(doc));
            if (doc.redo()) {
                tools.clearSelectionAndTransientState();
                host.invalidateCanvasCache();
                host.refreshWindowTitle();
                host.triggerRepaint();
            } else {
                host.tryRedoDocumentSwap();
            }
            return;
        case ToolbarActionKind::Copy: copyCurrentFrame(host); return;
        case ToolbarActionKind::Save: saveCurrentDocument(host); return;
        case ToolbarActionKind::CopyContactSheet: copyContactSheet(host); return;
        case ToolbarActionKind::SaveAllPng: saveAllFramesPng(host); return;
        case ToolbarActionKind::SaveGif: saveAnimatedGif(host); return;
        case ToolbarActionKind::SelectColor:
            tools.setColor(doc, action.color);
            host.triggerRepaint();
            return;
        case ToolbarActionKind::PickCustomColor:
            if (auto c = EditorDialogs::pickCustomColor(host.editorHwnd(), tools.activeColor())) {
                tools.setColor(doc, *c);
                host.triggerRepaint();
            }
            return;
        case ToolbarActionKind::SelectStrokeWidth:
            host.applyToolOutcome(tools.setStrokeWidth(doc, action.strokeWidth));
            host.flashBrushSizeHud();
            return;
        case ToolbarActionKind::SelectPixelateBlockSize:
            tools.setPixelateBlockSize(doc, action.pixelateBlockSize);
            host.triggerRepaint();
            return;
        case ToolbarActionKind::ToggleFilled: tools.toggleFilled(doc); host.triggerRepaint(); return;
        case ToolbarActionKind::ToggleTextBold: tools.toggleTextBold(doc); host.triggerRepaint(); return;
        case ToolbarActionKind::ToggleTextBackdrop: tools.toggleTextBackdrop(doc); host.triggerRepaint(); return;
        case ToolbarActionKind::TextSizeDown: host.applyToolOutcome(tools.adjustTextSize(doc, -3.0f)); return;
        case ToolbarActionKind::TextSizeUp: host.applyToolOutcome(tools.adjustTextSize(doc, 3.0f)); return;
        case ToolbarActionKind::CycleEraseMode: tools.cycleEraserMode(); host.triggerRepaint(); return;
        case ToolbarActionKind::CycleCloneSoftness: tools.cycleCloneSoftness(); host.triggerRepaint(); return;
        case ToolbarActionKind::CropApply: host.applyToolOutcome(tools.applyPendingCrop(doc)); return;
        case ToolbarActionKind::CropCancel: host.applyToolOutcome(tools.cancelPendingCrop()); return;
        case ToolbarActionKind::CropToSelection: host.applyToolOutcome(tools.cropToRegionSelection(doc)); return;
        case ToolbarActionKind::ClearSelection: tools.clearRegionSelection(); host.triggerRepaint(); return;
        case ToolbarActionKind::ToggleApplyAllFrames: tools.toggleApplyAllFrames(); host.triggerRepaint(); return;
        case ToolbarActionKind::TearToggleTop:
        case ToolbarActionKind::TearToggleBottom:
        case ToolbarActionKind::TearToggleLeft:
        case ToolbarActionKind::TearToggleRight:
        case ToolbarActionKind::TearToggleAll:
        case ToolbarActionKind::TearClear:
        case ToolbarActionKind::TearToggleShadow:
        case ToolbarActionKind::TearRandomizeSeed:
        case ToolbarActionKind::TearDepthDown:
        case ToolbarActionKind::TearDepthUp: {
            TearBorderConfig cfg = doc.activeFrame().tearBorder();
            if (action.kind == ToolbarActionKind::TearToggleTop) cfg.top = !cfg.top;
            else if (action.kind == ToolbarActionKind::TearToggleBottom) cfg.bottom = !cfg.bottom;
            else if (action.kind == ToolbarActionKind::TearToggleLeft) cfg.left = !cfg.left;
            else if (action.kind == ToolbarActionKind::TearToggleRight) cfg.right = !cfg.right;
            else if (action.kind == ToolbarActionKind::TearToggleAll) {
                const bool en = !(cfg.top && cfg.bottom && cfg.left && cfg.right);
                cfg.top = cfg.bottom = cfg.left = cfg.right = en;
            } else if (action.kind == ToolbarActionKind::TearClear) {
                cfg.top = cfg.bottom = cfg.left = cfg.right = false;
            } else if (action.kind == ToolbarActionKind::TearToggleShadow) {
                cfg.dropShadow = !cfg.dropShadow;
            } else if (action.kind == ToolbarActionKind::TearRandomizeSeed) {
                cfg.seed = cfg.seed * 1664525u + 1013904223u;
            } else if (action.kind == ToolbarActionKind::TearDepthDown) {
                cfg.toothDepth = std::max(4.0f, cfg.toothDepth - 2.0f);
            } else if (action.kind == ToolbarActionKind::TearDepthUp) {
                cfg.toothDepth = std::min(26.0f, cfg.toothDepth + 2.0f);
            }
            doc.setTearBorderActiveOrAll(cfg, tools.applyAllFrames());
            host.triggerRepaint();
            return;
        }
        case ToolbarActionKind::ZoomOut: host.zoomStepCentered(1.0f / 1.25f); return;
        case ToolbarActionKind::Zoom100: host.resetZoom100(); return;
        case ToolbarActionKind::ZoomIn: host.zoomStepCentered(1.25f); return;
        case ToolbarActionKind::ZoomFit: host.fitCanvasToWindow(); return;
        case ToolbarActionKind::TogglePixelGrid: host.togglePixelGrid(); return;
        default: return;
    }
}

void EditorCommandController::handleMenuAction(IEditorCommandHost& host, MenuActionKind action) {
    auto& doc = host.document();
    auto& tools = host.tools();
    switch (action) {
        case MenuActionKind::NewCapture: host.requestNewCapture(); return;
        case MenuActionKind::OpenFile: openDocumentDialog(host); return;
        case MenuActionKind::Save: saveCurrentDocument(host, false); return;
        case MenuActionKind::SaveAs: saveCurrentDocument(host, true); return;
        case MenuActionKind::ExportAllPng: saveAllFramesPng(host); return;
        case MenuActionKind::ExportGif: saveAnimatedGif(host); return;
        case MenuActionKind::Print: printCurrentFrame(host); return;
        case MenuActionKind::ImageInfo: showImageInfo(host); return;
        case MenuActionKind::OpenSettings: host.openSettingsDialog(); return;
        case MenuActionKind::CloseWindow: host.hideEditorWindow(); return;

        case MenuActionKind::Undo: handleToolbarAction(host, {ToolbarActionKind::Undo}); return;
        case MenuActionKind::Redo: handleToolbarAction(host, {ToolbarActionKind::Redo}); return;
        case MenuActionKind::Copy: copyCurrentFrame(host); return;
        case MenuActionKind::CopyContactSheet: copyContactSheet(host); return;
        case MenuActionKind::PasteImage: pasteImageFromClipboard(host); return;
        case MenuActionKind::SelectAll:
            if (!doc.empty()) host.applyToolOutcome(tools.selectAllImage(doc));
            return;
        case MenuActionKind::ClearSelection:
            tools.clearSelectionAndTransientState();
            host.triggerRepaint();
            return;
        case MenuActionKind::BringLayerForward:
        case MenuActionKind::SendLayerBackward:
            if (!doc.empty() && tools.selectedAnnotationId().has_value()) {
                const uint64_t sid = *tools.selectedAnnotationId();
                const int delta = (action == MenuActionKind::BringLayerForward) ? +1 : -1;
                doc.pushUndoSingleFrame(doc.activeIndex());
                if (doc.activeFrame().moveAnnotationLayer(sid, delta)) {
                    host.invalidateCanvasCache();
                    host.triggerRepaint();
                }
            }
            return;
        case MenuActionKind::DeleteSelected:
            host.applyToolOutcome(tools.deleteSelected(doc));
            return;

        case MenuActionKind::FreeTransform: host.startFreeTransform(true); return;
        case MenuActionKind::ResizeImage: promptAndResizeImage(host); return;
        case MenuActionKind::RotateCW: rotateImage(host, 1); return;
        case MenuActionKind::RotateCCW: rotateImage(host, 3); return;
        case MenuActionKind::Rotate180: rotateImage(host, 2); return;
        case MenuActionKind::FlipHorizontal: flipImage(host, true); return;
        case MenuActionKind::FlipVertical: flipImage(host, false); return;
        case MenuActionKind::ResetTransforms: resetImageTransforms(host); return;
        case MenuActionKind::SelectCropTool: handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Crop}); return;
        case MenuActionKind::SelectTearTool: handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Tear}); return;
        case MenuActionKind::SelectCloneStampTool: handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::CloneStamp}); return;

        case MenuActionKind::ZoomIn: host.zoomStepCentered(1.25f); return;
        case MenuActionKind::ZoomOut: host.zoomStepCentered(1.0f / 1.25f); return;
        case MenuActionKind::Zoom100: host.resetZoom100(); return;
        case MenuActionKind::ZoomFit: host.fitCanvasToWindow(); return;
        case MenuActionKind::TogglePixelGrid: host.togglePixelGrid(); return;
        case MenuActionKind::ToggleRecents: host.toggleRecentsPanel(); return;
        case MenuActionKind::ToggleLayers: host.toggleLayersPanel(); return;
        case MenuActionKind::ToggleViewerMode: host.toggleViewerMode(); return;
        case MenuActionKind::ToggleFullscreen: host.toggleFullscreen(); return;
        case MenuActionKind::PrevGalleryImage: host.navigateGallery(-1); return;
        case MenuActionKind::NextGalleryImage: host.navigateGallery(1); return;

        case MenuActionKind::KeyboardShortcuts: EditorFeatureDialogs::showKeyboardShortcutsDialog(host.editorHwnd()); return;
        case MenuActionKind::CheckUpdates: host.requestCheckUpdates(); return;
        case MenuActionKind::AboutFastSnip: EditorFeatureDialogs::showAboutDialog(host.editorHwnd(), host.appVersionString()); return;
    }
}

void EditorCommandController::handleFilmstripAction(IEditorCommandHost& host, const FilmstripAction& action) {
    auto& doc = host.document();
    auto& tools = host.tools();
    if (doc.empty()) return;

    host.commitActiveFreeTransformIfNeeded();
    host.applyToolOutcome(tools.commitTextEdit(doc));
    switch (action.kind) {
        case FilmstripActionKind::SelectFrame:
            doc.setActiveIndex(action.frameIndex);
            tools.clearForFrameSwitch(doc.activeFrame().displayWidth(), doc.activeFrame().displayHeight());
            host.invalidateCanvasCache();
            host.refreshWindowTitle();
            host.triggerRepaint();
            return;
        case FilmstripActionKind::PrevFrame:
            doc.setActiveIndex((doc.activeIndex() + doc.frameCount() - 1) % doc.frameCount());
            tools.clearForFrameSwitch(doc.activeFrame().displayWidth(), doc.activeFrame().displayHeight());
            host.invalidateCanvasCache();
            host.refreshWindowTitle();
            host.triggerRepaint();
            return;
        case FilmstripActionKind::NextFrame:
            doc.setActiveIndex((doc.activeIndex() + 1) % doc.frameCount());
            tools.clearForFrameSwitch(doc.activeFrame().displayWidth(), doc.activeFrame().displayHeight());
            host.invalidateCanvasCache();
            host.refreshWindowTitle();
            host.triggerRepaint();
            return;
        case FilmstripActionKind::TogglePlay:
            host.togglePlayback();
            return;
        case FilmstripActionKind::CycleFps: {
            const int cur = doc.playbackFps();
            doc.setPlaybackFps(cur < 6 ? 6 : (cur < 15 ? 15 : (cur < 30 ? 30 : (cur < 60 ? 60 : 6))));
            host.syncPlaybackTimer();
            host.triggerRepaint();
            return;
        }
        case FilmstripActionKind::ToggleOnionSkin:
            host.toggleOnionSkin();
            return;
        case FilmstripActionKind::CopyAnnToAll:
            doc.copyAnnotationsFromActiveToAll();
            host.showStatusToast(L"Copied annotations to all " + std::to_wstring(doc.frameCount()) + L" frames!");
            return;
        case FilmstripActionKind::DeleteActiveFrame:
            if (doc.deleteFrame(doc.activeIndex())) {
                tools.clearSelectionAndTransientState();
                host.invalidateCanvasCache();
                host.filmstrip().clearCache();
                host.refreshWindowTitle();
                host.showStatusToast(L"Deleted frame (Ctrl+Z to undo)");
            }
            return;
    }
}

void EditorCommandController::handleKeyDown(
    IEditorCommandHost& host,
    WPARAM key,
    bool ctrlHeld,
    bool shiftHeld,
    bool altHeld) {
    auto& doc = host.document();
    auto& tools = host.tools();

    if (tools.editingTextId().has_value()) {
        if (key == VK_ESCAPE || (key == VK_RETURN && ctrlHeld)) {
            host.applyToolOutcome(tools.commitTextEdit(doc));
        }
        return;
    }

    if (altHeld && !ctrlHeld) {
        if (key == VK_RETURN && !doc.empty()) {
            showImageInfo(host);
            return;
        }
    }

    if (ctrlHeld && altHeld) {
        if (key == 'I' && !doc.empty()) {
            promptAndResizeImage(host);
            return;
        }
    }

    if (ctrlHeld) {
        if (key == VK_OEM_COMMA) { host.openSettingsDialog(); return; }
        if (key == 'E' && !doc.empty()) { host.toggleViewerMode(); return; }
        if (key == 'R') {
            if (shiftHeld && !doc.empty()) rotateImage(host, 1);
            else {
                if (host.isViewerMode()) host.setViewerMode(false);
                handleToolbarAction(host, {ToolbarActionKind::ToggleRecents});
            }
            return;
        }
        if (key == 'O') { openDocumentDialog(host); return; }
        if (key == 'L') {
            if (host.isViewerMode()) host.setViewerMode(false);
            host.toggleLayersPanel();
            return;
        }
        if (key == VK_OEM_6) {
            if (!host.isViewerMode()) handleMenuAction(host, MenuActionKind::BringLayerForward);
            return;
        }
        if (key == VK_OEM_4) {
            if (!host.isViewerMode()) handleMenuAction(host, MenuActionKind::SendLayerBackward);
            return;
        }
        if (key == 'T' && !doc.empty()) {
            if (host.isViewerMode()) host.setViewerMode(false);
            host.startFreeTransform(true);
            return;
        }
        if (key == 'P' && !doc.empty()) { printCurrentFrame(host); return; }
        if (key == 'V') { pasteImageFromClipboard(host); return; }
        if (key == 'A' && !doc.empty()) {
            if (!host.isViewerMode()) host.applyToolOutcome(tools.selectAllImage(doc));
            return;
        }
        if (key == 'D') {
            if (!host.isViewerMode()) {
                tools.clearSelectionAndTransientState();
                host.triggerRepaint();
            }
            return;
        }
        if (key == 'Z') { handleToolbarAction(host, {shiftHeld ? ToolbarActionKind::Redo : ToolbarActionKind::Undo}); return; }
        if (key == 'Y') { handleToolbarAction(host, {ToolbarActionKind::Redo}); return; }
        if (key == VK_RIGHT && !doc.empty()) { rotateImage(host, 1); return; }
        if (key == VK_LEFT && !doc.empty()) { rotateImage(host, 3); return; }
        if (key == 'C') {
            if (shiftHeld && doc.frameCount() > 1) copyContactSheet(host);
            else copyCurrentFrame(host);
            return;
        }
        if (key == 'S') {
            if (shiftHeld) saveCurrentDocument(host, true);
            else saveCurrentDocument(host, false);
            return;
        }
    }

    if (shiftHeld && !ctrlHeld && !altHeld && !doc.empty()) {
        if (key == 'H') { flipImage(host, true); return; }
        if (key == 'V') { flipImage(host, false); return; }
    }

    // Clean Photo Viewer Mode shortcuts: Windows Photo Viewer navigation & viewing only.
    // Single-key annotation tools are suppressed until Edit Mode is toggled ON (E / Ctrl+E).
    if (host.isViewerMode()) {
        switch (key) {
            case 'E':
                if (!doc.empty()) host.setViewerMode(false);
                return;
            case 'I':
                if (!doc.empty()) showImageInfo(host);
                return;
            case VK_F1:
                EditorFeatureDialogs::showKeyboardShortcutsDialog(host.editorHwnd());
                return;
            case VK_F11:
                host.toggleFullscreen();
                return;
            case VK_ESCAPE:
                if (host.isFullscreen()) host.toggleFullscreen();
                else if (host.tryResumePausedReview()) return;
                else host.hideEditorWindow();
                return;
            case VK_LEFT:
            case VK_BACK:
                if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::PrevFrame});
                else if (host.hasFolderGallery()) host.navigateGallery(-1);
                return;
            case VK_RIGHT:
                if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::NextFrame});
                else if (host.hasFolderGallery()) host.navigateGallery(1);
                return;
            case VK_PRIOR:
                if (host.hasFolderGallery()) host.navigateGallery(-1);
                else if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::PrevFrame});
                return;
            case VK_NEXT:
                if (host.hasFolderGallery()) host.navigateGallery(1);
                else if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::NextFrame});
                return;
            case VK_SPACE:
                if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::TogglePlay});
                else if (host.hasFolderGallery()) host.navigateGallery(1);
                return;
            case VK_HOME:
                if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::SelectFrame, 0});
                else if (host.hasFolderGallery()) host.navigateGallery(-2);
                return;
            case VK_END:
                if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::SelectFrame, doc.frameCount() - 1});
                else if (host.hasFolderGallery()) host.navigateGallery(2);
                return;
            case '0':
            case VK_NUMPAD0:
                host.fitCanvasToWindow();
                return;
            case '1':
            case VK_NUMPAD1:
                host.resetZoom100();
                return;
            case VK_OEM_PLUS:
            case VK_ADD:
                host.zoomStepCentered(1.25f);
                return;
            case VK_OEM_MINUS:
            case VK_SUBTRACT:
                host.zoomStepCentered(1.0f / 1.25f);
                return;
            default:
                return;
        }
    }

    ToolEventOutcome out;
    switch (key) {
        case VK_F1: EditorFeatureDialogs::showKeyboardShortcutsDialog(host.editorHwnd()); return;
        case VK_F11: host.toggleFullscreen(); return;
        case VK_SPACE: host.setSpacePanHeld(true); return;
        case VK_ESCAPE:
            if (host.isFullscreen()) { host.toggleFullscreen(); return; }
            if (tools.handleEscape(doc, out)) host.applyToolOutcome(out);
            else if (host.tryResumePausedReview()) return;
            else host.hideEditorWindow();
            return;
        case VK_RETURN:
            if (tools.activeTool() == ToolKind::Crop && tools.hasCropBox()) {
                host.applyToolOutcome(tools.applyPendingCrop(doc));
            }
            return;
        case VK_DELETE: case VK_BACK: host.applyToolOutcome(tools.deleteSelected(doc)); return;
        case VK_LEFT: case VK_OEM_COMMA:
            if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::PrevFrame});
            else if (key == VK_LEFT && host.hasFolderGallery()) host.navigateGallery(-1);
            return;
        case VK_RIGHT: case VK_OEM_PERIOD:
            if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::NextFrame});
            else if (key == VK_RIGHT && host.hasFolderGallery()) host.navigateGallery(1);
            return;
        case VK_PRIOR:
            if (host.hasFolderGallery()) host.navigateGallery(-1);
            else if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::PrevFrame});
            return;
        case VK_NEXT:
            if (host.hasFolderGallery()) host.navigateGallery(1);
            else if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::NextFrame});
            return;
        case VK_HOME:
            if (doc.frameCount() <= 1 && host.hasFolderGallery()) host.navigateGallery(-2);
            return;
        case VK_END:
            if (doc.frameCount() <= 1 && host.hasFolderGallery()) host.navigateGallery(2);
            return;
        case 'V': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Select}); return;
        case 'A': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Arrow}); return;
        case 'P': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Pen}); return;
        case 'H': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Highlighter}); return;
        case 'L': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Line}); return;
        case 'R': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Rect}); return;
        case 'E': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Ellipse}); return;
        case 'T': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Text}); return;
        case 'N': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::StepBadge}); return;
        case 'B': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Pixelate}); return;
        case 'S': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::CloneStamp}); return;
        case 'Q': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Transform}); return;
        case 'X': {
            ToolKind et = ToolKind::EraseAnnotation;
            if (tools.eraserMode() == EraserMode::ImagePixels) et = ToolKind::ErasePixel;
            else if (tools.eraserMode() == EraserMode::WholeObject) et = ToolKind::EraseWholeObject;
            handleToolbarAction(host, {ToolbarActionKind::SelectTool, et});
            return;
        }
        case 'C': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Crop}); return;
        case 'J': handleToolbarAction(host, {ToolbarActionKind::SelectTool, ToolKind::Tear}); return;
        case 'G': handleToolbarAction(host, {ToolbarActionKind::TogglePixelGrid}); return;
        case 'O': if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::ToggleOnionSkin}); return;
        case '0': case VK_NUMPAD0: handleToolbarAction(host, {ToolbarActionKind::ZoomFit}); return;
        case '1': case VK_NUMPAD1: handleToolbarAction(host, {ToolbarActionKind::Zoom100}); return;
        case VK_OEM_PLUS: case VK_ADD: handleToolbarAction(host, {ToolbarActionKind::ZoomIn}); return;
        case VK_OEM_MINUS: case VK_SUBTRACT: handleToolbarAction(host, {ToolbarActionKind::ZoomOut}); return;
        case VK_OEM_4:
            if (tools.usesPixelateSlider(doc)) {
                tools.setPixelateBlockSize(doc, tools.pixelateBlockSize() - 2);
                host.triggerRepaint();
            } else if (tools.usesTextSizing(doc)) {
                host.applyToolOutcome(tools.adjustTextSize(doc, -3.0f));
            } else {
                host.applyToolOutcome(tools.setStrokeWidth(doc, tools.strokeWidth() - 2.0f));
                host.flashBrushSizeHud();
            }
            return;
        case VK_OEM_6:
            if (tools.usesPixelateSlider(doc)) {
                tools.setPixelateBlockSize(doc, tools.pixelateBlockSize() + 2);
                host.triggerRepaint();
            } else if (tools.usesTextSizing(doc)) {
                host.applyToolOutcome(tools.adjustTextSize(doc, 3.0f));
            } else {
                host.applyToolOutcome(tools.setStrokeWidth(doc, tools.strokeWidth() + 2.0f));
                host.flashBrushSizeHud();
            }
            return;
        default: return;
    }
}

void EditorCommandController::copyCurrentFrame(IEditorCommandHost& host) {
    auto& doc = host.document();
    if (doc.empty()) return;
    host.commitActiveFreeTransformIfNeeded();
    host.applyToolOutcome(host.tools().commitTextEdit(doc));
    if (host.tools().hasRegionSelection()) {
        const PixelRect sel = host.tools().regionSelection();
        if (exporter_.copyFrameRegionToClipboard(host.editorHwnd(), doc.activeFrame(), sel)) {
            host.showStatusToast(
                L"Copied selection (" + std::to_wstring(sel.width) + L" × " + std::to_wstring(sel.height) +
                L" px) to clipboard");
        }
        return;
    }
    if (exporter_.copyFrameToClipboard(host.editorHwnd(), doc.activeFrame())) {
        host.showStatusToast(L"Copied frame to clipboard (PNG + DIB)");
    }
}

void EditorCommandController::copyContactSheet(IEditorCommandHost& host) {
    auto& doc = host.document();
    if (doc.empty()) return;
    host.applyToolOutcome(host.tools().commitTextEdit(doc));
    const FrameBuffer sheet = exporter_.buildContactSheet(doc, 4, 12);
    if (exporter_.copyBufferToClipboard(host.editorHwnd(), sheet)) {
        host.showStatusToast(L"Copied " + std::to_wstring(doc.frameCount()) + L"-frame contact sheet to clipboard!");
    }
}

void EditorCommandController::pasteImageFromClipboard(IEditorCommandHost& host) {
    FrameBuffer fb = exporter_.readImageFromClipboard(host.editorHwnd());
    if (!fb.isValid()) {
        host.showStatusToast(L"Clipboard does not contain an image");
        return;
    }
    CaptureDocument pasted;
    pasted.loadFrames({std::move(fb)}, 30);
    pasted.mutableMetadata().formatName = L"Clipboard Image";
    pasted.mutableMetadata().isExternalViewerFile = false;
    host.loadPastedDocument(std::move(pasted));
}

void EditorCommandController::saveCurrentDocument(IEditorCommandHost& host, bool forceSaveAs) {
    auto& doc = host.document();
    if (doc.empty()) return;
    host.commitActiveFreeTransformIfNeeded();
    host.applyToolOutcome(host.tools().commitTextEdit(doc));

    std::optional<std::wstring> targetPath;
    if (!forceSaveAs && !host.backedFilePath().empty() &&
        (hasFsnipExt(host.backedFilePath()) || hasWritableRasterExt(host.backedFilePath()))) {
        targetPath = host.backedFilePath();
    } else {
        std::wstring defName = L"fastsnip_capture.png";
        if (!host.backedFilePath().empty()) {
            defName = std::filesystem::path(host.backedFilePath()).filename().wstring();
        }
        targetPath = EditorDialogs::pickSaveImagePath(host.editorHwnd(), defName.c_str());
    }

    if (targetPath) {
        bool ok = false;
        if (hasFsnipExt(*targetPath)) {
            ok = LayeredDocumentIO::save(d2d_, doc, *targetPath);
        } else {
            ok = exporter_.saveFrameToFile(doc.activeFrame(), *targetPath);
        }
        if (ok) {
            host.backedFilePath() = *targetPath;
            doc.mutableMetadata().filePath = *targetPath;
            std::error_code ec;
            const auto sz = std::filesystem::file_size(*targetPath, ec);
            if (!ec) doc.mutableMetadata().fileSizeBytes = static_cast<uint64_t>(sz);
            host.lastManualSaveSignature() = computeRevisionSignature(doc);
            host.refreshWindowTitle();
            const std::wstring fname = std::filesystem::path(*targetPath).filename().wstring();
            host.showStatusToast(hasFsnipExt(*targetPath) ? (L"Saved " + fname) : (L"Saved " + fname));
        } else {
            host.showStatusToast(L"Could not save file");
        }
    }
}

void EditorCommandController::printCurrentFrame(IEditorCommandHost& host) {
    auto& doc = host.document();
    if (doc.empty()) return;
    host.commitActiveFreeTransformIfNeeded();
    host.applyToolOutcome(host.tools().commitTextEdit(doc));
    const std::wstring jobName = host.backedFilePath().empty()
        ? L"FastSnip Image"
        : std::filesystem::path(host.backedFilePath()).filename().wstring();
    const PrintOutcome res = PrintPreviewDialog::showAndPrint(
        host.editorHwnd(),
        d2d_,
        doc.activeFrame(),
        static_cast<float>(doc.metadata().dpiX),
        static_cast<float>(doc.metadata().dpiY),
        jobName);
    if (res == PrintOutcome::Printed) {
        host.showStatusToast(L"Sent to printer");
    } else if (res == PrintOutcome::Failed) {
        host.showStatusToast(L"Printing failed");
    }
}

void EditorCommandController::showImageInfo(IEditorCommandHost& host) {
    const auto& doc = host.document();
    if (doc.empty()) return;
    const auto& fd = doc.activeFrame();

    ImageInfoSummary info;
    info.rawWidth = fd.image().width;
    info.rawHeight = fd.image().height;
    info.displayWidth = fd.displayWidth();
    info.displayHeight = fd.displayHeight();
    info.frameCount = doc.frameCount();
    info.playbackFps = doc.playbackFps();
    info.annotationCount = fd.annotations().size();
    info.transform = fd.transform();
    info.metadata = doc.metadata();
    if (info.metadata.filePath.empty() && !host.backedFilePath().empty()) {
        info.metadata.filePath = host.backedFilePath();
    }
    uint64_t memBytes = 0;
    for (size_t i = 0; i < doc.frameCount(); ++i) {
        memBytes += static_cast<uint64_t>(doc.frameAt(i).image().pixels.size());
    }
    info.memoryBytes = memBytes;
    EditorFeatureDialogs::showImageInfoDialog(host.editorHwnd(), info);
}

void EditorCommandController::promptAndResizeImage(IEditorCommandHost& host) {
    auto& doc = host.document();
    if (doc.empty()) return;
    host.commitActiveFreeTransformIfNeeded();
    host.applyToolOutcome(host.tools().commitTextEdit(doc));

    const auto& fd = doc.activeFrame();
    const auto [rotW, rotH] = fd.transform().rotatedSize(fd.image().width, fd.image().height);
    const auto res = EditorFeatureDialogs::promptResizeImage(
        host.editorHwnd(),
        rotW,
        rotH,
        fd.displayWidth(),
        fd.displayHeight(),
        fd.transform().lockAspect,
        fd.image().width,
        fd.image().height);
    if (!res) return;

    if (res->resetToOriginal) {
        resetImageTransforms(host);
        return;
    }

    if (doc.resizeActiveOrAll(res->width, res->height, res->lockAspect, host.tools().applyAllFrames())) {
        host.tools().clearSelectionAndTransientState();
        host.tools().clearCloneSource();
        host.invalidateCanvasCache();
        host.fitCanvasToWindow();
        host.refreshWindowTitle();
        host.showStatusToast(
            L"Resized to " + std::to_wstring(res->width) + L" × " + std::to_wstring(res->height) +
            L" px (original lossless layer preserved)");
    }
}

void EditorCommandController::rotateImage(IEditorCommandHost& host, int deltaQuarterTurns) {
    auto& doc = host.document();
    if (doc.empty()) return;
    host.commitActiveFreeTransformIfNeeded();
    host.applyToolOutcome(host.tools().commitTextEdit(doc));
    if (doc.rotateActiveOrAll(deltaQuarterTurns, host.tools().applyAllFrames())) {
        host.tools().clearSelectionAndTransientState();
        host.tools().clearCloneSource();
        host.invalidateCanvasCache();
        host.fitCanvasToWindow();
        host.refreshWindowTitle();
        const int q = ((deltaQuarterTurns % 4) + 4) % 4;
        const wchar_t* msg = (q == 1) ? L"Rotated 90° CW" : ((q == 2) ? L"Rotated 180°" : L"Rotated 90° CCW");
        host.showStatusToast(msg);
    }
}

void EditorCommandController::flipImage(IEditorCommandHost& host, bool horizontal) {
    auto& doc = host.document();
    if (doc.empty()) return;
    host.commitActiveFreeTransformIfNeeded();
    host.applyToolOutcome(host.tools().commitTextEdit(doc));
    if (doc.flipActiveOrAll(horizontal, host.tools().applyAllFrames())) {
        host.tools().clearSelectionAndTransientState();
        host.tools().clearCloneSource();
        host.invalidateCanvasCache();
        host.refreshWindowTitle();
        host.showStatusToast(horizontal ? L"Flipped Horizontal" : L"Flipped Vertical");
    }
}

void EditorCommandController::resetImageTransforms(IEditorCommandHost& host) {
    auto& doc = host.document();
    if (doc.empty()) return;
    host.commitActiveFreeTransformIfNeeded();
    host.applyToolOutcome(host.tools().commitTextEdit(doc));
    if (doc.resetTransformActiveOrAll(host.tools().applyAllFrames())) {
        host.tools().clearSelectionAndTransientState();
        host.tools().clearCloneSource();
        host.invalidateCanvasCache();
        host.fitCanvasToWindow();
        host.refreshWindowTitle();
        host.showStatusToast(L"Restored original lossless dimensions & orientation");
    }
}

void EditorCommandController::openDocumentDialog(IEditorCommandHost& host) {
    if (auto path = EditorDialogs::pickOpenDocumentPath(host.editorHwnd())) {
        host.requestOpenDocumentPath(*path);
    }
}

void EditorCommandController::saveAllFramesPng(IEditorCommandHost& host) {
    auto& doc = host.document();
    if (doc.empty()) return;
    host.applyToolOutcome(host.tools().commitTextEdit(doc));
    if (auto folder = EditorDialogs::pickOutputFolder(host.editorHwnd(), L"Select Folder to Export All Frames (PNG)")) {
        const int count = exporter_.saveAllFramesPng(doc, *folder, L"fastsnip_frame");
        if (count > 0) host.lastManualSaveSignature() = computeRevisionSignature(doc);
        host.showStatusToast(L"Saved " + std::to_wstring(count) + L" PNG frames!");
    }
}

void EditorCommandController::saveAnimatedGif(IEditorCommandHost& host) {
    auto& doc = host.document();
    if (doc.empty()) return;
    host.applyToolOutcome(host.tools().commitTextEdit(doc));
    if (auto path = EditorDialogs::pickSaveGifPath(host.editorHwnd())) {
        if (exporter_.saveAnimatedGif(doc, *path)) {
            host.lastManualSaveSignature() = computeRevisionSignature(doc);
            host.showStatusToast(L"Saved looping Animated GIF!");
        }
    }
}

} // namespace fastsnip
