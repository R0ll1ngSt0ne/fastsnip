#include "ui/EditorWindow.h"

#include "ui/EditorDialogs.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <windows.h>
#include <dwmapi.h>
#include <windowsx.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
constexpr wchar_t kEditorClassName[] = L"FastSnipEditorClass";
constexpr UINT_PTR kTimerCaret = 201;
constexpr UINT_PTR kTimerToast = 202;
constexpr UINT_PTR kTimerPlayback = 203;
constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
} // namespace

EditorWindow::EditorWindow(HINSTANCE hInstance, D2DContext& d2d)
    : hInstance_(hInstance), d2d_(d2d), renderer_(d2d), exporter_(d2d), toolbar_(d2d), filmstrip_(d2d) {}

EditorWindow::~EditorWindow() {
    destroy();
}

bool EditorWindow::create() {
    if (hwnd_) return true;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInstance_;
    wc.hIcon = LoadIconW(hInstance_, MAKEINTRESOURCEW(101));
    wc.hIconSm = static_cast<HICON>(LoadImageW(hInstance_, MAKEINTRESOURCEW(101), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kEditorClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        0, kEditorClassName, L"FastSnip Editor", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, clientW_, clientH_, nullptr, nullptr, hInstance_, this);
    if (!hwnd_) return false;

    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
    ensureRenderTarget();
    return true;
}

void EditorWindow::destroy() {
    if (hwnd_) {
        KillTimer(hwnd_, kTimerCaret);
        KillTimer(hwnd_, kTimerToast);
        KillTimer(hwnd_, kTimerPlayback);
    }
    invalidateBitmapCache();
    filmstrip_.clearCache();
    rt_.Reset();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

bool EditorWindow::isVisible() const noexcept {
    return hwnd_ && IsWindowVisible(hwnd_);
}

void EditorWindow::bringToFront() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(hwnd_);
}

void EditorWindow::hideAndReleaseMemory() {
    if (!hwnd_) return;
    applyOutcome(tools_.commitTextEdit(doc_));
    isPlaying_ = false;
    updatePlaybackTimer();
    KillTimer(hwnd_, kTimerCaret);
    KillTimer(hwnd_, kTimerToast);
    ShowWindow(hwnd_, SW_HIDE);

    if (onClosingWithEdits_ && !doc_.empty()) {
        const uint64_t curSig = computeDocRevisionSignature();
        if (curSig != initialRevisionSig_ && curSig != lastManualSaveSig_) {
            // Zero-copy move onto the background auto-save thread so accidental close never loses annotations!
            onClosingWithEdits_(std::move(doc_));
        }
    }
    doc_.clear();
    tools_.resetForNewDocument();
    invalidateBitmapCache();
    filmstrip_.clearCache();
}

void EditorWindow::openDocument(CaptureDocument doc, bool autoCopiedToast) {
    if (!hwnd_ || doc.empty()) return;

    applyOutcome(tools_.commitTextEdit(doc_));
    doc_ = std::move(doc);
    initialRevisionSig_ = computeDocRevisionSignature();
    lastManualSaveSig_ = initialRevisionSig_;
    tools_.resetForNewDocument();
    isPlaying_ = false;
    onionSkin_ = false;
    invalidateBitmapCache();
    filmstrip_.clearCache();
    updatePlaybackTimer();

    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    const int workW = mi.rcWork.right - mi.rcWork.left;
    const int workH = mi.rcWork.bottom - mi.rcWork.top;

    const auto& img = doc_.activeFrame().image();
    const int extraH = static_cast<int>(EditorToolbar::kTotalH + kStatusBarH + (doc_.frameCount() > 1 ? FilmstripBar::kHeight : 0.0f) + 96.0f);
    const int desiredW = std::clamp(img.width + 120, 960, workW - 60);
    const int desiredH = std::clamp(img.height + extraH, 600, workH - 60);
    if (!IsZoomed(hwnd_)) {
        SetWindowPos(hwnd_, nullptr, mi.rcWork.left + (workW - desiredW) / 2, mi.rcWork.top + (workH - desiredH) / 2, desiredW, desiredH, SWP_NOZORDER);
    }

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    clientW_ = std::max(1, static_cast<int>(rc.right - rc.left));
    clientH_ = std::max(1, static_cast<int>(rc.bottom - rc.top));
    ensureRenderTarget();
    if (rt_) rt_->Resize(D2D1::SizeU(static_cast<UINT32>(clientW_), static_cast<UINT32>(clientH_)));

    zoomToFit();
    updateWindowTitle();
    if (autoCopiedToast) {
        showToast(doc_.frameCount() > 1
                      ? (L"Captured " + std::to_wstring(doc_.frameCount()) + L" frames — Frame #1 copied to clipboard!")
                      : L"Copied to clipboard (PNG + DIB)");
    }

    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    render();
}

void EditorWindow::ensureRenderTarget() {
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

void EditorWindow::invalidateBitmapCache() {
    cachedFrameBmp_.Reset();
    cachedOnionBmp_.Reset();
    cachedFrameIdx_ = static_cast<size_t>(-1);
    cachedFrameRev_ = 0;
}

void EditorWindow::ensureCachedBitmaps() {
    if (!rt_ || doc_.empty()) return;
    const size_t idx = doc_.activeIndex();
    const auto& fd = doc_.activeFrame();
    const Annotation* draft = tools_.activeDraft();
    const bool draftPixelErase = draft && draft->kind == AnnotationKind::PixelErase;

    if (!cachedFrameBmp_ || cachedFrameIdx_ != idx || cachedFrameRev_ != fd.revision() || draftPixelErase) {
        const FrameBuffer eff = CanvasRenderer::buildEffectiveImage(fd, draftPixelErase ? draft : nullptr);
        cachedFrameBmp_ = CanvasRenderer::createBitmapFromBuffer(rt_.Get(), eff);
        cachedFrameIdx_ = idx;
        cachedFrameRev_ = fd.revision();

        cachedOnionBmp_.Reset();
        if (onionSkin_ && idx > 0) {
            cachedOnionBmp_ = CanvasRenderer::createBitmapFromBuffer(rt_.Get(), CanvasRenderer::buildEffectiveImage(doc_.frameAt(idx - 1)));
        }
    } else if (onionSkin_ && idx > 0 && !cachedOnionBmp_) {
        cachedOnionBmp_ = CanvasRenderer::createBitmapFromBuffer(rt_.Get(), CanvasRenderer::buildEffectiveImage(doc_.frameAt(idx - 1)));
    } else if (!onionSkin_ && cachedOnionBmp_) {
        cachedOnionBmp_.Reset();
    }
}

D2D1_RECT_F EditorWindow::canvasViewport() const noexcept {
    const float bottom = static_cast<float>(clientH_) - kStatusBarH - (doc_.frameCount() > 1 ? FilmstripBar::kHeight : 0.0f);
    return D2D1::RectF(0.0f, EditorToolbar::kTotalH, static_cast<float>(clientW_), std::max(EditorToolbar::kTotalH + 20.0f, bottom));
}

D2D1_RECT_F EditorWindow::filmstripRect() const noexcept {
    const float bottom = static_cast<float>(clientH_) - kStatusBarH;
    return D2D1::RectF(0.0f, bottom - FilmstripBar::kHeight, static_cast<float>(clientW_), bottom);
}

Vec2 EditorWindow::screenToImage(float sx, float sy) const noexcept {
    const auto vp = canvasViewport();
    const float cx = (vp.left + vp.right) * 0.5f + panX_;
    const float cy = (vp.top + vp.bottom) * 0.5f + panY_;
    const float imgW = doc_.empty() ? 1.0f : static_cast<float>(doc_.activeFrame().image().width);
    const float imgH = doc_.empty() ? 1.0f : static_cast<float>(doc_.activeFrame().image().height);
    return {(sx - (cx - imgW * zoom_ * 0.5f)) / zoom_, (sy - (cy - imgH * zoom_ * 0.5f)) / zoom_};
}

Vec2 EditorWindow::imageToScreen(Vec2 img) const noexcept {
    const auto vp = canvasViewport();
    const float cx = (vp.left + vp.right) * 0.5f + panX_;
    const float cy = (vp.top + vp.bottom) * 0.5f + panY_;
    const float imgW = doc_.empty() ? 1.0f : static_cast<float>(doc_.activeFrame().image().width);
    const float imgH = doc_.empty() ? 1.0f : static_cast<float>(doc_.activeFrame().image().height);
    return {(cx - imgW * zoom_ * 0.5f) + img.x * zoom_, (cy - imgH * zoom_ * 0.5f) + img.y * zoom_};
}

void EditorWindow::zoomToFit() {
    if (doc_.empty()) return;
    const auto vp = canvasViewport();
    const float availW = std::max(64.0f, (vp.right - vp.left) - 48.0f);
    const float availH = std::max(64.0f, (vp.bottom - vp.top) - 48.0f);
    const float imgW = static_cast<float>(std::max(1, doc_.activeFrame().image().width));
    const float imgH = static_cast<float>(std::max(1, doc_.activeFrame().image().height));
    zoom_ = std::clamp(std::min(1.0f, std::min(availW / imgW, availH / imgH)), 0.1f, 32.0f);
    panX_ = panY_ = 0.0f;
}

void EditorWindow::setZoomCentered(float newZoom, float anchorScreenX, float anchorScreenY) {
    newZoom = std::clamp(newZoom, 0.1f, 32.0f);
    const Vec2 beforeImg = screenToImage(anchorScreenX, anchorScreenY);
    zoom_ = newZoom;
    const Vec2 afterScreen = imageToScreen(beforeImg);
    panX_ += (anchorScreenX - afterScreen.x);
    panY_ += (anchorScreenY - afterScreen.y);
}

ToolbarState EditorWindow::buildToolbarState() const noexcept {
    ToolbarState s;
    s.activeTool = tools_.activeTool();
    s.activeColor = tools_.activeColor();
    s.strokeWidth = tools_.strokeWidth();
    s.shapeFilled = tools_.shapeFilled();
    s.textFontSize = tools_.textFontSize();
    s.textBold = tools_.textBold();
    s.textBackdrop = tools_.textBackdrop();
    s.erasePixelsMode = tools_.erasePixelsMode();
    s.applyAllFrames = tools_.applyAllFrames();
    if (!doc_.empty()) s.tearBorder = doc_.activeFrame().tearBorder();
    s.canUndo = doc_.canUndo();
    s.canRedo = doc_.canRedo();
    s.isMultiFrame = doc_.frameCount() > 1;
    s.hasPendingCrop = tools_.hasCropBox() && !tools_.pendingCrop().isEmpty();
    s.zoom = zoom_;
    s.showPixelGrid = showPixelGrid_;
    return s;
}

void EditorWindow::applyOutcome(const ToolEventOutcome& outcome) {
    if (outcome.capturePointer) SetCapture(hwnd_);
    if (outcome.releasePointer) ReleaseCapture();
    if (outcome.startCaretTimer) SetTimer(hwnd_, kTimerCaret, 520, nullptr);
    if (outcome.stopCaretTimer) KillTimer(hwnd_, kTimerCaret);
    if (outcome.invalidateBitmap) invalidateBitmapCache();
    if (outcome.zoomFitRequested) zoomToFit();
    if (outcome.titleChanged) updateWindowTitle();
    if (!outcome.toastMessage.empty()) showToast(outcome.toastMessage);
    else if (outcome.needsRepaint) render();
}

void EditorWindow::showToast(const std::wstring& msg) {
    toastText_ = msg;
    toastExpireTick_ = GetTickCount() + 1900;
    SetTimer(hwnd_, kTimerToast, 1950, nullptr);
    render();
}

void EditorWindow::updateWindowTitle() {
    if (!hwnd_) return;
    if (doc_.empty()) {
        SetWindowTextW(hwnd_, L"FastSnip Editor");
        return;
    }
    const auto& img = doc_.activeFrame().image();
    std::wostringstream oss;
    oss << L"FastSnip Editor — " << img.width << L"×" << img.height;
    if (doc_.frameCount() > 1) {
        oss << L"  [Frame " << (doc_.activeIndex() + 1) << L" / " << doc_.frameCount() << L"]";
    }
    SetWindowTextW(hwnd_, oss.str().c_str());
}

void EditorWindow::updatePlaybackTimer() {
    if (!hwnd_) return;
    if (isPlaying_ && doc_.frameCount() > 1) {
        const UINT ms = static_cast<UINT>(std::clamp(1000 / std::max(1, doc_.playbackFps()), 16, 500));
        SetTimer(hwnd_, kTimerPlayback, ms, nullptr);
    } else {
        KillTimer(hwnd_, kTimerPlayback);
    }
}

void EditorWindow::render() {
    ensureRenderTarget();
    if (!rt_) return;

    const ToolbarState tbState = buildToolbarState();
    toolbar_.layout(static_cast<float>(clientW_), tbState);

    rt_->BeginDraw();
    rt_->Clear(EditorPalette::kWindowBg);

    const auto vp = canvasViewport();
    rt_->PushAxisAlignedClip(vp, D2D1_ANTIALIAS_MODE_ALIASED);
    if (!doc_.empty()) {
        ensureCachedBitmaps();
        const auto& fd = doc_.activeFrame();
        const Vec2 origin = imageToScreen({0.0f, 0.0f});

        D2D1_MATRIX_3X2_F prevXform{};
        rt_->GetTransform(&prevXform);
        rt_->SetTransform(D2D1::Matrix3x2F::Scale(zoom_, zoom_) * D2D1::Matrix3x2F::Translation(origin.x, origin.y));

        if (!fd.tearBorder().anyEnabled()) {
            ComPtr<ID2D1SolidColorBrush> sh;
            rt_->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.45f), &sh);
            const float pad = 4.0f / std::max(0.25f, zoom_);
            rt_->FillRectangle(D2D1::RectF(pad, pad, static_cast<float>(fd.image().width) + pad, static_cast<float>(fd.image().height) + pad), sh.Get());
        }

        RenderOptions ro;
        ro.drawCheckerboard = true;
        ro.drawPixelGrid = showPixelGrid_;
        ro.zoom = zoom_;
        ro.selectedAnnotationId = tools_.selectedAnnotationId();
        ro.activeDraftAnnotation = tools_.activeDraft();
        ro.editingTextId = tools_.editingTextId();
        ro.showTextCaret = tools_.caretVisible();
        ro.onionSkinOpacity = onionSkin_ ? 0.35f : 0.0f;
        renderer_.renderDocument(rt_.Get(), fd, cachedFrameBmp_.Get(), cachedOnionBmp_.Get(), ro);

        if (tools_.activeTool() == ToolKind::Crop && tools_.hasCropBox() && !tools_.pendingCrop().isEmpty()) {
            const auto& c = tools_.pendingCrop();
            const float iw = static_cast<float>(fd.image().width);
            const float ih = static_cast<float>(fd.image().height);
            ComPtr<ID2D1SolidColorBrush> dim, accent;
            rt_->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.56f), &dim);
            rt_->CreateSolidColorBrush(EditorPalette::kAccent, &accent);
            rt_->FillRectangle(D2D1::RectF(0.0f, 0.0f, iw, static_cast<float>(c.y)), dim.Get());
            rt_->FillRectangle(D2D1::RectF(0.0f, static_cast<float>(c.bottom()), iw, ih), dim.Get());
            rt_->FillRectangle(D2D1::RectF(0.0f, static_cast<float>(c.y), static_cast<float>(c.x), static_cast<float>(c.bottom())), dim.Get());
            rt_->FillRectangle(D2D1::RectF(static_cast<float>(c.right()), static_cast<float>(c.y), iw, static_cast<float>(c.bottom())), dim.Get());
            rt_->DrawRectangle(D2D1::RectF(static_cast<float>(c.x), static_cast<float>(c.y), static_cast<float>(c.right()), static_cast<float>(c.bottom())), accent.Get(), 2.0f / std::max(0.25f, zoom_));
        }

        if (tools_.activeTool() == ToolKind::Tear && tools_.draggingSplitTear()) {
            const Vec2 a = tools_.tearDragStart();
            const Vec2 b = tools_.tearDragCurr();
            const float iw = static_cast<float>(fd.image().width);
            const float ih = static_cast<float>(fd.image().height);
            ComPtr<ID2D1SolidColorBrush> cutFill, cutBorder;
            rt_->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.32f, 0.24f, 0.32f), &cutFill);
            rt_->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.45f, 0.30f, 0.95f), &cutBorder);
            const float lw = 2.0f / std::max(0.25f, zoom_);
            if (std::abs(b.y - a.y) >= std::abs(b.x - a.x)) {
                const float y0 = std::clamp(std::min(a.y, b.y), 0.0f, ih);
                const float y1 = std::clamp(std::max(a.y, b.y), 0.0f, ih);
                rt_->FillRectangle(D2D1::RectF(0.0f, y0, iw, y1), cutFill.Get());
                rt_->DrawLine(D2D1::Point2F(0.0f, y0), D2D1::Point2F(iw, y0), cutBorder.Get(), lw);
                rt_->DrawLine(D2D1::Point2F(0.0f, y1), D2D1::Point2F(iw, y1), cutBorder.Get(), lw);
            } else {
                const float x0 = std::clamp(std::min(a.x, b.x), 0.0f, iw);
                const float x1 = std::clamp(std::max(a.x, b.x), 0.0f, iw);
                rt_->FillRectangle(D2D1::RectF(x0, 0.0f, x1, ih), cutFill.Get());
                rt_->DrawLine(D2D1::Point2F(x0, 0.0f), D2D1::Point2F(x0, ih), cutBorder.Get(), lw);
                rt_->DrawLine(D2D1::Point2F(x1, 0.0f), D2D1::Point2F(x1, ih), cutBorder.Get(), lw);
            }
        }
        rt_->SetTransform(prevXform);
    }
    rt_->PopAxisAlignedClip();

    toolbar_.render(rt_.Get(), tbState);
    if (doc_.frameCount() > 1) filmstrip_.render(rt_.Get(), doc_, filmstripRect(), isPlaying_, onionSkin_);
    renderStatusBar();
    renderToast();
    toolbar_.renderTooltip(rt_.Get(), static_cast<float>(clientW_));

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        invalidateBitmapCache();
        filmstrip_.clearCache();
        rt_.Reset();
    }
}

