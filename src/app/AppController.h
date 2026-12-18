#pragma once

#include "app/AppConfig.h"
#include "app/GlobalHotkeyHook.h"
#include "app/TrayIcon.h"
#include "app/UpdateChecker.h"
#include "capture/CaptureEngine.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "review/ReviewBridge.h"
#include "storage/AutoSaveQueue.h"
#include "storage/FolderGalleryService.h"
#include "storage/RecentCapturesService.h"
#include "ui/BurstHudWindow.h"
#include "ui/EditorWindow.h"
#include "ui/OverlayWindow.h"
#include "ui/SettingsWindow.h"
#include "ui/pdf/PdfReaderWindow.h"

#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>

namespace fastsnip {

constexpr ULONG_PTR kFastSnipCopyDataOpenFile = 0x46534F50u;   // 'FSOP'
constexpr ULONG_PTR kFastSnipCopyDataOpenUrl = 0x46535552u;    // 'FSUR'
constexpr ULONG_PTR kFastSnipCopyDataOpenReview = 0x46535256u; // 'FSRV'
constexpr wchar_t kFastSnipMsgClassName[] = L"FastSnipControllerMsgClass";
constexpr wchar_t kFastSnipMsgWindowTitle[] = L"FastSnipHost";

class AppController {
public:
    explicit AppController(HINSTANCE hInstance);
    ~AppController();

    AppController(const AppController&) = delete;
    AppController& operator=(const AppController&) = delete;

    bool initialize(
        bool startImmediateCapture = false,
        const std::wstring& initialFileToOpen = L"",
        const std::wstring& initialUrlToOpen = L"",
        const std::wstring& initialReviewManifest = L"",
        bool openSettingsOnStart = false,
        bool syncElevatedAutoStart = false);
    int runMessageLoop();
    void shutdown();

private:
    static constexpr UINT WM_BURST_PROGRESS = WM_APP + 20;
    static constexpr UINT WM_UPDATE_CHECK_DONE = WM_APP + 21;
    static constexpr UINT WM_CLEANUP_DONE = WM_APP + 22;
    static constexpr UINT WM_RECENTS_UPDATED = WM_APP + 23;
    static constexpr UINT WM_RECENT_LOADED = WM_APP + 24;
    static constexpr UINT WM_AUTOSAVE_DONE = WM_APP + 25;
    static constexpr UINT WM_REVIEW_LOADED = WM_APP + 26;
    static constexpr UINT WM_RECENT_DELETED = WM_APP + 27;
    static constexpr UINT WM_GALLERY_SCANNED = WM_APP + 28;

    static constexpr UINT_PTR kTimerStartupUpdate = 301;
    static constexpr UINT_PTR kTimerPeriodicUpdate = 302;
    static constexpr UINT_PTR kTimerStartupCleanup = 303;

    static LRESULT CALLBACK msgWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void onHotkey(HotkeyAction action);
    void onTrayCommand(UINT cmd);
    void openSettingsWindow(SettingsCategory cat = SettingsCategory::GeneralCapture);
    void syncSettingsWindow(const std::wstring& statusBanner = L"");
    void openPdfPromptOrFocus();
    void handleRunElevatedToggle(bool enable);
    void applyThemeGlobally();
    void openAutoSaveFolder();
    void openFileAsync(const std::wstring& path, bool isDirectory);
    void navigateGallery(int delta);
    void scheduleGalleryPrefetch();
    bool isPathInsideAutoSaveFolder(const std::wstring& path) const;
    void deleteRecentCaptureAsync(const std::wstring& path);
    void openUrlTargetAsync(const std::wstring& urlOrPath);
    void openReviewManifestAsync(const std::wstring& manifestPath);
    void triggerRecentsRefresh();
    void triggerManualCleanup();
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
    PdfReaderWindow pdfReader_;
    SettingsWindow settingsWin_;
    Exporter exporter_;
    ReviewBridge reviewBridge_;
    AutoSaveQueue autoSaveQueue_;
    RecentCapturesService recentsService_;
    FolderGalleryService gallery_;
    UpdateChecker updater_;

    std::mutex progressMutex_;
    BurstProgress latestProgress_{};

    std::mutex updateMutex_;
    UpdateCheckResult latestUpdateResult_{};
    bool hasPendingUpdateResult_ = false;
    std::wstring availableUpdateVersion_;
    std::wstring availableUpdateUrl_;
    bool balloonClickOpensUpdate_ = false;

    std::mutex cleanupMutex_;
    CleanupSummary latestCleanupSummary_{};
    bool hasPendingCleanup_ = false;

    std::mutex recentsMutex_;
    std::vector<RecentCaptureEntry> latestRecents_;
    bool latestRecentsLoading_ = false;
    bool hasPendingRecents_ = false;

    std::mutex loadedDocMutex_;
    CaptureDocument pendingLoadedDoc_;
    std::wstring pendingLoadedPath_;
    bool hasPendingLoadedDoc_ = false;

    std::wstring activeViewerPath_;
    std::mutex galleryScanMutex_;
    FolderGalleryScanResult pendingGalleryScan_;
    bool hasPendingGalleryScan_ = false;

    std::mutex deletedRecentMutex_;
    bool pendingDeleteOk_ = false;
    std::wstring pendingDeletedPath_;
    bool hasPendingDelete_ = false;

    std::mutex autoSaveMutex_;
    AutoSaveResult latestAutoSaveResult_{};
    bool hasPendingAutoSave_ = false;

    // On-demand worker for URL image fetches & --review manifests (zero idle thread when unused!).
    std::thread reviewLoadWorker_;
    std::mutex reviewLoadMutex_;
    ReviewLoadResult pendingReviewLoad_{};
    bool hasPendingReviewLoad_ = false;
};

} // namespace fastsnip
