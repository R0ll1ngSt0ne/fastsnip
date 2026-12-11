#include "ui/SettingsWindow.h"

#include "ui/EditorDialogs.h"
#include "ui/EditorTheme.h"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
constexpr wchar_t kSettingsClassName[] = L"FastSnipSettingsClass";
constexpr UINT_PTR kTimerSettingsToast = 401;
constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;

const std::vector<int> kFpsValues = {10, 15, 30, 60};
const std::vector<int> kMaxFrameValues = {30, 60, 90, 150};
const std::vector<int> kAgeValues = {0, 7, 14, 30, 90};
const std::vector<int> kSizeValues = {0, 250, 500, 1024, 2048};
const std::vector<int> kCountValues = {0, 100, 250, 500, 1000};

int indexOfValue(const std::vector<int>& list, int value, int fallback = 0) noexcept {
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i] == value) return static_cast<int>(i);
    }
    return fallback;
}
} // namespace

SettingsWindow::SettingsWindow(HINSTANCE hInstance, D2DContext& d2d)
    : hInstance_(hInstance), d2d_(d2d), widgets_(d2d) {}

SettingsWindow::~SettingsWindow() {
    destroy();
}

bool SettingsWindow::create() {
    if (hwnd_) return true;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInstance_;
    wc.hIcon = LoadIconW(hInstance_, MAKEINTRESOURCEW(101));
    wc.hIconSm = static_cast<HICON>(LoadImageW(hInstance_, MAKEINTRESOURCEW(101), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kSettingsClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        0,
        kSettingsClassName,
        L"FastSnip Settings",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        clientW_,
        clientH_,
        nullptr,
        nullptr,
        hInstance_,
        this);
    if (!hwnd_) return false;

    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
    ensureRenderTarget();
    return true;
}

void SettingsWindow::destroy() {
    if (hwnd_) KillTimer(hwnd_, kTimerSettingsToast);
    rt_.Reset();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

bool SettingsWindow::isVisible() const noexcept {
    return hwnd_ && IsWindowVisible(hwnd_);
}

void SettingsWindow::hide() {
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
}

void SettingsWindow::open(
    const AppConfig& config,
    bool autoStartEnabled,
    bool fsnipAssociated,
    const std::wstring& appVersion,
    const std::wstring& availableUpdateVersion,
    SettingsCategory initialCategory) {
    if (!hwnd_) return;

    config_ = config;
    autoStartEnabled_ = autoStartEnabled;
    fsnipAssociated_ = fsnipAssociated;
    appVersion_ = appVersion;
    availableUpdateVersion_ = availableUpdateVersion;
    activeCategory_ = initialCategory;
    refreshFolderStats();

    if (!IsWindowVisible(hwnd_)) {
        POINT pt{};
        GetCursorPos(&pt);
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        const int workW = mi.rcWork.right - mi.rcWork.left;
        const int workH = mi.rcWork.bottom - mi.rcWork.top;
        const int w = 868;
        const int h = 656;
        SetWindowPos(hwnd_, nullptr, mi.rcWork.left + (workW - w) / 2, mi.rcWork.top + (workH - h) / 2, w, h, SWP_NOZORDER);
    }

    ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    render();
}

void SettingsWindow::syncState(
    const AppConfig& config,
    bool autoStartEnabled,
    bool fsnipAssociated,
    const std::wstring& availableUpdateVersion,
    const std::wstring& statusBanner) {
    config_ = config;
    autoStartEnabled_ = autoStartEnabled;
    fsnipAssociated_ = fsnipAssociated;
    availableUpdateVersion_ = availableUpdateVersion;
    refreshFolderStats();
    if (!statusBanner.empty()) {
        showToast(statusBanner);
    } else if (isVisible()) {
        render();
    }
}

void SettingsWindow::refreshFolderStats() {
    folderStats_ = AutoSaveCleaner::inspect(config_.autoSave);
}

void SettingsWindow::ensureRenderTarget() {
    if (rt_ || !hwnd_ || !d2d_.d2dFactory()) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    clientW_ = std::max(1, static_cast<int>(rc.right - rc.left));
    clientH_ = std::max(1, static_cast<int>(rc.bottom - rc.top));

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    D2D1_HWND_RENDER_TARGET_PROPERTIES hprops = D2D1::HwndRenderTargetProperties(
        hwnd_, D2D1::SizeU(static_cast<UINT32>(clientW_), static_cast<UINT32>(clientH_)));
    d2d_.d2dFactory()->CreateHwndRenderTarget(props, hprops, &rt_);
}

void SettingsWindow::commitConfigChange(const std::wstring& toastMsg) {
    if (callbacks_.onConfigChanged) {
        callbacks_.onConfigChanged(config_);
    }
    showToast(toastMsg);
}

void SettingsWindow::showToast(const std::wstring& msg) {
    toastText_ = msg;
    toastExpireTick_ = GetTickCount() + 2000;
    if (hwnd_) SetTimer(hwnd_, kTimerSettingsToast, 2050, nullptr);
    if (isVisible()) render();
}

void SettingsWindow::render() {
    ensureRenderTarget();
    if (!rt_) return;

    widgets_.beginLayout(hits_, hoveredHitId_);

    rt_->BeginDraw();
    rt_->Clear(EditorPalette::kWindowBg);

    renderSidebar();
    renderActivePage();
    renderToast();

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        rt_.Reset();
    }
}

void SettingsWindow::renderSidebar() {
    const float h = static_cast<float>(clientH_);
    ComPtr<ID2D1SolidColorBrush> sideBg, border, text, muted, hoverBg, activeBg, accent;
    rt_->CreateSolidColorBrush(EditorPalette::kBarBg, &sideBg);
    rt_->CreateSolidColorBrush(EditorPalette::kBorder, &border);
    rt_->CreateSolidColorBrush(EditorPalette::kText, &text);
    rt_->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
    rt_->CreateSolidColorBrush(EditorPalette::kBtnHover, &hoverBg);
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.14f, 0.25f, 0.38f, 1.0f), &activeBg);
    rt_->CreateSolidColorBrush(EditorPalette::kAccent, &accent);

    rt_->FillRectangle(D2D1::RectF(0.0f, 0.0f, kSidebarW, h), sideBg.Get());
    rt_->DrawLine(D2D1::Point2F(kSidebarW, 0.0f), D2D1::Point2F(kSidebarW, h), border.Get(), 1.0f);

    if (auto titleFmt = d2d_.createTextFormat(16.0f, true)) {
        rt_->DrawTextW(L"FastSnip", 8, titleFmt.Get(), D2D1::RectF(18.0f, 18.0f, kSidebarW - 12.0f, 40.0f), text.Get());
    }
    if (auto verFmt = d2d_.createTextFormat(11.5f, false, L"Consolas")) {
        const std::wstring v = L"v" + appVersion_ + L"  •  Settings";
        rt_->DrawTextW(v.c_str(), static_cast<UINT32>(v.size()), verFmt.Get(),
                       D2D1::RectF(18.0f, 40.0f, kSidebarW - 12.0f, 58.0f), muted.Get());
    }

    struct NavItem {
        SettingsCategory cat;
        const wchar_t* label;
    };
    const NavItem navs[] = {
        {SettingsCategory::GeneralCapture, L"General & Capture"},
        {SettingsCategory::AutoSaveQueue, L"Auto-Save Queue"},
        {SettingsCategory::RetentionCleanup, L"Retention & Cleanup"},
        {SettingsCategory::UpdatesAbout, L"Updates & About"},
    };

    auto navFmt = d2d_.createTextFormat(13.0f, true);
    if (navFmt) navFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float y = 76.0f;
    for (int i = 0; i < 4; ++i) {
        const int hitId = 10 + i;
        const D2D1_RECT_F r = D2D1::RectF(10.0f, y, kSidebarW - 10.0f, y + 38.0f);
        const bool isActive = (activeCategory_ == navs[i].cat);
        const bool isHov = (hoveredHitId_ == hitId);

        if (isActive) {
            rt_->FillRoundedRectangle(D2D1::RoundedRect(r, 7.0f, 7.0f), activeBg.Get());
            rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left, r.top + 7.0f, r.left + 3.5f, r.bottom - 7.0f), 2.0f, 2.0f), accent.Get());
        } else if (isHov) {
            rt_->FillRoundedRectangle(D2D1::RoundedRect(r, 7.0f, 7.0f), hoverBg.Get());
        }

        if (navFmt) {
            rt_->DrawTextW(
                navs[i].label,
                static_cast<UINT32>(wcslen(navs[i].label)),
                navFmt.Get(),
                D2D1::RectF(r.left + 14.0f, r.top, r.right - 8.0f, r.bottom),
                isActive ? text.Get() : muted.Get());
        }

        const SettingsCategory targetCat = navs[i].cat;
        hits_.push_back({r, hitId, [this, targetCat]() {
            activeCategory_ = targetCat;
            if (targetCat == SettingsCategory::RetentionCleanup) refreshFolderStats();
            render();
        }});
        y += 44.0f;
    }

    // Bottom sidebar actions: Reset Defaults & Close
    widgets_.drawButton(rt_.Get(), D2D1::RectF(14.0f, h - 86.0f, kSidebarW - 14.0f, h - 54.0f), 20, L"Reset Defaults", false, [this]() {
        if (callbacks_.onResetDefaults) callbacks_.onResetDefaults();
    });
    widgets_.drawButton(rt_.Get(), D2D1::RectF(14.0f, h - 46.0f, kSidebarW - 14.0f, h - 14.0f), 21, L"Close (Esc)", true, [this]() {
        hide();
    });
}

