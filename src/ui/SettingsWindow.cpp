#include "ui/SettingsWindow.h"

#include "ui/EditorTheme.h"

#include <algorithm>
#include <windows.h>
#include <dwmapi.h>
#include <windowsx.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
constexpr wchar_t kSettingsClassName[] = L"FastSnipSettingsClass";
constexpr UINT_PTR kTimerSettingsToast = 401;
} // namespace

SettingsWindow::SettingsWindow(HINSTANCE hInstance, D2DContext& d2d)
    : hInstance_(hInstance), d2d_(d2d), widgets_(d2d), pageRenderer_(d2d, widgets_) {}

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
        900,
        710,
        nullptr,
        nullptr,
        hInstance_,
        this);
    if (!hwnd_) return false;

    EditorPalette::applyWindowTitleBarTheme(hwnd_);
    ensureRenderTarget();
    return true;
}

void SettingsWindow::applyTheme() {
    if (!hwnd_) return;
    EditorPalette::applyWindowTitleBarTheme(hwnd_);
    if (isVisible()) render();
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
    SettingsCategory initialCategory,
    bool isElevated,
    bool viewerRegistered,
    bool pdfReaderRegistered) {
    if (!hwnd_) return;

    config_ = config;
    autoStartEnabled_ = autoStartEnabled;
    fsnipAssociated_ = fsnipAssociated;
    viewerRegistered_ = viewerRegistered;
    pdfReaderRegistered_ = pdfReaderRegistered;
    isElevated_ = isElevated;
    appVersion_ = appVersion;
    availableUpdateVersion_ = availableUpdateVersion;
    activeCategory_ = initialCategory;
    scrollY_ = 0.0f;
    refreshFolderStats();

    if (!IsWindowVisible(hwnd_)) {
        POINT pt{};
        GetCursorPos(&pt);
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        const int workW = mi.rcWork.right - mi.rcWork.left;
        const int workH = mi.rcWork.bottom - mi.rcWork.top;
        const int w = std::min(900, workW - 40);
        const int h = std::min(710, workH - 40);
        SetWindowPos(hwnd_, nullptr, mi.rcWork.left + (workW - w) / 2, mi.rcWork.top + (workH - h) / 2, w, h, SWP_NOZORDER);
    }

    EditorPalette::applyWindowTitleBarTheme(hwnd_);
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
    const std::wstring& statusBanner,
    bool isElevated,
    bool viewerRegistered,
    bool pdfReaderRegistered) {
    config_ = config;
    autoStartEnabled_ = autoStartEnabled;
    fsnipAssociated_ = fsnipAssociated;
    viewerRegistered_ = viewerRegistered;
    pdfReaderRegistered_ = pdfReaderRegistered;
    isElevated_ = isElevated;
    availableUpdateVersion_ = availableUpdateVersion;
    refreshFolderStats();
    if (!statusBanner.empty()) {
        showToast(statusBanner);
    } else if (isVisible()) {
        render();
    }
}

void SettingsWindow::setStateForPreview(
    const AppConfig& config,
    bool autoStartEnabled,
    bool fsnipAssociated,
    const std::wstring& appVersion,
    const std::wstring& availableUpdateVersion,
    SettingsCategory category,
    const FolderUsageStats& stats,
    bool isElevated) {
    config_ = config;
    autoStartEnabled_ = autoStartEnabled;
    fsnipAssociated_ = fsnipAssociated;
    isElevated_ = isElevated;
    appVersion_ = appVersion;
    availableUpdateVersion_ = availableUpdateVersion;
    activeCategory_ = category;
    folderStats_ = stats;
    scrollY_ = 0.0f;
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

SettingsPageContext SettingsWindow::buildPageContext() {
    SettingsPageContext ctx;
    ctx.ownerHwnd = hwnd_;
    ctx.config = &config_;
    ctx.autoStartEnabled = &autoStartEnabled_;
    ctx.fsnipAssociated = &fsnipAssociated_;
    ctx.viewerRegistered = &viewerRegistered_;
    ctx.pdfReaderRegistered = &pdfReaderRegistered_;
    ctx.isElevated = isElevated_;
    ctx.appVersion = &appVersion_;
    ctx.availableUpdateVersion = &availableUpdateVersion_;
    ctx.folderStats = &folderStats_;
    ctx.callbacks = &callbacks_;
    ctx.commitConfigChange = [this](const std::wstring& msg) { commitConfigChange(msg); };
    ctx.showToast = [this](const std::wstring& msg) { showToast(msg); };
    ctx.refreshFolderStats = [this]() { refreshFolderStats(); };
    return ctx;
}

void SettingsWindow::render() {
    ensureRenderTarget();
    if (!rt_) return;

    rt_->BeginDraw();
    renderToTarget(rt_.Get(), clientW_, clientH_, hwnd_ && IsZoomed(hwnd_) != FALSE);
    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        rt_.Reset();
    }
}

