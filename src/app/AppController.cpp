#include "app/AppController.h"

#include "ui/EditorDialogs.h"

#include <filesystem>
#include <iomanip>
#include <random>
#include <shellapi.h>
#include <sstream>
#include <utility>

namespace fastsnip {

namespace {
constexpr wchar_t kMsgClassName[] = L"FastSnipControllerMsgClass";
constexpr int64_t kUpdateIntervalSeconds = 86400; // 24 hours
constexpr UINT kPeriodicCheckTimerMs = 6 * 60 * 60 * 1000; // 6 hours

SemVer compiledAppVersion() noexcept {
#ifdef FASTSNIP_VERSION_W
    if (auto v = SemVer::parse(FASTSNIP_VERSION_W)) return *v;
#endif
    return {1, 1, 0};
}
} // namespace

AppController::AppController(HINSTANCE hInstance)
    : hInstance_(hInstance),
      burstHud_(hInstance, d2d_),
      overlay_(hInstance, d2d_),
      editor_(hInstance, d2d_),
      exporter_(d2d_),
      updater_(L"R0ll1ngSt0ne", L"fastsnip", compiledAppVersion()) {}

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
    editor_.setOnClosingWithEdits([this](CaptureDocument editedDoc) {
        if (config_.autoSave.enabled && config_.autoSave.saveEditedOnClose) {
            autoSaveQueue_.enqueueDocument(std::move(editedDoc), config_.autoSave, true);
        }
    });
    autoSaveQueue_.start();

    tray_.create(msgHwnd_);
    hotkeyHook_.install(msgHwnd_);

    tray_.showBalloon(
        L"FastSnip Ready (Resident)",
        L"PrintScreen: Snip  •  Shift+PrintScreen: Rapid Burst  •  Ctrl+PrintScreen: Multi-Tap");

    // Non-blocking initial folder retention pass 15s after startup
    if (config_.autoSave.enabled) {
        SetTimer(msgHwnd_, kTimerStartupCleanup, 15000u, nullptr);
    }

    // Schedule lightweight background update check 35–65s after boot (with random jitter)
    // and re-check eligibility every 6h so resident sessions stay cleanly throttled to once per 24h.
    if (config_.autoCheckUpdates) {
        std::random_device rd;
        const UINT jitterMs = 35000u + (rd() % 30001u);
        SetTimer(msgHwnd_, kTimerStartupUpdate, jitterMs, nullptr);
        SetTimer(msgHwnd_, kTimerPeriodicUpdate, kPeriodicCheckTimerMs, nullptr);
    }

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
    if (msgHwnd_) {
        KillTimer(msgHwnd_, kTimerStartupUpdate);
        KillTimer(msgHwnd_, kTimerPeriodicUpdate);
        KillTimer(msgHwnd_, kTimerStartupCleanup);
    }
    updater_.shutdown();
    hotkeyHook_.uninstall();
    tray_.destroy();
    burstHud_.destroy();
    overlay_.destroy();
    editor_.destroy();
    // Gracefully flush every queued auto-save capture before exiting
    autoSaveQueue_.shutdown();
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