void SettingsWindow::renderActivePage() {
    const float x = kSidebarW + 24.0f;
    const float y = 20.0f;
    const float w = std::max(320.0f, static_cast<float>(clientW_) - kSidebarW - 48.0f);

    switch (activeCategory_) {
        case SettingsCategory::GeneralCapture: renderGeneralPage(x, y, w); break;
        case SettingsCategory::AutoSaveQueue: renderAutoSavePage(x, y, w); break;
        case SettingsCategory::RetentionCleanup: renderRetentionPage(x, y, w); break;
        case SettingsCategory::UpdatesAbout: renderUpdatesPage(x, y, w); break;
    }
}

void SettingsWindow::renderGeneralPage(float x, float y, float w) {
    widgets_.drawPageHeader(rt_.Get(), x, y, w, L"General & Capture", L"Configure startup behavior, clipboard workflow, and rapid burst defaults.");
    y += 68.0f;

    widgets_.drawSectionCard(rt_.Get(), x, y, w, 214.0f, L"BEHAVIOR & FILE ASSOCIATION");
    float cy = y + 32.0f;
    cy = widgets_.drawToggleRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, 100,
                                L"Start FastSnip with Windows",
                                L"Launch silently into the system tray when signing in",
                                autoStartEnabled_, [this]() {
                                    autoStartEnabled_ = !autoStartEnabled_;
                                    if (callbacks_.onAutoStartToggled) callbacks_.onAutoStartToggled(autoStartEnabled_);
                                    showToast(autoStartEnabled_ ? L"Auto-start enabled" : L"Auto-start disabled");
                                });
    cy = widgets_.drawToggleRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, 103,
                                L"Associate .fsnip layered files with FastSnip",
                                L"Double-click .fsnip files in Explorer to reopen editable layers (per-user, no admin)",
                                fsnipAssociated_, [this]() {
                                    fsnipAssociated_ = !fsnipAssociated_;
                                    if (callbacks_.onFileAssocToggled) callbacks_.onFileAssocToggled(fsnipAssociated_);
                                    showToast(fsnipAssociated_ ? L".fsnip associated for current user" : L".fsnip association removed");
                                });
    cy = widgets_.drawToggleRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, 101,
                                L"Auto-copy selection to clipboard",
                                L"Immediately places PNG + CF_DIB on clipboard after region selection",
                                config_.autoCopyOnSelect, [this]() {
                                    config_.autoCopyOnSelect = !config_.autoCopyOnSelect;
                                    commitConfigChange();
                                });
    widgets_.drawToggleRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, 102,
                           L"Open Editor automatically after capture",
                           L"Hold Ctrl while releasing selection to copy without opening the editor",
                           config_.openEditorByDefault, [this]() {
                               config_.openEditorByDefault = !config_.openEditorByDefault;
                               commitConfigChange();
                           });
    y += 226.0f;

    widgets_.drawSectionCard(rt_.Get(), x, y, w, 152.0f, L"MULTI-FRAME BURST DEFAULTS");
    cy = y + 32.0f;
    cy = widgets_.drawSegmentedRow(
        rt_.Get(), x + 10.0f, cy, w - 20.0f, 110, L"Burst Capture Speed (DXGI)",
        {L"10 FPS", L"15 FPS", L"30 FPS", L"60 FPS"},
        indexOfValue(kFpsValues, config_.burstFps, 2),
        [this](int idx) {
            config_.burstFps = kFpsValues[static_cast<size_t>(idx)];
            commitConfigChange();
        });
    widgets_.drawSegmentedRow(
        rt_.Get(), x + 10.0f, cy, w - 20.0f, 120, L"Max Burst Frames",
        {L"30 frames", L"60 frames", L"90 frames", L"150 frames"},
        indexOfValue(kMaxFrameValues, config_.maxBurstFrames, 2),
        [this](int idx) {
            config_.maxBurstFrames = kMaxFrameValues[static_cast<size_t>(idx)];
            commitConfigChange();
        });
    y += 164.0f;

    widgets_.drawSectionCard(rt_.Get(), x, y, w, 122.0f, L"GLOBAL HOTKEYS");
    cy = y + 30.0f;
    cy = widgets_.drawKeyValueRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, L"Single Region Snip", L"PrintScreen");
    cy = widgets_.drawKeyValueRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, L"Start / Stop Rapid Burst", L"Shift + PrintScreen");
    widgets_.drawKeyValueRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, L"Step-by-Step Multi-Tap", L"Ctrl + PrintScreen");
}

