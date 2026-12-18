#include "app/AppController.h"
#include "app/ElevationService.h"
#include "app/ImageViewerRegistry.h"

#include <cwctype>
#include <filesystem>
#include <iomanip>
#include <objbase.h>
#include <random>
#include <shellapi.h>
#include <sstream>
#include <utility>

namespace fastsnip {

namespace {
constexpr int64_t kUpdateIntervalSeconds = 86400; // 24 hours
constexpr UINT kPeriodicCheckTimerMs = 6 * 60 * 60 * 1000; // 6 hours

SemVer compiledAppVersion() noexcept {
#ifdef FASTSNIP_VERSION_W
    if (auto v = SemVer::parse(FASTSNIP_VERSION_W)) return *v;
#endif
    return {1, 3, 0};
}

bool endsWithFsnip(const std::wstring& path) {
    std::wstring ext = std::filesystem::path(path).extension().wstring();
    for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
    return ext == L".fsnip";
}
} // namespace

AppController::AppController(HINSTANCE hInstance)
    : hInstance_(hInstance),
      burstHud_(hInstance, d2d_),
      overlay_(hInstance, d2d_),
      editor_(hInstance, d2d_),
      settingsWin_(hInstance, d2d_),
      exporter_(d2d_),
      reviewBridge_(d2d_),
      updater_(L"R0ll1ngSt0ne", L"fastsnip", compiledAppVersion()) {}

AppController::~AppController() {
    shutdown();
}

bool AppController::initialize(
    bool startImmediateCapture,
    const std::wstring& initialFileToOpen,
    const std::wstring& initialUrlToOpen,
    const std::wstring& initialReviewManifest,
    bool openSettingsOnStart,
    bool syncElevatedAutoStart) {
    config_ = AppConfig::load();
    EditorPalette::setActiveThemeMode(config_.themeMode);
    AppConfig::ensureFsnipShellRegistrationSynced(compiledAppVersion().toString());
    ImageViewerRegistry::ensureShellVerbSynced();
    const bool elevated = ElevationService::isProcessElevated();
    if (syncElevatedAutoStart && elevated && AppConfig::isAutoStartEnabled()) {
        AppConfig::setAutoStartEnabled(true, true);
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = msgWndProc;
    wc.hInstance = hInstance_;
    wc.lpszClassName = kFastSnipMsgClassName;
    RegisterClassExW(&wc);

    // Top-level invisible message window (not HWND_MESSAGE) so FindWindowW + WM_COPYDATA works reliably!
    msgHwnd_ = CreateWindowExW(
        0, kFastSnipMsgClassName, kFastSnipMsgWindowTitle, WS_OVERLAPPED,
        0, 0, 0, 0, nullptr, nullptr, hInstance_, this);
    if (!msgHwnd_) return false;
    // Allow unelevated Explorer / CLI processes to forward .fsnip files, URLs, and --review sessions
    // even when FastSnip runs elevated as Administrator!
    ChangeWindowMessageFilterEx(msgHwnd_, WM_COPYDATA, MSGFLT_ALLOW, nullptr);

    if (!d2d_.initialize()) return false;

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
    settingsWin_.create();

    editor_.setAppVersion(compiledAppVersion().toString());
    editor_.setToolbarConfig(config_.toolbar);
    editor_.setOnOpenSettings([this]() { openSettingsWindow(); });
    editor_.setOnOpenToolbarSettings([this]() { openSettingsWindow(SettingsCategory::Toolbar); });
    editor_.setOnToolbarConfigChanged([this](const ToolbarConfig& nextTb) {
        config_.toolbar = nextTb;
        config_.save();
        if (settingsWin_.isVisible()) {
            settingsWin_.syncState(
                config_,
                AppConfig::isAutoStartEnabled(),
                AppConfig::isFsnipAssociated(),
                availableUpdateVersion_,
                L"",
                ElevationService::isProcessElevated(),
                ImageViewerRegistry::isRegisteredAsImageViewer());
        }
    });
    editor_.setOnNewCapture([this]() { triggerSingleCapture(); });
    editor_.setOnCheckUpdates([this]() { triggerUpdateCheck(true); });
    editor_.setOnGalleryNavigate([this](int delta) { navigateGallery(delta); });
    editor_.setOnOpenAutoSaveFolder([this]() { openAutoSaveFolder(); });
    editor_.setOnRequestRecentsRefresh([this]() { triggerRecentsRefresh(); });
    editor_.setOnSelectRecent([this](std::wstring path, bool isDir) { openFileAsync(path, isDir); });
    editor_.setOnDeleteRecent([this](std::wstring path, bool) { deleteRecentCaptureAsync(path); });
    editor_.setOnReviewSubmit([this](
                                  const ReviewSessionConfig& cfg,
                                  ReviewVerdict verdict,
                                  const std::wstring& summaryComment,
                                  const CaptureDocument& doc,
                                  const std::vector<TileFlag>& flags) {
        reviewBridge_.submitReviewResult(cfg, verdict, summaryComment, doc, flags);
    });
    editor_.setOnReviewSaveSheetPng([this](
                                        const ReviewSessionConfig& cfg,
                                        int origFrameIndex,
                                        const FrameDocument& frame,
                                        const std::vector<TileFlag>& flags) {
        return reviewBridge_.saveSingleReviewSheetPng(cfg, origFrameIndex, frame, flags);
    });
    editor_.setOnReviewSubmitMultiSheet([this](
                                            const ReviewSessionConfig& cfg,
                                            ReviewVerdict overallVerdict,
                                            std::vector<ReviewSheetResult> completedSheets) {
        reviewBridge_.submitMultiSheetReviewResult(cfg, overallVerdict, std::move(completedSheets));
    });
    editor_.setOnClosingWithEdits([this](CaptureDocument editedDoc, std::wstring backedPath) {
        if (editedDoc.isExternalViewerFile()) return;
        if (!config_.autoSave.enabled || !config_.autoSave.saveEditedOnClose) return;
        const std::wstring overrideFsnip = endsWithFsnip(backedPath) ? backedPath : L"";
        autoSaveQueue_.enqueueDocument(
            std::move(editedDoc),
            config_.autoSave,
            overrideFsnip.empty(),
            [this](AutoSaveResult res) {
                bool shouldPost = false;
                {
                    std::lock_guard<std::mutex> lock(autoSaveMutex_);
                    latestAutoSaveResult_ = std::move(res);
                    shouldPost = !hasPendingAutoSave_;
                    hasPendingAutoSave_ = true;
                }
                if (shouldPost && msgHwnd_) PostMessageW(msgHwnd_, WM_AUTOSAVE_DONE, 0, 0);
            },
            overrideFsnip);
    });

    SettingsCallbacks sc;
    sc.onConfigChanged = [this](const AppConfig& next) {
        const bool folderChanged = (next.autoSave.folderPath != config_.autoSave.folderPath);
        const bool themeChanged = (next.themeMode != config_.themeMode);
        const bool toolbarChanged = !(next.toolbar == config_.toolbar);
        config_ = next;
        config_.save();
        if (toolbarChanged) editor_.setToolbarConfig(config_.toolbar);
        if (themeChanged) applyThemeGlobally();
        if (config_.autoCheckUpdates) {
            SetTimer(msgHwnd_, kTimerPeriodicUpdate, kPeriodicCheckTimerMs, nullptr);
        } else {
            KillTimer(msgHwnd_, kTimerStartupUpdate);
            KillTimer(msgHwnd_, kTimerPeriodicUpdate);
        }
        if (folderChanged) triggerRecentsRefresh();
    };
    sc.onAutoStartToggled = [this](bool enable) {
        AppConfig::setAutoStartEnabled(enable, config_.runElevated && ElevationService::isProcessElevated());
    };
    sc.onRunElevatedToggled = [this](bool enable) { handleRunElevatedToggle(enable); };
    sc.onFileAssocToggled = [](bool enable) { AppConfig::setFsnipAssociated(enable); };
    sc.onViewerRegistryToggled = [](bool enable) { ImageViewerRegistry::setRegisteredAsImageViewer(enable); };
    sc.onOpenDefaultAppsSettings = []() { ImageViewerRegistry::openWindowsDefaultAppsSettings(); };
    sc.onRunCleanupNow = [this]() { triggerManualCleanup(); };
    sc.onCheckUpdatesNow = [this]() { triggerUpdateCheck(true); };
    sc.onOpenUpdateUrl = [this]() { openPendingUpdateUrl(); };
    sc.onOpenAutoSaveFolder = [this]() { openAutoSaveFolder(); };
    sc.onOpenConfigIni = []() {
        ShellExecuteW(nullptr, L"open", AppConfig::configFilePath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    };
    sc.onResetDefaults = [this]() {
        AppConfig fresh;
        fresh.autoSave.folderPath = AppConfig::defaultAutoSaveFolder();
        fresh.lastUpdateCheckEpoch = config_.lastUpdateCheckEpoch;
        fresh.lastNotifiedVersion = config_.lastNotifiedVersion;
        config_ = fresh;
        config_.save();
        editor_.setToolbarConfig(config_.toolbar);
        applyThemeGlobally();
        settingsWin_.syncState(
            config_,
            AppConfig::isAutoStartEnabled(),
            AppConfig::isFsnipAssociated(),
            availableUpdateVersion_,
            L"Restored default settings",
            ElevationService::isProcessElevated(),
            ImageViewerRegistry::isRegisteredAsImageViewer());
        triggerRecentsRefresh();
    };
    settingsWin_.setCallbacks(std::move(sc));

    autoSaveQueue_.start();
    recentsService_.start();

    tray_.create(msgHwnd_, elevated);
    hotkeyHook_.install(msgHwnd_);

    if (!openSettingsOnStart && initialReviewManifest.empty() && initialUrlToOpen.empty() && initialFileToOpen.empty()) {
        tray_.showBalloon(
            elevated ? L"FastSnip Ready (Admin)" : L"FastSnip Ready (Resident)",
            L"PrintScreen: Snip  •  Shift+PrintScreen: Rapid Burst  •  Ctrl+PrintScreen: Multi-Tap");
    }

    if (config_.autoSave.enabled) {
        SetTimer(msgHwnd_, kTimerStartupCleanup, 15000u, nullptr);
    }
    if (config_.autoCheckUpdates) {
        std::random_device rd;
        const UINT jitterMs = 35000u + (rd() % 30001u);
        SetTimer(msgHwnd_, kTimerStartupUpdate, jitterMs, nullptr);
        SetTimer(msgHwnd_, kTimerPeriodicUpdate, kPeriodicCheckTimerMs, nullptr);
    }

    if (openSettingsOnStart) {
        openSettingsWindow(SettingsCategory::GeneralCapture);
        settingsWin_.syncState(
            config_,
            AppConfig::isAutoStartEnabled(),
            AppConfig::isFsnipAssociated(),
            availableUpdateVersion_,
            elevated
                ? L"Running elevated (Admin) — PrintScreen works over Admin windows"
                : L"Running in standard mode",
            elevated,
            ImageViewerRegistry::isRegisteredAsImageViewer());
    } else if (!initialReviewManifest.empty()) {
        openReviewManifestAsync(initialReviewManifest);
    } else if (!initialUrlToOpen.empty()) {
        openUrlTargetAsync(initialUrlToOpen);
    } else if (!initialFileToOpen.empty()) {
        std::error_code ec;
        const bool isDir = std::filesystem::is_directory(initialFileToOpen, ec);
        openFileAsync(initialFileToOpen, isDir);
    } else if (startImmediateCapture) {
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
    if (reviewLoadWorker_.joinable()) {
        reviewLoadWorker_.join();
    }
    updater_.shutdown();
    recentsService_.shutdown();
    hotkeyHook_.setOverlayActive(false);
    hotkeyHook_.setCaptureSessionActive(false);
    hotkeyHook_.uninstall();
    tray_.destroy();
    burstHud_.destroy();
    overlay_.destroy();
    settingsWin_.destroy();
    editor_.destroy();
    autoSaveQueue_.shutdown();
    capture_.shutdown();
    if (msgHwnd_) {
        DestroyWindow(msgHwnd_);
        msgHwnd_ = nullptr;
    }
}

void AppController::openSettingsWindow(SettingsCategory cat) {
    settingsWin_.open(
        config_,
        AppConfig::isAutoStartEnabled(),
        AppConfig::isFsnipAssociated(),
        compiledAppVersion().toString(),
        availableUpdateVersion_,
        cat,
        ElevationService::isProcessElevated(),
        ImageViewerRegistry::isRegisteredAsImageViewer());
}

void AppController::handleRunElevatedToggle(bool enable) {
    const bool currentlyElevated = ElevationService::isProcessElevated();
    const std::wstring exePath = ElevationService::currentExecutablePath();

    if (enable) {
        config_.runElevated = true;
        config_.save();
        if (currentlyElevated) {
            if (AppConfig::isAutoStartEnabled()) {
                AppConfig::setAutoStartEnabled(true, true);
            }
            settingsWin_.syncState(
                config_,
                AppConfig::isAutoStartEnabled(),
                AppConfig::isFsnipAssociated(),
                availableUpdateVersion_,
                L"Running elevated (Admin)",
                true,
                ImageViewerRegistry::isRegisteredAsImageViewer());
            return;
        }
        if (ElevationService::relaunchElevated(
                exePath,
                L"--replace-instance --open-settings --sync-elevated-autostart --no-elevate",
                settingsWin_.hwnd())) {
            PostQuitMessage(0);
            return;
        }
        // User declined UAC — revert cleanly without disrupting the running session
        config_.runElevated = false;
        config_.save();
        settingsWin_.syncState(
            config_,
            AppConfig::isAutoStartEnabled(),
            AppConfig::isFsnipAssociated(),
            availableUpdateVersion_,
            L"Elevation cancelled — staying in standard mode",
            false,
            ImageViewerRegistry::isRegisteredAsImageViewer());
        return;
    }

    const bool hadAutoStart = AppConfig::isAutoStartEnabled();
    config_.runElevated = false;
    config_.save();
    if (currentlyElevated) {
        ElevationService::removeElevatedAutoStartTask();
        if (hadAutoStart) {
            AppConfig::setAutoStartEnabled(true, false);
        }
        if (ElevationService::relaunchUnelevated(exePath, L"--replace-instance --open-settings --no-elevate")) {
            PostQuitMessage(0);
            return;
        }
        settingsWin_.syncState(
            config_,
            AppConfig::isAutoStartEnabled(),
            AppConfig::isFsnipAssociated(),
            availableUpdateVersion_,
            L"Elevated mode disabled (takes effect on next restart)",
            true,
            ImageViewerRegistry::isRegisteredAsImageViewer());
        return;
    }
    settingsWin_.syncState(
        config_,
        AppConfig::isAutoStartEnabled(),
        AppConfig::isFsnipAssociated(),
        availableUpdateVersion_,
        L"Standard mode active",
        false,
        ImageViewerRegistry::isRegisteredAsImageViewer());
}

void AppController::applyThemeGlobally() {
    EditorPalette::setActiveThemeMode(config_.themeMode);
    editor_.applyTheme();
    settingsWin_.applyTheme();
}

void AppController::openAutoSaveFolder() {
    std::error_code ec;
    std::filesystem::create_directories(config_.autoSave.folderPath, ec);
    ShellExecuteW(nullptr, L"open", config_.autoSave.folderPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

bool AppController::isPathInsideAutoSaveFolder(const std::wstring& path) const {
    if (path.empty() || config_.autoSave.folderPath.empty()) return false;
    std::wstring p = std::filesystem::path(path).lexically_normal().wstring();
    std::wstring root = std::filesystem::path(config_.autoSave.folderPath).lexically_normal().wstring();
    for (auto& ch : p) ch = static_cast<wchar_t>(std::towlower(ch));
    for (auto& ch : root) ch = static_cast<wchar_t>(std::towlower(ch));
    while (!root.empty() && (root.back() == L'\\' || root.back() == L'/')) root.pop_back();
    if (root.empty() || p.size() <= root.size()) return false;
    return p.compare(0, root.size(), root) == 0 && (p[root.size()] == L'\\' || p[root.size()] == L'/');
}

void AppController::scheduleGalleryPrefetch() {
    for (const auto& target : gallery_.prefetchTargets()) {
        if (gallery_.isPrefetched(target)) continue;
        recentsService_.prefetchCaptureAsync(target, [this](CaptureDocument doc, std::wstring loadedPath) {
            if (!doc.empty()) {
                gallery_.storePrefetched(loadedPath, std::move(doc));
            }
        });
    }
}

void AppController::navigateGallery(int delta) {
    std::optional<std::wstring> next;
    if (delta == -1) next = gallery_.previousPath();
    else if (delta == 1) next = gallery_.nextPath();
    else if (delta <= -2) next = gallery_.firstPath();
    else if (delta >= 2) next = gallery_.lastPath();
    if (!next || next->empty()) return;
    openFileAsync(*next, false);
}

void AppController::openFileAsync(const std::wstring& path, bool isDirectory) {
    const bool isExternalViewer = !isDirectory && (!endsWithFsnip(path) || !isPathInsideAutoSaveFolder(path));

    // Fast path: 0 ms instant hit from 1-ahead/1-behind folder gallery prefetch cache!
    if (!isDirectory) {
        if (auto prefetched = gallery_.takePrefetched(path)) {
            prefetched->mutableMetadata().isExternalViewerFile = isExternalViewer;
            activeViewerPath_ = path;
            if (!gallery_.trySelectInCachedFolder(path)) {
                gallery_.setCurrentFile(path);
            }
            editor_.openDocument(std::move(*prefetched), false, path);
            editor_.setGalleryStatus(gallery_.hasGallery(), gallery_.positionLabel());
            editor_.showStatusToast(std::filesystem::path(path).filename().wstring());
            scheduleGalleryPrefetch();
            return;
        }
    }

    recentsService_.loadCaptureAsync(path, isDirectory, [this](CaptureDocument doc, std::wstring loadedPath) {
        bool shouldPost = false;
        {
            std::lock_guard<std::mutex> lock(loadedDocMutex_);
            pendingLoadedDoc_ = std::move(doc);
            pendingLoadedPath_ = std::move(loadedPath);
            shouldPost = !hasPendingLoadedDoc_;
            hasPendingLoadedDoc_ = true;
        }
        if (shouldPost && msgHwnd_) PostMessageW(msgHwnd_, WM_RECENT_LOADED, 0, 0);
    }, isExternalViewer);
}

void AppController::deleteRecentCaptureAsync(const std::wstring& path) {
    recentsService_.deleteCaptureAsync(path, [this](bool ok, std::wstring deletedPath) {
        bool shouldPost = false;
        {
            std::lock_guard<std::mutex> lock(deletedRecentMutex_);
            pendingDeleteOk_ = ok;
            pendingDeletedPath_ = std::move(deletedPath);
            shouldPost = !hasPendingDelete_;
            hasPendingDelete_ = true;
        }
        if (shouldPost && msgHwnd_) PostMessageW(msgHwnd_, WM_RECENT_DELETED, 0, 0);
    });
}

void AppController::openUrlTargetAsync(const std::wstring& urlOrPath) {
    if (reviewLoadWorker_.joinable()) reviewLoadWorker_.join();
    reviewLoadWorker_ = std::thread([this, target = urlOrPath]() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ReviewLoadResult res = reviewBridge_.loadSingleTargetSync(target);
        if (SUCCEEDED(hr)) CoUninitialize();
        bool shouldPost = false;
        {
            std::lock_guard<std::mutex> lock(reviewLoadMutex_);
            pendingReviewLoad_ = std::move(res);
            shouldPost = !hasPendingReviewLoad_;
            hasPendingReviewLoad_ = true;
        }
        if (shouldPost && msgHwnd_) PostMessageW(msgHwnd_, WM_REVIEW_LOADED, 0, 0);
    });
}

void AppController::openReviewManifestAsync(const std::wstring& manifestPath) {
    if (reviewLoadWorker_.joinable()) reviewLoadWorker_.join();
    reviewLoadWorker_ = std::thread([this, path = manifestPath]() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ReviewLoadResult res = reviewBridge_.loadReviewManifestSync(path);
        if (SUCCEEDED(hr)) CoUninitialize();
        bool shouldPost = false;
        {
            std::lock_guard<std::mutex> lock(reviewLoadMutex_);
            pendingReviewLoad_ = std::move(res);
            shouldPost = !hasPendingReviewLoad_;
            hasPendingReviewLoad_ = true;
        }
        if (shouldPost && msgHwnd_) PostMessageW(msgHwnd_, WM_REVIEW_LOADED, 0, 0);
    });
}

void AppController::triggerRecentsRefresh() {
    if (config_.autoSave.folderPath.empty()) return;
    recentsService_.refreshAsync(config_.autoSave.folderPath, 24, [this](std::vector<RecentCaptureEntry> entries, bool loading) {
        bool shouldPost = false;
        {
            std::lock_guard<std::mutex> lock(recentsMutex_);
            latestRecents_ = std::move(entries);
            latestRecentsLoading_ = loading;
            shouldPost = !hasPendingRecents_;
            hasPendingRecents_ = true;
        }
        if (shouldPost && msgHwnd_) PostMessageW(msgHwnd_, WM_RECENTS_UPDATED, 0, 0);
    });
}

void AppController::triggerManualCleanup() {
    autoSaveQueue_.enqueueCleanup(config_.autoSave, [this](CleanupSummary s) {
        bool shouldPost = false;
        {
            std::lock_guard<std::mutex> lock(cleanupMutex_);
            latestCleanupSummary_ = s;
            shouldPost = !hasPendingCleanup_;
            hasPendingCleanup_ = true;
        }
        if (shouldPost && msgHwnd_) PostMessageW(msgHwnd_, WM_CLEANUP_DONE, 0, 0);
    });
}

void AppController::triggerSingleCapture() {
    if (overlay_.isActive()) return;
    if (capture_.isBurstActive()) { finishBurstAndSelect(); return; }
    if (capture_.isTapSessionActive()) { finishTapAndSelect(); return; }

    CaptureSession session = capture_.captureSingle();
    if (!session.empty()) openRegionSelector(std::move(session));
}

void AppController::toggleBurstCapture() {
    if (overlay_.isActive()) return;
    if (capture_.isTapSessionActive()) cancelTap();
    if (capture_.isBurstActive()) { finishBurstAndSelect(); return; }

    hotkeyHook_.setCaptureSessionActive(true);
    burstHud_.showBurst(0, config_.maxBurstFrames, config_.burstFps, 0.0, true);

    capture_.startBurst(config_.burstFps, config_.maxBurstFrames, [this](const BurstProgress& p) {
        {
            std::lock_guard<std::mutex> lock(progressMutex_);
            latestProgress_ = p;
        }
        if (msgHwnd_) PostMessageW(msgHwnd_, WM_BURST_PROGRESS, 0, 0);
    });
}

void AppController::finishBurstAndSelect() {
    hotkeyHook_.setCaptureSessionActive(false);
    burstHud_.hide();
    CaptureSession session = capture_.stopBurst();
    if (!session.empty()) openRegionSelector(std::move(session));
}

void AppController::cancelBurst() {
    hotkeyHook_.setCaptureSessionActive(false);
    burstHud_.hide();
    capture_.cancelBurst();
}

void AppController::triggerTapFrame() {
    if (overlay_.isActive()) return;
    if (capture_.isBurstActive()) { finishBurstAndSelect(); return; }
    if (capture_.captureTapFrame()) {
        hotkeyHook_.setCaptureSessionActive(true);
        burstHud_.showMultiTap(capture_.tapFrameCount());
    }
}

void AppController::finishTapAndSelect() {
    hotkeyHook_.setCaptureSessionActive(false);
    burstHud_.hide();
    CaptureSession session = capture_.finishTapSession();
    if (!session.empty()) openRegionSelector(std::move(session));
}

void AppController::cancelTap() {
    hotkeyHook_.setCaptureSessionActive(false);
    burstHud_.hide();
    capture_.cancelTapSession();
}

void AppController::openRegionSelector(CaptureSession session) {
    hotkeyHook_.setOverlayActive(true);
    overlay_.beginSelection(std::move(session), [this](SelectionResult result) {
        onSelectionComplete(std::move(result));
    });
}

void AppController::onSelectionComplete(SelectionResult result) {
    hotkeyHook_.setOverlayActive(false);
    if (result.cancelled || result.session.empty() || result.cropRect.isEmpty()) return;

    std::vector<FrameBuffer> croppedFrames;
    croppedFrames.reserve(result.session.frames.size());
    for (const auto& f : result.session.frames) {
        FrameBuffer c = f.crop(result.cropRect);
        if (c.isValid()) croppedFrames.push_back(std::move(c));
    }
    if (croppedFrames.empty()) return;

    // Enqueue immediately on background writer thread (<0.2ms, zero UI/editor delay!)
    if (config_.autoSave.enabled) {
        autoSaveQueue_.enqueueRawCapture(
            croppedFrames,
            result.session.targetFps,
            config_.autoSave,
            [this](AutoSaveResult res) {
                bool shouldPost = false;
                {
                    std::lock_guard<std::mutex> lock(autoSaveMutex_);
                    latestAutoSaveResult_ = std::move(res);
                    shouldPost = !hasPendingAutoSave_;
                    hasPendingAutoSave_ = true;
                }
                if (shouldPost && msgHwnd_) PostMessageW(msgHwnd_, WM_AUTOSAVE_DONE, 0, 0);
            });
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
        balloonClickOpensUpdate_ = false;
        tray_.showBalloon(L"FastSnip", L"Selected region copied to clipboard!");
    }
}

void AppController::onHotkey(HotkeyAction action) {
    switch (action) {
        case HotkeyAction::SingleCapture: triggerSingleCapture(); break;
        case HotkeyAction::ToggleBurst: toggleBurstCapture(); break;
        case HotkeyAction::TapFrame: triggerTapFrame(); break;
        case HotkeyAction::FinishActiveCapture:
            if (capture_.isBurstActive()) finishBurstAndSelect();
            else if (capture_.isTapSessionActive()) finishTapAndSelect();
            break;
        case HotkeyAction::CancelActiveCapture:
            if (overlay_.isActive()) overlay_.cancel();
            else if (capture_.isBurstActive()) cancelBurst();
            else if (capture_.isTapSessionActive()) cancelTap();
            break;
    }
}

void AppController::triggerUpdateCheck(bool isManual) {
    if (!isManual) {
        if (!config_.autoCheckUpdates) return;
        const int64_t now = UpdateChecker::currentEpochSeconds();
        if (!SemVer::isUpdateCheckDue(config_.lastUpdateCheckEpoch, now, kUpdateIntervalSeconds)) return;
    }

    const bool started = updater_.checkAsync(isManual, [this](UpdateCheckResult res) {
        bool shouldPost = false;
        {
            std::lock_guard<std::mutex> lock(updateMutex_);
            latestUpdateResult_ = std::move(res);
            shouldPost = !hasPendingUpdateResult_;
            hasPendingUpdateResult_ = true;
        }
        if (shouldPost && msgHwnd_) PostMessageW(msgHwnd_, WM_UPDATE_CHECK_DONE, 0, 0);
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
            tray_.showBalloon(L"Update Check Failed", L"Could not reach GitHub Releases. Please check your connection.");
            settingsWin_.syncState(config_, AppConfig::isAutoStartEnabled(), AppConfig::isFsnipAssociated(), availableUpdateVersion_, L"Update check failed (offline)", ElevationService::isProcessElevated(), ImageViewerRegistry::isRegisteredAsImageViewer());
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
            tray_.showBalloon(title.c_str(), L"Click here or open Settings to download the new release.");
        }
        settingsWin_.syncState(config_, AppConfig::isAutoStartEnabled(), AppConfig::isFsnipAssociated(), availableUpdateVersion_, L"Update v" + latestStr + L" available!", ElevationService::isProcessElevated(), ImageViewerRegistry::isRegisteredAsImageViewer());
    } else if (result.isManual) {
        balloonClickOpensUpdate_ = false;
        const std::wstring body = L"You are running the latest version (v" + result.currentVersion.toString() + L").";
        tray_.showBalloon(L"FastSnip Is Up to Date", body.c_str());
        settingsWin_.syncState(config_, AppConfig::isAutoStartEnabled(), AppConfig::isFsnipAssociated(), availableUpdateVersion_, L"Up to date (v" + result.currentVersion.toString() + L")", ElevationService::isProcessElevated(), ImageViewerRegistry::isRegisteredAsImageViewer());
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
        case IDM_CAPTURE_SINGLE: triggerSingleCapture(); break;
        case IDM_TOGGLE_BURST: toggleBurstCapture(); break;
        case IDM_TAP_FRAME: triggerTapFrame(); break;
        case IDM_FINISH_TAP: finishTapAndSelect(); break;
        case IDM_OPEN_SETTINGS: openSettingsWindow(); break;
        case IDM_OPEN_AUTOSAVE_FOLDER: openAutoSaveFolder(); break;
        case IDM_SHOW_EDITOR:
            if (editor_.hasDocument()) editor_.bringToFront();
            else editor_.openBrowserOnly();
            break;
        case IDM_CHECK_UPDATES: triggerUpdateCheck(true); break;
        case IDM_OPEN_UPDATE_URL: openPendingUpdateUrl(); break;
        case IDM_EXIT: PostQuitMessage(0); break;
        default: break;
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
        case WM_SETTINGCHANGE:
            if (lParam != 0 && _wcsicmp(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0) {
                if (config_.themeMode == ThemeMode::System && EditorPalette::refreshFromSystem()) {
                    editor_.applyTheme();
                    settingsWin_.applyTheme();
                }
            }
            return 0;
        case WM_COPYDATA: {
            const auto* cds = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
            if (cds && cds->lpData && cds->cbData >= sizeof(wchar_t)) {
                const size_t chars = cds->cbData / sizeof(wchar_t);
                std::wstring payload(reinterpret_cast<const wchar_t*>(cds->lpData), chars);
                while (!payload.empty() && payload.back() == L'\0') payload.pop_back();
                if (!payload.empty()) {
                    if (cds->dwData == kFastSnipCopyDataOpenReview) {
                        openReviewManifestAsync(payload);
                        return TRUE;
                    }
                    if (cds->dwData == kFastSnipCopyDataOpenUrl) {
                        openUrlTargetAsync(payload);
                        return TRUE;
                    }
                    if (cds->dwData == kFastSnipCopyDataOpenFile) {
                        std::error_code ec;
                        const bool isDir = std::filesystem::is_directory(payload, ec);
                        openFileAsync(payload, isDir);
                        return TRUE;
                    }
                }
            }
            return FALSE;
        }
        case WM_FASTSNIP_HOTKEY:
            onHotkey(static_cast<HotkeyAction>(wParam));
            return 0;
        case WM_BURST_PROGRESS: {
            BurstProgress p{};
            {
                std::lock_guard<std::mutex> lock(progressMutex_);
                p = latestProgress_;
            }
            if (p.frameCount >= p.maxFrames) finishBurstAndSelect();
            else if (capture_.isBurstActive()) burstHud_.showBurst(p.frameCount, p.maxFrames, p.targetFps, p.elapsedSec, p.usingDxgi);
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
        case WM_AUTOSAVE_DONE: {
            AutoSaveResult res{};
            {
                std::lock_guard<std::mutex> lock(autoSaveMutex_);
                if (!hasPendingAutoSave_) return 0;
                res = std::move(latestAutoSaveResult_);
                hasPendingAutoSave_ = false;
            }
            if (res.success && !res.isEditedSnapshot && endsWithFsnip(res.savedPath) && editor_.isVisible()) {
                editor_.setBackedFilePath(res.savedPath);
            }
            if (res.success) {
                if (editor_.isVisible()) triggerRecentsRefresh();
                if (settingsWin_.isVisible()) {
                    settingsWin_.syncState(config_, AppConfig::isAutoStartEnabled(), AppConfig::isFsnipAssociated(), availableUpdateVersion_, L"", ElevationService::isProcessElevated(), ImageViewerRegistry::isRegisteredAsImageViewer());
                }
            }
            return 0;
        }
        case WM_RECENTS_UPDATED: {
            std::vector<RecentCaptureEntry> entries;
            bool loading = false;
            {
                std::lock_guard<std::mutex> lock(recentsMutex_);
                if (!hasPendingRecents_) return 0;
                entries = std::move(latestRecents_);
                loading = latestRecentsLoading_;
                hasPendingRecents_ = false;
            }
            editor_.setRecentEntries(std::move(entries), loading);
            return 0;
        }
        case WM_RECENT_LOADED: {
            CaptureDocument doc;
            std::wstring path;
            {
                std::lock_guard<std::mutex> lock(loadedDocMutex_);
                if (!hasPendingLoadedDoc_) return 0;
                doc = std::move(pendingLoadedDoc_);
                path = std::move(pendingLoadedPath_);
                hasPendingLoadedDoc_ = false;
            }
            if (!doc.empty()) {
                std::error_code ec;
                const bool isDir = std::filesystem::is_directory(path, ec);
                activeViewerPath_ = isDir ? L"" : path;

                // Show decoded pixels IMMEDIATELY (0 ms waiting on folder enumeration!).
                editor_.openDocument(std::move(doc), false, isDir ? L"" : path);
                editor_.showStatusToast(L"Opened " + std::filesystem::path(path).filename().wstring());

                if (!isDir) {
                    if (gallery_.trySelectInCachedFolder(path)) {
                        editor_.setGalleryStatus(gallery_.hasGallery(), gallery_.positionLabel());
                        if (gallery_.hasGallery()) {
                            scheduleGalleryPrefetch();
                        }
                    } else {
                        gallery_.clear();
                        editor_.setGalleryStatus(false, L"");
                        recentsService_.scanGalleryAsync(path, [this](FolderGalleryScanResult scan) {
                            bool shouldPost = false;
                            {
                                std::lock_guard<std::mutex> lock(galleryScanMutex_);
                                pendingGalleryScan_ = std::move(scan);
                                shouldPost = !hasPendingGalleryScan_;
                                hasPendingGalleryScan_ = true;
                            }
                            if (shouldPost && msgHwnd_) PostMessageW(msgHwnd_, WM_GALLERY_SCANNED, 0, 0);
                        });
                    }
                } else {
                    gallery_.clear();
                    editor_.setGalleryStatus(false, L"");
                }
            } else {
                editor_.showStatusToast(L"Could not load image file");
            }
            return 0;
        }
        case WM_GALLERY_SCANNED: {
            FolderGalleryScanResult scan;
            {
                std::lock_guard<std::mutex> lock(galleryScanMutex_);
                if (!hasPendingGalleryScan_) return 0;
                scan = std::move(pendingGalleryScan_);
                hasPendingGalleryScan_ = false;
            }
            if (!activeViewerPath_.empty() && _wcsicmp(activeViewerPath_.c_str(), scan.targetPath.c_str()) == 0) {
                gallery_.applyScanResult(std::move(scan));
                editor_.setGalleryStatus(gallery_.hasGallery(), gallery_.positionLabel());
                if (gallery_.hasGallery()) {
                    scheduleGalleryPrefetch();
                }
            }
            return 0;
        }
        case WM_RECENT_DELETED: {
            bool ok = false;
            std::wstring path;
            {
                std::lock_guard<std::mutex> lock(deletedRecentMutex_);
                if (!hasPendingDelete_) return 0;
                ok = pendingDeleteOk_;
                path = std::move(pendingDeletedPath_);
                hasPendingDelete_ = false;
            }
            if (ok) {
                editor_.clearBackedFileIfMatches(path);
                editor_.showStatusToast(L"Moved capture to Recycle Bin");
                triggerRecentsRefresh();
                if (settingsWin_.isVisible()) {
                    settingsWin_.syncState(config_, AppConfig::isAutoStartEnabled(), AppConfig::isFsnipAssociated(), availableUpdateVersion_, L"", ElevationService::isProcessElevated(), ImageViewerRegistry::isRegisteredAsImageViewer());
                }
            } else {
                editor_.showStatusToast(L"Could not delete capture");
            }
            return 0;
        }
        case WM_REVIEW_LOADED: {
            ReviewLoadResult res{};
            {
                std::lock_guard<std::mutex> lock(reviewLoadMutex_);
                if (!hasPendingReviewLoad_) return 0;
                res = std::move(pendingReviewLoad_);
                hasPendingReviewLoad_ = false;
            }
            if (res.ok && !res.doc.empty()) {
                if (res.reviewConfig.has_value()) {
                    editor_.openReviewSession(std::move(res.doc), std::move(*res.reviewConfig));
                } else {
                    editor_.openDocument(std::move(res.doc), false);
                    editor_.showStatusToast(L"Opened " + res.displayName);
                }
            } else {
                const std::wstring err = res.error.empty() ? L"Could not load image/review target" : res.error;
                if (res.reviewConfig.has_value()) {
                    if (res.reviewConfig->isPerSheetMode()) {
                        reviewBridge_.submitMultiSheetReviewResult(*res.reviewConfig, ReviewVerdict::Cancel, {});
                    } else {
                        CaptureDocument emptyDoc;
                        reviewBridge_.submitReviewResult(*res.reviewConfig, ReviewVerdict::Cancel, err, emptyDoc, {});
                    }
                }
                balloonClickOpensUpdate_ = false;
                tray_.showBalloon(L"FastSnip Open Failed", err.c_str());
                if (editor_.isVisible()) editor_.showStatusToast(err);
            }
            return 0;
        }
        case WM_CLEANUP_DONE: {
            CleanupSummary s{};
            {
                std::lock_guard<std::mutex> lock(cleanupMutex_);
                if (!hasPendingCleanup_) return 0;
                s = latestCleanupSummary_;
                hasPendingCleanup_ = false;
            }
            balloonClickOpensUpdate_ = false;
            std::wstring msgText;
            if (s.removedItems > 0) {
                std::wostringstream oss;
                oss << L"Removed " << s.removedItems << (s.removedItems == 1 ? L" capture (" : L" captures (")
                    << std::fixed << std::setprecision(1) << (static_cast<double>(s.freedBytes) / (1024.0 * 1024.0))
                    << L" MB freed)";
                msgText = oss.str();
                tray_.showBalloon(L"Auto-Save Cleanup Complete", msgText.c_str());
            } else {
                msgText = L"Folder is already within retention limits";
                tray_.showBalloon(L"Auto-Save Folder Clean", msgText.c_str());
            }
            settingsWin_.syncState(config_, AppConfig::isAutoStartEnabled(), AppConfig::isFsnipAssociated(), availableUpdateVersion_, msgText, ElevationService::isProcessElevated(), ImageViewerRegistry::isRegisteredAsImageViewer());
            if (editor_.isVisible()) triggerRecentsRefresh();
            return 0;
        }
        case WM_UPDATE_CHECK_DONE: {
            UpdateCheckResult res{};
            {
                std::lock_guard<std::mutex> lock(updateMutex_);
                if (!hasPendingUpdateResult_) return 0;
                res = std::move(latestUpdateResult_);
                hasPendingUpdateResult_ = false;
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