void SettingsWindow::renderToTarget(ID2D1RenderTarget* rt, int width, int height, bool isMaximized) {
    if (!rt) return;
    const float fw = static_cast<float>(std::max(1, width));
    const float fh = static_cast<float>(std::max(1, height));

    widgets_.beginLayout(hits_, hoveredHitId_);
    rt->Clear(EditorPalette::current().windowBg);

    renderSidebar(rt, fh);
    renderActivePage(rt, fw, fh);
    renderResizeGrip(rt, fw, fh, isMaximized);
    renderToast(rt, fw, fh);
}

void SettingsWindow::renderSidebar(ID2D1RenderTarget* rt, float h) {
    constexpr float kSidePadX = 12.0f;
    constexpr float kTextRailX = 24.0f;

    const auto& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> sideBg, border, subtleLine, text, muted, hoverBg, activeBg, accent;
    rt->CreateSolidColorBrush(pal.barBg, &sideBg);
    rt->CreateSolidColorBrush(pal.border, &border);
    rt->CreateSolidColorBrush(pal.subtleLine, &subtleLine);
    rt->CreateSolidColorBrush(pal.text, &text);
    rt->CreateSolidColorBrush(pal.mutedText, &muted);
    rt->CreateSolidColorBrush(pal.btnHover, &hoverBg);
    rt->CreateSolidColorBrush(pal.sidebarActiveBg, &activeBg);
    rt->CreateSolidColorBrush(pal.accent, &accent);

    rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, kSidebarW, h), sideBg.Get());
    rt->DrawLine(D2D1::Point2F(kSidebarW, 0.0f), D2D1::Point2F(kSidebarW, h), border.Get(), 1.0f);

    if (auto titleFmt = d2d_.createTextFormat(17.0f, true)) {
        rt->DrawTextW(L"FastSnip", 8, titleFmt.Get(), D2D1::RectF(kTextRailX, 18.0f, kSidebarW - kSidePadX, 40.0f), text.Get());
    }
    if (auto verFmt = d2d_.createTextFormat(11.5f, false, L"Consolas")) {
        const std::wstring v = L"v" + appVersion_ + (isElevated_ ? L"  •  Admin" : L"  •  Settings");
        rt->DrawTextW(v.c_str(), static_cast<UINT32>(v.size()), verFmt.Get(),
                      D2D1::RectF(kTextRailX, 41.0f, kSidebarW - kSidePadX, 57.0f), muted.Get());
    }
    rt->DrawLine(D2D1::Point2F(kSidePadX, 70.0f), D2D1::Point2F(kSidebarW - kSidePadX, 70.0f), subtleLine.Get(), 1.0f);

    struct NavItem {
        SettingsCategory cat;
        const wchar_t* label;
    };
    const NavItem navs[] = {
        {SettingsCategory::GeneralCapture, L"General & Capture"},
        {SettingsCategory::Toolbar, L"Toolbar Icons"},
        {SettingsCategory::AutoSaveQueue, L"Auto-Save Queue"},
        {SettingsCategory::RetentionCleanup, L"Retention & Cleanup"},
        {SettingsCategory::UpdatesAbout, L"Updates & About"},
    };

    auto navFmt = d2d_.createTextFormat(13.0f, true);
    if (navFmt) navFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    float y = 82.0f;
    for (int i = 0; i < 5; ++i) {
        const int hitId = 10 + i;
        const D2D1_RECT_F r = D2D1::RectF(kSidePadX, y, kSidebarW - kSidePadX, y + 38.0f);
        const bool isActive = (activeCategory_ == navs[i].cat);
        const bool isHov = (hoveredHitId_ == hitId);

        if (isActive) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(r, 7.0f, 7.0f), activeBg.Get());
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left, r.top + 8.0f, r.left + 3.5f, r.bottom - 8.0f), 2.0f, 2.0f), accent.Get());
        } else if (isHov) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(r, 7.0f, 7.0f), hoverBg.Get());
        }

        if (navFmt) {
            rt->DrawTextW(
                navs[i].label,
                static_cast<UINT32>(wcslen(navs[i].label)),
                navFmt.Get(),
                D2D1::RectF(kTextRailX, r.top, r.right - 10.0f, r.bottom),
                isActive ? text.Get() : muted.Get());
        }

        const SettingsCategory targetCat = navs[i].cat;
        hits_.push_back({r, hitId, [this, targetCat]() {
            activeCategory_ = targetCat;
            scrollY_ = 0.0f;
            if (targetCat == SettingsCategory::RetentionCleanup) refreshFolderStats();
            render();
        }});
        y += 44.0f;
    }

    widgets_.drawButton(rt, D2D1::RectF(kSidePadX, h - 86.0f, kSidebarW - kSidePadX, h - 54.0f), 20, L"Reset Defaults", false, [this]() {
        if (callbacks_.onResetDefaults) callbacks_.onResetDefaults();
    });
    widgets_.drawButton(rt, D2D1::RectF(kSidePadX, h - 46.0f, kSidebarW - kSidePadX, h - 14.0f), 21, L"Close (Esc)", true, [this]() {
        hide();
    });
}

