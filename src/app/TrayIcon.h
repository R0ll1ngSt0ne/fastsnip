#pragma once

#include "app/AppConfig.h"

#include <string>
#include <windows.h>
#include <shellapi.h>

namespace fastsnip {

constexpr UINT WM_FASTSNIP_TRAY = WM_APP + 11;

enum TrayMenuCommand : UINT {
    IDM_CAPTURE_SINGLE = 1001,
    IDM_TOGGLE_BURST = 1002,
    IDM_TAP_FRAME = 1003,
    IDM_FINISH_TAP = 1004,
    IDM_OPEN_SETTINGS = 1020,
    IDM_OPEN_AUTOSAVE_FOLDER = 1021,
    IDM_SHOW_EDITOR = 1022,
    IDM_OPEN_PDF = 1023,
    IDM_CHECK_UPDATES = 1033,
    IDM_OPEN_UPDATE_URL = 1034,
    IDM_EXIT = 1099,
};

class TrayIcon {
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    bool create(HWND ownerHwnd, bool elevated = false);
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
