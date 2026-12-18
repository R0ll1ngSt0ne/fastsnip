#pragma once

#include "model/CaptureDocument.h"
#include "model/ToolbarConfig.h"
#include "render/CanvasRenderer.h"
#include "render/D2DContext.h"
#include "storage/RecentCapturesService.h"
#include "ui/CanvasToolController.h"
#include "ui/EditorChromeRenderer.h"
#include "ui/EditorCommandController.h"
#include "ui/EditorDocumentHistory.h"
#include "ui/EditorMenuBar.h"
#include "ui/EditorToolbar.h"
#include "ui/EditorViewport.h"
#include "ui/FilmstripBar.h"
#include "ui/FreeTransformController.h"
#include "ui/LayersPanel.h"
#include "ui/RecentCapturesPanel.h"
#include "ui/ReviewOverlayController.h"
#include "ui/ToolbarContextMenu.h"
#include "ui/TransformOverlayRenderer.h"
#include "ui/ViewerOverlayBar.h"

#include <d2d1.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <windows.h>

namespace fastsnip {

// Focused Win32 + Direct2D editor window shell coordinating viewport transforms,
// pointer routing, bitmap caching, and composed UI/command collaborators.
class EditorWindow : private IEditorCommandHost {
public:
    EditorWindow(HINSTANCE hInstance, D2DContext& d2d);
    ~EditorWindow() override;

    EditorWindow(const EditorWindow&) = delete;
    EditorWindow& operator=(const EditorWindow&) = delete;

    bool create();
    void destroy();

    void openDocument(CaptureDocument doc, bool autoCopiedToast = false, std::wstring backedPath = L"");
    void openReviewSession(CaptureDocument doc, ReviewSessionConfig cfg);
    void openBrowserOnly();
    void setBackedFilePath(std::wstring path) { backedFilePath_ = std::move(path); }
    void setGalleryStatus(bool hasGallery, std::wstring positionLabel);
    void setAppVersion(std::wstring version) { appVersion_ = std::move(version); }
    void setToolbarConfig(const ToolbarConfig& cfg);
    void clearBackedFileIfMatches(const std::wstring& deletedPath);
    void setRecentEntries(std::vector<RecentCaptureEntry> entries, bool loading);
    void showStatusToast(const std::wstring& msg) override { showToast(msg); }

    void setOnClosingWithEdits(std::function<void(CaptureDocument, std::wstring)> cb) { onClosingWithEdits_ = std::move(cb); }
    void setOnNewCapture(std::function<void()> cb) { onNewCapture_ = std::move(cb); }
    void setOnCheckUpdates(std::function<void()> cb) { onCheckUpdates_ = std::move(cb); }
    void setOnGalleryNavigate(std::function<void(int)> cb) { onGalleryNavigate_ = std::move(cb); }
    void setOnOpenSettings(std::function<void()> cb) { onOpenSettings_ = std::move(cb); }
    void setOnOpenToolbarSettings(std::function<void()> cb) { onOpenToolbarSettings_ = std::move(cb); }
    void setOnToolbarConfigChanged(std::function<void(const ToolbarConfig&)> cb) { onToolbarConfigChanged_ = std::move(cb); }
    void setOnOpenAutoSaveFolder(std::function<void()> cb) { onOpenAutoSaveFolder_ = std::move(cb); }
    void setOnSelectRecent(std::function<void(std::wstring, bool)> cb) { onSelectRecent_ = std::move(cb); }
    void setOnDeleteRecent(std::function<void(std::wstring, bool)> cb) { onDeleteRecent_ = std::move(cb); }
    void setOnRequestRecentsRefresh(std::function<void()> cb) { onRequestRecentsRefresh_ = std::move(cb); }
    void setOnReviewSubmit(
        std::function<void(
            const ReviewSessionConfig&,
            ReviewVerdict,
            const std::wstring&,
            const CaptureDocument&,
            const std::vector<TileFlag>&)> cb) {
        onReviewSubmit_ = std::move(cb);
    }
    void setOnReviewSaveSheetPng(
        std::function<std::wstring(
            const ReviewSessionConfig&,
            int,
            const FrameDocument&,
            const std::vector<TileFlag>&)> cb) {
        onReviewSaveSheetPng_ = std::move(cb);
    }
    void setOnReviewSubmitMultiSheet(
        std::function<void(
            const ReviewSessionConfig&,
            ReviewVerdict,
            std::vector<ReviewSheetResult>)> cb) {
        onReviewSubmitMultiSheet_ = std::move(cb);
    }

