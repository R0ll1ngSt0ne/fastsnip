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
constexpr UINT_PTR kOverlayAlternateTimerId = 102;
constexpr UINT kAlternateIntervalMs = 450;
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

void OverlayWindow::resetFrameBitmaps() {
    frameBitmap_.Reset();
    startBitmap_.Reset();
    endBitmap_.Reset();
    outlineBitmap_.Reset();
    outlineScale_ = 1;
}

void OverlayWindow::destroy() {
    if (hwnd_) {
        KillTimer(hwnd_, kOverlayPlayTimerId);
        KillTimer(hwnd_, kOverlayAlternateTimerId);
    }
    resetFrameBitmaps();
    rt_.Reset();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

void OverlayWindow::ensureRenderTarget(int w, int h) {
    if (!hwnd_ || !d2d_.d2dFactory() || w <= 0 || h <= 0) return;

    if (rt_ && rtW_ == w && rtH_ == h) return;

    resetFrameBitmaps();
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

void OverlayWindow::uploadFrameToBitmap(const FrameBuffer& fb, ComPtr<ID2D1Bitmap>& target) {
    if (!rt_ || !fb.isValid()) {
        target.Reset();
        return;
    }
    if (target) {
        const auto sz = target->GetPixelSize();
        if (sz.width == static_cast<UINT32>(fb.width) && sz.height == static_cast<UINT32>(fb.height)) {
            const D2D1_RECT_U dstRect = D2D1::RectU(0, 0, sz.width, sz.height);
            target->CopyFromMemory(&dstRect, fb.pixels.data(), static_cast<UINT32>(fb.stride));
            return;
        }
        target.Reset();
    }
    const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    rt_->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(fb.width), static_cast<UINT32>(fb.height)),
        fb.pixels.data(),
        static_cast<UINT32>(fb.stride),
        bmpProps,
        &target);
}

void OverlayWindow::uploadActiveFrame() {
    if (!rt_ || session_.frames.empty() || currentFrameIdx_ >= session_.frames.size()) return;
    uploadFrameToBitmap(session_.frames[currentFrameIdx_], frameBitmap_);
}

void OverlayWindow::uploadBurstEndpointsAndOutline() {
    startBitmap_.Reset();
    endBitmap_.Reset();
    outlineBitmap_.Reset();
    outlineScale_ = 1;
    if (!rt_ || session_.frames.size() <= 1) return;

    const auto& startFb = session_.frames.front();
    const auto& endFb = session_.frames.back();
    uploadFrameToBitmap(startFb, startBitmap_);
    uploadFrameToBitmap(endFb, endBitmap_);

    const BurstOutlineOverlay outline = BurstPreviewComposer::buildStartEndOutlineOverlay(startFb, endFb);
    if (outline.hasMotion()) {
        const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (SUCCEEDED(rt_->CreateBitmap(
                D2D1::SizeU(static_cast<UINT32>(outline.bitmap.width), static_cast<UINT32>(outline.bitmap.height)),
                outline.bitmap.pixels.data(),
                static_cast<UINT32>(outline.bitmap.stride),
                bmpProps,
                &outlineBitmap_))) {
            outlineScale_ = outline.scale;
        }
    }
}

