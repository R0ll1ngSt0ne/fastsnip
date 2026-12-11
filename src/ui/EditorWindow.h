#pragma once

#include "model/CaptureDocument.h"
#include "render/CanvasRenderer.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "storage/RecentCapturesService.h"
#include "ui/CanvasToolController.h"
#include "ui/EditorChromeRenderer.h"
#include "ui/EditorToolbar.h"
#include "ui/FilmstripBar.h"
#include "ui/RecentCapturesPanel.h"

#include <d2d1.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <windows.h>

namespace fastsnip {

class EditorWindow {
public:
    EditorWindow(HINSTANCE hInstance, D2DContext& d2d);
    ~EditorWindow();

    EditorWindow(const EditorWindow&) = delete;
    EditorWindow& operator=(const EditorWindow&) = delete;

    bool create();
    void destroy();

    void openDocument(CaptureDocument doc, bool autoCopiedToast = false, std::wstring backedPath = L"");
    void openBrowserOnly();
    void setBackedFilePath(std::wstring path) { backedFilePath_ = std::move(path); }
    void setRecentEntries(std::vector<RecentCaptureEntry> entries, bool loading);
    void showStatusToast(const std::wstring& msg) { showToast(msg); }

    void setOnClosingWithEdits(std::function<void(CaptureDocument, std::wstring)> cb) { onClosingWithEdits_ = std::move(cb); }
    void setOnOpenSettings(std::function<void()> cb) { onOpenSettings_ = std::move(cb); }
    void setOnSelectRecent(std::function<void(std::wstring, bool)> cb) { onSelectRecent_ = std::move(cb); }
    void setOnRequestRecentsRefresh(std::function<void()> cb) { onRequestRecentsRefresh_ = std::move(cb); }

    void hideAndReleaseMemory();
    void bringToFront();
    bool isVisible() const noexcept;
    bool hasDocument() const noexcept { return !doc_.empty(); }
    HWND hwnd() const noexcept { return hwnd_; }

private:
    static constexpr float kStatusBarH = 26.0f;
    static constexpr int kMinWindowW = 820;
    static constexpr int kMinWindowH = 520;

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void ensureRenderTarget();
    void invalidateBitmapCache();
    void ensureCachedBitmaps();
    void render();
    EditorChromeState buildChromeState() const noexcept;

    D2D1_RECT_F recentsPanelRect() const noexcept;
    D2D1_RECT_F canvasViewport() const noexcept;
    D2D1_RECT_F filmstripRect() const noexcept;
    Vec2 screenToImage(float sx, float sy) const noexcept;
    Vec2 imageToScreen(Vec2 img) const noexcept;

    void zoomToFit();
    void setZoomCentered(float newZoom, float anchorScreenX, float anchorScreenY);
    void applyOutcome(const ToolEventOutcome& outcome);
    void handleToolbarAction(const ToolbarAction& action);
    void handleFilmstripAction(const FilmstripAction& action);
    void flushPendingEditsIfNeeded();
    void showToast(const std::wstring& msg);
    void showBrushHudBriefly();
    void updateWindowTitle();
    void updatePlaybackTimer();

    void performCopyCurrent();
    void performCopyContactSheet();
    void performSaveCurrent();
    void performOpenDocument();
    void performSaveAllPng();
    void performSaveGif();
    uint64_t computeDocRevisionSignature() const noexcept;

    ToolbarState buildToolbarState() const noexcept;

    HINSTANCE hInstance_;
    D2DContext& d2d_;
    CanvasRenderer renderer_;
    EditorChromeRenderer chrome_;
    Exporter exporter_;
    EditorToolbar toolbar_;
    FilmstripBar filmstrip_;
    RecentCapturesPanel recentsPanel_;
    CanvasToolController tools_;

    HWND hwnd_ = nullptr;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    int clientW_ = 1160;
    int clientH_ = 740;

    CaptureDocument doc_;
    std::wstring backedFilePath_; // .fsnip path backed by auto-save or opened file
    Microsoft::WRL::ComPtr<ID2D1Bitmap> cachedFrameBmp_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> cachedOnionBmp_;
    size_t cachedFrameIdx_ = static_cast<size_t>(-1);
    uint64_t cachedFrameRev_ = 0;

    // View transform, panels & playback
    float zoom_ = 1.0f;
    float panX_ = 0.0f;
    float panY_ = 0.0f;
    bool showPixelGrid_ = true;
    bool showRecentsPanel_ = true;
    bool onionSkin_ = false;
    bool isPlaying_ = false;

    // Viewport pan & Adobe Alt+Right-Drag brush resize state
    bool isPanning_ = false;
    bool spaceDown_ = false;
    bool pannedWhileSpaceDown_ = false;
    float panStartMouseX_ = 0.0f;
    float panStartMouseY_ = 0.0f;
    float panStartX_ = 0.0f;
    float panStartY_ = 0.0f;

    bool isBrushSizingDrag_ = false;
    float brushDragAnchorX_ = 0.0f;
    float brushDragAnchorY_ = 0.0f;
    float brushDragStartWidth_ = 4.0f;
    DWORD brushBadgeExpireTick_ = 0;

    // Cursor tracking for status bar & circular brush cursor
    bool cursorInCanvas_ = false;
    float cursorScreenX_ = 0.0f;
    float cursorScreenY_ = 0.0f;
    int cursorImgX_ = 0;
    int cursorImgY_ = 0;

    std::wstring toastText_;
    DWORD toastExpireTick_ = 0;

    uint64_t initialRevisionSig_ = 0;
    uint64_t lastManualSaveSig_ = 0;
    std::function<void(CaptureDocument, std::wstring)> onClosingWithEdits_;
    std::function<void()> onOpenSettings_;
    std::function<void(std::wstring, bool)> onSelectRecent_;
    std::function<void()> onRequestRecentsRefresh_;
};

} // namespace fastsnip
