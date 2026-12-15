#include "app/GlobalHotkeyHook.h"

namespace fastsnip {

std::atomic<HWND> GlobalHotkeyHook::sTargetHwnd_{nullptr};
std::atomic<bool> GlobalHotkeyHook::sCaptureSessionActive_{false};
std::atomic<bool> GlobalHotkeyHook::sOverlayActive_{false};
std::atomic<bool> GlobalHotkeyHook::sPrtScHeld_{false};
std::atomic<bool> GlobalHotkeyHook::sEscSwallowed_{false};

GlobalHotkeyHook::~GlobalHotkeyHook() {
    uninstall();
}

bool GlobalHotkeyHook::install(HWND targetWindow) {
    if (hook_) return true;
    sTargetHwnd_.store(targetWindow, std::memory_order_release);
    sCaptureSessionActive_.store(false, std::memory_order_release);
    sOverlayActive_.store(false, std::memory_order_release);
    sPrtScHeld_.store(false, std::memory_order_release);
    sEscSwallowed_.store(false, std::memory_order_release);
    hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
    return hook_ != nullptr;
}

void GlobalHotkeyHook::uninstall() {
    if (hook_) {
        UnhookWindowsHookEx(hook_);
        hook_ = nullptr;
    }
    sCaptureSessionActive_.store(false, std::memory_order_release);
    sOverlayActive_.store(false, std::memory_order_release);
    sEscSwallowed_.store(false, std::memory_order_release);
    sTargetHwnd_.store(nullptr, std::memory_order_release);
}

void GlobalHotkeyHook::setCaptureSessionActive(bool active) noexcept {
    sCaptureSessionActive_.store(active, std::memory_order_release);
}

void GlobalHotkeyHook::setOverlayActive(bool active) noexcept {
    sOverlayActive_.store(active, std::memory_order_release);
}

GlobalKeyDecision GlobalHotkeyHook::evaluateSessionOrOverlayKey(
    DWORD vkCode,
    bool isKeyDown,
    bool isKeyUp,
    bool captureSessionActive,
    bool overlayActive,
    bool& escSwallowed) noexcept {
    GlobalKeyDecision d;
    if (vkCode == VK_ESCAPE) {
        if (isKeyUp && escSwallowed) {
            escSwallowed = false;
            d.swallow = true;
            return d;
        }
        if (isKeyDown && (overlayActive || captureSessionActive)) {
            escSwallowed = true;
            d.swallow = true;
            d.action = HotkeyAction::CancelActiveCapture;
            return d;
        }
    } else if (vkCode == VK_RETURN && isKeyDown && captureSessionActive && !overlayActive) {
        d.swallow = true;
        d.action = HotkeyAction::FinishActiveCapture;
        return d;
    }
    return d;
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
        } else if (target && (kb->vkCode == VK_ESCAPE || kb->vkCode == VK_RETURN)) {
            bool escSwallowed = sEscSwallowed_.load(std::memory_order_acquire);
            const GlobalKeyDecision dec = evaluateSessionOrOverlayKey(
                kb->vkCode,
                isKeyDown,
                isKeyUp,
                sCaptureSessionActive_.load(std::memory_order_acquire),
                sOverlayActive_.load(std::memory_order_acquire),
                escSwallowed);
            sEscSwallowed_.store(escSwallowed, std::memory_order_release);
            if (dec.action.has_value()) {
                PostMessageW(target, WM_FASTSNIP_HOTKEY, static_cast<WPARAM>(*dec.action), 0);
            }
            if (dec.swallow) {
                return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

} // namespace fastsnip
