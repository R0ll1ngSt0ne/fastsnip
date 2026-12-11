#include "app/TrayIcon.h"

#include <cstring>
#include <vector>

namespace fastsnip {

TrayIcon::~TrayIcon() {
    destroy();
}

HICON TrayIcon::createProgrammaticIcon() {
    constexpr int kSz = 32;
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = kSz;
    bi.bV5Height = -kSz;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP hColor = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, hdc);
    if (!hColor || !bits) return LoadIconW(nullptr, IDI_APPLICATION);

    auto* px = static_cast<uint32_t*>(bits);
    std::memset(px, 0, kSz * kSz * 4);

    auto setPx = [&](int x, int y, uint32_t argb) {
        if (x >= 0 && x < kSz && y >= 0 && y < kSz) px[y * kSz + x] = argb;
    };

    // Dark slate rounded tile + cyan viewfinder corners + bright red shutter dot
    for (int y = 2; y < kSz - 2; ++y) {
        for (int x = 2; x < kSz - 2; ++x) {
            const bool corner = (x < 5 || x >= kSz - 5) && (y < 5 || y >= kSz - 5);
            if (!corner) setPx(x, y, 0xFF161B26);
        }
    }
    const uint32_t cyan = 0xFF32C8FF;
    for (int i = 0; i < 8; ++i) {
        // Top-left & top-right & bottom-left & bottom-right brackets (2px thick)
        for (int t = 0; t < 2; ++t) {
            setPx(4 + i, 4 + t, cyan);
            setPx(4 + t, 4 + i, cyan);
            setPx(kSz - 5 - i, 4 + t, cyan);
            setPx(kSz - 5 - t, 4 + i, cyan);
            setPx(4 + i, kSz - 5 - t, cyan);
            setPx(4 + t, kSz - 5 - i, cyan);
            setPx(kSz - 5 - i, kSz - 5 - t, cyan);
            setPx(kSz - 5 - t, kSz - 5 - i, cyan);
        }
    }
    // Center lens circle + shutter accent
    for (int y = 10; y <= 21; ++y) {
        for (int x = 10; x <= 21; ++x) {
            const float dx = static_cast<float>(x) - 15.5f;
            const float dy = static_cast<float>(y) - 15.5f;
            const float d2 = dx * dx + dy * dy;
            if (d2 <= 18.0f) setPx(x, y, 0xFFFF3B30);
            else if (d2 <= 32.0f) setPx(x, y, 0xFFF2F6FF);
        }
    }

    HBITMAP hMask = CreateBitmap(kSz, kSz, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    HICON hIcon = CreateIconIndirect(&ii);
    DeleteObject(hColor);
    DeleteObject(hMask);
    return hIcon ? hIcon : LoadIconW(nullptr, IDI_APPLICATION);
}

bool TrayIcon::create(HWND ownerHwnd) {
    if (added_) return true;
    hIcon_ = createProgrammaticIcon();

    nid_ = {};
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = ownerHwnd;
    nid_.uID = 1;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = WM_FASTSNIP_TRAY;
    nid_.hIcon = hIcon_;
    wcscpy_s(nid_.szTip, L"FastSnip — PrtSc: Snip | Shift+PrtSc: Burst | Ctrl+PrtSc: Multi-Tap");

    added_ = Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE;
    return added_;
}

void TrayIcon::destroy() {
    if (added_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        added_ = false;
    }
    if (hIcon_) {
        DestroyIcon(hIcon_);
        hIcon_ = nullptr;
    }
}

void TrayIcon::showBalloon(const wchar_t* title, const wchar_t* body) {
    if (!added_) return;
    nid_.uFlags = NIF_INFO;
    nid_.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
    wcscpy_s(nid_.szInfoTitle, title);
    wcscpy_s(nid_.szInfo, body);
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void TrayIcon::showContextMenu(
    HWND ownerHwnd,
    const AppConfig& config,
    bool burstActive,
    bool tapActive,
    bool editorHasDoc,
    const std::wstring& availableUpdateVersion) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    if (!availableUpdateVersion.empty()) {
        const std::wstring dlLabel = L"Download Update (v" + availableUpdateVersion + L")...";
        AppendMenuW(menu, MF_STRING, IDM_OPEN_UPDATE_URL, dlLabel.c_str());
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }

    AppendMenuW(menu, MF_STRING, IDM_CAPTURE_SINGLE, L"Capture Region\tPrintScreen");
    AppendMenuW(menu, MF_STRING, IDM_TOGGLE_BURST,
                burstActive ? L"Stop Rapid Burst && Crop\tShift+PrintScreen"
                            : L"Start Rapid Burst\tShift+PrintScreen");
    AppendMenuW(menu, MF_STRING, IDM_TAP_FRAME, L"Multi-Tap Capture Frame\tCtrl+PrintScreen");
    if (tapActive) {
        AppendMenuW(menu, MF_STRING, IDM_FINISH_TAP, L"Finish Multi-Tap && Crop All\tEnter");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    HMENU fpsMenu = CreatePopupMenu();
    AppendMenuW(fpsMenu, MF_STRING | (config.burstFps == 10 ? MF_CHECKED : 0), IDM_FPS_10, L"10 FPS");
    AppendMenuW(fpsMenu, MF_STRING | (config.burstFps == 15 ? MF_CHECKED : 0), IDM_FPS_15, L"15 FPS");
    AppendMenuW(fpsMenu, MF_STRING | (config.burstFps == 30 ? MF_CHECKED : 0), IDM_FPS_30, L"30 FPS (Recommended)");
    AppendMenuW(fpsMenu, MF_STRING | (config.burstFps == 60 ? MF_CHECKED : 0), IDM_FPS_60, L"60 FPS");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(fpsMenu), L"Burst Capture Speed");

    HMENU maxMenu = CreatePopupMenu();
    AppendMenuW(maxMenu, MF_STRING | (config.maxBurstFrames == 30 ? MF_CHECKED : 0), IDM_MAX_30, L"30 frames");
    AppendMenuW(maxMenu, MF_STRING | (config.maxBurstFrames == 60 ? MF_CHECKED : 0), IDM_MAX_60, L"60 frames");
    AppendMenuW(maxMenu, MF_STRING | (config.maxBurstFrames == 90 ? MF_CHECKED : 0), IDM_MAX_90, L"90 frames");
    AppendMenuW(maxMenu, MF_STRING | (config.maxBurstFrames == 150 ? MF_CHECKED : 0), IDM_MAX_150, L"150 frames");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(maxMenu), L"Max Burst Frames");

    AppendMenuW(menu, MF_STRING | (config.autoCopyOnSelect ? MF_CHECKED : 0), IDM_TOGGLE_AUTOCOPY,
                L"Auto-Copy Selection to Clipboard");
    AppendMenuW(menu, MF_STRING | (AppConfig::isAutoStartEnabled() ? MF_CHECKED : 0), IDM_TOGGLE_AUTOSTART,
                L"Start FastSnip with Windows");
    AppendMenuW(menu, MF_STRING | (config.autoCheckUpdates ? MF_CHECKED : 0), IDM_TOGGLE_AUTOUPDATE,
                L"Check for Updates Automatically");
    AppendMenuW(menu, MF_STRING, IDM_CHECK_UPDATES, L"Check for Updates...");

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (editorHasDoc) {
        AppendMenuW(menu, MF_STRING, IDM_SHOW_EDITOR, L"Show Editor Window");
    }
    AppendMenuW(menu, MF_STRING, IDM_EXIT, L"Exit FastSnip");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(ownerHwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, ownerHwnd, nullptr);
    PostMessageW(ownerHwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

} // namespace fastsnip
