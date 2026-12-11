#include "ui/BurstHudWindow.h"

#include <cmath>
#include <iomanip>
#include <sstream>
#include <windowsx.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
constexpr wchar_t kHudClassName[] = L"FastSnipBurstHudClass";
constexpr int kHudW = 540;
constexpr int kHudH = 44;
} // namespace

BurstHudWindow::BurstHudWindow(HINSTANCE hInstance, D2DContext& d2d)
    : hInstance_(hInstance), d2d_(d2d) {}

BurstHudWindow::~BurstHudWindow() {
    destroy();
}

bool BurstHudWindow::create() {
    if (hwnd_) return true;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kHudClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kHudClassName,
        L"FastSnip Capture HUD",
        WS_POPUP,
        0,
        0,
        kHudW,
        kHudH,
        nullptr,
        nullptr,
        hInstance_,
        this);
    if (!hwnd_) return false;

    // Exclude our HUD from all DXGI / GDI screen captures!
    SetWindowDisplayAffinity(hwnd_, WDA_EXCLUDEFROMCAPTURE);

    // Apply subtle rounded region
    HRGN rgn = CreateRoundRectRgn(0, 0, kHudW + 1, kHudH + 1, 18, 18);
    SetWindowRgn(hwnd_, rgn, TRUE);

    ensureRenderTarget();
    return true;
}

void BurstHudWindow::destroy() {
    rt_.Reset();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

void BurstHudWindow::setCallbacks(std::function<void()> onFinish, std::function<void()> onCancel) {
    onFinish_ = std::move(onFinish);
    onCancel_ = std::move(onCancel);
}

void BurstHudWindow::positionTopCenter() {
    const int primaryW = GetSystemMetrics(SM_CXSCREEN);
    const int x = (primaryW - kHudW) / 2;
    const int y = 14;
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, kHudW, kHudH, SWP_NOACTIVATE);
}

