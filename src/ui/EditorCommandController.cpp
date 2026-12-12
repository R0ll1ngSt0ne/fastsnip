#include "ui/EditorCommandController.h"

#include "storage/LayeredDocumentIO.h"
#include "ui/EditorDialogs.h"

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
    if (action.kind == ToolbarActionKind::OpenSettings) {
        host.openSettingsDialog();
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
            tools.setActiveTool(doc, action.tool, out);
            host.applyToolOutcome(out);
            return;
        case ToolbarActionKind::Undo:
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

void EditorCommandController::handleFilmstripAction(IEditorCommandHost& host, const FilmstripAction& action) {
    auto& doc = host.document();
    auto& tools = host.tools();
    if (doc.empty()) return;

    host.applyToolOutcome(tools.commitTextEdit(doc));
    switch (action.kind) {
        case FilmstripActionKind::SelectFrame:
            doc.setActiveIndex(action.frameIndex);
            tools.clearForFrameSwitch(doc.activeFrame().image().width, doc.activeFrame().image().height);
            host.invalidateCanvasCache();
            host.refreshWindowTitle();
            host.triggerRepaint();
            return;
        case FilmstripActionKind::PrevFrame:
            doc.setActiveIndex((doc.activeIndex() + doc.frameCount() - 1) % doc.frameCount());
            tools.clearForFrameSwitch(doc.activeFrame().image().width, doc.activeFrame().image().height);
            host.invalidateCanvasCache();
            host.refreshWindowTitle();
            host.triggerRepaint();
            return;
        case FilmstripActionKind::NextFrame:
            doc.setActiveIndex((doc.activeIndex() + 1) % doc.frameCount());
            tools.clearForFrameSwitch(doc.activeFrame().image().width, doc.activeFrame().image().height);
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

void EditorCommandController::handleKeyDown(IEditorCommandHost& host, WPARAM key, bool ctrlHeld, bool shiftHeld) {
    auto& doc = host.document();
    auto& tools = host.tools();

    if (tools.editingTextId().has_value()) {
        if (key == VK_ESCAPE || (key == VK_RETURN && ctrlHeld)) {
            host.applyToolOutcome(tools.commitTextEdit(doc));
        }
        return;
    }

    if (ctrlHeld) {
        if (key == VK_OEM_COMMA) { host.openSettingsDialog(); return; }
        if (key == 'R') { handleToolbarAction(host, {ToolbarActionKind::ToggleRecents}); return; }
        if (key == 'O') { openDocumentDialog(host); return; }
        if (key == 'A' && !doc.empty()) { host.applyToolOutcome(tools.selectAllImage(doc)); return; }
        if (key == 'D') { tools.clearSelectionAndTransientState(); host.triggerRepaint(); return; }
        if (key == 'Z') { handleToolbarAction(host, {shiftHeld ? ToolbarActionKind::Redo : ToolbarActionKind::Undo}); return; }
        if (key == 'Y') { handleToolbarAction(host, {ToolbarActionKind::Redo}); return; }
        if (key == 'C') {
            if (shiftHeld && doc.frameCount() > 1) copyContactSheet(host);
            else copyCurrentFrame(host);
            return;
        }
        if (key == 'S') {
            if (shiftHeld && doc.frameCount() > 1) saveAllFramesPng(host);
            else saveCurrentDocument(host);
            return;
        }
    }

    ToolEventOutcome out;
    switch (key) {
        case VK_SPACE: host.setSpacePanHeld(true); return;
        case VK_ESCAPE:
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
        case VK_LEFT: case VK_OEM_COMMA: if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::PrevFrame}); return;
        case VK_RIGHT: case VK_OEM_PERIOD: if (doc.frameCount() > 1) handleFilmstripAction(host, {FilmstripActionKind::NextFrame}); return;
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
        case '0': handleToolbarAction(host, {ToolbarActionKind::ZoomFit}); return;
        case '1': handleToolbarAction(host, {ToolbarActionKind::Zoom100}); return;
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

void EditorCommandController::saveCurrentDocument(IEditorCommandHost& host) {
    auto& doc = host.document();
    if (doc.empty()) return;
    host.applyToolOutcome(host.tools().commitTextEdit(doc));
    if (auto path = EditorDialogs::pickSaveImagePath(host.editorHwnd())) {
        bool ok = false;
        if (hasFsnipExt(*path)) {
            ok = LayeredDocumentIO::save(d2d_, doc, *path);
            if (ok) {
                host.backedFilePath() = *path;
                host.refreshWindowTitle();
            }
        } else {
            ok = exporter_.saveFrameToFile(doc.activeFrame(), *path);
        }
        if (ok) {
            host.lastManualSaveSignature() = computeRevisionSignature(doc);
            host.showStatusToast(hasFsnipExt(*path) ? L"Saved layered .fsnip project!" : L"Saved image!");
        }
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
