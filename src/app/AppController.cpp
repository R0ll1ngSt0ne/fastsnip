#include "app/AppController.h"

#include <utility>

namespace fastsnip {

namespace {
constexpr wchar_t kMsgClassName[] = L"FastSnipControllerMsgClass";
} // namespace

AppController::AppController(HINSTANCE hInstance)
    : hInstance_(hInstance),
      burstHud_(hInstance, d2d_),
      overlay_(hInstance, d2d_),
      editor_(hInstance, d2d_),
      exporter_(d2d_) {}

AppController::~AppController() {
    shutdown();
}

bool AppController::initialize(bool startImmediateCapture) {
    config_ = AppConfig::load();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = msgWndProc;
    wc.hInstance = hInstance_;
    wc.lpszClassName = kMsgClassName;
    RegisterClassExW(&wc);

    msgHwnd_ = CreateWindowExW(
        0, kMsgClassName, L"FastSnipHost", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, hInstance_, this);
    if (!msgHwnd_) return false;

    if (!d2d_.initialize()) return false;

    // Pre-warm EVERYTHING in memory so PrintScreen responds in <15ms!
    capture_.warmUp();
    burstHud_.create();
    burstHud_.setCallbacks(
        [this]() {
            if (capture_.isBurstActive()) finishBurstAndSelect();
            else if (capture_.isTapSessionActive()) finishTapAndSelect();
        },
        [this]() {
            if (capture_.isBurstActive()) cancelBurst();
            else if (capture_.isTapSessionActive()) cancelTap();
        });
    overlay_.create();
    editor_.create();

    tray_.create(msgHwnd_);
    hotkeyHook_.install(msgHwnd_);

    tray_.showBalloon(
        L"FastSnip Ready (Resident)",
        L"PrintScreen: Snip  •  Shift+PrintScreen: Rapid Burst  •  Ctrl+PrintScreen: Multi-Tap");

    if (startImmediateCapture) {
        PostMessageW(msgHwnd_, WM_FASTSNIP_HOTKEY, static_cast<WPARAM>(HotkeyAction::SingleCapture), 0);
    }
    return true;
}

int AppController::runMessageLoop() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

void AppController::shutdown() {
    hotkeyHook_.uninstall();
    tray_.destroy();
    burstHud_.destroy();
    overlay_.destroy();
    editor_.destroy();
    capture_.shutdown();
    if (msgHwnd_) {
        DestroyWindow(msgHwnd_);
        msgHwnd_ = nullptr;
    }
}

void AppController::triggerSingleCapture() {
    if (overlay_.isActive()) return;
    if (capture_.isBurstActive()) {
        finishBurstAndSelect();
        return;
    }
    if (capture_.isTapSessionActive()) {
        finishTapAndSelect();
        return;
    }

    CaptureSession session = capture_.captureSingle();
    if (!session.empty()) {
        openRegionSelector(std::move(session));
    }
}

void AppController::toggleBurstCapture() {
    if (overlay_.isActive()) return;
    if (capture_.isTapSessionActive()) cancelTap();

    if (capture_.isBurstActive()) {
        finishBurstAndSelect();
        return;
    }

    hotkeyHook_.setCaptureSessionActive(true);
    burstHud_.showBurst(0, config_.maxBurstFrames, config_.burstFps, 0.0, true);

    capture_.startBurst(config_.burstFps, config_.maxBurstFrames, [this](const BurstProgress& p) {
        {
            std::lock_guard<std::mutex> lock(progressMutex_);
            latestProgress_ = p;
        }
        if (msgHwnd_) {
            PostMessageW(msgHwnd_, WM_BURST_PROGRESS, 0, 0);
        }
    });
}

void AppController::finishBurstAndSelect() {
    hotkeyHook_.setCaptureSessionActive(false);
    burstHud_.hide();
    CaptureSession session = capture_.stopBurst();
    if (!session.empty()) {
        openRegionSelector(std::move(session));
    }
}

void AppController::cancelBurst() {
    hotkeyHook_.setCaptureSessionActive(false);
    burstHud_.hide();
    capture_.cancelBurst();
}

void AppController::triggerTapFrame() {
    if (overlay_.isActive()) return;
    if (capture_.isBurstActive()) {
        finishBurstAndSelect();
        return;
    }

    if (capture_.captureTapFrame()) {
        hotkeyHook_.setCaptureSessionActive(true);
        burstHud_.showMultiTap(capture_.tapFrameCount());
    }
}

void AppController::finishTapAndSelect() {
    hotkeyHook_.setCaptureSessionActive(false);
    burstHud_.hide();
    CaptureSession session = capture_.finishTapSession();
    if (!session.empty()) {
        openRegionSelector(std::move(session));
    }
}

void AppController::cancelTap() {
    hotkeyHook_.setCaptureSessionActive(false);
    burstHud_.hide();
    capture_.cancelTapSession();
}

void AppController::openRegionSelector(CaptureSession session) {
    overlay_.beginSelection(std::move(session), [this](SelectionResult result) {
        onSelectionComplete(std::move(result));
    });
}

void AppController::onSelectionComplete(SelectionResult result) {
    if (result.cancelled || result.session.empty() || result.cropRect.isEmpty()) {
        return;
    }

    std::vector<FrameBuffer> croppedFrames;
    croppedFrames.reserve(result.session.frames.size());
    for (const auto& f : result.session.frames) {
        FrameBuffer c = f.crop(result.cropRect);
        if (c.isValid()) {
            croppedFrames.push_back(std::move(c));
        }
    }
    if (croppedFrames.empty()) return;

    bool copied = false;
    if (config_.autoCopyOnSelect || !result.openEditor) {
        FrameDocument firstDoc(croppedFrames[0]);
        copied = exporter_.copyFrameToClipboard(msgHwnd_, firstDoc);
    }

    if (result.openEditor && config_.openEditorByDefault) {
        CaptureDocument doc;
        doc.loadFrames(std::move(croppedFrames), result.session.targetFps);
        editor_.openDocument(std::move(doc), copied);
    } else if (copied) {
        tray_.showBalloon(L"FastSnip", L"Selected region copied to clipboard!");
    }
}

void AppController::onHotkey(HotkeyAction action) {
    switch (action) {
        case HotkeyAction::SingleCapture:
            triggerSingleCapture();
            break;
        case HotkeyAction::ToggleBurst:
            toggleBurstCapture();
            break;
        case HotkeyAction::TapFrame:
            triggerTapFrame();
            break;
        case HotkeyAction::FinishActiveCapture:
            if (capture_.isBurstActive()) finishBurstAndSelect();
            else if (capture_.isTapSessionActive()) finishTapAndSelect();
            break;
        case HotkeyAction::CancelActiveCapture:
            if (capture_.isBurstActive()) cancelBurst();
            else if (capture_.isTapSessionActive()) cancelTap();
            break;
    }
}

void AppController::onTrayCommand(UINT cmd) {
    switch (cmd) {
        case IDM_CAPTURE_SINGLE:
            triggerSingleCapture();
            break;
        case IDM_TOGGLE_BURST:
            toggleBurstCapture();
            break;
        case IDM_TAP_FRAME:
            triggerTapFrame();
            break;
        case IDM_FINISH_TAP:
            finishTapAndSelect();
            break;
        case IDM_FPS_10: config_.burstFps = 10; config_.save(); break;
        case IDM_FPS_15: config_.burstFps = 15; config_.save(); break;
        case IDM_FPS_30: config_.burstFps = 30; config_.save(); break;
        case IDM_FPS_60: config_.burstFps = 60; config_.save(); break;
        case IDM_MAX_30: config_.maxBurstFrames = 30; config_.save(); break;
        case IDM_MAX_60: config_.maxBurstFrames = 60; config_.save(); break;
        case IDM_MAX_90: config_.maxBurstFrames = 90; config_.save(); break;
        case IDM_MAX_150: config_.maxBurstFrames = 150; config_.save(); break;
        case IDM_TOGGLE_AUTOCOPY:
            config_.autoCopyOnSelect = !config_.autoCopyOnSelect;
            config_.save();
            break;
        case IDM_TOGGLE_AUTOSTART:
            AppConfig::setAutoStartEnabled(!AppConfig::isAutoStartEnabled());
            break;
        case IDM_SHOW_EDITOR:
            editor_.bringToFront();
            break;
        case IDM_EXIT:
            PostQuitMessage(0);
            break;
        default:
            break;
    }
}

LRESULT CALLBACK AppController::msgWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppController* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<AppController*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->msgHwnd_ = hwnd;
    } else {
        self = reinterpret_cast<AppController*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handleMessage(msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT AppController::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_FASTSNIP_HOTKEY:
            onHotkey(static_cast<HotkeyAction>(wParam));
            return 0;
        case WM_BURST_PROGRESS: {
            BurstProgress p{};
            {
                std::lock_guard<std::mutex> lock(progressMutex_);
                p = latestProgress_;
            }
            if (p.frameCount >= p.maxFrames) {
                finishBurstAndSelect();
            } else if (capture_.isBurstActive()) {
                burstHud_.showBurst(p.frameCount, p.maxFrames, p.targetFps, p.elapsedSec, p.usingDxgi);
            }
            return 0;
        }
        case WM_FASTSNIP_TRAY:
            if (lParam == WM_LBUTTONUP) {
                triggerSingleCapture();
            } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                tray_.showContextMenu(
                    msgHwnd_, config_, capture_.isBurstActive(), capture_.isTapSessionActive(), editor_.hasDocument());
            }
            return 0;
        case WM_COMMAND:
            onTrayCommand(LOWORD(wParam));
            return 0;
        default:
            return DefWindowProcW(msgHwnd_, msg, wParam, lParam);
    }
}

} // namespace fastsnip