void EditorWindow::renderStatusBar() {
    const float y0 = static_cast<float>(clientH_) - kStatusBarH;
    ComPtr<ID2D1SolidColorBrush> bg, border, text;
    rt_->CreateSolidColorBrush(EditorPalette::kSubBarBg, &bg);
    rt_->CreateSolidColorBrush(EditorPalette::kBorder, &border);
    rt_->CreateSolidColorBrush(EditorPalette::kMutedText, &text);
    rt_->FillRectangle(D2D1::RectF(0.0f, y0, static_cast<float>(clientW_), static_cast<float>(clientH_)), bg.Get());
    rt_->DrawLine(D2D1::Point2F(0.0f, y0), D2D1::Point2F(static_cast<float>(clientW_), y0), border.Get(), 1.0f);

    std::wostringstream oss;
    if (!doc_.empty()) {
        const auto& img = doc_.activeFrame().image();
        oss << img.width << L" × " << img.height << L" px   |   Zoom " << static_cast<int>(std::round(zoom_ * 100.0f)) << L"%";
        if (cursorInCanvas_ && cursorImgX_ >= 0 && cursorImgY_ >= 0 && cursorImgX_ < img.width && cursorImgY_ < img.height) {
            const uint32_t argb = img.sampleArgb(cursorImgX_, cursorImgY_);
            oss << L"   |   (" << cursorImgX_ << L", " << cursorImgY_ << L")  #"
                << std::uppercase << std::hex << std::setfill(L'0')
                << std::setw(2) << ((argb >> 16) & 0xFF) << std::setw(2) << ((argb >> 8) & 0xFF)
                << std::setw(2) << (argb & 0xFF) << std::dec;
        }
        if (doc_.frameCount() > 1) oss << L"   |   Frame " << (doc_.activeIndex() + 1) << L" / " << doc_.frameCount();
        if (tools_.activeTool() == ToolKind::Tear) {
            oss << L"   |   Toggle borders above, or drag vertically/horizontally to Split-Tear cut a strip!";
        } else if (tools_.activeTool() == ToolKind::Crop) {
            oss << L"   |   Drag crop box then press Enter";
        } else if (tools_.activeTool() == ToolKind::Text) {
            oss << L"   |   Click to type • Enter: newline • Ctrl+Enter / click outside: commit";
        }
    }

    auto fmt = d2d_.createTextFormat(11.5f, false, L"Consolas");
    if (fmt) {
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const std::wstring s = oss.str();
        rt_->DrawTextW(s.c_str(), static_cast<UINT32>(s.size()), fmt.Get(),
                       D2D1::RectF(12.0f, y0, static_cast<float>(clientW_) - 12.0f, static_cast<float>(clientH_)), text.Get());
    }
}

