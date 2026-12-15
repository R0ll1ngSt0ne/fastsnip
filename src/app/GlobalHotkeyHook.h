#pragma once

#include <atomic>
#include <optional>
#include <windows.h>

namespace fastsnip {

constexpr UINT WM_FASTSNIP_HOTKEY = WM_APP + 10;

enum class HotkeyAction : WPARAM {
    SingleCapture = 1,
    ToggleBurst = 2,
    TapFrame = 3,
    FinishActiveCapture = 4,
    CancelActiveCapture = 5,
};

struct GlobalKeyDecision {
    bool swallow = false;
    std::optional<HotkeyAction> action;
};

class GlobalHotkeyHook {
public:
    GlobalHotkeyHook() = default;
    ~GlobalHotkeyHook();

    GlobalHotkeyHook(const GlobalHotkeyHook&) = delete;
    GlobalHotkeyHook& operator=(const GlobalHotkeyHook&) = delete;

    bool install(HWND targetWindow);
    void uninstall();

    // When true, Enter/Esc also finish or cancel an active Burst or Multi-Tap session globally.
    void setCaptureSessionActive(bool active) noexcept;

    // When true, Esc globally cancels the active Region Selection overlay even if Windows
    // foreground lock or an elevated window prevented OverlayWindow from taking keyboard focus.
    void setOverlayActive(bool active) noexcept;

    // Pure decision helper for Escape/Enter interception during capture or overlay selection.
    static GlobalKeyDecision evaluateSessionOrOverlayKey(
        DWORD vkCode,
        bool isKeyDown,
        bool isKeyUp,
        bool captureSessionActive,
        bool overlayActive,
        bool& escSwallowed) noexcept;

private:
    static LRESULT CALLBACK lowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);

    HHOOK hook_ = nullptr;
    static std::atomic<HWND> sTargetHwnd_;
    static std::atomic<bool> sCaptureSessionActive_;
    static std::atomic<bool> sOverlayActive_;
    static std::atomic<bool> sPrtScHeld_;
    static std::atomic<bool> sEscSwallowed_;
};

} // namespace fastsnip