void BurstHudWindow::showBurst(int frameCount, int maxFrames, int fps, double elapsedSec, bool usingDxgi) {
    if (!hwnd_) return;
    mode_ = HudMode::BurstRecording;

    std::wostringstream oss;
    oss << L"REC  " << frameCount << L"/" << maxFrames << L"  •  " << fps << L" FPS";
    oss << L"  •  " << std::fixed << std::setprecision(1) << elapsedSec << L"s";
    if (usingDxgi) oss << L"  (DXGI)";
    statusText_ = oss.str();
    hintText_ = L"Shift+PrtSc / Enter: Crop";

    if (!IsWindowVisible(hwnd_)) {
        positionTopCenter();
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void BurstHudWindow::showMultiTap(int frameCount) {
    if (!hwnd_) return;
    mode_ = HudMode::MultiTap;

    std::wostringstream oss;
    oss << L"TAP  " << frameCount << (frameCount == 1 ? L" frame" : L" frames");
    statusText_ = oss.str();
    hintText_ = L"Ctrl+PrtSc: +Frame  •  Enter: Crop All";

    if (!IsWindowVisible(hwnd_)) {
        positionTopCenter();
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void BurstHudWindow::hide() {
    mode_ = HudMode::Hidden;
    hoverBtn_ = 0;
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
}

void BurstHudWindow::ensureRenderTarget() {
    if (rt_ || !hwnd_ || !d2d_.d2dFactory()) return;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f);
    D2D1_HWND_RENDER_TARGET_PROPERTIES hprops =
        D2D1::HwndRenderTargetProperties(hwnd_, D2D1::SizeU(kHudW, kHudH));
    d2d_.d2dFactory()->CreateHwndRenderTarget(props, hprops, &rt_);
}

void BurstHudWindow::render() {
    ensureRenderTarget();
    if (!rt_) return;

    rt_->BeginDraw();
    rt_->Clear(D2D1::ColorF(0.08f, 0.10f, 0.14f, 1.0f));

    ComPtr<ID2D1SolidColorBrush> borderBrush, dotBrush, textBrush, subBrush, btnBg, btnHover, cancelBg;
    rt_->CreateSolidColorBrush(
        mode_ == HudMode::BurstRecording ? D2D1::ColorF(0.95f, 0.28f, 0.28f, 0.85f)
                                         : D2D1::ColorF(0.20f, 0.76f, 0.98f, 0.85f),
        &borderBrush);
    rt_->CreateSolidColorBrush(
        mode_ == HudMode::BurstRecording ? D2D1::ColorF(1.0f, 0.24f, 0.24f, 1.0f)
                                         : D2D1::ColorF(0.22f, 0.82f, 1.0f, 1.0f),
        &dotBrush);
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.96f, 0.97f, 1.0f, 1.0f), &textBrush);
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.68f, 0.73f, 0.82f, 1.0f), &subBrush);
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.16f, 0.52f, 0.92f, 1.0f), &btnBg);
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.24f, 0.62f, 1.0f, 1.0f), &btnHover);
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.20f, 0.22f, 0.28f, 1.0f), &cancelBg);

    rt_->DrawRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(1.0f, 1.0f, kHudW - 1.0f, kHudH - 1.0f), 9.0f, 9.0f),
        borderBrush.Get(),
        1.5f);

    // Status indicator dot
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(20.0f, kHudH * 0.5f), 5.5f, 5.5f), dotBrush.Get());

    auto titleFmt = d2d_.createTextFormat(13.0f, true);
    auto hintFmt = d2d_.createTextFormat(11.0f, false);
    if (titleFmt) {
        titleFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt_->DrawTextW(
            statusText_.c_str(),
            static_cast<UINT32>(statusText_.size()),
            titleFmt.Get(),
            D2D1::RectF(34.0f, 2.0f, 358.0f, 23.0f),
            textBrush.Get());
    }
    if (hintFmt) {
        hintFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt_->DrawTextW(
            hintText_.c_str(),
            static_cast<UINT32>(hintText_.size()),
            hintFmt.Get(),
            D2D1::RectF(34.0f, 22.0f, 358.0f, 41.0f),
            subBrush.Get());
    }

    finishBtnRect_ = D2D1::RectF(366.0f, 8.0f, 464.0f, kHudH - 8.0f);
    cancelBtnRect_ = D2D1::RectF(472.0f, 8.0f, kHudW - 10.0f, kHudH - 8.0f);

    rt_->FillRoundedRectangle(D2D1::RoundedRect(finishBtnRect_, 6.0f, 6.0f), hoverBtn_ == 1 ? btnHover.Get() : btnBg.Get());
    rt_->FillRoundedRectangle(D2D1::RoundedRect(cancelBtnRect_, 6.0f, 6.0f), hoverBtn_ == 2 ? borderBrush.Get() : cancelBg.Get());

    auto btnFmt = d2d_.createTextFormat(12.0f, true);
    if (btnFmt) {
        btnFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        btnFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const wchar_t* finishLbl = L"Crop All";
        const wchar_t* cancelLbl = L"Cancel";
        rt_->DrawTextW(finishLbl, 8, btnFmt.Get(), finishBtnRect_, textBrush.Get());
        rt_->DrawTextW(cancelLbl, 6, btnFmt.Get(), cancelBtnRect_, textBrush.Get());
    }

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        rt_.Reset();
    }
}

LRESULT CALLBACK BurstHudWindow::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    BurstHudWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<BurstHudWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<BurstHudWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handleMessage(msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT BurstHudWindow::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            render();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            const float x = static_cast<float>(GET_X_LPARAM(lParam));
            const float y = static_cast<float>(GET_Y_LPARAM(lParam));
            int hit = 0;
            if (x >= finishBtnRect_.left && x <= finishBtnRect_.right && y >= finishBtnRect_.top && y <= finishBtnRect_.bottom) {
                hit = 1;
            } else if (x >= cancelBtnRect_.left && x <= cancelBtnRect_.right && y >= cancelBtnRect_.top && y <= cancelBtnRect_.bottom) {
                hit = 2;
            }
            if (hit != hoverBtn_) {
                hoverBtn_ = hit;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hoverBtn_ != 0) {
                hoverBtn_ = 0;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP: {
            const float x = static_cast<float>(GET_X_LPARAM(lParam));
            const float y = static_cast<float>(GET_Y_LPARAM(lParam));
            if (x >= finishBtnRect_.left && x <= finishBtnRect_.right && y >= finishBtnRect_.top && y <= finishBtnRect_.bottom) {
                if (onFinish_) onFinish_();
            } else if (x >= cancelBtnRect_.left && x <= cancelBtnRect_.right && y >= cancelBtnRect_.top && y <= cancelBtnRect_.bottom) {
                if (onCancel_) onCancel_();
            }
            return 0;
        }
        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

} // namespace fastsnip