void EditorWindow::renderToast() {
    if (toastText_.empty() || GetTickCount() > toastExpireTick_) return;
    auto fmt = d2d_.createTextFormat(12.5f, true);
    if (!fmt) return;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(d2d_.dwriteFactory()->CreateTextLayout(toastText_.c_str(), static_cast<UINT32>(toastText_.size()), fmt.Get(), 600.0f, 32.0f, &layout))) return;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);

    const float w = m.width + 28.0f;
    const float h = 32.0f;
    const float x = (static_cast<float>(clientW_) - w) * 0.5f;
    const float y = EditorToolbar::kTotalH + 14.0f;
    const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), 8.0f, 8.0f);

    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt_->CreateSolidColorBrush(D2D1::ColorF(0.06f, 0.14f, 0.10f, 0.94f), &bg);
    rt_->CreateSolidColorBrush(EditorPalette::kSuccess, &border);
    rt_->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt_->FillRoundedRectangle(pill, bg.Get());
    rt_->DrawRoundedRectangle(pill, border.Get(), 1.5f);
    rt_->DrawTextLayout(D2D1::Point2F(x + 14.0f, y + 7.0f), layout.Get(), fg.Get());
}

void EditorWindow::handleToolbarAction(const ToolbarAction& action) {
    if (doc_.empty()) return;
    ToolEventOutcome out;
    switch (action.kind) {
        case ToolbarActionKind::SelectTool:
            tools_.setActiveTool(doc_, action.tool, out);
            applyOutcome(out);
            return;
        case ToolbarActionKind::Undo:
            applyOutcome(tools_.commitTextEdit(doc_));
            if (doc_.undo()) {
                tools_.clearSelectionAndTransientState();
                invalidateBitmapCache();
                updateWindowTitle();
                render();
            }
            return;
        case ToolbarActionKind::Redo:
            applyOutcome(tools_.commitTextEdit(doc_));
            if (doc_.redo()) {
                tools_.clearSelectionAndTransientState();
                invalidateBitmapCache();
                updateWindowTitle();
                render();
            }
            return;
        case ToolbarActionKind::Copy: performCopyCurrent(); return;
        case ToolbarActionKind::Save: performSaveCurrent(); return;
        case ToolbarActionKind::CopyContactSheet: performCopyContactSheet(); return;
        case ToolbarActionKind::SaveAllPng: performSaveAllPng(); return;
        case ToolbarActionKind::SaveGif: performSaveGif(); return;
        case ToolbarActionKind::SelectColor:
            tools_.setColor(doc_, action.color);
            render();
            return;
        case ToolbarActionKind::PickCustomColor:
            if (auto c = EditorDialogs::pickCustomColor(hwnd_, tools_.activeColor())) {
                tools_.setColor(doc_, *c);
                render();
            }
            return;
        case ToolbarActionKind::SelectStrokeWidth: tools_.setStrokeWidth(action.strokeWidth); render(); return;
        case ToolbarActionKind::ToggleFilled: tools_.toggleFilled(); render(); return;
        case ToolbarActionKind::ToggleTextBold: tools_.toggleTextBold(doc_); render(); return;
        case ToolbarActionKind::ToggleTextBackdrop: tools_.toggleTextBackdrop(doc_); render(); return;
        case ToolbarActionKind::TextSizeDown: tools_.adjustTextSize(doc_, -3.0f); render(); return;
        case ToolbarActionKind::TextSizeUp: tools_.adjustTextSize(doc_, 3.0f); render(); return;
        case ToolbarActionKind::ToggleEraseMode: tools_.toggleErasePixelsMode(); render(); return;
        case ToolbarActionKind::CropApply: applyOutcome(tools_.applyPendingCrop(doc_)); return;
        case ToolbarActionKind::CropCancel: applyOutcome(tools_.cancelPendingCrop()); return;
        case ToolbarActionKind::ToggleApplyAllFrames: tools_.toggleApplyAllFrames(); render(); return;
        case ToolbarActionKind::TearToggleTop:
        case ToolbarActionKind::TearToggleBottom:
        case ToolbarActionKind::TearToggleLeft:
        case ToolbarActionKind::TearToggleRight:
        case ToolbarActionKind::TearToggleAll:
        case ToolbarActionKind::TearClear:
        case ToolbarActionKind::TearToggleShadow:
        case ToolbarActionKind::TearRandomizeSeed:
        case ToolbarActionKind::TearDepthDown:
        case ToolbarActionKind::TearDepthUp: {
            TearBorderConfig cfg = doc_.activeFrame().tearBorder();
            if (action.kind == ToolbarActionKind::TearToggleTop) cfg.top = !cfg.top;
            else if (action.kind == ToolbarActionKind::TearToggleBottom) cfg.bottom = !cfg.bottom;
            else if (action.kind == ToolbarActionKind::TearToggleLeft) cfg.left = !cfg.left;
            else if (action.kind == ToolbarActionKind::TearToggleRight) cfg.right = !cfg.right;
            else if (action.kind == ToolbarActionKind::TearToggleAll) {
                const bool en = !(cfg.top && cfg.bottom && cfg.left && cfg.right);
                cfg.top = cfg.bottom = cfg.left = cfg.right = en;
            } else if (action.kind == ToolbarActionKind::TearClear) cfg.top = cfg.bottom = cfg.left = cfg.right = false;
            else if (action.kind == ToolbarActionKind::TearToggleShadow) cfg.dropShadow = !cfg.dropShadow;
            else if (action.kind == ToolbarActionKind::TearRandomizeSeed) cfg.seed = cfg.seed * 1664525u + 1013904223u;
            else if (action.kind == ToolbarActionKind::TearDepthDown) cfg.toothDepth = std::max(4.0f, cfg.toothDepth - 2.0f);
            else if (action.kind == ToolbarActionKind::TearDepthUp) cfg.toothDepth = std::min(26.0f, cfg.toothDepth + 2.0f);
            doc_.setTearBorderActiveOrAll(cfg, tools_.applyAllFrames());
            render();
            return;
        }
        case ToolbarActionKind::ZoomOut: {
            const auto vp = canvasViewport();
            setZoomCentered(zoom_ / 1.25f, (vp.left + vp.right) * 0.5f, (vp.top + vp.bottom) * 0.5f);
            render();
            return;
        }
        case ToolbarActionKind::Zoom100: zoom_ = 1.0f; panX_ = panY_ = 0.0f; render(); return;
        case ToolbarActionKind::ZoomIn: {
            const auto vp = canvasViewport();
            setZoomCentered(zoom_ * 1.25f, (vp.left + vp.right) * 0.5f, (vp.top + vp.bottom) * 0.5f);
            render();
            return;
        }
        case ToolbarActionKind::ZoomFit: zoomToFit(); render(); return;
        case ToolbarActionKind::TogglePixelGrid: showPixelGrid_ = !showPixelGrid_; render(); return;
    }
}