void OverlayWindow::beginSelection(CaptureSession session, std::function<void(SelectionResult)> onComplete) {
    if (session.empty() || !hwnd_) {
        if (onComplete) onComplete({true, false, {}, {}});
        return;
    }

    session_ = std::move(session);
    onComplete_ = std::move(onComplete);
    currentFrameIdx_ = 0;
    const bool isBurst = session_.frames.size() > 1;
    previewMode_ = isBurst ? BurstPreviewMode::StartEndMerge : BurstPreviewMode::Single;
    playing_ = false;
    alternateShowEnd_ = false;
    hoverHudAction_ = OverlayHudAction::None;
    hoveringHudBar_ = false;
    helpPillAtBottom_ = false;
    multiBarAtBottom_ = false;
    hasSelection_ = false;
    fineTuneMode_ = false;
    dragMode_ = DragMode::None;
    selection_ = {};
    active_ = true;

    const PixelRect vr = session_.virtualDesktop;
    SetWindowPos(hwnd_, HWND_TOPMOST, vr.x, vr.y, vr.width, vr.height, SWP_NOACTIVATE);
    ensureRenderTarget(vr.width, vr.height);
    uploadActiveFrame();
    if (isBurst) {
        uploadBurstEndpointsAndOutline();
    } else {
        startBitmap_.Reset();
        endBitmap_.Reset();
        outlineBitmap_.Reset();
        outlineScale_ = 1;
    }
    updateTimers();

    POINT pt{};
    GetCursorPos(&pt);
    cursorX_ = std::clamp(static_cast<int>(pt.x) - vr.x, 0, std::max(0, vr.width - 1));
    cursorY_ = std::clamp(static_cast<int>(pt.y) - vr.y, 0, std::max(0, vr.height - 1));
    precision_.reset(cursorX_, cursorY_);
    if ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0) {
        precision_.setActive(true, cursorX_, cursorY_);
    }
    updateHudHover(cursorX_, cursorY_);

    ShowWindow(hwnd_, SW_SHOW);
    // Reliably acquire Windows foreground + keyboard focus even when triggered from the tray hook
    // while another application owns foreground, so Esc / O / Space / Enter work on the first keypress!
    HWND fg = GetForegroundWindow();
    if (fg && fg != hwnd_) {
        const DWORD fgThread = GetWindowThreadProcessId(fg, nullptr);
        const DWORD myThread = GetCurrentThreadId();
        if (fgThread != 0 && fgThread != myThread) {
            AttachThreadInput(fgThread, myThread, TRUE);
            BringWindowToTop(hwnd_);
            SetForegroundWindow(hwnd_);
            SetActiveWindow(hwnd_);
            SetFocus(hwnd_);
            AttachThreadInput(fgThread, myThread, FALSE);
        } else {
            BringWindowToTop(hwnd_);
            SetForegroundWindow(hwnd_);
            SetActiveWindow(hwnd_);
            SetFocus(hwnd_);
        }
    } else {
        BringWindowToTop(hwnd_);
        SetForegroundWindow(hwnd_);
        SetActiveWindow(hwnd_);
        SetFocus(hwnd_);
    }
    // Immediate synchronous draw for zero-flash instant response!
    render();
}

