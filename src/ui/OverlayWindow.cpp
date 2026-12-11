#include "ui/OverlayWindow.h"

#include "capture/ICaptureBackend.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <windowsx.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
constexpr wchar_t kOverlayClassName[] = L"FastSnipOverlayClass";
constexpr UINT_PTR kOverlayPlayTimerId = 101;
} // namespace

OverlayWindow::OverlayWindow(HINSTANCE hInstance, D2DContext& d2d)
    : hInstance_(hInstance), d2d_(d2d), hudRenderer_(d2d) {}

OverlayWindow::~OverlayWindow() {
    destroy();
}

bool OverlayWindow::create() {
    if (hwnd_) return true;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    wc.lpszClassName = kOverlayClassName;
    RegisterClassExW(&wc);

    const PixelRect vr = queryVirtualDesktopBounds();
    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kOverlayClassName,
        L"FastSnip Region Selector",
        WS_POPUP,
        vr.x,
        vr.y,
        std::max(1, vr.width),
        std::max(1, vr.height),
        nullptr,
        nullptr,
        hInstance_,
        this);
    if (!hwnd_) return false;

    ensureRenderTarget(vr.width, vr.height);
    return true;
}

void OverlayWindow::destroy() {
    KillTimer(hwnd_, kOverlayPlayTimerId);
    frameBitmap_.Reset();
    onionBitmap_.Reset();
    rt_.Reset();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

void OverlayWindow::ensureRenderTarget(int w, int h) {
    if (!hwnd_ || !d2d_.d2dFactory() || w <= 0 || h <= 0) return;

    if (rt_ && rtW_ == w && rtH_ == h) return;

    frameBitmap_.Reset();
    onionBitmap_.Reset();
    if (rt_) {
        if (SUCCEEDED(rt_->Resize(D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h))))) {
            rtW_ = w;
            rtH_ = h;
            return;
        }
        rt_.Reset();
    }

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
        96.0f,
        96.0f);
    D2D1_HWND_RENDER_TARGET_PROPERTIES hprops = D2D1::HwndRenderTargetProperties(
        hwnd_,
        D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h)),
        D2D1_PRESENT_OPTIONS_IMMEDIATELY);
    if (SUCCEEDED(d2d_.d2dFactory()->CreateHwndRenderTarget(props, hprops, &rt_))) {
        rtW_ = w;
        rtH_ = h;
    }
}

void OverlayWindow::uploadActiveFrame() {
    if (!rt_ || session_.frames.empty() || currentFrameIdx_ >= session_.frames.size()) return;
    const auto& fb = session_.frames[currentFrameIdx_];
    if (!fb.isValid()) return;

    if (frameBitmap_) {
        const auto sz = frameBitmap_->GetPixelSize();
        if (sz.width == static_cast<UINT32>(fb.width) && sz.height == static_cast<UINT32>(fb.height)) {
            const D2D1_RECT_U dstRect = D2D1::RectU(0, 0, sz.width, sz.height);
            frameBitmap_->CopyFromMemory(&dstRect, fb.pixels.data(), static_cast<UINT32>(fb.stride));
            return;
        }
        frameBitmap_.Reset();
    }

    const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    rt_->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(fb.width), static_cast<UINT32>(fb.height)),
        fb.pixels.data(),
        static_cast<UINT32>(fb.stride),
        bmpProps,
        &frameBitmap_);
}

void OverlayWindow::uploadOnionBaseFrame() {
    onionBitmap_.Reset();
    if (!rt_ || session_.frames.size() <= 1) return;
    const auto& fb = session_.frames[0];
    if (!fb.isValid()) return;
    const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    rt_->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(fb.width), static_cast<UINT32>(fb.height)),
        fb.pixels.data(),
        static_cast<UINT32>(fb.stride),
        bmpProps,
        &onionBitmap_);
}