void SettingsWindow::renderActivePage(ID2D1RenderTarget* rt, float clientW, float clientH) {
    const float x = kSidebarW + 24.0f;
    const float w = std::max(360.0f, clientW - kSidebarW - 48.0f);
    const SettingsPageContext ctx = buildPageContext();

    pageRenderer_.renderPageHeader(rt, activeCategory_, x, 18.0f, w);

    const float viewTop = kHeaderAreaH;
    const float viewBottom = std::max(viewTop + 40.0f, clientH - 12.0f);
    const float viewH = viewBottom - viewTop;

    const float contentH = pageRenderer_.renderCategoryCards(nullptr, activeCategory_, x, 0.0f, w, ctx);
    maxScrollY_ = std::max(0.0f, contentH - viewH + 4.0f);
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScrollY_);

    const size_t hitStartIdx = hits_.size();
    const D2D1_RECT_F clipRect = D2D1::RectF(kSidebarW + 1.0f, viewTop, clientW, viewBottom);
    rt->PushAxisAlignedClip(clipRect, D2D1_ANTIALIAS_MODE_ALIASED);
    pageRenderer_.renderCategoryCards(rt, activeCategory_, x, viewTop + 4.0f - scrollY_, w, ctx);
    rt->PopAxisAlignedClip();

    for (size_t i = hitStartIdx; i < hits_.size(); ++i) {
        auto& r = hits_[i].rect;
        if (r.bottom <= viewTop || r.top >= viewBottom) {
            r = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
        } else {
            r.top = std::max(r.top, viewTop);
            r.bottom = std::min(r.bottom, viewBottom);
        }
    }

    if (maxScrollY_ > 1.0f && contentH > 1.0f) {
        const float trackH = viewH - 12.0f;
        const float thumbH = std::max(30.0f, trackH * (viewH / contentH));
        const float frac = scrollY_ / maxScrollY_;
        const float thumbY = viewTop + 6.0f + frac * (trackH - thumbH);
        ComPtr<ID2D1SolidColorBrush> sbBrush;
        rt->CreateSolidColorBrush(EditorPalette::current().scrollbarThumb, &sbBrush);
        rt->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(clientW - 8.0f, thumbY, clientW - 3.5f, thumbY + thumbH), 2.25f, 2.25f),
            sbBrush.Get());
    }
}

