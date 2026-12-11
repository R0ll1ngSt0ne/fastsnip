#pragma once

#include "render/D2DContext.h"

#include <d2d1.h>
#include <wrl/client.h>

#include <functional>
#include <string>
#include <windows.h>

namespace fastsnip {

enum class HudMode {
    Hidden,
    BurstRecording,
    MultiTap,
};

class BurstHudWindow {
public:
    BurstHudWindow(HINSTANCE hInstance, D2DContext& d2d);
    ~BurstHudWindow();

    BurstHudWindow(const BurstHudWindow&) = delete;
    BurstHudWindow& operator=(const BurstHudWindow&) = delete;

    bool create();
    void destroy();

    void setCallbacks(std::function<void()> onFinish, std::function<void()> onCancel);
    void showBurst(int frameCount, int maxFrames, int fps, double elapsedSec, bool usingDxgi);
    void showMultiTap(int frameCount);
    void hide();

    HWND hwnd() const noexcept { return hwnd_; }
    bool isVisible() const noexcept { return mode_ != HudMode::Hidden; }

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void ensureRenderTarget();
    void render();
    void positionTopCenter();

    HINSTANCE hInstance_;
    D2DContext& d2d_;
    HWND hwnd_ = nullptr;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;

    HudMode mode_ = HudMode::Hidden;
    std::wstring statusText_;
    std::wstring hintText_;
    D2D1_RECT_F finishBtnRect_{};
    D2D1_RECT_F cancelBtnRect_{};
    int hoverBtn_ = 0; // 0=none, 1=finish, 2=cancel

    std::function<void()> onFinish_;
    std::function<void()> onCancel_;
};

} // namespace fastsnip
