#pragma once

#include "model/CaptureDocument.h"
#include "render/CanvasRenderer.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "ui/CanvasToolController.h"
#include "ui/EditorToolbar.h"
#include "ui/FilmstripBar.h"

#include <d2d1.h>
#include <wrl/client.h>

#include <cstdint>
#include <functional>
#include <string>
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

    void openDocument(CaptureDocument doc, bool autoCopiedToast = false);
    void setOnClosingWithEdits(std::function<void(CaptureDocument)> cb) { onClosingWithEdits_ = std::move(cb); }
    void hideAndReleaseMemory();
    void bringToFront();
    bool isVisible() const noexcept;
    bool hasDocument() const noexcept { return !doc_.empty(); }
    HWND hwnd() const noexcept { return hwnd_; }

private:
    static constexpr float kStatusBarH = 26.0f;

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void ensureRenderTarget();
    void invalidateBitmapCache();
    void ensureCachedBitmaps();
    void render();
    void renderStatusBar();
    void renderToast();

    D2D1_RECT_F canvasViewport() const noexcept;
    D2D1_RECT_F filmstripRect() const noexcept;
    Vec2 screenToImage(float sx, float sy) const noexcept;
    Vec2 imageToScreen(Vec2 img) const noexcept;

    void zoomToFit();
    void setZoomCentered(float newZoom, float anchorScreenX, float anchorScreenY);
    void applyOutcome(const ToolEventOutcome& outcome);
    void handleToolbarAction(const ToolbarAction& action);
    void handleFilmstripAction(const FilmstripAction& action);
    void showToast(const std::wstring& msg);
    void updateWindowTitle();
    void updatePlaybackTimer();

    void performCopyCurrent();
    void performCopyContactSheet();
    void performSaveCurrent();
    void performSaveAllPng();
    void performSaveGif();
    uint64_t computeDocRevisionSignature() const noexcept;

    ToolbarState buildToolbarState() const noexcept;

    HINSTANCE hInstance_;
    D2DContext& d2d_;
    CanvasRenderer renderer_;
    Exporter exporter_;
    EditorToolbar toolbar_;
    FilmstripBar filmstrip_;
    CanvasToolController tools_;

    HWND hwnd_ = nullptr;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    int clientW_ = 1120;
    int clientH_ = 740;

    CaptureDocument doc_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> cachedFrameBmp_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> cachedOnionBmp_;
    size_t cachedFrameIdx_ = static_cast<size_t>(-1);
    uint64_t cachedFrameRev_ = 0;

    // View transform & playback
    float zoom_ = 1.0f;
    float panX_ = 0.0f;
    float panY_ = 0.0f;
    bool showPixelGrid_ = true;
    bool onionSkin_ = false;
    bool isPlaying_ = false;

    // Viewport pan state
    bool isPanning_ = false;
    bool spaceDown_ = false;
    bool pannedWhileSpaceDown_ = false;
    float panStartMouseX_ = 0.0f;
    float panStartMouseY_ = 0.0f;
    float panStartX_ = 0.0f;
    float panStartY_ = 0.0f;

    // Status bar cursor info & toast
    bool cursorInCanvas_ = false;
    int cursorImgX_ = 0;
    int cursorImgY_ = 0;
    std::wstring toastText_;
    DWORD toastExpireTick_ = 0;

    uint64_t initialRevisionSig_ = 0;
    uint64_t lastManualSaveSig_ = 0;
    std::function<void(CaptureDocument)> onClosingWithEdits_;
};

} // namespace fastsnip