void SettingsWindow::renderResizeGrip(ID2D1RenderTarget* rt, float clientW, float clientH, bool isMaximized) const {
    if (!rt || isMaximized) return;
    const auto& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> lightGrip, darkGrip;
    rt->CreateSolidColorBrush(pal.gripLight, &lightGrip);
    rt->CreateSolidColorBrush(pal.gripDark, &darkGrip);

    const float rx = clientW - 4.0f;
    const float by = clientH - 4.0f;
    const float offsets[] = {4.0f, 8.0f, 12.0f};
    for (float off : offsets) {
        rt->DrawLine(D2D1::Point2F(rx - off + 1.0f, by + 1.0f), D2D1::Point2F(rx + 1.0f, by - off + 1.0f), darkGrip.Get(), 1.4f);
        rt->DrawLine(D2D1::Point2F(rx - off, by), D2D1::Point2F(rx, by - off), lightGrip.Get(), 1.4f);
    }
}

void SettingsWindow::renderToast(ID2D1RenderTarget* rt, float clientW, float clientH) const {
    if (!rt || toastText_.empty() || GetTickCount() > toastExpireTick_) return;
    auto fmt = d2d_.createTextFormat(12.5f, true);
    if (!fmt) return;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(d2d_.dwriteFactory()->CreateTextLayout(toastText_.c_str(), static_cast<UINT32>(toastText_.size()), fmt.Get(), 480.0f, 30.0f, &layout))) return;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);

    const float w = m.width + 26.0f;
    const float h = 30.0f;
    const float x = clientW - w - 20.0f;
    const float y = clientH - h - 18.0f;
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), 7.0f, 7.0f);

    const auto& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(pal.toastBg, &bg);
    rt->CreateSolidColorBrush(pal.success, &border);
    rt->CreateSolidColorBrush(pal.toastText, &fg);
    rt->FillRoundedRectangle(rr, bg.Get());
    rt->DrawRoundedRectangle(rr, border.Get(), 1.5f);
    rt->DrawTextLayout(D2D1::Point2F(x + 13.0f, y + 6.0f), layout.Get(), fg.Get());
}

bool SettingsWindow::dispatchClickAt(float mx, float my) {
    std::function<void()> action;
    for (const auto& item : hits_) {
        if (mx >= item.rect.left && mx <= item.rect.right && my >= item.rect.top && my <= item.rect.bottom) {
            action = item.onClick;
            break;
        }
    }
    if (!action) return false;
    action();
    return true;
}

std::optional<D2D1_RECT_F> SettingsWindow::hitRectForId(int hitId) const noexcept {
    for (const auto& item : hits_) {
        if (item.id == hitId) return item.rect;
    }
    return std::nullopt;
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
        case WM_SETTINGCHANGE:
            if (lParam != 0 && _wcsicmp(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0) {
                if (EditorPalette::refreshFromSystem()) {
                    applyTheme();
                }
            }
            return 0;
        case WM_CLOSE: hide(); return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = kMinWindowW;
            mmi->ptMinTrackSize.y = kMinWindowH;
            return 0;
        }
        case WM_NCHITTEST: {
            const LRESULT baseHit = DefWindowProcW(hwnd_, msg, wParam, lParam);
            if (baseHit == HTCLIENT && !IsZoomed(hwnd_)) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd_, &pt);
                if (pt.x >= clientW_ - 18 && pt.y >= clientH_ - 18) return HTBOTTOMRIGHT;
            }
            return baseHit;
        }
        case WM_ERASEBKGND: return 1;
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
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (maxScrollY_ > 0.0f) {
                scrollY_ = std::clamp(scrollY_ - static_cast<float>(delta) * 0.45f, 0.0f, maxScrollY_);
                render();
            }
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
            dispatchClickAt(mx, my);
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