void OverlayWindow::beginSelection(CaptureSession session, std::function<void(SelectionResult)> onComplete) {
    if (session.empty() || !hwnd_) {
        if (onComplete) onComplete({true, false, {}, {}});
        return;
    }

    session_ = std::move(session);
    onComplete_ = std::move(onComplete);
    currentFrameIdx_ = 0;
    playing_ = false;
    onionSkin_ = false;
    hasSelection_ = false;
    fineTuneMode_ = false;
    dragMode_ = DragMode::None;
    selection_ = {};
    active_ = true;

    const PixelRect vr = session_.virtualDesktop;
    SetWindowPos(hwnd_, HWND_TOPMOST, vr.x, vr.y, vr.width, vr.height, SWP_NOACTIVATE);
    ensureRenderTarget(vr.width, vr.height);
    uploadActiveFrame();
    if (session_.frames.size() > 1) {
        uploadOnionBaseFrame();
    } else {
        onionBitmap_.Reset();
    }

    POINT pt{};
    GetCursorPos(&pt);
    cursorX_ = pt.x - vr.x;
    cursorY_ = pt.y - vr.y;

    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    // Immediate synchronous draw for zero-flash instant response!
    render();
}

void OverlayWindow::cancel() {
    if (!active_) return;
    active_ = false;
    playing_ = false;
    KillTimer(hwnd_, kOverlayPlayTimerId);
    ReleaseCapture();
    ShowWindow(hwnd_, SW_HIDE);

    auto cb = std::move(onComplete_);
    session_ = {};
    if (cb) {
        cb({true, false, {}, {}});
    }
}

void OverlayWindow::completeSelection(bool openEditor) {
    if (!active_) return;
    PixelRect crop = selection_.clampedTo(session_.virtualDesktop.width, session_.virtualDesktop.height);
    if (crop.width < 4 || crop.height < 4) {
        cancel();
        return;
    }

    active_ = false;
    playing_ = false;
    KillTimer(hwnd_, kOverlayPlayTimerId);
    ReleaseCapture();
    ShowWindow(hwnd_, SW_HIDE);

    SelectionResult res;
    res.cancelled = false;
    res.openEditor = openEditor;
    res.cropRect = crop;
    res.session = std::move(session_);
    session_ = {};

    auto cb = std::move(onComplete_);
    if (cb) cb(std::move(res));
}

void OverlayWindow::selectMonitorAt(int localX, int localY) {
    const int absX = session_.virtualDesktop.x + localX;
    const int absY = session_.virtualDesktop.y + localY;
    for (const auto& m : session_.monitors) {
        if (absX >= m.bounds.x && absX < m.bounds.right() && absY >= m.bounds.y && absY < m.bounds.bottom()) {
            selection_ = {
                m.bounds.x - session_.virtualDesktop.x,
                m.bounds.y - session_.virtualDesktop.y,
                m.bounds.width,
                m.bounds.height,
            };
            hasSelection_ = true;
            return;
        }
    }
    selection_ = {0, 0, session_.virtualDesktop.width, session_.virtualDesktop.height};
    hasSelection_ = true;
}

void OverlayWindow::stepFrame(int delta) {
    if (session_.frames.size() <= 1) return;
    const int n = static_cast<int>(session_.frames.size());
    int next = (static_cast<int>(currentFrameIdx_) + delta) % n;
    if (next < 0) next += n;
    currentFrameIdx_ = static_cast<size_t>(next);
    uploadActiveFrame();
    render();
}

void OverlayWindow::updatePlaybackTimer() {
    if (playing_ && session_.frames.size() > 1) {
        const UINT ms = static_cast<UINT>(std::clamp(1000 / std::max(1, session_.targetFps), 16, 500));
        SetTimer(hwnd_, kOverlayPlayTimerId, ms, nullptr);
    } else {
        KillTimer(hwnd_, kOverlayPlayTimerId);
    }
}

OverlayWindow::DragMode OverlayWindow::hitTestHandle(int mx, int my) const noexcept {
    if (!hasSelection_ || selection_.isEmpty()) return DragMode::None;
    constexpr int kTol = 9;
    const int l = selection_.x;
    const int t = selection_.y;
    const int r = selection_.right();
    const int b = selection_.bottom();
    const bool nearL = std::abs(mx - l) <= kTol;
    const bool nearR = std::abs(mx - r) <= kTol;
    const bool nearT = std::abs(my - t) <= kTol;
    const bool nearB = std::abs(my - b) <= kTol;

    if (nearL && nearT) return DragMode::ResizeTL;
    if (nearR && nearT) return DragMode::ResizeTR;
    if (nearR && nearB) return DragMode::ResizeBR;
    if (nearL && nearB) return DragMode::ResizeBL;
    if (nearT && mx > l && mx < r) return DragMode::ResizeT;
    if (nearB && mx > l && mx < r) return DragMode::ResizeB;
    if (nearL && my > t && my < b) return DragMode::ResizeL;
    if (nearR && my > t && my < b) return DragMode::ResizeR;
    if (mx > l && mx < r && my > t && my < b) return DragMode::Moving;
    return DragMode::None;
}

