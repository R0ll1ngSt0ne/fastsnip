#include "ui/EditorWindow.h"

#include "storage/LayeredDocumentIO.h"
#include "ui/EditorDialogs.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <filesystem>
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
constexpr UINT_PTR kTimerBrushBadge = 204;
constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;

bool hasFsnipExt(const std::wstring& path) {
    std::wstring ext = std::filesystem::path(path).extension().wstring();
    for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
    return ext == L".fsnip";
}
} // namespace

EditorWindow::EditorWindow(HINSTANCE hInstance, D2DContext& d2d)
    : hInstance_(hInstance),
      d2d_(d2d),
      renderer_(d2d),
      chrome_(d2d),
      exporter_(d2d),
      toolbar_(d2d),
      filmstrip_(d2d),
      recentsPanel_(d2d) {}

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
        KillTimer(hwnd_, kTimerBrushBadge);
    }
    invalidateBitmapCache();
    filmstrip_.clearCache();
    recentsPanel_.clearBitmaps();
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
    if (onRequestRecentsRefresh_) onRequestRecentsRefresh_();
}

void EditorWindow::flushPendingEditsIfNeeded() {
    if (onClosingWithEdits_ && !doc_.empty()) {
        const uint64_t curSig = computeDocRevisionSignature();
        if (curSig != initialRevisionSig_ && curSig != lastManualSaveSig_) {
            onClosingWithEdits_(std::move(doc_), backedFilePath_);
        }
    }
}

void EditorWindow::hideAndReleaseMemory() {
    if (!hwnd_) return;
    applyOutcome(tools_.commitTextEdit(doc_));
    isPlaying_ = false;
    updatePlaybackTimer();
    KillTimer(hwnd_, kTimerCaret);
    KillTimer(hwnd_, kTimerToast);
    KillTimer(hwnd_, kTimerBrushBadge);
    ShowWindow(hwnd_, SW_HIDE);

    flushPendingEditsIfNeeded();
    doc_.clear();
    backedFilePath_.clear();
    tools_.resetForNewDocument();
    invalidateBitmapCache();
    filmstrip_.clearCache();
}

void EditorWindow::openBrowserOnly() {
    if (!hwnd_) return;
    showRecentsPanel_ = true;
    if (!IsWindowVisible(hwnd_)) {
        POINT pt{};
        GetCursorPos(&pt);
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        const int workW = mi.rcWork.right - mi.rcWork.left;
        const int workH = mi.rcWork.bottom - mi.rcWork.top;
        const int w = std::min(1080, workW - 80);
        const int h = std::min(700, workH - 80);
        SetWindowPos(hwnd_, nullptr, mi.rcWork.left + (workW - w) / 2, mi.rcWork.top + (workH - h) / 2, w, h, SWP_NOZORDER);
    }
    updateWindowTitle();
    ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    render();
    if (onRequestRecentsRefresh_) onRequestRecentsRefresh_();
}