void EditorWindow::handleFilmstripAction(const FilmstripAction& action) {
    if (doc_.empty()) return;
    applyOutcome(tools_.commitTextEdit(doc_));
    switch (action.kind) {
        case FilmstripActionKind::SelectFrame:
            doc_.setActiveIndex(action.frameIndex);
            tools_.clearSelectionAndTransientState();
            invalidateBitmapCache();
            updateWindowTitle();
            render();
            return;
        case FilmstripActionKind::PrevFrame:
            doc_.setActiveIndex((doc_.activeIndex() + doc_.frameCount() - 1) % doc_.frameCount());
            tools_.clearSelectionAndTransientState();
            invalidateBitmapCache();
            updateWindowTitle();
            render();
            return;
        case FilmstripActionKind::NextFrame:
            doc_.setActiveIndex((doc_.activeIndex() + 1) % doc_.frameCount());
            tools_.clearSelectionAndTransientState();
            invalidateBitmapCache();
            updateWindowTitle();
            render();
            return;
        case FilmstripActionKind::TogglePlay:
            isPlaying_ = !isPlaying_;
            updatePlaybackTimer();
            render();
            return;
        case FilmstripActionKind::CycleFps: {
            const int cur = doc_.playbackFps();
            doc_.setPlaybackFps(cur < 6 ? 6 : (cur < 15 ? 15 : (cur < 30 ? 30 : (cur < 60 ? 60 : 6))));
            updatePlaybackTimer();
            render();
            return;
        }
        case FilmstripActionKind::ToggleOnionSkin:
            onionSkin_ = !onionSkin_;
            cachedOnionBmp_.Reset();
            render();
            return;
        case FilmstripActionKind::CopyAnnToAll:
            doc_.copyAnnotationsFromActiveToAll();
            showToast(L"Copied annotations to all " + std::to_wstring(doc_.frameCount()) + L" frames!");
            return;
        case FilmstripActionKind::DeleteActiveFrame:
            if (doc_.deleteFrame(doc_.activeIndex())) {
                tools_.clearSelectionAndTransientState();
                invalidateBitmapCache();
                filmstrip_.clearCache();
                updateWindowTitle();
                showToast(L"Deleted frame (Ctrl+Z to undo)");
            }
            return;
    }
}