    void hideAndReleaseMemory();
    void bringToFront();
    void applyTheme();
    bool isVisible() const noexcept;
    bool hasDocument() const noexcept { return !doc_.empty(); }
    HWND hwnd() const noexcept { return hwnd_; }

private:
    static constexpr float kChromeTopH = EditorMenuBar::kHeight + EditorToolbar::kTotalH;
    static constexpr float kStatusBarH = 26.0f;
    static constexpr int kMinWindowW = 900;
    static constexpr int kMinWindowH = 540;

    // IEditorCommandHost implementation
    HWND editorHwnd() const noexcept override { return hwnd_; }
    CaptureDocument& document() noexcept override { return doc_; }
    CanvasToolController& tools() noexcept override { return tools_; }
    FilmstripBar& filmstrip() noexcept override { return filmstrip_; }
    std::wstring& backedFilePath() noexcept override { return backedFilePath_; }
    uint64_t& lastManualSaveSignature() noexcept override { return lastManualSaveSig_; }
    bool toggleRecentsPanel() override;
    bool toggleLayersPanel() override;
    void openSettingsDialog() override;
    void requestNewCapture() override;
    void requestCheckUpdates() override;
    void requestOpenDocumentPath(const std::wstring& path) override;
    void loadPastedDocument(CaptureDocument doc) override;
    void hideEditorWindow() override { hideAndReleaseMemory(); }
    bool isViewerMode() const noexcept override { return viewerMode_; }
    void setViewerMode(bool enable) override;
    void toggleViewerMode() override;
    void toggleFullscreen() override;
    bool isFullscreen() const noexcept override { return isFullscreen_; }
    bool hasFolderGallery() const noexcept override { return hasFolderGallery_; }
    void navigateGallery(int delta) override;
    std::wstring appVersionString() const override { return appVersion_; }
    void applyToolOutcome(const ToolEventOutcome& outcome) override { applyOutcome(outcome); }
    void invalidateCanvasCache() override { invalidateBitmapCache(); }
    void clearOnionSkinCache() override { cachedOnionBmp_.Reset(); }
    void refreshWindowTitle() override { updateWindowTitle(); }
    void triggerRepaint() override { render(); }
    void flashBrushSizeHud() override { showBrushHudBriefly(); }
    void zoomStepCentered(float factor) override;
    void resetZoom100() override;
    void fitCanvasToWindow() override;
    void togglePixelGrid() override;
    void toggleOnionSkin() override;
    void togglePlayback() override;
    void syncPlaybackTimer() override { updatePlaybackTimer(); }
    void setSpacePanHeld(bool down) override;
    bool tryUndoDocumentSwap() override;
    bool tryRedoDocumentSwap() override;
    bool tryResumePausedReview() override;
    void startFreeTransform(bool wholeImageFallback = false) override;
    void handleFreeTransformToolbarAction(ToolbarActionKind kind) override;
    bool commitActiveFreeTransformIfNeeded() override;
    bool cancelActiveFreeTransform() override;
    bool isFreeTransformActive() const noexcept override { return freeTransform_.isActive(); }

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void ensureRenderTarget();
    void invalidateBitmapCache();
    void ensureCachedBitmaps();
    void render();
    EditorChromeState buildChromeState() const noexcept;
    ToolbarState buildToolbarState() const noexcept;
    MenuBarState buildMenuBarState() const noexcept;
    ViewerBarState buildViewerBarState() const noexcept;

    D2D1_RECT_F reviewBannerRect() const noexcept;
    D2D1_RECT_F recentsPanelRect() const noexcept;
    D2D1_RECT_F layersPanelRect() const noexcept;
    D2D1_RECT_F canvasViewport() const noexcept;
    D2D1_RECT_F filmstripRect() const noexcept;
    Vec2 screenToImage(float sx, float sy) const noexcept;
    Vec2 imageToScreen(Vec2 img) const noexcept;
    TransformViewport buildTransformViewport() const noexcept;
    uint64_t currentFreeTransformCutoutSig() const noexcept;
    float currentSplitScreenX() const noexcept;

    void handleReviewBannerAction(const ReviewBannerAction& action);
    void handleToolbarMenuAction(const ToolbarMenuAction& action);
    void handleLayerPanelAction(const LayerPanelAction& action);
    void handleViewerBarAction(ViewerBarActionKind act);
    void promptTileNoteAt(int tileIndex);
    void requestSendActiveReviewFeedback();
    void requestApproveActiveReview();
    void submitActiveReviewSheetOrFinish(ReviewVerdict verdict, bool hideWhenFinished);
    void finishActiveReview(ReviewVerdict verdict, bool hideAfter);
    void focusWindowReliably();
    const ReviewSessionSnapshot* activePausedReview() const noexcept;
    EditorDocumentSnapshot captureCurrentSnapshot();
    void restoreDocumentSnapshot(EditorDocumentSnapshot snap, const std::wstring& toastMsg);
    void flushOrCancelSnapshot(EditorDocumentSnapshot snap);
    void presentDocumentWindow(bool allowResizeIfVisible, const std::wstring& toastMsg);