void EditorWindow::openDocument(CaptureDocument doc, bool autoCopiedToast, std::wstring backedPath) {
    if (!hwnd_ || doc.empty()) return;

    applyOutcome(tools_.commitTextEdit(doc_));
    flushPendingEditsIfNeeded();

    doc_ = std::move(doc);
    backedFilePath_ = std::move(backedPath);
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
    const int extraW = static_cast<int>(showRecentsPanel_ ? RecentCapturesPanel::kWidth : 0.0f) + 120;
    const int extraH = static_cast<int>(EditorToolbar::kTotalH + kStatusBarH + (doc_.frameCount() > 1 ? FilmstripBar::kHeight : 0.0f) + 96.0f);
    const int desiredW = std::clamp(img.width + extraW, 1020, workW - 60);
    const int desiredH = std::clamp(img.height + extraH, 620, workH - 60);
    if (!IsZoomed(hwnd_) && !IsWindowVisible(hwnd_)) {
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

    ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    render();

    // Kick off non-blocking async scan of recent captures AFTER the editor is already visible and interactive!
    if (onRequestRecentsRefresh_) onRequestRecentsRefresh_();
}

void EditorWindow::setRecentEntries(std::vector<RecentCaptureEntry> entries, bool loading) {
    recentsPanel_.setEntries(std::move(entries), loading);
    if (isVisible()) render();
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

D2D1_RECT_F EditorWindow::recentsPanelRect() const noexcept {
    const float bottom = static_cast<float>(clientH_) - kStatusBarH;
    return D2D1::RectF(0.0f, EditorToolbar::kTotalH, showRecentsPanel_ ? RecentCapturesPanel::kWidth : 0.0f, std::max(EditorToolbar::kTotalH + 20.0f, bottom));
}

D2D1_RECT_F EditorWindow::canvasViewport() const noexcept {
    const float left = showRecentsPanel_ ? RecentCapturesPanel::kWidth : 0.0f;
    const float bottom = static_cast<float>(clientH_) - kStatusBarH - (doc_.frameCount() > 1 ? FilmstripBar::kHeight : 0.0f);
    return D2D1::RectF(left, EditorToolbar::kTotalH, std::max(left + 20.0f, static_cast<float>(clientW_)), std::max(EditorToolbar::kTotalH + 20.0f, bottom));
}

D2D1_RECT_F EditorWindow::filmstripRect() const noexcept {
    const float left = showRecentsPanel_ ? RecentCapturesPanel::kWidth : 0.0f;
    const float bottom = static_cast<float>(clientH_) - kStatusBarH;
    return D2D1::RectF(left, bottom - FilmstripBar::kHeight, std::max(left + 20.0f, static_cast<float>(clientW_)), bottom);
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
    s.effectiveDiameter = tools_.effectiveBrushDiameter();
    s.shapeFilled = tools_.shapeFilled();
    s.textFontSize = tools_.textFontSize();
    s.textBold = tools_.textBold();
    s.textBackdrop = tools_.textBackdrop();
    s.eraserMode = tools_.eraserMode();
    s.applyAllFrames = tools_.applyAllFrames();
    if (!doc_.empty()) s.tearBorder = doc_.activeFrame().tearBorder();
    s.canUndo = doc_.canUndo();
    s.canRedo = doc_.canRedo();
    s.isMultiFrame = doc_.frameCount() > 1;
    s.hasPendingCrop = tools_.hasCropBox() && !tools_.pendingCrop().isEmpty();
    s.recentsOpen = showRecentsPanel_;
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
    if (hwnd_) SetTimer(hwnd_, kTimerToast, 1950, nullptr);
    if (isVisible()) render();
}

void EditorWindow::showBrushHudBriefly() {
    brushBadgeExpireTick_ = GetTickCount() + 900;
    if (hwnd_) SetTimer(hwnd_, kTimerBrushBadge, 950, nullptr);
}

void EditorWindow::updateWindowTitle() {
    if (!hwnd_) return;
    if (doc_.empty()) {
        SetWindowTextW(hwnd_, L"FastSnip Editor — Recent Captures");
        return;
    }
    const auto& img = doc_.activeFrame().image();
    std::wostringstream oss;
    oss << L"FastSnip Editor — " << img.width << L"×" << img.height;
    if (doc_.frameCount() > 1) {
        oss << L"  [Frame " << (doc_.activeIndex() + 1) << L" / " << doc_.frameCount() << L"]";
    }
    if (!backedFilePath_.empty()) {
        oss << L"  •  " << std::filesystem::path(backedFilePath_).filename().wstring();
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
        chrome_.renderCanvasToolOverlays(rt_.Get(), fd, tools_, zoom_);
        rt_->SetTransform(prevXform);

        const EditorChromeState chromeState = buildChromeState();
        chrome_.renderBrushCursorOverlay(rt_.Get(), tools_, chromeState);
    } else if (auto emptyFmt = d2d_.createTextFormat(14.0f, false)) {
        ComPtr<ID2D1SolidColorBrush> muted;
        rt_->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
        emptyFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        emptyFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const std::wstring msg = L"Press PrintScreen to capture, Ctrl+O to open a .fsnip / image, or click a recent capture on the left.";
        rt_->DrawTextW(msg.c_str(), static_cast<UINT32>(msg.size()), emptyFmt.Get(), vp, muted.Get());
    }
    rt_->PopAxisAlignedClip();

    if (showRecentsPanel_) {
        recentsPanel_.render(rt_.Get(), recentsPanelRect());
    }
    toolbar_.render(rt_.Get(), tbState);
    if (doc_.frameCount() > 1) filmstrip_.render(rt_.Get(), doc_, filmstripRect(), isPlaying_, onionSkin_);
    const EditorChromeState chromeState = buildChromeState();
    chrome_.renderStatusBar(rt_.Get(), doc_, tools_, chromeState);
    chrome_.renderResizeGrip(rt_.Get(), chromeState);
    chrome_.renderToast(rt_.Get(), chromeState);
    toolbar_.renderTooltip(rt_.Get(), static_cast<float>(clientW_));

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        invalidateBitmapCache();
        filmstrip_.clearCache();
        recentsPanel_.clearBitmaps();
        rt_.Reset();
    }
}

EditorChromeState EditorWindow::buildChromeState() const noexcept {
    EditorChromeState s;
    s.clientW = clientW_;
    s.clientH = clientH_;
    s.statusBarH = kStatusBarH;
    s.toolbarTotalH = EditorToolbar::kTotalH;
    s.canvasViewport = canvasViewport();
    s.zoom = zoom_;
    s.isZoomedWindow = hwnd_ && IsZoomed(hwnd_) != FALSE;
    s.isPanning = isPanning_;
    s.spaceDown = spaceDown_;
    s.isBrushSizingDrag = isBrushSizingDrag_;
    s.brushDragAnchorX = brushDragAnchorX_;
    s.brushDragAnchorY = brushDragAnchorY_;
    s.showBrushBadge = GetTickCount() <= brushBadgeExpireTick_;
    s.cursorInCanvas = cursorInCanvas_;
    s.cursorScreenX = cursorScreenX_;
    s.cursorScreenY = cursorScreenY_;
    s.cursorImgX = cursorImgX_;
    s.cursorImgY = cursorImgY_;
    if (!toastText_.empty() && GetTickCount() <= toastExpireTick_) {
        s.toastText = toastText_;
    }
    return s;
}

void EditorWindow::handleToolbarAction(const ToolbarAction& action) {
    if (action.kind == ToolbarActionKind::ToggleRecents) {
        showRecentsPanel_ = !showRecentsPanel_;
        if (showRecentsPanel_ && onRequestRecentsRefresh_) onRequestRecentsRefresh_();
        render();
        return;
    }
    if (action.kind == ToolbarActionKind::OpenSettings) {
        if (onOpenSettings_) onOpenSettings_();
        return;
    }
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
        case ToolbarActionKind::SelectStrokeWidth:
            tools_.setStrokeWidth(doc_, action.strokeWidth);
            showBrushHudBriefly();
            render();
            return;
        case ToolbarActionKind::ToggleFilled: tools_.toggleFilled(); render(); return;
        case ToolbarActionKind::ToggleTextBold: tools_.toggleTextBold(doc_); render(); return;
        case ToolbarActionKind::ToggleTextBackdrop: tools_.toggleTextBackdrop(doc_); render(); return;
        case ToolbarActionKind::TextSizeDown: tools_.adjustTextSize(doc_, -3.0f); render(); return;
        case ToolbarActionKind::TextSizeUp: tools_.adjustTextSize(doc_, 3.0f); render(); return;
        case ToolbarActionKind::CycleEraseMode: tools_.cycleEraserMode(); render(); return;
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
        default: return;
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
        bool ok = false;
        if (hasFsnipExt(*path)) {
            ok = LayeredDocumentIO::save(d2d_, doc_, *path);
            if (ok) {
                backedFilePath_ = *path;
                updateWindowTitle();
            }
        } else {
            ok = exporter_.saveFrameToFile(doc_.activeFrame(), *path);
        }
        if (ok) {
            lastManualSaveSig_ = computeDocRevisionSignature();
            showToast(hasFsnipExt(*path) ? L"Saved layered .fsnip project!" : L"Saved image!");
        }
    }
}