void SettingsWindow::renderAutoSavePage(float x, float y, float w) {
    widgets_.drawPageHeader(rt_.Get(), x, y, w, L"Auto-Save Queue", L"Persist screenshots asynchronously on a dedicated background thread with zero UI delay.");
    y += 68.0f;

    widgets_.drawSectionCard(rt_.Get(), x, y, w, 190.0f, L"BACKGROUND QUEUE & FILE FORMAT");
    float cy = y + 32.0f;
    cy = widgets_.drawToggleRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, 200,
                                L"Enable Background Auto-Save Queue",
                                L"Queues every capture to disk immediately so closing the editor never loses it",
                                config_.autoSave.enabled, [this]() {
                                    config_.autoSave.enabled = !config_.autoSave.enabled;
                                    commitConfigChange();
                                });
    cy = widgets_.drawToggleRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, 201,
                                L"Auto-save edits when closing Editor",
                                L"Updates .fsnip in place (or saves _edited PNG) when closing with unsaved edits",
                                config_.autoSave.saveEditedOnClose, [this]() {
                                    config_.autoSave.saveEditedOnClose = !config_.autoSave.saveEditedOnClose;
                                    commitConfigChange();
                                });
    widgets_.drawSegmentedRow(
        rt_.Get(), x + 10.0f, cy + 2.0f, w - 20.0f, 205, L"Auto-Save Document Format",
        {L"Layered .fsnip (Editable)", L"Flattened PNG / Burst", L"Both .fsnip + PNG"},
        static_cast<int>(config_.autoSave.format),
        [this](int idx) {
            config_.autoSave.format = static_cast<AutoSaveFormat>(idx);
            commitConfigChange();
        });
    y += 200.0f;

    widgets_.drawSectionCard(rt_.Get(), x, y, w, 134.0f, L"DESTINATION FOLDER & ORGANIZATION");
    cy = y + 34.0f;
    const float btnW = 86.0f;
    widgets_.drawPathBox(rt_.Get(), D2D1::RectF(x + 14.0f, cy, x + w - btnW * 2.0f - 28.0f, cy + 32.0f), config_.autoSave.folderPath);
    widgets_.drawButton(rt_.Get(), D2D1::RectF(x + w - btnW * 2.0f - 20.0f, cy, x + w - btnW - 20.0f, cy + 32.0f), 202, L"Browse...", false, [this]() {
        if (auto picked = EditorDialogs::pickOutputFolder(hwnd_, L"Choose FastSnip Auto-Save Folder")) {
            config_.autoSave.folderPath = *picked;
            refreshFolderStats();
            commitConfigChange(L"Auto-save folder updated");
        }
    });
    widgets_.drawButton(rt_.Get(), D2D1::RectF(x + w - btnW - 14.0f, cy, x + w - 14.0f, cy + 32.0f), 203, L"Open", false, [this]() {
        if (callbacks_.onOpenAutoSaveFolder) callbacks_.onOpenAutoSaveFolder();
    });
    cy += 42.0f;
    widgets_.drawSegmentedRow(
        rt_.Get(), x + 10.0f, cy, w - 20.0f, 210, L"Folder Layout",
        {L"Flat Folder", L"Daily Subfolders (YYYY-MM-DD)"},
        static_cast<int>(config_.autoSave.folderLayout),
        [this](int idx) {
            config_.autoSave.folderLayout = static_cast<FolderLayout>(idx);
            commitConfigChange();
        });
    y += 146.0f;

    widgets_.drawSectionCard(rt_.Get(), x, y, w, 128.0f, L"MULTI-FRAME BURST HANDLING");
    widgets_.drawSegmentedRow(
        rt_.Get(), x + 10.0f, y + 30.0f, w - 20.0f, 220, L"How multi-frame bursts & multi-tap captures are queued to disk",
        {L"PNG Subfolder", L"Contact Sheet PNG", L"Animated GIF", L"PNG Subfolder + GIF", L"First Frame Only", L"Skip Bursts"},
        static_cast<int>(config_.autoSave.burstMode),
        [this](int idx) {
            config_.autoSave.burstMode = static_cast<BurstAutoSaveMode>(idx);
            commitConfigChange();
        },
        3);
}

