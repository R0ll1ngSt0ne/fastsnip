#include "app/GlobalHotkeyHook.h"

namespace fastsnip {

std::atomic<HWND> GlobalHotkeyHook::sTargetHwnd_{nullptr};
std::atomic<bool> GlobalHotkeyHook::sCaptureSessionActive_{false};
std::atomic<bool> GlobalHotkeyHook::sPrtScHeld_{false};

GlobalHotkeyHook::~GlobalHotkeyHook() {
    uninstall();
}

bool GlobalHotkeyHook::install(HWND targetWindow) {
    if (hook_) return true;
    sTargetHwnd_.store(targetWindow, std::memory_order_release);
    sPrtScHeld_.store(false, std::memory_order_release);
    hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
    return hook_ != nullptr;
}

void GlobalHotkeyHook::uninstall() {
    if (hook_) {
        UnhookWindowsHookEx(hook_);
        hook_ = nullptr;
    }
    sTargetHwnd_.store(nullptr, std::memory_order_release);
}

void GlobalHotkeyHook::setCaptureSessionActive(bool active) noexcept {
    sCaptureSessionActive_.store(active, std::memory_order_release);
}

LRESULT CALLBACK GlobalHotkeyHook::lowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && lParam != 0) {
        const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        const bool isKeyDown = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
        const bool isKeyUp = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);
        HWND target = sTargetHwnd_.load(std::memory_order_acquire);

        if (kb->vkCode == VK_SNAPSHOT) {
            const bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
            if (alt) {
                return CallNextHookEx(nullptr, nCode, wParam, lParam);
            }
            if (isKeyUp) {
                sPrtScHeld_.store(false, std::memory_order_release);
                return 1; // Swallow key-up too so Windows Snipping Tool stays dormant
            }
            if (isKeyDown) {
                if (!sPrtScHeld_.exchange(true, std::memory_order_acq_rel) && target) {
                    const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                    HotkeyAction act = HotkeyAction::SingleCapture;
                    if (shift && !ctrl) {
                        act = HotkeyAction::ToggleBurst;
                    } else if (ctrl && !shift) {
                        act = HotkeyAction::TapFrame;
                    } else if (ctrl && shift) {
                        act = HotkeyAction::FinishActiveCapture;
                    }
                    PostMessageW(target, WM_FASTSNIP_HOTKEY, static_cast<WPARAM>(act), 0);
                }
                return 1; // Intercept PrintScreen before Windows Snipping Tool!
            }
        } else if (isKeyDown && sCaptureSessionActive_.load(std::memory_order_acquire) && target) {
            if (kb->vkCode == VK_RETURN) {
                PostMessageW(target, WM_FASTSNIP_HOTKEY, static_cast<WPARAM>(HotkeyAction::FinishActiveCapture), 0);
                return 1;
            }
            if (kb->vkCode == VK_ESCAPE) {
                PostMessageW(target, WM_FASTSNIP_HOTKEY, static_cast<WPARAM>(HotkeyAction::CancelActiveCapture), 0);
                return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

} // namespace fastsnip