void OverlayWindow::render() {
    if (!rt_ || !frameBitmap_) return;

    const float w = static_cast<float>(rtW_);
    const float h = static_cast<float>(rtH_);

    rt_->BeginDraw();
    rt_->DrawBitmap(frameBitmap_.Get(), D2D1::RectF(0.0f, 0.0f, w, h));

    if (onionSkin_ && onionBitmap_ && currentFrameIdx_ > 0) {
        rt_->DrawBitmap(onionBitmap_.Get(), D2D1::RectF(0.0f, 0.0f, w, h), 0.40f);
    }

    ComPtr<ID2D1SolidColorBrush> dimBrush, accentBrush, whiteBrush, shadowBrush, pillBg;
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.02f, 0.03f, 0.06f, 0.46f), &dimBrush);
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.18f, 0.78f, 1.0f, 1.0f), &accentBrush);
    rt_->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.96f), &whiteBrush);
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.85f), &shadowBrush);
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.07f, 0.09f, 0.13f, 0.90f), &pillBg);

    if (hasSelection_ && !selection_.isEmpty()) {
        const float l = static_cast<float>(selection_.x);
        const float t = static_cast<float>(selection_.y);
        const float r = static_cast<float>(selection_.right());
        const float b = static_cast<float>(selection_.bottom());

        // Dim the 4 bands outside selection so selected area stays 100% crisp and unaltered
        rt_->FillRectangle(D2D1::RectF(0.0f, 0.0f, w, t), dimBrush.Get());
        rt_->FillRectangle(D2D1::RectF(0.0f, b, w, h), dimBrush.Get());
        rt_->FillRectangle(D2D1::RectF(0.0f, t, l, b), dimBrush.Get());
        rt_->FillRectangle(D2D1::RectF(r, t, w, b), dimBrush.Get());

        // Crisp 2-tone border
        rt_->DrawRectangle(D2D1::RectF(l - 1.5f, t - 1.5f, r + 1.5f, b + 1.5f), shadowBrush.Get(), 1.0f);
        rt_->DrawRectangle(D2D1::RectF(l - 0.5f, t - 0.5f, r + 0.5f, b + 0.5f), accentBrush.Get(), 1.5f);

        // Handles in fine-tune mode
        if (fineTuneMode_) {
            const float hs = 4.0f;
            const D2D1_POINT_2F handles[] = {
                {l, t}, {(l + r) * 0.5f, t}, {r, t},
                {r, (t + b) * 0.5f}, {r, b}, {(l + r) * 0.5f, b},
                {l, b}, {l, (t + b) * 0.5f},
            };
            for (const auto& hp : handles) {
                const auto hr = D2D1::RectF(hp.x - hs, hp.y - hs, hp.x + hs, hp.y + hs);
                rt_->FillRectangle(hr, whiteBrush.Get());
                rt_->DrawRectangle(hr, accentBrush.Get(), 1.5f);
            }
        }

        // Dimension badge right above/inside top-left of selection
        std::wostringstream dimOss;
        dimOss << selection_.width << L" × " << selection_.height << L" px";
        if (session_.frames.size() > 1) {
            dimOss << L"  (" << session_.frames.size() << L" frames)";
        }
        if (fineTuneMode_) {
            dimOss << L"  •  Enter: Confirm";
        }
        const std::wstring dimStr = dimOss.str();
        const float badgeW = fineTuneMode_ ? 265.0f : (session_.frames.size() > 1 ? 210.0f : 118.0f);
        const float badgeH = 24.0f;
        const float bx = std::clamp(l, 8.0f, w - badgeW - 8.0f);
        const float by = (t >= badgeH + 8.0f) ? (t - badgeH - 6.0f) : (t + 6.0f);
        const D2D1_ROUNDED_RECT badge = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + badgeW, by + badgeH), 5.0f, 5.0f);
        rt_->FillRoundedRectangle(badge, pillBg.Get());
        rt_->DrawRoundedRectangle(badge, accentBrush.Get(), 1.0f);
        auto fmt = d2d_.createTextFormat(12.0f, true);
        if (fmt) {
            fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rt_->DrawTextW(dimStr.c_str(), static_cast<UINT32>(dimStr.size()), fmt.Get(), badge.rect, whiteBrush.Get());
        }
    } else {
        rt_->FillRectangle(D2D1::RectF(0.0f, 0.0f, w, h), dimBrush.Get());
        // Subtle full-screen crosshair guide lines
        ComPtr<ID2D1SolidColorBrush> guideBrush;
        rt_->CreateSolidColorBrush(D2D1::ColorF(0.18f, 0.78f, 1.0f, 0.35f), &guideBrush);
        rt_->DrawLine(D2D1::Point2F(static_cast<float>(cursorX_) + 0.5f, 0.0f), D2D1::Point2F(static_cast<float>(cursorX_) + 0.5f, h), guideBrush.Get(), 1.0f);
        rt_->DrawLine(D2D1::Point2F(0.0f, static_cast<float>(cursorY_) + 0.5f), D2D1::Point2F(w, static_cast<float>(cursorY_) + 0.5f), guideBrush.Get(), 1.0f);
    }

    if (dragMode_ != DragMode::Moving && currentFrameIdx_ < session_.frames.size()) {
        hudRenderer_.drawMagnifier(
            rt_.Get(),
            frameBitmap_.Get(),
            session_.frames[currentFrameIdx_],
            rtW_,
            rtH_,
            static_cast<float>(cursorX_),
            static_cast<float>(cursorY_));
    }
    if (session_.frames.size() > 1) {
        hudRenderer_.drawMultiFrameBar(rt_.Get(), session_, rtW_, currentFrameIdx_, playing_, onionSkin_);
    } else {
        hudRenderer_.drawHelpPill(rt_.Get(), session_, rtW_);
    }

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        rt_.Reset();
    }
}