void SettingsWindow::renderRetentionPage(float x, float y, float w) {
    widgets_.drawPageHeader(rt_.Get(), x, y, w, L"Retention & Cleanup", L"Keep your auto-save folder tidy automatically without ever deleting unrelated files.");
    y += 68.0f;

    // Live Folder Usage Summary Card
    widgets_.drawSectionCard(rt_.Get(), x, y, w, 78.0f, L"CURRENT AUTO-SAVE USAGE");
    std::wostringstream usageOss;
    usageOss << folderStats_.captureCount << (folderStats_.captureCount == 1 ? L" managed capture  •  " : L" managed captures  •  ")
             << std::fixed << std::setprecision(1) << (static_cast<double>(folderStats_.totalBytes) / (1024.0 * 1024.0))
             << L" MB used";
    const std::wstring usageStr = usageOss.str();
    ComPtr<ID2D1SolidColorBrush> fg, muted;
    rt_->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt_->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
    if (auto fmt = d2d_.createTextFormat(14.5f, true)) {
        rt_->DrawTextW(usageStr.c_str(), static_cast<UINT32>(usageStr.size()), fmt.Get(),
                       D2D1::RectF(x + 14.0f, y + 34.0f, x + w - 160.0f, y + 60.0f), fg.Get());
    }
    widgets_.drawButton(rt_.Get(), D2D1::RectF(x + w - 150.0f, y + 26.0f, x + w - 14.0f, y + 58.0f), 300, L"Run Cleanup Now", true, [this]() {
        if (callbacks_.onRunCleanupNow) callbacks_.onRunCleanupNow();
    });
    y += 90.0f;

    widgets_.drawSectionCard(rt_.Get(), x, y, w, 240.0f, L"AUTOMATIC PRUNING RULES (OLDEST FIRST)");
    float cy = y + 32.0f;
    cy = widgets_.drawSegmentedRow(
        rt_.Get(), x + 10.0f, cy, w - 20.0f, 310, L"Maximum Capture Age",
        {L"Forever", L"7 Days", L"14 Days", L"30 Days", L"90 Days"},
        indexOfValue(kAgeValues, config_.autoSave.maxAgeDays, 3),
        [this](int idx) {
            config_.autoSave.maxAgeDays = kAgeValues[static_cast<size_t>(idx)];
            commitConfigChange();
        });
    cy = widgets_.drawSegmentedRow(
        rt_.Get(), x + 10.0f, cy, w - 20.0f, 320, L"Maximum Folder Size",
        {L"Unlimited", L"250 MB", L"500 MB", L"1 GB", L"2 GB"},
        indexOfValue(kSizeValues, config_.autoSave.maxFolderSizeMB, 2),
        [this](int idx) {
            config_.autoSave.maxFolderSizeMB = kSizeValues[static_cast<size_t>(idx)];
            commitConfigChange();
        });
    widgets_.drawSegmentedRow(
        rt_.Get(), x + 10.0f, cy, w - 20.0f, 330, L"Maximum Managed Captures",
        {L"Unlimited", L"100", L"250", L"500", L"1000"},
        indexOfValue(kCountValues, config_.autoSave.maxCaptures, 3),
        [this](int idx) {
            config_.autoSave.maxCaptures = kCountValues[static_cast<size_t>(idx)];
            commitConfigChange();
        });
    y += 252.0f;

    if (auto noteFmt = d2d_.createTextFormat(11.5f, false)) {
        const std::wstring note =
            L"Safety guarantee: Cleanup runs on the background thread and removes only FastSnip-timestamped files/burst folders "
            L"and empty YYYY-MM-DD folders. Any unrelated files in the chosen directory are never touched.";
        rt_->DrawTextW(note.c_str(), static_cast<UINT32>(note.size()), noteFmt.Get(),
                       D2D1::RectF(x + 4.0f, y, x + w - 4.0f, y + 48.0f), muted.Get());
    }
}