    void applyOutcome(const ToolEventOutcome& outcome);
    void flushPendingEditsIfNeeded();
    void showToast(const std::wstring& msg);
    void showBrushHudBriefly();
    void updateWindowTitle();
    void updatePlaybackTimer();
    bool syncModifierStates() noexcept;

    HINSTANCE hInstance_;
    D2DContext& d2d_;
    CanvasRenderer renderer_;
    EditorChromeRenderer chrome_;
    EditorCommandController commands_;
    EditorMenuBar menuBar_;
    EditorToolbar toolbar_;
    ViewerOverlayBar viewerBar_;
    EditorViewport viewport_;
    FilmstripBar filmstrip_;
    RecentCapturesPanel recentsPanel_;
    LayersPanel layersPanel_;
    ReviewOverlayController review_;
    CanvasToolController tools_;
    FreeTransformController freeTransform_;
    TransformOverlayRenderer transformOverlay_;
    ToolbarContextMenu toolbarMenu_;
    ToolbarConfig toolbarConfig_{};
    bool transformCaretVisible_ = true;
    uint64_t cachedTransformCutoutSig_ = 0;

    HWND hwnd_ = nullptr;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    int clientW_ = 1160;
    int clientH_ = 740;

    CaptureDocument doc_;
    std::wstring backedFilePath_;
    EditorDocumentHistory docHistory_;
    FrameBuffer cachedEffectiveImg_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> cachedFrameBmp_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> cachedOnionBmp_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> cachedCompareBmp_;
    size_t cachedFrameIdx_ = static_cast<size_t>(-1);
    uint64_t cachedFrameRev_ = 0;
    size_t cachedCompareIdx_ = static_cast<size_t>(-1);
    uint64_t cachedCompareRev_ = 0;

    bool showPixelGrid_ = true;
    bool showRecentsPanel_ = true;
    bool showLayersPanel_ = false;
    bool viewerMode_ = false;
    bool onionSkin_ = false;
    bool isPlaying_ = false;
    bool isFullscreen_ = false;
    DWORD preFullscreenStyle_ = 0;
    DWORD preFullscreenExStyle_ = 0;
    WINDOWPLACEMENT preFullscreenPlacement_{sizeof(WINDOWPLACEMENT)};
    bool hasFolderGallery_ = false;
    std::wstring galleryPositionLabel_;
    std::wstring appVersion_ = L"2.0.0";

    bool isBrushSizingDrag_ = false;
    float brushDragAnchorX_ = 0.0f;
    float brushDragAnchorY_ = 0.0f;
    float brushDragStartWidth_ = 4.0f;
    DWORD brushBadgeExpireTick_ = 0;

    bool cursorInCanvas_ = false;
    float cursorScreenX_ = 0.0f;
    float cursorScreenY_ = 0.0f;
    int cursorImgX_ = 0;
    int cursorImgY_ = 0;
    bool shiftHeld_ = false;
    bool ctrlHeld_ = false;
    bool altHeld_ = false;

    std::wstring toastText_;
    DWORD toastExpireTick_ = 0;

    uint64_t initialRevisionSig_ = 0;
    uint64_t lastManualSaveSig_ = 0;
    std::function<void(CaptureDocument, std::wstring)> onClosingWithEdits_;
    std::function<void()> onNewCapture_;
    std::function<void()> onCheckUpdates_;
    std::function<void(int)> onGalleryNavigate_;
    std::function<void()> onOpenSettings_;
    std::function<void()> onOpenToolbarSettings_;
    std::function<void(const ToolbarConfig&)> onToolbarConfigChanged_;
    std::function<void()> onOpenAutoSaveFolder_;
    std::function<void(std::wstring, bool)> onSelectRecent_;
    std::function<void(std::wstring, bool)> onDeleteRecent_;
    std::function<void()> onRequestRecentsRefresh_;
    std::function<void(
        const ReviewSessionConfig&,
        ReviewVerdict,
        const std::wstring&,
        const CaptureDocument&,
        const std::vector<TileFlag>&)> onReviewSubmit_;
    std::function<std::wstring(
        const ReviewSessionConfig&,
        int,
        const FrameDocument&,
        const std::vector<TileFlag>&)> onReviewSaveSheetPng_;
    std::function<void(
        const ReviewSessionConfig&,
        ReviewVerdict,
        std::vector<ReviewSheetResult>)> onReviewSubmitMultiSheet_;
};

} // namespace fastsnip