LRESULT CALLBACK OverlayWindow::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    OverlayWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<OverlayWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<OverlayWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handleMessage(msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT OverlayWindow::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            if (active_) render();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_TIMER:
            if (wParam == kOverlayPlayTimerId && active_ && playing_) {
                stepFrame(1);
            }
            return 0;
        case WM_MOUSEWHEEL:
            if (active_ && session_.frames.size() > 1) {
                const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                stepFrame(delta > 0 ? -1 : 1);
            }
            return 0;
        case WM_RBUTTONUP:
            if (active_) cancel();
            return 0;
        case WM_LBUTTONDBLCLK:
            if (active_) {
                if (!fineTuneMode_) {
                    selectMonitorAt(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                }
                const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                completeSelection(!ctrl);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            if (!active_) return 0;
            const int mx = GET_X_LPARAM(lParam);
            const int my = GET_Y_LPARAM(lParam);
            cursorX_ = mx;
            cursorY_ = my;
            SetCapture(hwnd_);

            if (fineTuneMode_) {
                dragMode_ = hitTestHandle(mx, my);
                if (dragMode_ == DragMode::None) {
                    dragMode_ = DragMode::Creating;
                    fineTuneMode_ = false;
                    selection_ = {mx, my, 0, 0};
                    hasSelection_ = true;
                }
            } else {
                dragMode_ = DragMode::Creating;
                selection_ = {mx, my, 0, 0};
                hasSelection_ = true;
            }
            dragStartX_ = mx;
            dragStartY_ = my;
            dragOrigSel_ = selection_;
            render();
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!active_) return 0;
            const int mx = GET_X_LPARAM(lParam);
            const int my = GET_Y_LPARAM(lParam);
            cursorX_ = mx;
            cursorY_ = my;

            if (dragMode_ != DragMode::None) {
                const int dx = mx - dragStartX_;
                const int dy = my - dragStartY_;
                const int maxW = session_.virtualDesktop.width;
                const int maxH = session_.virtualDesktop.height;

                if (dragMode_ == DragMode::Creating) {
                    selection_ = PixelRect::fromPoints(dragStartX_, dragStartY_, mx, my).clampedTo(maxW, maxH);
                } else if (dragMode_ == DragMode::Moving) {
                    const int nx = std::clamp(dragOrigSel_.x + dx, 0, std::max(0, maxW - dragOrigSel_.width));
                    const int ny = std::clamp(dragOrigSel_.y + dy, 0, std::max(0, maxH - dragOrigSel_.height));
                    selection_ = {nx, ny, dragOrigSel_.width, dragOrigSel_.height};
                } else {
                    int l = dragOrigSel_.x;
                    int t = dragOrigSel_.y;
                    int r = dragOrigSel_.right();
                    int b = dragOrigSel_.bottom();
                    if (dragMode_ == DragMode::ResizeL || dragMode_ == DragMode::ResizeTL || dragMode_ == DragMode::ResizeBL) l += dx;
                    if (dragMode_ == DragMode::ResizeR || dragMode_ == DragMode::ResizeTR || dragMode_ == DragMode::ResizeBR) r += dx;
                    if (dragMode_ == DragMode::ResizeT || dragMode_ == DragMode::ResizeTL || dragMode_ == DragMode::ResizeTR) t += dy;
                    if (dragMode_ == DragMode::ResizeB || dragMode_ == DragMode::ResizeBL || dragMode_ == DragMode::ResizeBR) b += dy;
                    selection_ = PixelRect::fromPoints(l, t, r, b).clampedTo(maxW, maxH);
                }
            }
            render();
            return 0;
        }
        case WM_LBUTTONUP: {
            if (!active_ || dragMode_ == DragMode::None) return 0;
            ReleaseCapture();
            const DragMode finishedMode = dragMode_;
            dragMode_ = DragMode::None;

            if (selection_.width < 4 || selection_.height < 4) {
                hasSelection_ = false;
                fineTuneMode_ = false;
                render();
                return 0;
            }

            const bool shiftHeld = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            const bool ctrlHeld = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (finishedMode == DragMode::Creating && !shiftHeld) {
                completeSelection(!ctrlHeld);
            } else {
                fineTuneMode_ = true;
                render();
            }
            return 0;
        }
        case WM_KEYDOWN: {
            if (!active_) return 0;
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            switch (wParam) {
                case VK_ESCAPE:
                    cancel();
                    return 0;
                case VK_RETURN:
                    if (hasSelection_ && !selection_.isEmpty()) {
                        completeSelection(!ctrl);
                    }
                    return 0;
                case VK_SPACE:
                    if (session_.frames.size() > 1) {
                        playing_ = !playing_;
                        updatePlaybackTimer();
                        render();
                    }
                    return 0;
                case 'O':
                    if (session_.frames.size() > 1) {
                        onionSkin_ = !onionSkin_;
                        render();
                    }
                    return 0;
                case 'A':
                    selection_ = {0, 0, session_.virtualDesktop.width, session_.virtualDesktop.height};
                    hasSelection_ = true;
                    fineTuneMode_ = true;
                    render();
                    return 0;
                case 'M':
                    selectMonitorAt(cursorX_, cursorY_);
                    fineTuneMode_ = true;
                    render();
                    return 0;
                case VK_LEFT:
                    if (fineTuneMode_ && hasSelection_) {
                        if (shift) selection_.width = std::max(4, selection_.width - 1);
                        else selection_.x = std::max(0, selection_.x - 1);
                        render();
                    } else {
                        stepFrame(-1);
                    }
                    return 0;
                case VK_RIGHT:
                    if (fineTuneMode_ && hasSelection_) {
                        if (shift) selection_.width = std::min(session_.virtualDesktop.width - selection_.x, selection_.width + 1);
                        else selection_.x = std::min(session_.virtualDesktop.width - selection_.width, selection_.x + 1);
                        render();
                    } else {
                        stepFrame(1);
                    }
                    return 0;
                case VK_UP:
                    if (fineTuneMode_ && hasSelection_) {
                        if (shift) selection_.height = std::max(4, selection_.height - 1);
                        else selection_.y = std::max(0, selection_.y - 1);
                        render();
                    }
                    return 0;
                case VK_DOWN:
                    if (fineTuneMode_ && hasSelection_) {
                        if (shift) selection_.height = std::min(session_.virtualDesktop.height - selection_.y, selection_.height + 1);
                        else selection_.y = std::min(session_.virtualDesktop.height - selection_.height, selection_.y + 1);
                        render();
                    }
                    return 0;
                default:
                    break;
            }
            return 0;
        }
        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

} // namespace fastsnip
