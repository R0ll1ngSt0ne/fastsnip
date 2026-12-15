#pragma once

#include "capture/CapturedFrame.h"
#include "render/D2DContext.h"
#include "ui/BurstPreviewComposer.h"
#include "ui/OverlayHudRenderer.h"
#include "ui/PrecisionCursorController.h"

#include <d2d1.h>
#include <wrl/client.h>

#include <functional>
#include <windows.h>

namespace fastsnip {

struct SelectionResult {
    bool cancelled = true;
    bool openEditor = true;
    PixelRect cropRect{}; // In frame-local coordinates [0..W) x [0..H)
    CaptureSession session;
};

class OverlayWindow {
public:
    OverlayWindow(HINSTANCE hInstance, D2DContext& d2d);
    ~OverlayWindow();

    OverlayWindow(const OverlayWindow&) = delete;
    OverlayWindow& operator=(const OverlayWindow&) = delete;

    // Creates and pre-warms the full-virtual-desktop Direct2D window (kept hidden until needed).
    bool create();
    void destroy();

    bool isActive() const noexcept { return active_; }
    void beginSelection(CaptureSession session, std::function<void(SelectionResult)> onComplete);
    void cancel();

private:
    enum class DragMode { None, Creating, Moving, ResizeTL, ResizeT, ResizeTR, ResizeR, ResizeBR, ResizeB, ResizeBL, ResizeL };

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void ensureRenderTarget(int w, int h);
    void resetFrameBitmaps();
    void uploadFrameToBitmap(const FrameBuffer& fb, Microsoft::WRL::ComPtr<ID2D1Bitmap>& target);
    void uploadActiveFrame();
    void uploadBurstEndpointsAndOutline();
    void render();

    DragMode hitTestHandle(int mx, int my) const noexcept;
    void completeSelection(bool openEditor);
    void selectMonitorAt(int localX, int localY);
    void setPreviewMode(BurstPreviewMode mode);
    void togglePlayback();
    void stepFrame(int delta);
    void updateTimers();
    bool handleHudBarClick(int mx, int my);
    void updateHudHover(int mx, int my);
    bool syncPrecisionMode(bool altDown);
    void updateCursorIcon();

    HINSTANCE hInstance_;
    D2DContext& d2d_;
    OverlayHudRenderer hudRenderer_;
    HWND hwnd_ = nullptr;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> frameBitmap_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> startBitmap_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> endBitmap_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> outlineBitmap_;
    int outlineScale_ = 1;
    int rtW_ = 0;
    int rtH_ = 0;

    bool active_ = false;
    CaptureSession session_;
    std::function<void(SelectionResult)> onComplete_;
    size_t currentFrameIdx_ = 0;
    BurstPreviewMode previewMode_ = BurstPreviewMode::Single;
    bool playing_ = false;
    bool alternateShowEnd_ = false;
    OverlayHudAction hoverHudAction_ = OverlayHudAction::None;
    bool hoveringHudBar_ = false;
    bool helpPillAtBottom_ = false;
    bool multiBarAtBottom_ = false;

    bool hasSelection_ = false;
    bool fineTuneMode_ = false;
    PixelRect selection_{};
    DragMode dragMode_ = DragMode::None;
    int dragStartX_ = 0;
    int dragStartY_ = 0;
    PixelRect dragOrigSel_{};

    int cursorX_ = 0;
    int cursorY_ = 0;
    PrecisionCursorController precision_;
};

} // namespace fastsnip
