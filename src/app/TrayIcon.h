#pragma once

#include "app/AppConfig.h"

#include <windows.h>
#include <shellapi.h>

namespace fastsnip {

constexpr UINT WM_FASTSNIP_TRAY = WM_APP + 11;

enum TrayMenuCommand : UINT {
    IDM_CAPTURE_SINGLE = 1001,
    IDM_TOGGLE_BURST = 1002,
    IDM_TAP_FRAME = 1003,
    IDM_FINISH_TAP = 1004,
    IDM_FPS_10 = 1010,
    IDM_FPS_15 = 1011,
    IDM_FPS_30 = 1012,
    IDM_FPS_60 = 1013,
    IDM_MAX_30 = 1020,
    IDM_MAX_60 = 1021,
    IDM_MAX_90 = 1022,
    IDM_MAX_150 = 1023,
    IDM_TOGGLE_AUTOCOPY = 1030,
    IDM_TOGGLE_AUTOSTART = 1031,
    IDM_TOGGLE_AUTOUPDATE = 1032,
    IDM_CHECK_UPDATES = 1033,
    IDM_OPEN_UPDATE_URL = 1034,
    IDM_SHOW_EDITOR = 1040,

    // Auto-Save Queue & Retention commands
    IDM_AUTOSAVE_TOGGLE = 1100,
    IDM_AUTOSAVE_TOGGLE_EDITED = 1101,
    IDM_AUTOSAVE_OPEN_FOLDER = 1102,
    IDM_AUTOSAVE_CHOOSE_FOLDER = 1103,
    IDM_AUTOSAVE_CLEANUP_NOW = 1104,
    IDM_AUTOSAVE_LAYOUT_FLAT = 1110,
    IDM_AUTOSAVE_LAYOUT_DAILY = 1111,
    IDM_AUTOSAVE_BURST_SUBFOLDER = 1120,
    IDM_AUTOSAVE_BURST_SHEET = 1121,
    IDM_AUTOSAVE_BURST_GIF = 1122,
    IDM_AUTOSAVE_BURST_SUBFOLDER_GIF = 1123,
    IDM_AUTOSAVE_BURST_FIRST = 1124,
    IDM_AUTOSAVE_BURST_SKIP = 1125,
    IDM_AUTOSAVE_AGE_0 = 1130,
    IDM_AUTOSAVE_AGE_7 = 1131,
    IDM_AUTOSAVE_AGE_14 = 1132,
    IDM_AUTOSAVE_AGE_30 = 1133,
    IDM_AUTOSAVE_AGE_90 = 1134,
    IDM_AUTOSAVE_SIZE_0 = 1140,
    IDM_AUTOSAVE_SIZE_250 = 1141,
    IDM_AUTOSAVE_SIZE_500 = 1142,
    IDM_AUTOSAVE_SIZE_1024 = 1143,
    IDM_AUTOSAVE_SIZE_2048 = 1144,
    IDM_AUTOSAVE_COUNT_0 = 1150,
    IDM_AUTOSAVE_COUNT_100 = 1151,
    IDM_AUTOSAVE_COUNT_250 = 1152,
    IDM_AUTOSAVE_COUNT_500 = 1153,
    IDM_AUTOSAVE_COUNT_1000 = 1154,

    IDM_EXIT = 1099,
};

class TrayIcon {
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    bool create(HWND ownerHwnd);
    void destroy();
    void showBalloon(const wchar_t* title, const wchar_t* body);
    void showContextMenu(
        HWND ownerHwnd,
        const AppConfig& config,
        bool burstActive,
        bool tapActive,
        bool editorHasDoc,
        const std::wstring& availableUpdateVersion = L"");

private:
    static HICON createProgrammaticIcon();

    NOTIFYICONDATAW nid_{};
    HICON hIcon_ = nullptr;
    bool added_ = false;
};

} // namespace fastsnip