void SettingsWindow::renderUpdatesPage(float x, float y, float w) {
    widgets_.drawPageHeader(rt_.Get(), x, y, w, L"Updates & About", L"Rate-limit-free GitHub Releases update notifications and configuration shortcuts.");
    y += 68.0f;

    widgets_.drawSectionCard(rt_.Get(), x, y, w, 138.0f, L"AUTOMATIC UPDATE NOTIFICATIONS");
    float cy = y + 32.0f;
    cy = widgets_.drawToggleRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, 400,
                                L"Check for updates automatically",
                                L"Lightweight WinHTTP HEAD redirect once per 24h (zero GitHub REST API quota)",
                                config_.autoCheckUpdates, [this]() {
                                    config_.autoCheckUpdates = !config_.autoCheckUpdates;
                                    commitConfigChange();
                                });
    widgets_.drawButton(rt_.Get(), D2D1::RectF(x + 18.0f, cy + 4.0f, x + 190.0f, cy + 36.0f), 401, L"Check for Updates Now", true, [this]() {
        if (callbacks_.onCheckUpdatesNow) callbacks_.onCheckUpdatesNow();
        showToast(L"Checking GitHub Releases...");
    });
    if (!availableUpdateVersion_.empty()) {
        const std::wstring dlText = L"Download v" + availableUpdateVersion_ + L"...";
        widgets_.drawButton(rt_.Get(), D2D1::RectF(x + 202.0f, cy + 4.0f, x + 380.0f, cy + 36.0f), 402, dlText, false, [this]() {
            if (callbacks_.onOpenUpdateUrl) callbacks_.onOpenUpdateUrl();
        });
    }
    y += 152.0f;

    widgets_.drawSectionCard(rt_.Get(), x, y, w, 168.0f, L"ABOUT FASTSNIP");
    cy = y + 32.0f;
    cy = widgets_.drawKeyValueRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, L"Installed Version", L"v" + appVersion_ + L" (x64)");
    cy = widgets_.drawKeyValueRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, L"Graphics & Capture Engine", L"Direct2D 1.1 + DXGI");
    cy = widgets_.drawKeyValueRow(rt_.Get(), x + 10.0f, cy, w - 20.0f, L"Config File Location", L"%APPDATA%\\FastSnip");

    widgets_.drawButton(rt_.Get(), D2D1::RectF(x + 18.0f, cy + 8.0f, x + 196.0f, cy + 40.0f), 403, L"Open config.ini", false, [this]() {
        if (callbacks_.onOpenConfigIni) callbacks_.onOpenConfigIni();
    });
    widgets_.drawButton(rt_.Get(), D2D1::RectF(x + 208.0f, cy + 8.0f, x + 390.0f, cy + 40.0f), 404, L"GitHub Releases Page", false, [this]() {
        ShellExecuteW(nullptr, L"open", L"https://github.com/R0ll1ngSt0ne/fastsnip/releases", nullptr, nullptr, SW_SHOWNORMAL);
    });
}

