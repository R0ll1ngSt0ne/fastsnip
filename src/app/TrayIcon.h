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