void EditorWindow::performOpenDocument() {
    if (auto path = EditorDialogs::pickOpenDocumentPath(hwnd_)) {
        if (onSelectRecent_) {
            showToast(L"Loading document...");
            onSelectRecent_(*path, false);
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
                if (pt.x >= clientW_ - 18 && pt.y >= clientH_ - 18) {
                    return HTBOTTOMRIGHT;
                }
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
        case WM_TIMER:
            if (wParam == kTimerCaret && tools_.editingTextId().has_value()) {
                tools_.toggleCaretBlink();
                render();
            } else if (wParam == kTimerToast) {
                KillTimer(hwnd_, kTimerToast);
                toastText_.clear();
                render();
            } else if (wParam == kTimerBrushBadge) {
                KillTimer(hwnd_, kTimerBrushBadge);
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

            // Adobe-style Alt + Mouse Wheel resizes brush/stroke right on the picture!
            if ((GetKeyState(VK_MENU) & 0x8000) != 0) {
                const float step = (tools_.strokeWidth() >= 16.0f) ? 3.0f : (tools_.strokeWidth() >= 8.0f ? 2.0f : 1.0f);
                tools_.setStrokeWidth(doc_, tools_.strokeWidth() + (delta > 0 ? step : -step));
                showBrushHudBriefly();
                render();
                return 0;
            }
            if (showRecentsPanel_ && recentsPanel_.onMouseWheel(delta, mx, my, recentsPanelRect())) {
                render();
                return 0;
            }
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
        case WM_RBUTTONDOWN: {
            const float mx = static_cast<float>(GET_X_LPARAM(lParam));
            const float my = static_cast<float>(GET_Y_LPARAM(lParam));
            // Classic Adobe Photoshop Alt + Right-Drag horizontal brush size resize!
            if ((GetKeyState(VK_MENU) & 0x8000) != 0 && !doc_.empty()) {
                isBrushSizingDrag_ = true;
                brushDragAnchorX_ = mx;
                brushDragAnchorY_ = my;
                brushDragStartWidth_ = tools_.strokeWidth();
                tools_.beginContinuousStrokeEdit(doc_);
                SetCapture(hwnd_);
                render();
                return 0;
            }
            return 0;
        }
        case WM_RBUTTONUP:
            if (isBrushSizingDrag_) {
                isBrushSizingDrag_ = false;
                tools_.endContinuousStrokeEdit();
                ReleaseCapture();
                showBrushHudBriefly();
                render();
                return 0;
            }
            return 0;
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
                if (auto act = toolbar_.onMouseDown(mx, my)) {
                    if (toolbar_.isDraggingSlider()) {
                        tools_.beginContinuousStrokeEdit(doc_);
                        SetCapture(hwnd_);
                    }
                    handleToolbarAction(*act);
                }
                return 0;
            }
            if (showRecentsPanel_ && mx <= RecentCapturesPanel::kWidth && my <= recentsPanelRect().bottom) {
                if (auto click = recentsPanel_.onClick(mx, my, recentsPanelRect())) {
                    if (onSelectRecent_) {
                        showToast(L"Loading screenshot...");
                        onSelectRecent_(click->path, click->isDirectory);
                    }
                }
                return 0;
            }
            if (doc_.frameCount() > 1 && my >= filmstripRect().top && my <= filmstripRect().bottom && mx >= filmstripRect().left) {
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
            cursorScreenX_ = mx;
            cursorScreenY_ = my;

            if (isBrushSizingDrag_) {
                const float dx = mx - brushDragAnchorX_;
                tools_.setStrokeWidth(doc_, brushDragStartWidth_ + dx * 0.16f, false);
                render();
                return 0;
            }
            if (isPanning_) {
                panX_ = panStartX_ + (mx - panStartMouseX_);
                panY_ = panStartY_ + (my - panStartMouseY_);
                render();
                return 0;
            }

            std::optional<float> draggedStroke;
            const bool tbChanged = toolbar_.onMouseMove(mx, my, draggedStroke);
            if (draggedStroke.has_value()) {
                tools_.setStrokeWidth(doc_, *draggedStroke, false);
                showBrushHudBriefly();
                render();
                return 0;
            }

            const bool recChanged = showRecentsPanel_ && recentsPanel_.onMouseMove(mx, my, recentsPanelRect());
            const auto vp = canvasViewport();
            cursorInCanvas_ = (!doc_.empty() && mx >= vp.left && mx <= vp.right && my >= vp.top && my <= vp.bottom);
            const Vec2 imgPt = screenToImage(mx, my);
            if (cursorInCanvas_) {
                cursorImgX_ = static_cast<int>(std::floor(imgPt.x));
                cursorImgY_ = static_cast<int>(std::floor(imgPt.y));
            }
            const auto out = tools_.onPointerMove(doc_, imgPt, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            if (out.needsRepaint || tbChanged || recChanged || cursorInCanvas_) render();
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            toolbar_.onMouseLeave();
            recentsPanel_.onMouseLeave();
            cursorInCanvas_ = false;
            render();
            return 0;
        case WM_LBUTTONUP:
            if (toolbar_.isDraggingSlider()) {
                toolbar_.onMouseUp();
                tools_.endContinuousStrokeEdit();
                ReleaseCapture();
                render();
                return 0;
            }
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
                const float mx = static_cast<float>(pt.x);
                const float my = static_cast<float>(pt.y);
                const auto vp = canvasViewport();
                const bool inCanvas = (!doc_.empty() && mx >= vp.left && mx <= vp.right && my >= vp.top && my <= vp.bottom);

                if (isBrushSizingDrag_) {
                    SetCursor(nullptr); // Live circular brush overlay is the cursor
                    return TRUE;
                }
                if (isPanning_ || spaceDown_) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                    return TRUE;
                }
                if (inCanvas && tools_.usesCircularCursor()) {
                    SetCursor(nullptr); // Adobe-style exact circular brush/eraser overlay replaces cross cursor!
                    return TRUE;
                }
                LPCWSTR cur = IDC_ARROW;
                if (inCanvas) {
                    if (tools_.activeTool() == ToolKind::Text) cur = IDC_IBEAM;
                    else if (tools_.activeTool() == ToolKind::Select) {
                        if (tools_.isHoveringControlHandle(doc_, screenToImage(mx, my), zoom_)) cur = IDC_HAND;
                    } else {
                        cur = IDC_CROSS;
                    }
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
                if (wParam == VK_OEM_COMMA) { if (onOpenSettings_) onOpenSettings_(); return 0; }
                if (wParam == 'R') { handleToolbarAction({ToolbarActionKind::ToggleRecents}); return 0; }
                if (wParam == 'O') { performOpenDocument(); return 0; }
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
                case 'X': {
                    ToolKind et = ToolKind::EraseAnnotation;
                    if (tools_.eraserMode() == EraserMode::ImagePixels) et = ToolKind::ErasePixel;
                    else if (tools_.eraserMode() == EraserMode::WholeObject) et = ToolKind::EraseWholeObject;
                    handleToolbarAction({ToolbarActionKind::SelectTool, et});
                    return 0;
                }
                case 'C': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Crop}); return 0;
                case 'J': handleToolbarAction({ToolbarActionKind::SelectTool, ToolKind::Tear}); return 0;
                case 'G': handleToolbarAction({ToolbarActionKind::TogglePixelGrid}); return 0;
                case 'O': if (doc_.frameCount() > 1) handleFilmstripAction({FilmstripActionKind::ToggleOnionSkin}); return 0;
                case '0': handleToolbarAction({ToolbarActionKind::ZoomFit}); return 0;
                case '1': handleToolbarAction({ToolbarActionKind::Zoom100}); return 0;
                case VK_OEM_PLUS: case VK_ADD: handleToolbarAction({ToolbarActionKind::ZoomIn}); return 0;
                case VK_OEM_MINUS: case VK_SUBTRACT: handleToolbarAction({ToolbarActionKind::ZoomOut}); return 0;
                case VK_OEM_4:
                    tools_.setStrokeWidth(doc_, tools_.strokeWidth() - 2.0f);
                    showBrushHudBriefly();
                    render();
                    return 0;
                case VK_OEM_6:
                    tools_.setStrokeWidth(doc_, tools_.strokeWidth() + 2.0f);
                    showBrushHudBriefly();
                    render();
                    return 0;
                default: return 0;
            }
        }
        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

} // namespace fastsnip
