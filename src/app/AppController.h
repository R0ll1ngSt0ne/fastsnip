#pragma once

#include "app/AppConfig.h"
#include "app/GlobalHotkeyHook.h"
#include "app/TrayIcon.h"
#include "app/UpdateChecker.h"
#include "capture/CaptureEngine.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "storage/AutoSaveQueue.h"
#include "ui/BurstHudWindow.h"
#include "ui/EditorWindow.h"
#include "ui/OverlayWindow.h"

#include <mutex>
#include <windows.h>

namespace fastsnip {

class AppController {
public:
    explicit AppController(HINSTANCE hInstance);
    ~AppController();

    AppController(const AppController&) = delete;
    AppController& operator=(const AppController&) = delete;

    bool initialize(bool startImmediateCapture = false);
    int runMessageLoop();
    void shutdown();

private:
    static constexpr UINT WM_BURST_PROGRESS = WM_APP + 20;
    static constexpr UINT WM_UPDATE_CHECK_DONE = WM_APP + 21;
    static constexpr UINT WM_CLEANUP_DONE = WM_APP + 22;
    static constexpr UINT_PTR kTimerStartupUpdate = 301;
    static constexpr UINT_PTR kTimerPeriodicUpdate = 302;
    static constexpr UINT_PTR kTimerStartupCleanup = 303;

    static LRESULT CALLBACK msgWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void onHotkey(HotkeyAction action);
    void onTrayCommand(UINT cmd);
    void triggerUpdateCheck(bool isManual);
    void onUpdateCheckDone(const UpdateCheckResult& result);
    void openPendingUpdateUrl();

    void triggerSingleCapture();
    void toggleBurstCapture();
    void finishBurstAndSelect();
    void cancelBurst();
    void triggerTapFrame();
    void finishTapAndSelect();
    void cancelTap();
    void openRegionSelector(CaptureSession session);
    void onSelectionComplete(SelectionResult result);

    HINSTANCE hInstance_;
    HWND msgHwnd_ = nullptr;
    AppConfig config_;
    D2DContext d2d_;
    CaptureEngine capture_;
    GlobalHotkeyHook hotkeyHook_;
    TrayIcon tray_;
    BurstHudWindow burstHud_;
    OverlayWindow overlay_;
    EditorWindow editor_;
    Exporter exporter_;
    AutoSaveQueue autoSaveQueue_;
    UpdateChecker updater_;

    std::mutex progressMutex_;
    BurstProgress latestProgress_{};

    std::mutex updateMutex_;
    UpdateCheckResult latestUpdateResult_{};
    std::wstring availableUpdateVersion_;
    std::wstring availableUpdateUrl_;
    bool balloonClickOpensUpdate_ = false;

    std::mutex cleanupMutex_;
    CleanupSummary latestCleanupSummary_{};
};

} // namespace fastsnip