void EditorWindow::performCopyCurrent() {
    if (doc_.empty()) return;
    applyOutcome(tools_.commitTextEdit(doc_));
    if (exporter_.copyFrameToClipboard(hwnd_, doc_.activeFrame())) {
        showToast(L"Copied frame to clipboard (PNG + DIB)");
    }
}

void EditorWindow::performCopyContactSheet() {
    if (doc_.empty()) return;
    applyOutcome(tools_.commitTextEdit(doc_));
    const FrameBuffer sheet = exporter_.buildContactSheet(doc_, 4, 12);
    if (exporter_.copyBufferToClipboard(hwnd_, sheet)) {
        showToast(L"Copied " + std::to_wstring(doc_.frameCount()) + L"-frame contact sheet to clipboard!");
    }
}

uint64_t EditorWindow::computeDocRevisionSignature() const noexcept {
    uint64_t sig = static_cast<uint64_t>(doc_.frameCount()) * 1315423911ULL;
    for (size_t i = 0; i < doc_.frameCount(); ++i) {
        sig ^= (doc_.frameAt(i).revision() + 0x9E3779B97F4A7C15ULL + (sig << 6) + (sig >> 2));
    }
    return sig;
}

void EditorWindow::performSaveCurrent() {
    if (doc_.empty()) return;
    applyOutcome(tools_.commitTextEdit(doc_));
    if (auto path = EditorDialogs::pickSaveImagePath(hwnd_)) {
        if (exporter_.saveFrameToFile(doc_.activeFrame(), *path)) {
            lastManualSaveSig_ = computeDocRevisionSignature();
            showToast(L"Saved image!");
        }
    }
}