void OverlayWindow::cancel() {
    if (!active_) return;
    active_ = false;
    playing_ = false;
    hoverHudAction_ = OverlayHudAction::None;
    hoveringHudBar_ = false;
    precision_.reset(cursorX_, cursorY_);
    updateTimers();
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
    if (crop.width < 1 || crop.height < 1) {
        cancel();
        return;
    }

    active_ = false;
    playing_ = false;
    hoverHudAction_ = OverlayHudAction::None;
    hoveringHudBar_ = false;
    precision_.reset(cursorX_, cursorY_);
    updateTimers();
    ReleaseCapture();

    SelectionResult res;
    res.cancelled = false;
    res.openEditor = openEditor;
    res.cropRect = crop;
    res.session = std::move(session_);
    session_ = {};

    if (!openEditor) {
        ShowWindow(hwnd_, SW_HIDE);
    } else {
        // Keep foreground thread ownership intact until EditorWindow opens so Windows never drops focus
        // back to an underlying app between hiding the overlay and showing the editor!
        SetWindowPos(hwnd_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    auto cb = std::move(onComplete_);
    if (cb) cb(std::move(res));

    if (openEditor && hwnd_) {
        ShowWindow(hwnd_, SW_HIDE);
        SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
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

void OverlayWindow::setPreviewMode(BurstPreviewMode mode) {
    if (session_.frames.size() <= 1) return;
    if (previewMode_ == BurstPreviewMode::Alternate && mode == BurstPreviewMode::Single) {
        currentFrameIdx_ = alternateShowEnd_ ? (session_.frames.size() - 1) : 0;
    }
    previewMode_ = mode;
    playing_ = false;
    if (mode == BurstPreviewMode::Alternate) {
        alternateShowEnd_ = false;
        currentFrameIdx_ = 0;
    } else if (mode == BurstPreviewMode::Single) {
        uploadActiveFrame();
    }
    updateTimers();
    render();
}

void OverlayWindow::togglePlayback() {
    if (session_.frames.size() <= 1) return;
    if (playing_) {
        playing_ = false;
    } else {
        if (previewMode_ == BurstPreviewMode::Alternate) {
            currentFrameIdx_ = alternateShowEnd_ ? (session_.frames.size() - 1) : 0;
        }
        previewMode_ = BurstPreviewMode::Single;
        playing_ = true;
        uploadActiveFrame();
    }
    updateTimers();
    render();
}

void OverlayWindow::stepFrame(int delta) {
    if (session_.frames.size() <= 1) return;
    if (previewMode_ == BurstPreviewMode::Alternate) {
        currentFrameIdx_ = alternateShowEnd_ ? (session_.frames.size() - 1) : 0;
    }
    if (previewMode_ != BurstPreviewMode::Single || playing_) {
        previewMode_ = BurstPreviewMode::Single;
        playing_ = false;
        updateTimers();
    }
    const int n = static_cast<int>(session_.frames.size());
    int next = (static_cast<int>(currentFrameIdx_) + delta) % n;
    if (next < 0) next += n;
    currentFrameIdx_ = static_cast<size_t>(next);
    uploadActiveFrame();
    render();
}

void OverlayWindow::updateTimers() {
    if (!hwnd_) return;
    const bool multi = active_ && session_.frames.size() > 1;
    if (multi && playing_) {
        const UINT ms = static_cast<UINT>(std::clamp(1000 / std::max(1, session_.targetFps), 16, 500));
        SetTimer(hwnd_, kOverlayPlayTimerId, ms, nullptr);
    } else {
        KillTimer(hwnd_, kOverlayPlayTimerId);
    }

    if (multi && !playing_ && previewMode_ == BurstPreviewMode::Alternate) {
        SetTimer(hwnd_, kOverlayAlternateTimerId, kAlternateIntervalMs, nullptr);
    } else {
        KillTimer(hwnd_, kOverlayAlternateTimerId);
    }
}

void OverlayWindow::updateHudHover(int mx, int my) {
    if (session_.frames.size() <= 1 || dragMode_ != DragMode::None) {
        hoverHudAction_ = OverlayHudAction::None;
        hoveringHudBar_ = false;
        return;
    }
    const OverlayHudLayout layout = OverlayHudRenderer::computeMultiFrameBarLayout(session_, rtW_, rtH_, multiBarAtBottom_);
    hoveringHudBar_ = OverlayHudRenderer::pointInRect(layout.barRect, static_cast<float>(mx), static_cast<float>(my));
    hoverHudAction_ = hoveringHudBar_
                          ? OverlayHudRenderer::hitTestMultiFrameBar(layout, static_cast<float>(mx), static_cast<float>(my))
                          : OverlayHudAction::None;
}

bool OverlayWindow::handleHudBarClick(int mx, int my) {
    if (session_.frames.size() <= 1) return false;
    const OverlayHudLayout layout = OverlayHudRenderer::computeMultiFrameBarLayout(session_, rtW_, rtH_, multiBarAtBottom_);
    if (!OverlayHudRenderer::pointInRect(layout.barRect, static_cast<float>(mx), static_cast<float>(my))) {
        return false;
    }
    const OverlayHudAction act =
        OverlayHudRenderer::hitTestMultiFrameBar(layout, static_cast<float>(mx), static_cast<float>(my));
    switch (act) {
        case OverlayHudAction::ModeStartEnd: setPreviewMode(BurstPreviewMode::StartEndMerge); break;
        case OverlayHudAction::ModeAlternate: setPreviewMode(BurstPreviewMode::Alternate); break;
        case OverlayHudAction::ModeSingle: setPreviewMode(BurstPreviewMode::Single); break;
        case OverlayHudAction::TogglePlay: togglePlayback(); break;
        case OverlayHudAction::PrevFrame: stepFrame(-1); break;
        case OverlayHudAction::NextFrame: stepFrame(1); break;
        case OverlayHudAction::ToggleDockEdge:
            multiBarAtBottom_ = !multiBarAtBottom_;
            updateHudHover(mx, my);
            render();
            break;
        case OverlayHudAction::None: break;
    }
    return true;
}

bool OverlayWindow::syncPrecisionMode(bool altDown) {
    if (!active_) altDown = false;
    if (!precision_.setActive(altDown, cursorX_, cursorY_)) return false;
    if (!altDown && active_ && !session_.empty()) {
        SetCursorPos(session_.virtualDesktop.x + cursorX_, session_.virtualDesktop.y + cursorY_);
    }
    updateCursorIcon();
    return true;
}

void OverlayWindow::updateCursorIcon() {
    if (!active_) return;
    if (precision_.isActive() && !hoveringHudBar_) {
        SetCursor(nullptr); // Jitter-free Direct2D precision crosshair replaces hardware cursor
        return;
    }
    LPCWSTR cursorId = IDC_CROSS;
    if (hoverHudAction_ != OverlayHudAction::None) {
        cursorId = IDC_HAND;
    } else if (hoveringHudBar_) {
        cursorId = IDC_ARROW;
    } else if (fineTuneMode_ && dragMode_ == DragMode::None) {
        switch (hitTestHandle(cursorX_, cursorY_)) {
            case DragMode::ResizeTL:
            case DragMode::ResizeBR: cursorId = IDC_SIZENWSE; break;
            case DragMode::ResizeTR:
            case DragMode::ResizeBL: cursorId = IDC_SIZENESW; break;
            case DragMode::ResizeL:
            case DragMode::ResizeR: cursorId = IDC_SIZEWE; break;
            case DragMode::ResizeT:
            case DragMode::ResizeB: cursorId = IDC_SIZENS; break;
            case DragMode::Moving: cursorId = IDC_SIZEALL; break;
            default: cursorId = IDC_CROSS; break;
        }
    }
    SetCursor(LoadCursorW(nullptr, cursorId));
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
    const D2D1_RECT_F fullRect = D2D1::RectF(0.0f, 0.0f, w, h);
    const bool isBurst = session_.frames.size() > 1;

    ID2D1Bitmap* loupePrimary = frameBitmap_.Get();
    ID2D1Bitmap* loupeSecondary = nullptr;
    float loupeSecondaryOpacity = 0.0f;
    ID2D1Bitmap* loupeOutline = nullptr;
    size_t loupeFrameIdx = currentFrameIdx_;

    rt_->BeginDraw();
    if (isBurst && previewMode_ == BurstPreviewMode::StartEndMerge && startBitmap_ && endBitmap_) {
        rt_->DrawBitmap(startBitmap_.Get(), fullRect);
        rt_->DrawBitmap(endBitmap_.Get(), fullRect, 0.50f);
        if (outlineBitmap_) {
            rt_->DrawBitmap(outlineBitmap_.Get(), fullRect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
        loupePrimary = startBitmap_.Get();
        loupeSecondary = endBitmap_.Get();
        loupeSecondaryOpacity = 0.50f;
        loupeOutline = outlineBitmap_.Get();
        loupeFrameIdx = 0;
    } else if (isBurst && previewMode_ == BurstPreviewMode::Alternate && startBitmap_ && endBitmap_) {
        loupePrimary = alternateShowEnd_ ? endBitmap_.Get() : startBitmap_.Get();
        loupeFrameIdx = alternateShowEnd_ ? (session_.frames.size() - 1) : 0;
        rt_->DrawBitmap(loupePrimary, fullRect);
    } else {
        rt_->DrawBitmap(frameBitmap_.Get(), fullRect);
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

        // Crisp 2-tone border strictly OUTSIDE [l, r) x [t, b) so zero selected pixels are overlaid
        rt_->DrawRectangle(D2D1::RectF(l - 1.5f, t - 1.5f, r + 1.5f, b + 1.5f), shadowBrush.Get(), 1.0f);
        rt_->DrawRectangle(D2D1::RectF(l - 0.5f, t - 0.5f, r + 0.5f, b + 0.5f), accentBrush.Get(), 1.0f);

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

        std::wostringstream dimOss;
        dimOss << selection_.width << L" × " << selection_.height << L" px";
        if (isBurst) {
            dimOss << L"  (" << session_.frames.size() << L" frames)";
        }
        if (fineTuneMode_) {
            dimOss << L"  •  Enter: Confirm";
        }
        const std::wstring dimStr = dimOss.str();
        const float badgeW = fineTuneMode_ ? 265.0f : (isBurst ? 210.0f : 118.0f);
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
        rt_->FillRectangle(fullRect, dimBrush.Get());
        if (!hoveringHudBar_) {
            ComPtr<ID2D1SolidColorBrush> guideBrush;
            rt_->CreateSolidColorBrush(D2D1::ColorF(0.18f, 0.78f, 1.0f, 0.35f), &guideBrush);
            // Align pre-drag guides directly outside pixel corner (cursorX_, cursorY_) matching selection border
            rt_->DrawLine(D2D1::Point2F(static_cast<float>(cursorX_) - 0.5f, 0.0f), D2D1::Point2F(static_cast<float>(cursorX_) - 0.5f, h), guideBrush.Get(), 1.0f);
            rt_->DrawLine(D2D1::Point2F(0.0f, static_cast<float>(cursorY_) - 0.5f), D2D1::Point2F(w, static_cast<float>(cursorY_) - 0.5f), guideBrush.Get(), 1.0f);
        }
    }

    if (precision_.isActive() && !hoveringHudBar_) {
        hudRenderer_.drawPrecisionCrosshair(rt_.Get(), static_cast<float>(cursorX_), static_cast<float>(cursorY_));
    }

    if (dragMode_ != DragMode::Moving && !hoveringHudBar_ && loupeFrameIdx < session_.frames.size()) {
        const PixelRect* activeSel = (hasSelection_ && !selection_.isEmpty()) ? &selection_ : nullptr;
        hudRenderer_.drawMagnifier(
            rt_.Get(),
            loupePrimary,
            session_.frames[loupeFrameIdx],
            rtW_,
            rtH_,
            static_cast<float>(cursorX_),
            static_cast<float>(cursorY_),
            loupeSecondary,
            loupeSecondaryOpacity,
            loupeOutline,
            outlineScale_,
            precision_.isActive(),
            activeSel);
    }
    if (isBurst) {
        // While dragging a selection across the Multi-Frame Bar's edge, auto-dodge it to the opposite edge!
        if (dragMode_ != DragMode::None) {
            const auto curBar = OverlayHudRenderer::computeMultiFrameBarLayout(session_, rtW_, rtH_, multiBarAtBottom_).barRect;
            const auto altBar = OverlayHudRenderer::computeMultiFrameBarLayout(session_, rtW_, rtH_, !multiBarAtBottom_).barRect;
            auto blocked = [&](D2D1_RECT_F r) {
                const D2D1_RECT_F zone = D2D1::RectF(r.left - 24.0f, r.top - 24.0f, r.right + 24.0f, r.bottom + 24.0f);
                if (OverlayHudRenderer::pointInRect(zone, static_cast<float>(cursorX_), static_cast<float>(cursorY_))) return true;
                if (hasSelection_ && !selection_.isEmpty()) {
                    const D2D1_RECT_F sr = D2D1::RectF(
                        static_cast<float>(selection_.x),
                        static_cast<float>(selection_.y),
                        static_cast<float>(selection_.right()),
                        static_cast<float>(selection_.bottom()));
                    if (OverlayHudRenderer::rectsIntersect(zone, sr)) return true;
                }
                return false;
            };
            if (blocked(curBar) && !blocked(altBar)) {
                multiBarAtBottom_ = !multiBarAtBottom_;
            }
        }
        hudRenderer_.drawMultiFrameBar(
            rt_.Get(),
            session_,
            rtW_,
            rtH_,
            currentFrameIdx_,
            previewMode_,
            playing_,
            alternateShowEnd_,
            hoverHudAction_,
            multiBarAtBottom_);
    } else {
        const HelpPillPlacement placement = OverlayHudRenderer::computeHelpPillPlacement(
            session_,
            rtW_,
            rtH_,
            static_cast<float>(cursorX_),
            static_cast<float>(cursorY_),
            hasSelection_,
            selection_,
            helpPillAtBottom_);
        helpPillAtBottom_ = placement.atBottom;
        const bool shiftHeld = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool ctrlHeld = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        hudRenderer_.drawHelpPill(rt_.Get(), placement, shiftHeld, ctrlHeld, precision_.isActive());
    }

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        resetFrameBitmaps();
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
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE && syncPrecisionMode(false)) {
                render();
            }
            return 0;
        case WM_SYSCOMMAND:
            if (active_ && (wParam & 0xFFF0) == SC_KEYMENU) {
                return 0;
            }
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT && active_) {
                syncPrecisionMode((GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
                updateCursorIcon();
                return TRUE;
            }
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            if (active_) render();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_TIMER:
            if (wParam == kOverlayPlayTimerId && active_ && playing_ && session_.frames.size() > 1) {
                currentFrameIdx_ = (currentFrameIdx_ + 1) % session_.frames.size();
                uploadActiveFrame();
                render();
            } else if (wParam == kOverlayAlternateTimerId && active_ && !playing_ &&
                       previewMode_ == BurstPreviewMode::Alternate && session_.frames.size() > 1) {
                alternateShowEnd_ = !alternateShowEnd_;
                currentFrameIdx_ = alternateShowEnd_ ? (session_.frames.size() - 1) : 0;
                render();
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
                syncPrecisionMode((GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
                const int mx = precision_.isActive() ? precision_.cursorX() : GET_X_LPARAM(lParam);
                const int my = precision_.isActive() ? precision_.cursorY() : GET_Y_LPARAM(lParam);
                if (handleHudBarClick(mx, my)) return 0;
                if (!fineTuneMode_) {
                    selectMonitorAt(mx, my);
                }
                const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                completeSelection(!ctrl);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            if (!active_) return 0;
            syncPrecisionMode((GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
            const int mx = precision_.isActive() ? precision_.cursorX() : GET_X_LPARAM(lParam);
            const int my = precision_.isActive() ? precision_.cursorY() : GET_Y_LPARAM(lParam);
            cursorX_ = mx;
            cursorY_ = my;
            if (handleHudBarClick(mx, my)) return 0;

            SetCapture(hwnd_);
            hoverHudAction_ = OverlayHudAction::None;
            hoveringHudBar_ = false;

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
            const int maxW = std::max(1, session_.virtualDesktop.width);
            const int maxH = std::max(1, session_.virtualDesktop.height);
            const bool precisionChanged = syncPrecisionMode((GetAsyncKeyState(VK_MENU) & 0x8000) != 0);

            const PrecisionMoveResult mv = precision_.onOsMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), maxW, maxH);
            if (mv.shouldWarpOsCursor) {
                SetCursorPos(session_.virtualDesktop.x + mv.cursorX, session_.virtualDesktop.y + mv.cursorY);
            }
            if (!mv.moved && !precisionChanged) {
                return 0;
            }

            const int mx = mv.cursorX;
            const int my = mv.cursorY;
            cursorX_ = mx;
            cursorY_ = my;
            updateHudHover(mx, my);
            if (precision_.isActive()) {
                updateCursorIcon();
            }

            if (dragMode_ != DragMode::None) {
                const int dx = mx - dragStartX_;
                const int dy = my - dragStartY_;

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

            if (selection_.width < 1 || selection_.height < 1) {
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
        case WM_SYSKEYDOWN:
            if (active_ && wParam == VK_ESCAPE) {
                cancel();
                return 0;
            }
            if (active_ && wParam == VK_MENU) {
                if (syncPrecisionMode(true)) render();
                return 0;
            }
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
        case WM_SYSKEYUP:
            if (active_ && wParam == VK_MENU) {
                if (syncPrecisionMode(false)) render();
                return 0;
            }
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
        case WM_KEYUP:
            if (active_ && wParam == VK_MENU) {
                if (syncPrecisionMode(false)) render();
                return 0;
            }
            if (active_ && (wParam == VK_SHIFT || wParam == VK_CONTROL)) {
                render();
                return 0;
            }
            return 0;
        case WM_KEYDOWN: {
            if (!active_) return 0;
            if (wParam == VK_MENU) {
                if (syncPrecisionMode(true)) render();
                return 0;
            }
            if (wParam == VK_SHIFT || wParam == VK_CONTROL) {
                render();
                return 0;
            }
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
                case VK_TAB:
                    if (session_.frames.size() > 1) {
                        multiBarAtBottom_ = !multiBarAtBottom_;
                        updateHudHover(cursorX_, cursorY_);
                        render();
                    }
                    return 0;
                case VK_SPACE:
                    togglePlayback();
                    return 0;
                case 'O':
                    if (session_.frames.size() > 1) {
                        setPreviewMode(nextBurstPreviewMode(previewMode_));
                    }
                    return 0;
                case '1':
                    setPreviewMode(BurstPreviewMode::StartEndMerge);
                    return 0;
                case '2':
                    setPreviewMode(BurstPreviewMode::Alternate);
                    return 0;
                case '3':
                    setPreviewMode(BurstPreviewMode::Single);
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
                        if (shift) selection_.width = std::max(1, selection_.width - 1);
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
                        if (shift) selection_.height = std::max(1, selection_.height - 1);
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
