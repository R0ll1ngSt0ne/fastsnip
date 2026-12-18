#pragma once

#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "ui/CanvasToolController.h"
#include "ui/EditorMenuBar.h"
#include "ui/EditorToolbar.h"
#include "ui/FilmstripBar.h"

#include <cstdint>
#include <functional>
#include <string>
#include <windows.h>

namespace fastsnip {

// Narrow host interface implemented by EditorWindow so EditorCommandController stays decoupled
// from Win32 message-loop internals (Dependency Inversion / Interface Segregation).
struct IEditorCommandHost {
    virtual ~IEditorCommandHost() = default;

    virtual HWND editorHwnd() const noexcept = 0;
    virtual CaptureDocument& document() noexcept = 0;
    virtual CanvasToolController& tools() noexcept = 0;
    virtual FilmstripBar& filmstrip() noexcept = 0;
    virtual std::wstring& backedFilePath() noexcept = 0;
    virtual uint64_t& lastManualSaveSignature() noexcept = 0;

    virtual bool toggleRecentsPanel() = 0;
    virtual bool toggleLayersPanel() = 0;
    virtual void openSettingsDialog() = 0;
    virtual void requestNewCapture() = 0;
    virtual void requestCheckUpdates() = 0;
    virtual void requestOpenDocumentPath(const std::wstring& path) = 0;
    virtual void loadPastedDocument(CaptureDocument doc) = 0;
    virtual void hideEditorWindow() = 0;
    virtual bool isViewerMode() const noexcept = 0;
    virtual void setViewerMode(bool enable) = 0;
    virtual void toggleViewerMode() = 0;
    virtual void toggleFullscreen() = 0;
    virtual bool isFullscreen() const noexcept = 0;
    virtual bool hasFolderGallery() const noexcept = 0;
    virtual void navigateGallery(int delta) = 0; // -1 prev, +1 next, -2 first, +2 last
    virtual std::wstring appVersionString() const = 0;

    virtual void applyToolOutcome(const ToolEventOutcome& outcome) = 0;
    virtual void invalidateCanvasCache() = 0;
    virtual void clearOnionSkinCache() = 0;
    virtual void refreshWindowTitle() = 0;
    virtual void triggerRepaint() = 0;
    virtual void showStatusToast(const std::wstring& msg) = 0;
    virtual void flashBrushSizeHud() = 0;

    virtual void zoomStepCentered(float factor) = 0;
    virtual void resetZoom100() = 0;
    virtual void fitCanvasToWindow() = 0;
    virtual void togglePixelGrid() = 0;
    virtual void toggleOnionSkin() = 0;
    virtual void togglePlayback() = 0;
    virtual void syncPlaybackTimer() = 0;
    virtual void setSpacePanHeld(bool down) = 0;

    // Document-swap history & suspended Visual Review recovery (Ctrl+Z / Ctrl+Y / Esc)
    virtual bool tryUndoDocumentSwap() = 0;
    virtual bool tryRedoDocumentSwap() = 0;
    virtual bool tryResumePausedReview() = 0;

    // Interactive Visual Free Transform hooks
    virtual void startFreeTransform(bool wholeImageFallback = false) = 0;
    virtual void handleFreeTransformToolbarAction(ToolbarActionKind kind) = 0;
    virtual bool commitActiveFreeTransformIfNeeded() = 0;
    virtual bool cancelActiveFreeTransform() = 0;
    virtual bool isFreeTransformActive() const noexcept = 0;
};

// Handles Editor toolbar commands, filmstrip playback/frame actions, keyboard shortcuts,
// clipboard copy, and .fsnip / PNG / GIF file I/O against IEditorCommandHost.
class EditorCommandController {
public:
    explicit EditorCommandController(D2DContext& d2d);

    void handleToolbarAction(IEditorCommandHost& host, const ToolbarAction& action);
    void handleMenuAction(IEditorCommandHost& host, MenuActionKind action);
    void handleFilmstripAction(IEditorCommandHost& host, const FilmstripAction& action);
    void handleKeyDown(IEditorCommandHost& host, WPARAM key, bool ctrlHeld, bool shiftHeld, bool altHeld = false);

    void copyCurrentFrame(IEditorCommandHost& host);
    void copyContactSheet(IEditorCommandHost& host);
    void pasteImageFromClipboard(IEditorCommandHost& host);
    void saveCurrentDocument(IEditorCommandHost& host, bool forceSaveAs = false);
    void openDocumentDialog(IEditorCommandHost& host);
    void saveAllFramesPng(IEditorCommandHost& host);
    void saveAnimatedGif(IEditorCommandHost& host);
    void printCurrentFrame(IEditorCommandHost& host);
    void showImageInfo(IEditorCommandHost& host);
    void promptAndResizeImage(IEditorCommandHost& host);
    void rotateImage(IEditorCommandHost& host, int deltaQuarterTurns);
    void flipImage(IEditorCommandHost& host, bool horizontal);
    void resetImageTransforms(IEditorCommandHost& host);

    static uint64_t computeRevisionSignature(const CaptureDocument& doc) noexcept;

private:
    D2DContext& d2d_;
    Exporter exporter_;
};

} // namespace fastsnip