void EditorWindow::performSaveAllPng() {
    if (doc_.empty()) return;
    applyOutcome(tools_.commitTextEdit(doc_));
    if (auto folder = EditorDialogs::pickOutputFolder(hwnd_, L"Select Folder to Export All Frames (PNG)")) {
        const int count = exporter_.saveAllFramesPng(doc_, *folder, L"fastsnip_frame");
        if (count > 0) lastManualSaveSig_ = computeDocRevisionSignature();
        showToast(L"Saved " + std::to_wstring(count) + L" PNG frames!");
    }
}

void EditorWindow::performSaveGif() {
    if (doc_.empty()) return;
    applyOutcome(tools_.commitTextEdit(doc_));
    if (auto path = EditorDialogs::pickSaveGifPath(hwnd_)) {
        if (exporter_.saveAnimatedGif(doc_, *path)) {
            lastManualSaveSig_ = computeDocRevisionSignature();
            showToast(L"Saved looping Animated GIF!");
        }
    }
}

LRESULT CALLBACK EditorWindow::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    EditorWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<EditorWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<EditorWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handleMessage(msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT EditorWindow::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CLOSE: hideAndReleaseMemory(); return 0;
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
        case WM_TIMER:
            if (wParam == kTimerCaret && tools_.editingTextId().has_value()) {
                tools_.toggleCaretBlink();
                render();
            } else if (wParam == kTimerToast) {
                KillTimer(hwnd_, kTimerToast);
                toastText_.clear();
                render();
            } else if (wParam == kTimerPlayback && isPlaying_ && doc_.frameCount() > 1) {
                doc_.setActiveIndex((doc_.activeIndex() + 1) % doc_.frameCount());
                invalidateBitmapCache();
                updateWindowTitle();
                render();
            }
            return 0;
        case WM_MOUSEWHEEL: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd_, &pt);
            const float mx = static_cast<float>(pt.x);
            const float my = static_cast<float>(pt.y);
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (doc_.frameCount() > 1 && filmstrip_.onMouseWheel(delta, mx, my, filmstripRect())) {
                render();
                return 0;
            }
            if ((GetKeyState(VK_SHIFT) & 0x8000) != 0 && doc_.frameCount() > 1) {
                handleFilmstripAction({delta > 0 ? FilmstripActionKind::PrevFrame : FilmstripActionKind::NextFrame});
                return 0;
            }
            setZoomCentered(zoom_ * (delta > 0 ? 1.18f : (1.0f / 1.18f)), mx, my);
            render();
            return 0;
        }
        case WM_MBUTTONDOWN:
            isPanning_ = true;
            panStartMouseX_ = static_cast<float>(GET_X_LPARAM(lParam));
            panStartMouseY_ = static_cast<float>(GET_Y_LPARAM(lParam));
            panStartX_ = panX_;
            panStartY_ = panY_;
            SetCapture(hwnd_);
            return 0;
        case WM_MBUTTONUP:
            if (isPanning_) { isPanning_ = false; ReleaseCapture(); }
            return 0;
        case WM_LBUTTONDOWN: {
            const float mx = static_cast<float>(GET_X_LPARAM(lParam));
            const float my = static_cast<float>(GET_Y_LPARAM(lParam));
            if (my <= EditorToolbar::kTotalH) {
                if (auto act = toolbar_.onClick(mx, my)) handleToolbarAction(*act);
                return 0;
            }
            if (doc_.frameCount() > 1 && my >= filmstripRect().top && my <= filmstripRect().bottom) {
                if (auto act = filmstrip_.onClick(mx, my, doc_, filmstripRect())) handleFilmstripAction(*act);
                return 0;
            }
            if (doc_.empty()) return 0;
            if (spaceDown_) {
                isPanning_ = true;
                pannedWhileSpaceDown_ = true;
                panStartMouseX_ = mx;
                panStartMouseY_ = my;
                panStartX_ = panX_;
                panStartY_ = panY_;
                SetCapture(hwnd_);
                return 0;
            }
            applyOutcome(tools_.onPointerDown(doc_, screenToImage(mx, my), zoom_));
            return 0;
        }
        case WM_MOUSEMOVE: {
            const float mx = static_cast<float>(GET_X_LPARAM(lParam));
            const float my = static_cast<float>(GET_Y_LPARAM(lParam));
            if (isPanning_) {
                panX_ = panStartX_ + (mx - panStartMouseX_);
                panY_ = panStartY_ + (my - panStartMouseY_);
                render();
                return 0;
            }
            const bool tbChanged = toolbar_.onMouseMove(mx, my);
            const auto vp = canvasViewport();
            cursorInCanvas_ = (my >= vp.top && my <= vp.bottom && !doc_.empty());
            const Vec2 imgPt = screenToImage(mx, my);
            if (cursorInCanvas_) {
                cursorImgX_ = static_cast<int>(std::floor(imgPt.x));
                cursorImgY_ = static_cast<int>(std::floor(imgPt.y));
            }
            const auto out = tools_.onPointerMove(doc_, imgPt, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            if (out.needsRepaint || tbChanged || cursorInCanvas_) render();
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            toolbar_.onMouseLeave();
            cursorInCanvas_ = false;
            render();
            return 0;
        case WM_LBUTTONUP:
            if (isPanning_) { isPanning_ = false; ReleaseCapture(); return 0; }
            applyOutcome(tools_.onPointerUp(doc_, GetTickCount()));
            return 0;
        case WM_CHAR:
            applyOutcome(tools_.onTextChar(doc_, static_cast<wchar_t>(wParam), (GetKeyState(VK_CONTROL) & 0x8000) != 0));
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd_, &pt);
                const float my = static_cast<float>(pt.y);
                const auto vp = canvasViewport();
                LPCWSTR cur = IDC_ARROW;
                if (isPanning_ || spaceDown_) cur = IDC_SIZEALL;
                else if (my >= vp.top && my <= vp.bottom && !doc_.empty()) {
                    if (tools_.activeTool() == ToolKind::Text) cur = IDC_IBEAM;
                    else if (tools_.activeTool() != ToolKind::Select) cur = IDC_CROSS;
                }
                SetCursor(LoadCursorW(nullptr, cur));
                return TRUE;
            }
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
        case WM_KEYUP:
            if (wParam == VK_SPACE) {
                if (spaceDown_ && !pannedWhileSpaceDown_ && doc_.frameCount() > 1 && !tools_.editingTextId().has_value()) {
                    handleFilmstripAction({FilmstripActionKind::TogglePlay});
                }
                spaceDown_ = pannedWhileSpaceDown_ = false;
            }
            return 0;
        case WM_KEYDOWN: {
            const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (tools_.editingTextId().has_value()) {
                if (wParam == VK_ESCAPE || (wParam == VK_RETURN && ctrl)) applyOutcome(tools_.commitTextEdit(doc_));
                return 0;
            }
            if (ctrl) {
                if (wParam == 'Z') { handleToolbarAction({shift ? ToolbarActionKind::Redo : ToolbarActionKind::Undo}); return 0; }
                if (wParam == 'Y') { handleToolbarAction({ToolbarActionKind::Redo}); return 0; }
                if (wParam == 'C') { if (shift && doc_.frameCount() > 1) performCopyContactSheet(); else performCopyCurrent(); return 0; }
                if (wParam == 'S') { if (shift && doc_.frameCount() > 1) performSaveAllPng(); else performSaveCurrent(); return 0; }
            }
            ToolEventOutcome out;
            switch (wParam) {
                case VK_SPACE: if (!spaceDown_) { spaceDown_ = true; pannedWhileSpaceDown_ = false; } return 0;
                case VK_ESCAPE:
                    if (tools_.handleEscape(doc_, out)) applyOutcome(out);
                    else hideAndReleaseMemory();
                    return 0;
                case VK_RETURN:
                    if (tools_.activeTool() == ToolKind::Crop && tools_.hasCropBox()) applyOutcome(tools_.applyPendingCrop(doc_));
                    return 0;
                case VK_DELETE: case VK_BACK: applyOutcome(tools_.deleteSelected(doc_)); return 0;
                case VK_LEFT: case VK_OEM_COMMA: if (doc_.frameCount() > 1) handleFilmstripAction({FilmstripActionKind::PrevFrame}); return 0;
                case VK_RIGHT: case VK_OEM_PERIOD: if (doc_.frameCount() > 1) handleFilmstripAction({FilmstripActionKind::NextFrame}); return 0;
                case 'V': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Select}); return 0;
                case 'A': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Arrow}); return 0;
                case 'P': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Pen}); return 0;
                case 'H': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Highlighter}); return 0;
                case 'L': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Line}); return 0;
                case 'R': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Rect}); return 0;
                case 'E': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Ellipse}); return 0;
                case 'T': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Text}); return 0;
                case 'N': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::StepBadge}); return 0;
                case 'B': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Pixelate}); return 0;
                case 'X': handleToolbarAction({ToolbarActionKind::SelectTool, tools_.erasePixelsMode() ? ToolKind::ErasePixel : ToolKind::EraseAnnotation}); return 0;
                case 'C': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Crop}); return 0;
                case 'J': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Tear}); return 0;
                case 'G': handleToolbarAction({ToolbarActionKind::TogglePixelGrid}); return 0;
                case 'O': if (doc_.frameCount() > 1) handleFilmstripAction({FilmstripActionKind::ToggleOnionSkin}); return 0;
                case '0': handleToolbarAction({ToolbarActionKind::ZoomFit}); return 0;
                case '1': handleToolbarAction({ToolbarActionKind::Zoom100}); return 0;
                case VK_OEM_PLUS: case VK_ADD: handleToolbarAction({ToolbarActionKind::ZoomIn}); return 0;
                case VK_OEM_MINUS: case VK_SUBTRACT: handleToolbarAction({ToolbarActionKind::ZoomOut}); return 0;
                case VK_OEM_4: tools_.setStrokeWidth(tools_.strokeWidth() - 2.0f); render(); return 0;
                case VK_OEM_6: tools_.setStrokeWidth(tools_.strokeWidth() + 2.0f); render(); return 0;
                default: return 0;
            }
        }
        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

} // namespace fastsnip