void SettingsWindow::renderToast() {
    if (toastText_.empty() || GetTickCount() > toastExpireTick_) return;
    auto fmt = d2d_.createTextFormat(12.5f, true);
    if (!fmt) return;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(d2d_.dwriteFactory()->CreateTextLayout(toastText_.c_str(), static_cast<UINT32>(toastText_.size()), fmt.Get(), 480.0f, 30.0f, &layout))) return;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);

    const float w = m.width + 26.0f;
    const float h = 30.0f;
    const float x = static_cast<float>(clientW_) - w - 20.0f;
    const float y = static_cast<float>(clientH_) - h - 16.0f;
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), 7.0f, 7.0f);

    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.06f, 0.15f, 0.11f, 0.95f), &bg);
    rt_->CreateSolidColorBrush(EditorPalette::kSuccess, &border);
    rt_->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt_->FillRoundedRectangle(rr, bg.Get());
    rt_->DrawRoundedRectangle(rr, border.Get(), 1.5f);
    rt_->DrawTextLayout(D2D1::Point2F(x + 13.0f, y + 6.0f), layout.Get(), fg.Get());
}

LRESULT CALLBACK SettingsWindow::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handleMessage(msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsWindow::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CLOSE:
            hide();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = kMinWindowW;
            mmi->ptMinTrackSize.y = kMinWindowH;
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            clientW_ = std::max(1, static_cast<int>(LOWORD(lParam)));
            clientH_ = std::max(1, static_cast<int>(HIWORD(lParam)));
            if (rt_) rt_->Resize(D2D1::SizeU(static_cast<UINT32>(clientW_), static_cast<UINT32>(clientH_)));
            render();
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            render();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_TIMER:
            if (wParam == kTimerSettingsToast) {
                KillTimer(hwnd_, kTimerSettingsToast);
                toastText_.clear();
                render();
            }
            return 0;
        case WM_MOUSEMOVE: {
            const float mx = static_cast<float>(GET_X_LPARAM(lParam));
            const float my = static_cast<float>(GET_Y_LPARAM(lParam));
            int hit = -1;
            for (const auto& item : hits_) {
                if (mx >= item.rect.left && mx <= item.rect.right && my >= item.rect.top && my <= item.rect.bottom) {
                    hit = item.id;
                    break;
                }
            }
            if (hit != hoveredHitId_) {
                hoveredHitId_ = hit;
                render();
            }
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hoveredHitId_ != -1) {
                hoveredHitId_ = -1;
                render();
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, hoveredHitId_ >= 0 ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
        case WM_LBUTTONUP: {
            const float mx = static_cast<float>(GET_X_LPARAM(lParam));
            const float my = static_cast<float>(GET_Y_LPARAM(lParam));
            for (const auto& item : hits_) {
                if (mx >= item.rect.left && mx <= item.rect.right && my >= item.rect.top && my <= item.rect.bottom) {
                    if (item.onClick) item.onClick();
                    break;
                }
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                hide();
                return 0;
            }
            return 0;
        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

} // namespace fastsnip