    // Enqueue immediately on background writer thread (<1ms, zero UI/editor delay!)
    if (config_.autoSave.enabled) {
        autoSaveQueue_.enqueueRawCapture(croppedFrames, result.session.targetFps, config_.autoSave);
    }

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

void AppController::triggerUpdateCheck(bool isManual) {
    if (!isManual) {
        if (!config_.autoCheckUpdates) return;
        const int64_t now = UpdateChecker::currentEpochSeconds();
        if (!SemVer::isUpdateCheckDue(config_.lastUpdateCheckEpoch, now, kUpdateIntervalSeconds)) {
            return;
        }
    }

    const bool started = updater_.checkAsync(isManual, [this](UpdateCheckResult res) {
        {
            std::lock_guard<std::mutex> lock(updateMutex_);
            latestUpdateResult_ = std::move(res);
        }
        if (msgHwnd_) {
            PostMessageW(msgHwnd_, WM_UPDATE_CHECK_DONE, 0, 0);
        }
    });
    if (!started && isManual) {
        balloonClickOpensUpdate_ = false;
        tray_.showBalloon(L"FastSnip Update Check", L"An update check is already in progress...");
    }
}

void AppController::onUpdateCheckDone(const UpdateCheckResult& result) {
    if (!result.success) {
        if (result.isManual) {
            balloonClickOpensUpdate_ = false;
            tray_.showBalloon(
                L"Update Check Failed",
                L"Could not reach GitHub Releases. Please check your internet connection.");
        }
        return;
    }

    config_.lastUpdateCheckEpoch = UpdateChecker::currentEpochSeconds();
    if (result.updateAvailable) {
        const std::wstring latestStr = result.latestVersion.toString();
        availableUpdateVersion_ = latestStr;
        availableUpdateUrl_ = result.releaseUrl;

        const bool shouldNotify = result.isManual || (config_.lastNotifiedVersion != latestStr);
        if (shouldNotify) {
            config_.lastNotifiedVersion = latestStr;
            balloonClickOpensUpdate_ = true;
            const std::wstring title = L"FastSnip v" + latestStr + L" Available";
            const std::wstring body = L"Click here or choose Download Update from the tray menu to open GitHub Releases.";
            tray_.showBalloon(title.c_str(), body.c_str());
        }
    } else if (result.isManual) {
        balloonClickOpensUpdate_ = false;
        const std::wstring body = L"You are running the latest version (v" + result.currentVersion.toString() + L").";
        tray_.showBalloon(L"FastSnip Is Up to Date", body.c_str());
    }
    config_.save();
}

void AppController::openPendingUpdateUrl() {
    if (!availableUpdateUrl_.empty()) {
        ShellExecuteW(nullptr, L"open", availableUpdateUrl_.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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
        case IDM_TOGGLE_AUTOUPDATE:
            config_.autoCheckUpdates = !config_.autoCheckUpdates;
            config_.save();
            if (config_.autoCheckUpdates) {
                SetTimer(msgHwnd_, kTimerPeriodicUpdate, kPeriodicCheckTimerMs, nullptr);
            } else {
                KillTimer(msgHwnd_, kTimerStartupUpdate);
                KillTimer(msgHwnd_, kTimerPeriodicUpdate);
            }
            break;
        case IDM_CHECK_UPDATES:
            triggerUpdateCheck(true);
            break;
        case IDM_OPEN_UPDATE_URL:
            openPendingUpdateUrl();
            break;
        case IDM_AUTOSAVE_TOGGLE:
            config_.autoSave.enabled = !config_.autoSave.enabled;
            config_.save();
            break;
        case IDM_AUTOSAVE_TOGGLE_EDITED:
            config_.autoSave.saveEditedOnClose = !config_.autoSave.saveEditedOnClose;
            config_.save();
            break;
        case IDM_AUTOSAVE_OPEN_FOLDER: {
            std::error_code ec;
            std::filesystem::create_directories(config_.autoSave.folderPath, ec);
            ShellExecuteW(nullptr, L"open", config_.autoSave.folderPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        case IDM_AUTOSAVE_CHOOSE_FOLDER:
            if (auto folder = EditorDialogs::pickOutputFolder(msgHwnd_, L"Choose FastSnip Auto-Save Folder")) {
                config_.autoSave.folderPath = *folder;
                config_.save();
                balloonClickOpensUpdate_ = false;
                tray_.showBalloon(L"Auto-Save Folder Updated", config_.autoSave.folderPath.c_str());
            }
            break;
        case IDM_AUTOSAVE_CLEANUP_NOW:
            autoSaveQueue_.enqueueCleanup(config_.autoSave, [this](CleanupSummary s) {
                {
                    std::lock_guard<std::mutex> lock(cleanupMutex_);
                    latestCleanupSummary_ = s;
                }
                if (msgHwnd_) PostMessageW(msgHwnd_, WM_CLEANUP_DONE, 0, 0);
            });
            break;
        case IDM_AUTOSAVE_LAYOUT_FLAT: config_.autoSave.folderLayout = FolderLayout::Flat; config_.save(); break;
        case IDM_AUTOSAVE_LAYOUT_DAILY: config_.autoSave.folderLayout = FolderLayout::DailySubfolders; config_.save(); break;
        case IDM_AUTOSAVE_BURST_SUBFOLDER: config_.autoSave.burstMode = BurstAutoSaveMode::SubfolderPngs; config_.save(); break;
        case IDM_AUTOSAVE_BURST_SHEET: config_.autoSave.burstMode = BurstAutoSaveMode::ContactSheetPng; config_.save(); break;
        case IDM_AUTOSAVE_BURST_GIF: config_.autoSave.burstMode = BurstAutoSaveMode::AnimatedGif; config_.save(); break;
        case IDM_AUTOSAVE_BURST_SUBFOLDER_GIF: config_.autoSave.burstMode = BurstAutoSaveMode::SubfolderAndGif; config_.save(); break;
        case IDM_AUTOSAVE_BURST_FIRST: config_.autoSave.burstMode = BurstAutoSaveMode::FirstFrameOnly; config_.save(); break;
        case IDM_AUTOSAVE_BURST_SKIP: config_.autoSave.burstMode = BurstAutoSaveMode::SkipBursts; config_.save(); break;
        case IDM_AUTOSAVE_AGE_0: config_.autoSave.maxAgeDays = 0; config_.save(); break;
        case IDM_AUTOSAVE_AGE_7: config_.autoSave.maxAgeDays = 7; config_.save(); break;
        case IDM_AUTOSAVE_AGE_14: config_.autoSave.maxAgeDays = 14; config_.save(); break;
        case IDM_AUTOSAVE_AGE_30: config_.autoSave.maxAgeDays = 30; config_.save(); break;
        case IDM_AUTOSAVE_AGE_90: config_.autoSave.maxAgeDays = 90; config_.save(); break;
        case IDM_AUTOSAVE_SIZE_0: config_.autoSave.maxFolderSizeMB = 0; config_.save(); break;
        case IDM_AUTOSAVE_SIZE_250: config_.autoSave.maxFolderSizeMB = 250; config_.save(); break;
        case IDM_AUTOSAVE_SIZE_500: config_.autoSave.maxFolderSizeMB = 500; config_.save(); break;
        case IDM_AUTOSAVE_SIZE_1024: config_.autoSave.maxFolderSizeMB = 1024; config_.save(); break;
        case IDM_AUTOSAVE_SIZE_2048: config_.autoSave.maxFolderSizeMB = 2048; config_.save(); break;
        case IDM_AUTOSAVE_COUNT_0: config_.autoSave.maxCaptures = 0; config_.save(); break;
        case IDM_AUTOSAVE_COUNT_100: config_.autoSave.maxCaptures = 100; config_.save(); break;
        case IDM_AUTOSAVE_COUNT_250: config_.autoSave.maxCaptures = 250; config_.save(); break;
        case IDM_AUTOSAVE_COUNT_500: config_.autoSave.maxCaptures = 500; config_.save(); break;
        case IDM_AUTOSAVE_COUNT_1000: config_.autoSave.maxCaptures = 1000; config_.save(); break;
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
        case WM_TIMER:
            if (wParam == kTimerStartupUpdate) {
                KillTimer(msgHwnd_, kTimerStartupUpdate);
                triggerUpdateCheck(false);
            } else if (wParam == kTimerPeriodicUpdate) {
                triggerUpdateCheck(false);
            } else if (wParam == kTimerStartupCleanup) {
                KillTimer(msgHwnd_, kTimerStartupCleanup);
                autoSaveQueue_.enqueueCleanup(config_.autoSave);
            }
            return 0;
        case WM_CLEANUP_DONE: {
            CleanupSummary s{};
            {
                std::lock_guard<std::mutex> lock(cleanupMutex_);
                s = latestCleanupSummary_;
            }
            balloonClickOpensUpdate_ = false;
            if (s.removedItems > 0) {
                std::wostringstream oss;
                oss << L"Removed " << s.removedItems << (s.removedItems == 1 ? L" old capture (" : L" old captures (")
                    << std::fixed << std::setprecision(1) << (static_cast<double>(s.freedBytes) / (1024.0 * 1024.0))
                    << L" MB freed).";
                tray_.showBalloon(L"Auto-Save Cleanup Complete", oss.str().c_str());
            } else {
                tray_.showBalloon(L"Auto-Save Folder Clean", L"All captures are already within your retention limits.");
            }
            return 0;
        }
        case WM_UPDATE_CHECK_DONE: {
            UpdateCheckResult res{};
            {
                std::lock_guard<std::mutex> lock(updateMutex_);
                res = latestUpdateResult_;
            }
            onUpdateCheckDone(res);
            return 0;
        }
        case WM_FASTSNIP_TRAY:
            if (lParam == WM_LBUTTONUP) {
                triggerSingleCapture();
            } else if (lParam == NIN_BALLOONUSERCLICK) {
                if (balloonClickOpensUpdate_) {
                    balloonClickOpensUpdate_ = false;
                    openPendingUpdateUrl();
                }
            } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                tray_.showContextMenu(
                    msgHwnd_,
                    config_,
                    capture_.isBurstActive(),
                    capture_.isTapSessionActive(),
                    editor_.hasDocument(),
                    availableUpdateVersion_);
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
