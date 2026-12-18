#include "ui/EditorWindow.h"
#include "ui/EditorDialogs.h"
#include "ui/EditorWheelRouter.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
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
} // namespace

EditorWindow::EditorWindow(HINSTANCE hInstance, D2DContext& d2d)
    : hInstance_(hInstance),
      d2d_(d2d),
      renderer_(d2d),
      chrome_(d2d),
      commands_(d2d),
      menuBar_(d2d),
      toolbar_(d2d),
      viewerBar_(d2d),
      filmstrip_(d2d),
      recentsPanel_(d2d),
      layersPanel_(d2d),
      review_(d2d),
      transformOverlay_(d2d),
      toolbarMenu_(d2d) {
    toolbar_.setTopOffset(EditorMenuBar::kHeight);
}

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

    EditorPalette::applyWindowTitleBarTheme(hwnd_);
    ensureRenderTarget();
    return true;
}

void EditorWindow::applyTheme() {
    if (!hwnd_) return;
    EditorPalette::applyWindowTitleBarTheme(hwnd_);
    if (isVisible()) render();
}

void EditorWindow::setToolbarConfig(const ToolbarConfig& cfg) {
    toolbarConfig_ = cfg;
    if (isVisible()) render();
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

void EditorWindow::focusWindowReliably() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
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
            return;
        }
    }
    BringWindowToTop(hwnd_);
    SetForegroundWindow(hwnd_);
    SetActiveWindow(hwnd_);
    SetFocus(hwnd_);
}

void EditorWindow::bringToFront() {
    if (!hwnd_) return;
    focusWindowReliably();
    if (onRequestRecentsRefresh_) onRequestRecentsRefresh_();
}

void EditorWindow::flushPendingEditsIfNeeded() {
    if (onClosingWithEdits_ && !doc_.empty() && !doc_.isExternalViewerFile()) {
        const uint64_t curSig = EditorCommandController::computeRevisionSignature(doc_);
        if (curSig != initialRevisionSig_ && curSig != lastManualSaveSig_) {
            onClosingWithEdits_(std::move(doc_), backedFilePath_);
        }
    }
}

void EditorWindow::hideAndReleaseMemory() {
    if (!hwnd_) return;
    menuBar_.dismiss();
    toolbarMenu_.dismiss();
    if (isFullscreen_) toggleFullscreen();
    commitActiveFreeTransformIfNeeded();
    applyOutcome(tools_.commitTextEdit(doc_));
    isPlaying_ = false;
    updatePlaybackTimer();
    KillTimer(hwnd_, kTimerCaret);
    KillTimer(hwnd_, kTimerToast);
    KillTimer(hwnd_, kTimerBrushBadge);
    ShowWindow(hwnd_, SW_HIDE);

    finishActiveReview(ReviewVerdict::Cancel, false);
    flushPendingEditsIfNeeded();
    for (auto& snap : docHistory_.drainAll()) {
        flushOrCancelSnapshot(std::move(snap));
    }
    review_.resetForNonReviewDoc();
    doc_.clear();
    backedFilePath_.clear();
    viewerMode_ = false;
    viewerBar_.onMouseLeave();
    viewport_.resetTransient();
    viewport_.setAutoFitActive(false);
    freeTransform_.cancel();
    tools_.resetForNewDocument();
    invalidateBitmapCache();
    filmstrip_.clearCache();
}

const ReviewSessionSnapshot* EditorWindow::activePausedReview() const noexcept {
    return review_.isActive() ? nullptr : docHistory_.suspendedReview();
}

EditorDocumentSnapshot EditorWindow::captureCurrentSnapshot() {
    EditorDocumentSnapshot snap;
    snap.doc = std::move(doc_);
    snap.backedFilePath = std::move(backedFilePath_);
    snap.initialRevisionSig = initialRevisionSig_;
    snap.lastManualSaveSig = lastManualSaveSig_;
    snap.showRecentsPanel = showRecentsPanel_;
    snap.viewerMode = viewerMode_;
    snap.review = review_.captureSnapshot();
    doc_.clear();
    backedFilePath_.clear();
    return snap;
}

void EditorWindow::flushOrCancelSnapshot(EditorDocumentSnapshot snap) {
    if (snap.hasReview()) {
        if (snap.review->perSheetMode) {
            if (onReviewSubmitMultiSheet_) {
                onReviewSubmitMultiSheet_(snap.review->session, ReviewVerdict::Cancel, {});
            }
        } else if (onReviewSubmit_) {
            onReviewSubmit_(
                snap.review->session,
                ReviewVerdict::Cancel,
                snap.review->summaryComment,
                snap.doc,
                snap.review->tileFlags);
        }
        return;
    }
    if (onClosingWithEdits_ && !snap.doc.empty() && !snap.doc.isExternalViewerFile()) {
        const uint64_t curSig = EditorCommandController::computeRevisionSignature(snap.doc);
        if (snap.hasUnsavedNonReviewEdits(curSig)) {
            onClosingWithEdits_(std::move(snap.doc), snap.backedFilePath);
        }
    }
}

void EditorWindow::restoreDocumentSnapshot(EditorDocumentSnapshot snap, const std::wstring& toastMsg) {
    if (snap.doc.empty()) return;
    doc_ = std::move(snap.doc);
    backedFilePath_ = std::move(snap.backedFilePath);
    initialRevisionSig_ = snap.initialRevisionSig;
    lastManualSaveSig_ = snap.lastManualSaveSig;
    showRecentsPanel_ = snap.showRecentsPanel;
    if (snap.review.has_value()) {
        viewerMode_ = false;
        review_.restoreSnapshot(*snap.review);
    } else {
        viewerMode_ = snap.viewerMode;
        review_.resetForNonReviewDoc();
    }

    freeTransform_.cancel();
    tools_.resetForNewDocument();
    isPlaying_ = false;
    onionSkin_ = false;
    viewport_.setAutoFitActive(true);
    invalidateBitmapCache();
    filmstrip_.clearCache();
    updatePlaybackTimer();

    updateWindowTitle();
    focusWindowReliably();

    RECT rc{};
    if (GetClientRect(hwnd_, &rc) && (rc.right - rc.left) > 0 && (rc.bottom - rc.top) > 0) {
        clientW_ = static_cast<int>(rc.right - rc.left);
        clientH_ = static_cast<int>(rc.bottom - rc.top);
    }
    ensureRenderTarget();
    if (rt_) rt_->Resize(D2D1::SizeU(static_cast<UINT32>(clientW_), static_cast<UINT32>(clientH_)));

    viewport_.zoomToFit(canvasViewport(), doc_.activeFrame().displayWidth(), doc_.activeFrame().displayHeight());
    if (!toastMsg.empty()) showToast(toastMsg);
    else render();
}

bool EditorWindow::tryUndoDocumentSwap() {
    if (!docHistory_.canUndoSwap()) return false;
    applyOutcome(tools_.commitTextEdit(doc_));
    auto restored = docHistory_.undoSwap(captureCurrentSnapshot());
    if (!restored) return false;
    const std::wstring msg = restored->hasReview()
        ? L"Restored paused Review session (Ctrl+Y to switch back)"
        : L"Restored previous document (Ctrl+Y to switch back)";
    restoreDocumentSnapshot(std::move(*restored), msg);
    return true;
}

bool EditorWindow::tryRedoDocumentSwap() {
    if (!docHistory_.canRedoSwap()) return false;
    applyOutcome(tools_.commitTextEdit(doc_));
    auto restored = docHistory_.redoSwap(captureCurrentSnapshot());
    if (!restored) return false;
    const std::wstring msg = restored->hasReview()
        ? L"Switched forward to Review session (Ctrl+Z to go back)"
        : L"Switched forward to next document (Ctrl+Z to go back)";
    restoreDocumentSnapshot(std::move(*restored), msg);
    return true;
}

bool EditorWindow::tryResumePausedReview() {
    if (review_.isActive() || !docHistory_.hasSuspendedReview()) return false;
    applyOutcome(tools_.commitTextEdit(doc_));
    auto restored = docHistory_.resumeSuspendedReview(captureCurrentSnapshot());
    if (!restored) return false;
    restoreDocumentSnapshot(std::move(*restored), L"Resumed Review session (Ctrl+Y to switch back to snip)");
    return true;
}

void EditorWindow::openBrowserOnly() {
    if (!hwnd_) return;
    viewerMode_ = false;
    showRecentsPanel_ = true;
    const bool wasHidden = !IsWindowVisible(hwnd_);
    if (IsIconic(hwnd_)) {
        ShowWindow(hwnd_, SW_RESTORE);
    }
    if (wasHidden && !IsZoomed(hwnd_)) {
        POINT pt{};
        GetCursorPos(&pt);
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        const int workW = std::max(320, static_cast<int>(mi.rcWork.right - mi.rcWork.left));
        const int workH = std::max(240, static_cast<int>(mi.rcWork.bottom - mi.rcWork.top));
        const int w = std::min(1080, std::max(320, workW - 80));
        const int h = std::min(700, std::max(240, workH - 80));
        SetWindowPos(hwnd_, nullptr, mi.rcWork.left + (workW - w) / 2, mi.rcWork.top + (workH - h) / 2, w, h, SWP_NOZORDER);
    }
    updateWindowTitle();
    focusWindowReliably();
    render();
    if (onRequestRecentsRefresh_) onRequestRecentsRefresh_();
}

void EditorWindow::presentDocumentWindow(bool allowResizeIfVisible, const std::wstring& toastMsg) {
    initialRevisionSig_ = EditorCommandController::computeRevisionSignature(doc_);
    lastManualSaveSig_ = initialRevisionSig_;
    freeTransform_.cancel();
    tools_.resetForNewDocument();
    isPlaying_ = false;
    onionSkin_ = false;
    viewport_.setAutoFitActive(true);
    invalidateBitmapCache();
    filmstrip_.clearCache();
    updatePlaybackTimer();

    const bool wasHidden = !IsWindowVisible(hwnd_);
    const bool wasIconic = IsIconic(hwnd_) != FALSE;
    if (wasIconic) {
        // Restore iconic windows BEFORE checking IsZoomed / sizing / reading GetClientRect,
        // otherwise Windows returns a 0x0 client rect and zoomToFit collapses to ~10-35%!
        ShowWindow(hwnd_, SW_RESTORE);
    }

    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    const int workW = std::max(320, static_cast<int>(mi.rcWork.right - mi.rcWork.left));
    const int workH = std::max(240, static_cast<int>(mi.rcWork.bottom - mi.rcWork.top));

    const int dispW = doc_.activeFrame().displayWidth();
    const int dispH = doc_.activeFrame().displayHeight();
    RECT frameRc{0, 0, 0, 0};
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE));
    const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_EXSTYLE));
    const UINT dpi = std::max(96u, GetDpiForWindow(hwnd_));
    AdjustWindowRectExForDpi(&frameRc, style, FALSE, exStyle, dpi);

    EditorWindowSizingInput sizing;
    sizing.imgW = dispW;
    sizing.imgH = dispH;
    sizing.workW = workW;
    sizing.workH = workH;
    sizing.nonClientW = frameRc.right - frameRc.left;
    sizing.nonClientH = frameRc.bottom - frameRc.top;
    sizing.chromeW = viewerMode_
        ? 0.0f
        : ((showRecentsPanel_ ? RecentCapturesPanel::kWidth : 0.0f) +
           (showLayersPanel_ ? LayersPanel::kWidth : 0.0f));
    sizing.chromeH = viewerMode_
        ? (ViewerOverlayBar::kReservedBottomH + review_.bannerHeight(activePausedReview()))
        : (kChromeTopH +
           review_.bannerHeight(activePausedReview()) +
           kStatusBarH +
           (doc_.frameCount() > 1 ? FilmstripBar::kHeight : 0.0f));
    sizing.isReview = review_.isActive();
    const EditorWindowSize desired = EditorViewport::computeInitialWindowSize(sizing);

    if (!IsZoomed(hwnd_) && !isFullscreen_ && (allowResizeIfVisible || wasHidden)) {
        SetWindowPos(
            hwnd_,
            nullptr,
            mi.rcWork.left + (workW - desired.width) / 2,
            mi.rcWork.top + (workH - desired.height) / 2,
            desired.width,
            desired.height,
            SWP_NOZORDER);
    }

    updateWindowTitle();
    focusWindowReliably();

    RECT rc{};
    if (GetClientRect(hwnd_, &rc) && (rc.right - rc.left) > 0 && (rc.bottom - rc.top) > 0) {
        clientW_ = static_cast<int>(rc.right - rc.left);
        clientH_ = static_cast<int>(rc.bottom - rc.top);
    }
    ensureRenderTarget();
    if (rt_) rt_->Resize(D2D1::SizeU(static_cast<UINT32>(clientW_), static_cast<UINT32>(clientH_)));

    viewport_.zoomToFit(canvasViewport(), dispW, dispH);
    if (!toastMsg.empty()) showToast(toastMsg);
    else render();
}

void EditorWindow::openDocument(CaptureDocument doc, bool autoCopiedToast, std::wstring backedPath) {
    if (!hwnd_ || doc.empty()) return;

    const bool wasHiddenOrEmpty = !IsWindowVisible(hwnd_) || doc_.empty();
    const bool prevWasExternal = !doc_.empty() && doc_.isExternalViewerFile();
    commitActiveFreeTransformIfNeeded();
    applyOutcome(tools_.commitTextEdit(doc_));
    if (!doc_.empty()) {
        // Preserve outgoing document (AND any active Visual Review session!) in reversible history
        // so taking a PrintScreen snip or clicking a recent capture NEVER loses a review!
        for (auto& evicted : docHistory_.pushPrevious(captureCurrentSnapshot())) {
            flushOrCancelSnapshot(std::move(evicted));
        }
    }
    review_.resetForNonReviewDoc();

    const bool externalViewer = doc.isExternalViewerFile();
    if (externalViewer) {
        if (wasHiddenOrEmpty || !prevWasExternal) {
            viewerMode_ = true;
            showRecentsPanel_ = false;
            showLayersPanel_ = false;
        }
    } else {
        viewerMode_ = false;
        if (wasHiddenOrEmpty) {
            showRecentsPanel_ = true;
        }
        hasFolderGallery_ = false;
        galleryPositionLabel_.clear();
    }

    doc_ = std::move(doc);
    backedFilePath_ = std::move(backedPath);

    std::wstring toast;
    if (autoCopiedToast) {
        toast = doc_.frameCount() > 1
            ? (L"Captured " + std::to_wstring(doc_.frameCount()) + L" frames — Frame #1 copied to clipboard!")
            : L"Copied to clipboard (PNG + DIB)";
    }
    if (docHistory_.hasSuspendedReview()) {
        if (!toast.empty()) toast += L"  •  ";
        toast += L"Review paused (Ctrl+Z or Esc to resume)";
    }
    presentDocumentWindow(false, toast);

    // Kick off non-blocking async scan of recent captures ONLY when the Recents sidebar is actually visible
    // (avoids unnecessary Auto-Save folder scans contending with image viewer opens & neighbor prefetch).
    if (!viewerMode_ && showRecentsPanel_ && onRequestRecentsRefresh_) onRequestRecentsRefresh_();
}

void EditorWindow::openReviewSession(CaptureDocument doc, ReviewSessionConfig cfg) {
    if (!hwnd_ || doc.empty()) return;

    commitActiveFreeTransformIfNeeded();
    applyOutcome(tools_.commitTextEdit(doc_));
    if (review_.isActive()) {
        finishActiveReview(ReviewVerdict::Cancel, false);
    } else if (auto oldRev = docHistory_.takeSuspendedReview()) {
        flushOrCancelSnapshot(std::move(*oldRev));
    }
    if (!doc_.empty()) {
        for (auto& evicted : docHistory_.pushPrevious(captureCurrentSnapshot())) {
            flushOrCancelSnapshot(std::move(evicted));
        }
    }

    viewerMode_ = false;
    showRecentsPanel_ = false;
    doc_ = std::move(doc);
    backedFilePath_.clear();
    review_.startSession(std::move(cfg), doc_.frameCount());
    if (doc_.frameCount() == 2 && review_.isSplitWipeActive()) {
        doc_.setActiveIndex(1); // Frame 0 = Before (left), Frame 1 = After (right + annotations)
    }

    std::wstring hint = L"Annotate issues  •  Ctrl+S / Ctrl+Enter: Send to Agent  •  Ctrl+Shift+Enter: Approve";
    if (review_.isPerSheetMode()) {
        hint = L"Review each sheet (" + std::to_wstring(review_.totalSheetCount()) +
               L" sheets)  •  Ctrl+S / Ctrl+Enter: Submit Sheet  •  Ctrl+Shift+Enter: Approve Sheet";
    } else if (review_.hasGrid()) {
        hint = L"Tile Flag (K): Click=Cycle, Right-Click=Clear, Dbl-Click=Note  •  Ctrl+S / Ctrl+Enter: Send";
    } else if (review_.isSplitWipeActive()) {
        hint = L"Before/After Wipe (W): Drag divider  •  Space: Blink  •  Ctrl+S / Ctrl+Enter: Send";
    }
    presentDocumentWindow(true, hint);
}

void EditorWindow::requestSendActiveReviewFeedback() {
    if (!review_.isActive()) return;
    if (review_.isPerSheetMode()) {
        commitActiveFreeTransformIfNeeded();
        applyOutcome(tools_.commitTextEdit(doc_));
        const size_t activeIdx = doc_.activeIndex();
        const ReviewVerdict v = review_.hasSheetFeedback(doc_, activeIdx)
            ? ReviewVerdict::NeedsFix
            : ReviewVerdict::Approve;
        submitActiveReviewSheetOrFinish(v, true);
        return;
    }
    finishActiveReview(review_.hasAnyFeedback(doc_) ? ReviewVerdict::NeedsFix : ReviewVerdict::Approve, true);
}

void EditorWindow::requestApproveActiveReview() {
    if (!review_.isActive()) return;
    commitActiveFreeTransformIfNeeded();
    applyOutcome(tools_.commitTextEdit(doc_));
    if (review_.isPerSheetMode()) {
        const size_t activeIdx = doc_.activeIndex();
        const ReviewFeedbackSummary fb = review_.summarizeSheetFeedback(doc_, activeIdx);
        if (fb.any()) {
            const std::wstring details = ReviewOverlayController::formatFeedbackSummary(fb, true);
            const std::wstring label = review_.sheetLabelAt(activeIdx);
            const bool isMultiStep = review_.remainingSheetCount() > 1;
            const ApproveMarkupChoice choice = EditorDialogs::confirmApproveWithMarkup(hwnd_, details, label, isMultiStep);
            focusWindowReliably();
            if (choice == ApproveMarkupChoice::Cancel) {
                showToast(L"Approval cancelled — sheet remains open");
                return;
            }
            if (choice == ApproveMarkupChoice::SendFeedbackInstead) {
                submitActiveReviewSheetOrFinish(ReviewVerdict::NeedsFix, true);
                return;
            }
        }
        submitActiveReviewSheetOrFinish(ReviewVerdict::Approve, true);
        return;
    }

    const ReviewFeedbackSummary fb = review_.summarizeFeedback(doc_);
    if (fb.any()) {
        const std::wstring details = ReviewOverlayController::formatFeedbackSummary(fb);
        const ApproveMarkupChoice choice = EditorDialogs::confirmApproveWithMarkup(hwnd_, details);
        focusWindowReliably();
        if (choice == ApproveMarkupChoice::Cancel) {
            showToast(L"Approval cancelled — review remains open");
            return;
        }
        if (choice == ApproveMarkupChoice::SendFeedbackInstead) {
            finishActiveReview(ReviewVerdict::NeedsFix, true);
            return;
        }
    }
    finishActiveReview(ReviewVerdict::Approve, true);
}

void EditorWindow::submitActiveReviewSheetOrFinish(ReviewVerdict verdict, bool hideWhenFinished) {
    if (!review_.isActive()) return;
    if (!review_.isPerSheetMode()) {
        finishActiveReview(verdict, hideWhenFinished);
        return;
    }
    commitActiveFreeTransformIfNeeded();
    applyOutcome(tools_.commitTextEdit(doc_));
    if (doc_.empty()) return;

    const size_t activeIdx = doc_.activeIndex();
    const int origIdx = review_.sheetOrigIndexAt(activeIdx);
    const std::wstring sheetLabel = review_.sheetLabelAt(activeIdx);
    const int prevW = doc_.activeFrame().displayWidth();
    const int prevH = doc_.activeFrame().displayHeight();

    const bool hasGrid = review_.hasGridForFrame(activeIdx);
    const std::vector<TileFlag> sheetFlags = hasGrid ? review_.tileFlags() : std::vector<TileFlag>{};
    std::vector<Annotation> sheetAnnotations = doc_.frameAt(activeIdx).annotations();

    std::wstring savedPng;
    if (onReviewSaveSheetPng_ && review_.session()) {
        savedPng = onReviewSaveSheetPng_(*review_.session(), origIdx, doc_.frameAt(activeIdx), sheetFlags);
    }

    const bool allDone = review_.completeActiveSheet(
        activeIdx,
        verdict,
        std::move(savedPng),
        std::move(sheetAnnotations),
        sheetFlags);

    if (!allDone) {
        doc_.removeFrameForReview(activeIdx);
        if (doc_.frameCount() < 2) {
            isPlaying_ = false;
            onionSkin_ = false;
            updatePlaybackTimer();
            review_.setSplitWipeActive(false, doc_.frameCount());
        }
        const int nextW = doc_.activeFrame().displayWidth();
        const int nextH = doc_.activeFrame().displayHeight();
        tools_.clearForFrameSwitch(nextW, nextH);
        invalidateBitmapCache();
        filmstrip_.clearCache();
        if (viewport_.isAutoFitActive() || nextW != prevW || nextH != prevH) {
            viewport_.zoomToFit(canvasViewport(), nextW, nextH);
        } else {
            viewport_.onViewportResized(canvasViewport(), nextW, nextH);
        }
        updateWindowTitle();
        const std::wstring actionWord = (verdict == ReviewVerdict::Approve) ? L"Approved" : L"Submitted";
        showToast(
            actionWord + L" Sheet #" + std::to_wstring(origIdx + 1) +
            L" (" + sheetLabel + L") — " + std::to_wstring(review_.remainingSheetCount()) + L" left");
        return;
    }

    ReviewSessionConfig cfg = *review_.session();
    const ReviewVerdict overall = review_.computeCompletedOverallVerdict();
    std::vector<ReviewSheetResult> completed = review_.takeCompletedSheets();
    review_.clearSession();
    if (onReviewSubmitMultiSheet_) {
        onReviewSubmitMultiSheet_(cfg, overall, std::move(completed));
    }
    lastManualSaveSig_ = EditorCommandController::computeRevisionSignature(doc_);
    if (hideWhenFinished) hideAndReleaseMemory();
}

void EditorWindow::finishActiveReview(ReviewVerdict verdict, bool hideAfter) {
    if (!review_.isActive()) return;
    if (hideAfter) {
        commitActiveFreeTransformIfNeeded();
        applyOutcome(tools_.commitTextEdit(doc_));
    }
    const bool wasPerSheet = review_.isPerSheetMode();
    ReviewSessionConfig cfg = *review_.session();
    std::wstring comment = review_.summaryComment();
    std::vector<TileFlag> flags = review_.tileFlags();
    review_.clearSession();
    if (wasPerSheet) {
        if (onReviewSubmitMultiSheet_) {
            onReviewSubmitMultiSheet_(cfg, ReviewVerdict::Cancel, {});
        }
    } else if (onReviewSubmit_) {
        onReviewSubmit_(cfg, verdict, comment, doc_, flags);
    }
    lastManualSaveSig_ = EditorCommandController::computeRevisionSignature(doc_);
    if (hideAfter) hideAndReleaseMemory();
}

void EditorWindow::promptTileNoteAt(int tileIndex) {
    if (!review_.hasGridForFrame(doc_.activeIndex())) return;
    const std::wstring label = review_.session()->grid->labelFor(tileIndex);
    const TileFlag* existing = review_.findFlag(tileIndex);
    const std::wstring initial = existing ? existing->note : L"";
    if (auto note = EditorDialogs::promptReviewNote(
            hwnd_,
            L"Tile Note — " + label,
            L"Describe the issue on tile " + label + L" (or pick preset tags below):",
            initial,
            review_.session()->presetTags)) {
        review_.setTileNote(tileIndex, *note);
        showToast(L"Updated note on " + label);
        render();
    }
}

void EditorWindow::handleReviewBannerAction(const ReviewBannerAction& action) {
    switch (action.kind) {
        case ReviewBannerActionKind::ToggleTileFlagMode:
            review_.toggleTileFlagMode();
            showToast(review_.isTileFlagMode() ? L"Tile-Flag Snap ON (K)" : L"Tile-Flag Snap OFF — drawing tools active");
            render();
            return;
        case ReviewBannerActionKind::ToggleSplitWipe:
            review_.toggleSplitWipe(doc_.frameCount());
            invalidateBitmapCache();
            showToast(review_.isSplitWipeActive() ? L"Before/After Split-Wipe ON (W)" : L"Split-Wipe OFF");
            render();
            return;
        case ReviewBannerActionKind::ApplyPresetTag: {
            const std::wstring target = review_.applyPresetTag(action.tagText, doc_.activeIndex());
            showToast(L"Tagged [" + action.tagText + L"] -> " + target);
            render();
            return;
        }
        case ReviewBannerActionKind::EditSummaryNote:
            if (review_.isPerSheetMode()) {
                const size_t activeIdx = doc_.activeIndex();
                const std::wstring label = review_.sheetLabelAt(activeIdx);
                if (auto note = EditorDialogs::promptReviewNote(
                        hwnd_,
                        L"Sheet Note — " + label,
                        L"Feedback note for " + label + L" (optional):",
                        review_.sheetNoteAt(activeIdx),
                        review_.session() ? review_.session()->presetTags : std::vector<std::wstring>{})) {
                    review_.setSheetNoteAt(activeIdx, *note);
                    showToast(L"Updated note for " + label);
                    render();
                }
                return;
            }
            if (auto note = EditorDialogs::promptReviewNote(
                    hwnd_,
                    L"Review Summary Note",
                    L"Overall feedback for this review (optional):",
                    review_.summaryComment(),
                    review_.session() ? review_.session()->presetTags : std::vector<std::wstring>{})) {
                review_.setSummaryComment(*note);
                showToast(L"Updated summary note");
                render();
            }
            return;
        case ReviewBannerActionKind::Approve:
            requestApproveActiveReview();
            return;
        case ReviewBannerActionKind::SendFeedback:
            requestSendActiveReviewFeedback();
            return;
        case ReviewBannerActionKind::Cancel:
            finishActiveReview(ReviewVerdict::Cancel, true);
            return;
        case ReviewBannerActionKind::ResumePausedReview:
            tryResumePausedReview();
            return;
        case ReviewBannerActionKind::CancelPausedReview:
            if (auto rev = docHistory_.takeSuspendedReview()) {
                flushOrCancelSnapshot(std::move(*rev));
                showToast(L"Cancelled paused review");
                render();
            }
            return;
        default:
            return;
    }
}

void EditorWindow::setGalleryStatus(bool hasGallery, std::wstring positionLabel) {
    hasFolderGallery_ = hasGallery;
    galleryPositionLabel_ = std::move(positionLabel);
    if (isVisible()) {
        updateWindowTitle();
        render();
    }
}

void EditorWindow::clearBackedFileIfMatches(const std::wstring& deletedPath) {
    docHistory_.clearBackedFileIfMatches(deletedPath);
    if (backedFilePath_.empty() || deletedPath.empty()) return;
    if (_wcsicmp(backedFilePath_.c_str(), deletedPath.c_str()) == 0) {
        backedFilePath_.clear();
        lastManualSaveSig_ = EditorCommandController::computeRevisionSignature(doc_);
        updateWindowTitle();
    }
}

void EditorWindow::setRecentEntries(std::vector<RecentCaptureEntry> entries, bool loading) {
    recentsPanel_.setEntries(std::move(entries), loading);
    if (isVisible()) render();
}

void EditorWindow::ensureRenderTarget() {
    if (rt_ || !hwnd_ || !d2d_.d2dFactory() || IsIconic(hwnd_)) return;
    RECT rc{};
    if (GetClientRect(hwnd_, &rc) && (rc.right - rc.left) > 0 && (rc.bottom - rc.top) > 0) {
        clientW_ = static_cast<int>(rc.right - rc.left);
        clientH_ = static_cast<int>(rc.bottom - rc.top);
    }
    if (clientW_ <= 0 || clientH_ <= 0) return;

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    D2D1_HWND_RENDER_TARGET_PROPERTIES hprops = D2D1::HwndRenderTargetProperties(
        hwnd_, D2D1::SizeU(static_cast<UINT32>(clientW_), static_cast<UINT32>(clientH_)));
    d2d_.d2dFactory()->CreateHwndRenderTarget(props, hprops, &rt_);
}

void EditorWindow::invalidateBitmapCache() {
    cachedEffectiveImg_ = {};
    cachedFrameBmp_.Reset();
    cachedOnionBmp_.Reset();
    cachedCompareBmp_.Reset();
    cachedFrameIdx_ = static_cast<size_t>(-1);
    cachedFrameRev_ = 0;
    cachedCompareIdx_ = static_cast<size_t>(-1);
    cachedCompareRev_ = 0;
    cachedTransformCutoutSig_ = 0;
}

uint64_t EditorWindow::currentFreeTransformCutoutSig() const noexcept {
    if (!freeTransform_.isActive()) return 0;
    const Annotation* d = freeTransform_.draftAnnotation();
    if (!d) return 0;
    uint64_t sig = 1469598103934665603ULL;
    auto mix = [&](uint64_t v) {
        sig ^= v;
        sig *= 1099511628211ULL;
    };
    mix(d->eraseSourceCutout ? 1u : 2u);
    mix(freeTransform_.editingExistingId().value_or(0u));
    mix(static_cast<uint64_t>(static_cast<uint32_t>(d->sourceCutoutRect.x)));
    mix(static_cast<uint64_t>(static_cast<uint32_t>(d->sourceCutoutRect.y)));
    mix(static_cast<uint64_t>(static_cast<uint32_t>(d->sourceCutoutRect.width)));
    mix(static_cast<uint64_t>(static_cast<uint32_t>(d->sourceCutoutRect.height)));
    return sig;
}

void EditorWindow::ensureCachedBitmaps() {
    if (!rt_ || doc_.empty()) return;
    const size_t idx = doc_.activeIndex();
    const auto& fd = doc_.activeFrame();
    const Annotation* draft = freeTransform_.isActive() ? freeTransform_.draftAnnotation() : tools_.activeDraft();
    const bool draftPixelErase = draft && draft->kind == AnnotationKind::PixelErase;
    const uint64_t trCutSig = currentFreeTransformCutoutSig();

    if (!cachedFrameBmp_ || cachedFrameIdx_ != idx || cachedFrameRev_ != fd.revision() ||
        draftPixelErase || cachedTransformCutoutSig_ != trCutSig) {
        const Annotation* baseDraft = (draftPixelErase || freeTransform_.isActive()) ? draft : nullptr;
        cachedEffectiveImg_ = CanvasRenderer::buildEffectiveImage(fd, baseDraft, freeTransform_.editingExistingId());
        cachedFrameBmp_ = CanvasRenderer::createBitmapFromBuffer(rt_.Get(), cachedEffectiveImg_);
        cachedFrameIdx_ = idx;
        cachedFrameRev_ = fd.revision();
        cachedTransformCutoutSig_ = trCutSig;

        cachedOnionBmp_.Reset();
        if (onionSkin_ && doc_.frameCount() > 1) {
            const size_t onionIdx = (idx > 0) ? (idx - 1) : (doc_.frameCount() - 1);
            cachedOnionBmp_ = CanvasRenderer::createBitmapFromBuffer(rt_.Get(), CanvasRenderer::buildEffectiveImage(doc_.frameAt(onionIdx)));
        }
    } else if (onionSkin_ && doc_.frameCount() > 1 && !cachedOnionBmp_) {
        const size_t onionIdx = (idx > 0) ? (idx - 1) : (doc_.frameCount() - 1);
        cachedOnionBmp_ = CanvasRenderer::createBitmapFromBuffer(rt_.Get(), CanvasRenderer::buildEffectiveImage(doc_.frameAt(onionIdx)));
    } else if (!onionSkin_ && cachedOnionBmp_) {
        cachedOnionBmp_.Reset();
    }

    if (review_.isSplitWipeActive() && doc_.frameCount() >= 2) {
        const size_t cmpIdx = review_.compareBeforeFrameIndex(doc_);
        const auto& cmpFd = doc_.frameAt(cmpIdx);
        if (!cachedCompareBmp_ || cachedCompareIdx_ != cmpIdx || cachedCompareRev_ != cmpFd.revision()) {
            cachedCompareBmp_ = CanvasRenderer::createBitmapFromBuffer(rt_.Get(), CanvasRenderer::buildEffectiveImage(cmpFd));
            cachedCompareIdx_ = cmpIdx;
            cachedCompareRev_ = cmpFd.revision();
        }
    } else if (cachedCompareBmp_) {
        cachedCompareBmp_.Reset();
        cachedCompareIdx_ = static_cast<size_t>(-1);
        cachedCompareRev_ = 0;
    }
}

D2D1_RECT_F EditorWindow::reviewBannerRect() const noexcept {
    const float top = viewerMode_ ? 0.0f : kChromeTopH;
    return D2D1::RectF(0.0f, top, static_cast<float>(clientW_), top + review_.bannerHeight(activePausedReview()));
}

D2D1_RECT_F EditorWindow::recentsPanelRect() const noexcept {
    const float top = kChromeTopH + review_.bannerHeight(activePausedReview());
    const float bottom = static_cast<float>(clientH_) - kStatusBarH;
    return D2D1::RectF(0.0f, top, showRecentsPanel_ ? RecentCapturesPanel::kWidth : 0.0f, std::max(top + 20.0f, bottom));
}

D2D1_RECT_F EditorWindow::layersPanelRect() const noexcept {
    const float top = kChromeTopH + review_.bannerHeight(activePausedReview());
    const float bottom = static_cast<float>(clientH_) - kStatusBarH;
    const float right = static_cast<float>(clientW_);
    const float left = showLayersPanel_ ? std::max(0.0f, right - LayersPanel::kWidth) : right;
    return D2D1::RectF(left, top, right, std::max(top + 20.0f, bottom));
}

D2D1_RECT_F EditorWindow::canvasViewport() const noexcept {
    if (viewerMode_) {
        const float top = (activePausedReview() != nullptr) ? review_.bannerHeight(activePausedReview()) : 0.0f;
        const float bottomPad = isFullscreen_ ? 0.0f : ViewerOverlayBar::kReservedBottomH;
        return D2D1::RectF(
            0.0f,
            top,
            std::max(20.0f, static_cast<float>(clientW_)),
            std::max(top + 40.0f, static_cast<float>(clientH_) - bottomPad));
    }
    const float left = showRecentsPanel_ ? RecentCapturesPanel::kWidth : 0.0f;
    const float rightLimit = showLayersPanel_
        ? std::max(left + 20.0f, static_cast<float>(clientW_) - LayersPanel::kWidth)
        : std::max(left + 20.0f, static_cast<float>(clientW_));
    const float top = kChromeTopH + review_.bannerHeight(activePausedReview());
    const float bottom = static_cast<float>(clientH_) - kStatusBarH - (doc_.frameCount() > 1 ? FilmstripBar::kHeight : 0.0f);
    return D2D1::RectF(left, top, rightLimit, std::max(top + 20.0f, bottom));
}

float EditorWindow::currentSplitScreenX() const noexcept {
    if (doc_.empty()) return canvasViewport().left;
    const float imgX = static_cast<float>(doc_.activeFrame().displayWidth()) * review_.splitWipeRatio();
    return imageToScreen({imgX, 0.0f}).x;
}

D2D1_RECT_F EditorWindow::filmstripRect() const noexcept {
    const float left = showRecentsPanel_ ? RecentCapturesPanel::kWidth : 0.0f;
    const float rightLimit = showLayersPanel_
        ? std::max(left + 20.0f, static_cast<float>(clientW_) - LayersPanel::kWidth)
        : std::max(left + 20.0f, static_cast<float>(clientW_));
    const float bottom = static_cast<float>(clientH_) - kStatusBarH;
    return D2D1::RectF(left, bottom - FilmstripBar::kHeight, rightLimit, bottom);
}

Vec2 EditorWindow::screenToImage(float sx, float sy) const noexcept {
    const int w = doc_.empty() ? 1 : doc_.activeFrame().displayWidth();
    const int h = doc_.empty() ? 1 : doc_.activeFrame().displayHeight();
    return viewport_.screenToImage(sx, sy, canvasViewport(), w, h);
}

Vec2 EditorWindow::imageToScreen(Vec2 img) const noexcept {
    const int w = doc_.empty() ? 1 : doc_.activeFrame().displayWidth();
    const int h = doc_.empty() ? 1 : doc_.activeFrame().displayHeight();
    return viewport_.imageToScreen(img, canvasViewport(), w, h);
}

TransformViewport EditorWindow::buildTransformViewport() const noexcept {
    const Vec2 origin = imageToScreen({0.0f, 0.0f});
    return TransformViewport{viewport_.zoom(), origin.x, origin.y, canvasViewport()};
}

ToolbarState EditorWindow::buildToolbarState() const noexcept {
    ToolbarState s;
    s.activeTool = tools_.activeTool();
    s.selectedAnnotationKind = tools_.selectedAnnotationKind(doc_);
    s.activeColor = tools_.activeColor();
    s.strokeWidth = tools_.strokeWidth();
    s.effectiveDiameter = tools_.effectiveBrushDiameter();
    s.pixelateBlockSize = tools_.pixelateBlockSize();
    s.shapeFilled = tools_.shapeFilled();
    s.textFontSize = tools_.textFontSize();
    s.textBold = tools_.textBold();
    s.textBackdrop = tools_.textBackdrop();
    s.eraserMode = tools_.eraserMode();
    s.cloneSoftness = tools_.cloneSoftness();
    s.hasCloneSource = tools_.hasCloneSource();
    s.applyAllFrames = tools_.applyAllFrames();
    if (!doc_.empty()) s.tearBorder = doc_.activeFrame().tearBorder();
    s.canUndo = doc_.canUndo() || docHistory_.canUndoSwap();
    s.canRedo = doc_.canRedo() || docHistory_.canRedoSwap();
    s.isMultiFrame = doc_.frameCount() > 1;
    s.hasPendingCrop = tools_.hasCropBox() && !tools_.pendingCrop().isEmpty();
    s.hasRegionSelection = tools_.hasRegionSelection();
    s.regionSelection = tools_.regionSelection();
    s.recentsOpen = showRecentsPanel_;
    s.layersOpen = showLayersPanel_;
    s.zoom = viewport_.zoom();
    s.showPixelGrid = showPixelGrid_;
    s.config = toolbarConfig_;
    s.hasDocument = !doc_.empty();
    s.hasImageTransform = !doc_.empty() && !doc_.activeFrame().transform().isIdentity();
    s.canPasteImage = Exporter::clipboardHasImage();
    s.isFullscreen = isFullscreen_;
    s.freeTransformActive = freeTransform_.isActive();
    s.freeTransformCutMode = freeTransform_.isCutSource();
    s.freeTransformLockAspect = freeTransform_.isLockAspect();
    s.freeTransformAngleDeg = freeTransform_.angleDeg();
    return s;
}

MenuBarState EditorWindow::buildMenuBarState() const noexcept {
    MenuBarState m;
    m.hasDocument = !doc_.empty();
    m.isMultiFrame = doc_.frameCount() > 1;
    m.canUndo = doc_.canUndo() || docHistory_.canUndoSwap();
    m.canRedo = doc_.canRedo() || docHistory_.canRedoSwap();
    m.hasRegionSelection = tools_.hasRegionSelection();
    m.hasAnnotationSelected = tools_.selectedAnnotationId().has_value();
    m.hasImageTransform = !doc_.empty() && !doc_.activeFrame().transform().isIdentity();
    m.canPasteImage = Exporter::clipboardHasImage();
    m.showPixelGrid = showPixelGrid_;
    m.recentsOpen = showRecentsPanel_;
    m.layersOpen = showLayersPanel_;
    m.viewerMode = viewerMode_;
    m.isFullscreen = isFullscreen_;
    m.hasGallery = hasFolderGallery_ && doc_.frameCount() <= 1;
    m.galleryPosition = galleryPositionLabel_;
    return m;
}

ViewerBarState EditorWindow::buildViewerBarState() const noexcept {
    ViewerBarState s;
    s.hasDocument = !doc_.empty();
    s.isMultiFrame = doc_.frameCount() > 1;
    s.hasGallery = hasFolderGallery_ && !s.isMultiFrame;
    s.isFullscreen = isFullscreen_;
    s.zoom = viewport_.zoom();
    if (s.isMultiFrame) {
        s.positionLabel = std::to_wstring(doc_.activeIndex() + 1) + L" / " + std::to_wstring(doc_.frameCount());
    } else if (s.hasGallery) {
        s.positionLabel = galleryPositionLabel_;
    }
    return s;
}

void EditorWindow::handleViewerBarAction(ViewerBarActionKind act) {
    switch (act) {
        case ViewerBarActionKind::PrevImage:
            if (doc_.frameCount() > 1) commands_.handleFilmstripAction(*this, {FilmstripActionKind::PrevFrame});
            else if (hasFolderGallery_) navigateGallery(-1);
            return;
        case ViewerBarActionKind::NextImage:
            if (doc_.frameCount() > 1) commands_.handleFilmstripAction(*this, {FilmstripActionKind::NextFrame});
            else if (hasFolderGallery_) navigateGallery(1);
            return;
        case ViewerBarActionKind::ZoomOut: zoomStepCentered(1.0f / 1.25f); return;
        case ViewerBarActionKind::Zoom100: resetZoom100(); return;
        case ViewerBarActionKind::ZoomIn: zoomStepCentered(1.25f); return;
        case ViewerBarActionKind::ZoomFit: fitCanvasToWindow(); return;
        case ViewerBarActionKind::RotateCCW: commands_.rotateImage(*this, 3); return;
        case ViewerBarActionKind::RotateCW: commands_.rotateImage(*this, 1); return;
        case ViewerBarActionKind::CopyImage: commands_.copyCurrentFrame(*this); return;
        case ViewerBarActionKind::PrintImage: commands_.printCurrentFrame(*this); return;
        case ViewerBarActionKind::ImageInfo: commands_.showImageInfo(*this); return;
        case ViewerBarActionKind::ToggleFullscreen: toggleFullscreen(); return;
        case ViewerBarActionKind::EnterEditMode: setViewerMode(false); return;
        case ViewerBarActionKind::None: return;
    }
}

void EditorWindow::setViewerMode(bool enable) {
    if (enable && (doc_.empty() || review_.isActive())) return;
    if (viewerMode_ == enable) return;

    if (enable) {
        commitActiveFreeTransformIfNeeded();
        applyOutcome(tools_.commitTextEdit(doc_));
        menuBar_.dismiss();
        toolbarMenu_.dismiss();
        tools_.clearSelectionAndTransientState();
        isBrushSizingDrag_ = false;
        viewport_.resetTransient();
        viewerMode_ = true;
    } else {
        viewerMode_ = false;
        viewerBar_.onMouseLeave();
        viewport_.endPan();
        if (hwnd_ && !IsZoomed(hwnd_) && !isFullscreen_) {
            RECT wr{};
            if (GetWindowRect(hwnd_, &wr)) {
                const int curW = wr.right - wr.left;
                const int curH = wr.bottom - wr.top;
                if (curW < kMinWindowW || curH < kMinWindowH) {
                    SetWindowPos(
                        hwnd_, nullptr, 0, 0,
                        std::max(curW, kMinWindowW),
                        std::max(curH, kMinWindowH),
                        SWP_NOMOVE | SWP_NOZORDER);
                }
            }
        }
    }

    if (!doc_.empty()) {
        const int dw = doc_.activeFrame().displayWidth();
        const int dh = doc_.activeFrame().displayHeight();
        if (viewport_.isAutoFitActive()) {
            viewport_.zoomToFit(canvasViewport(), dw, dh);
        } else {
            viewport_.onViewportResized(canvasViewport(), dw, dh);
        }
    }
    updateWindowTitle();
    showToast(viewerMode_
        ? L"Clean Viewer Mode — Press E or click Edit to annotate"
        : L"Edit Mode ON — Press Ctrl+E for Clean Viewer Mode");
}

void EditorWindow::toggleViewerMode() {
    setViewerMode(!viewerMode_);
}

void EditorWindow::applyOutcome(const ToolEventOutcome& outcome) {
    if (outcome.capturePointer) SetCapture(hwnd_);
    if (outcome.releasePointer) ReleaseCapture();
    if (outcome.startCaretTimer) SetTimer(hwnd_, kTimerCaret, 520, nullptr);
    if (outcome.stopCaretTimer) KillTimer(hwnd_, kTimerCaret);
    if (outcome.canvasExpansion.expanded()) {
        viewport_.compensateCanvasExpansion(
            outcome.canvasExpansion.padLeft,
            outcome.canvasExpansion.padTop,
            outcome.canvasExpansion.padRight,
            outcome.canvasExpansion.padBottom);
    }
    if (outcome.invalidateBitmap) invalidateBitmapCache();
    if (outcome.zoomFitRequested && !doc_.empty()) {
        viewport_.zoomToFit(canvasViewport(), doc_.activeFrame().displayWidth(), doc_.activeFrame().displayHeight());
    }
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
    const auto& fd = doc_.activeFrame();
    const int dw = fd.displayWidth();
    const int dh = fd.displayHeight();
    std::wostringstream oss;
    if (review_.isActive() && review_.session()) {
        oss << L"FastSnip Review — " << review_.session()->title << L"  (" << dw << L"×" << dh << L")";
    } else if (viewerMode_) {
        oss << L"FastSnip Viewer — " << dw << L"×" << dh;
    } else {
        oss << L"FastSnip Editor — " << dw << L"×" << dh;
    }
    if (review_.isPerSheetMode()) {
        const int origIdx = review_.sheetOrigIndexAt(doc_.activeIndex());
        const std::wstring label = review_.sheetLabelAt(doc_.activeIndex());
        oss << L"  [Sheet #" << (origIdx + 1) << L": " << label
            << L" • " << review_.remainingSheetCount() << L" left]";
    } else if (doc_.frameCount() > 1) {
        oss << L"  [Frame " << (doc_.activeIndex() + 1) << L" / " << doc_.frameCount() << L"]";
    } else if (hasFolderGallery_ && !galleryPositionLabel_.empty()) {
        oss << L"  [" << galleryPositionLabel_ << L"]";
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
    if (!hwnd_ || IsIconic(hwnd_)) return;
    ensureRenderTarget();
    if (!rt_) return;

    MenuBarState mbState{};
    ToolbarState tbState{};
    if (!viewerMode_) {
        mbState = buildMenuBarState();
        menuBar_.layout(static_cast<float>(clientW_), mbState);
        tbState = buildToolbarState();
        toolbar_.layout(static_cast<float>(clientW_), tbState);
    }
    const auto& pal = EditorPalette::current();

    rt_->BeginDraw();
    rt_->Clear(pal.windowBg);

    const auto vp = canvasViewport();
    rt_->PushAxisAlignedClip(vp, D2D1_ANTIALIAS_MODE_ALIASED);
    if (!doc_.empty()) {
        ensureCachedBitmaps();
        const auto& fd = doc_.activeFrame();
        const Vec2 origin = imageToScreen({0.0f, 0.0f});

        const float z = viewport_.zoom();
        D2D1_MATRIX_3X2_F prevXform{};
        rt_->GetTransform(&prevXform);
        rt_->SetTransform(D2D1::Matrix3x2F::Scale(z, z) * D2D1::Matrix3x2F::Translation(origin.x, origin.y));

        if (!fd.tearBorder().anyEnabled()) {
            ComPtr<ID2D1SolidColorBrush> sh;
            rt_->CreateSolidColorBrush(pal.canvasShadow, &sh);
            const float pad = 4.0f / std::max(0.25f, z);
            rt_->FillRectangle(D2D1::RectF(pad, pad, static_cast<float>(fd.displayWidth()) + pad, static_cast<float>(fd.displayHeight()) + pad), sh.Get());
        }

        RenderOptions ro;
        ro.drawCheckerboard = true;
        ro.drawPixelGrid = !viewerMode_ && showPixelGrid_;
        ro.zoom = z;
        ro.selectedAnnotationId = (viewerMode_ || freeTransform_.isActive()) ? std::nullopt : tools_.selectedAnnotationId();
        ro.hiddenAnnotationId = viewerMode_ ? std::nullopt : freeTransform_.editingExistingId();
        ro.activeDraftAnnotation = viewerMode_
            ? nullptr
            : (freeTransform_.isActive() ? freeTransform_.draftAnnotation() : tools_.activeDraft());
        ro.draftAtBottomOfStack = !viewerMode_ && freeTransform_.isActive() && !freeTransform_.editingExistingId().has_value();
        ro.overrideAnnotations = (!viewerMode_ && freeTransform_.isActive() && !freeTransform_.liveCompanionAnnotations().empty())
            ? &freeTransform_.liveCompanionAnnotations()
            : nullptr;
        ro.editingTextId = viewerMode_ ? std::nullopt : tools_.editingTextId();
        ro.showTextCaret = !viewerMode_ && tools_.caretVisible();
        ro.cachedEffectiveImage = cachedEffectiveImg_.isValid() ? &cachedEffectiveImg_ : nullptr;
        ro.onionSkinOpacity = (!viewerMode_ && onionSkin_) ? 0.35f : 0.0f;
        ro.checkerLight = pal.checkerLight;
        ro.checkerDark = pal.checkerDark;

        if (review_.isSplitWipeActive() && doc_.frameCount() >= 2 && cachedCompareBmp_) {
            const float imgW = static_cast<float>(fd.displayWidth());
            const float imgH = static_cast<float>(fd.displayHeight());
            const float splitImgX = imgW * review_.splitWipeRatio();
            const size_t cmpIdx = review_.compareBeforeFrameIndex(doc_);
            RenderOptions roLeft = ro;
            roLeft.selectedAnnotationId.reset();
            roLeft.activeDraftAnnotation = nullptr;
            roLeft.editingTextId.reset();
            roLeft.onionSkinOpacity = 0.0f;

            rt_->PushAxisAlignedClip(D2D1::RectF(0.0f, 0.0f, splitImgX, imgH), D2D1_ANTIALIAS_MODE_ALIASED);
            renderer_.renderDocument(rt_.Get(), doc_.frameAt(cmpIdx), cachedCompareBmp_.Get(), nullptr, roLeft);
            rt_->PopAxisAlignedClip();

            rt_->PushAxisAlignedClip(D2D1::RectF(splitImgX, 0.0f, imgW, imgH), D2D1_ANTIALIAS_MODE_ALIASED);
            renderer_.renderDocument(rt_.Get(), fd, cachedFrameBmp_.Get(), nullptr, ro);
            rt_->PopAxisAlignedClip();
        } else {
            renderer_.renderDocument(rt_.Get(), fd, cachedFrameBmp_.Get(), cachedOnionBmp_.Get(), ro);
        }

        if (!viewerMode_ && review_.hasGridForFrame(doc_.activeIndex())) {
            review_.renderCanvasOverlays(rt_.Get(), doc_.activeIndex());
        }
        if (!viewerMode_) {
            chrome_.renderCanvasToolOverlays(rt_.Get(), fd, tools_, z);
        }
        rt_->SetTransform(prevXform);

        if (!viewerMode_ && (freeTransform_.isActive() || freeTransform_.isDraggingRegionPick())) {
            transformOverlay_.render(rt_.Get(), freeTransform_, buildTransformViewport(), transformCaretVisible_, shiftHeld_, altHeld_, &fd);
        }

        if (!viewerMode_ && review_.isSplitWipeActive() && doc_.frameCount() >= 2) {
            const size_t cmpIdx = review_.compareBeforeFrameIndex(doc_);
            const std::wstring leftLbl = review_.isActive()
                ? review_.sheetLabelAt(cmpIdx)
                : (L"Frame " + std::to_wstring(cmpIdx + 1));
            const std::wstring rightLbl = review_.isActive()
                ? review_.sheetLabelAt(doc_.activeIndex())
                : (L"Frame " + std::to_wstring(doc_.activeIndex() + 1));
            review_.renderSplitWipeOverlay(rt_.Get(), vp, currentSplitScreenX(), leftLbl, rightLbl);
        }

        if (!viewerMode_) {
            const EditorChromeState chromeState = buildChromeState();
            if (!review_.isTileFlagModeForFrame(doc_.activeIndex()) && !review_.isDraggingWipe()) {
                chrome_.renderBrushCursorOverlay(rt_.Get(), tools_, chromeState);
            }
        }
    } else if (auto emptyFmt = d2d_.createTextFormat(14.0f, false)) {
        ComPtr<ID2D1SolidColorBrush> muted;
        rt_->CreateSolidColorBrush(pal.mutedText, &muted);
        emptyFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        emptyFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const std::wstring msg = L"Press PrintScreen to capture, Ctrl+O to open a .fsnip / image, or click a recent capture on the left.";
        rt_->DrawTextW(msg.c_str(), static_cast<UINT32>(msg.size()), emptyFmt.Get(), vp, muted.Get());
    }
    rt_->PopAxisAlignedClip();

    const ReviewSessionSnapshot* pausedRev = activePausedReview();
    if (viewerMode_) {
        if (pausedRev != nullptr) {
            const auto br = reviewBannerRect();
            review_.layoutBanner(br, doc_.frameCount(), doc_.activeIndex(), pausedRev);
            review_.renderBanner(rt_.Get(), br, doc_.frameCount(), doc_.activeIndex(), pausedRev);
        }
        const float hudTop = (pausedRev != nullptr) ? review_.bannerHeight(pausedRev) : 0.0f;
        const ViewerBarState vbs = buildViewerBarState();
        viewerBar_.layout(D2D1::RectF(0.0f, hudTop, static_cast<float>(clientW_), static_cast<float>(clientH_)), vbs);
        viewerBar_.render(rt_.Get(), vbs);

        const EditorChromeState chromeState = buildChromeState();
        chrome_.renderResizeGrip(rt_.Get(), chromeState);
        chrome_.renderToast(rt_.Get(), chromeState);
        viewerBar_.renderTooltip(rt_.Get(), static_cast<float>(clientW_));
    } else {
        if (showRecentsPanel_) {
            recentsPanel_.render(rt_.Get(), recentsPanelRect());
        }
        if (showLayersPanel_) {
            layersPanel_.render(
                rt_.Get(),
                layersPanelRect(),
                doc_.empty() ? nullptr : &doc_.activeFrame(),
                freeTransform_.isActive() ? freeTransform_.editingExistingId() : tools_.selectedAnnotationId());
        }
        toolbar_.render(rt_.Get(), tbState);
        menuBar_.renderBar(rt_.Get(), mbState);
        if (review_.isActive() || pausedRev != nullptr) {
            const auto br = reviewBannerRect();
            review_.layoutBanner(br, doc_.frameCount(), doc_.activeIndex(), pausedRev);
            review_.renderBanner(rt_.Get(), br, doc_.frameCount(), doc_.activeIndex(), pausedRev);
        }
        if (doc_.frameCount() > 1) {
            if (review_.isPerSheetMode()) {
                std::vector<bool> sheetNotes;
                sheetNotes.reserve(doc_.frameCount());
                for (size_t i = 0; i < doc_.frameCount(); ++i) {
                    sheetNotes.push_back(review_.hasSheetNoteAt(i));
                }
                filmstrip_.render(
                    rt_.Get(), doc_, filmstripRect(), isPlaying_, onionSkin_,
                    &review_.openSheetIndices(), &sheetNotes);
            } else {
                filmstrip_.render(rt_.Get(), doc_, filmstripRect(), isPlaying_, onionSkin_);
            }
        }
        const EditorChromeState chromeState = buildChromeState();
        chrome_.renderStatusBar(rt_.Get(), doc_, tools_, chromeState);
        chrome_.renderResizeGrip(rt_.Get(), chromeState);
        chrome_.renderToast(rt_.Get(), chromeState);
        if (!menuBar_.isDropdownOpen() && !toolbarMenu_.isOpen()) {
            toolbar_.renderTooltip(rt_.Get(), static_cast<float>(clientW_));
            if (showRecentsPanel_) {
                recentsPanel_.renderTooltip(rt_.Get(), recentsPanelRect(), static_cast<float>(clientW_));
            }
            if (showLayersPanel_) {
                layersPanel_.renderTooltip(rt_.Get(), layersPanelRect(), static_cast<float>(clientW_));
            }
        }
        menuBar_.renderOpenDropdown(rt_.Get());
        toolbarMenu_.render(rt_.Get());
    }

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
    s.toolbarTotalH = viewerMode_
        ? ((activePausedReview() != nullptr) ? review_.bannerHeight(activePausedReview()) : 0.0f)
        : kChromeTopH;
    s.canvasViewport = canvasViewport();
    s.zoom = viewport_.zoom();
    s.isZoomedWindow = isFullscreen_ || (hwnd_ && IsZoomed(hwnd_) != FALSE);
    s.isPanning = viewport_.isPanning();
    s.spaceDown = viewport_.isSpaceDown();
    s.isBrushSizingDrag = isBrushSizingDrag_;
    s.brushDragAnchorX = brushDragAnchorX_;
    s.brushDragAnchorY = brushDragAnchorY_;
    s.showBrushBadge = GetTickCount() <= brushBadgeExpireTick_;
    s.cursorInCanvas = cursorInCanvas_;
    s.cursorScreenX = cursorScreenX_;
    s.cursorScreenY = cursorScreenY_;
    s.cursorImgX = cursorImgX_;
    s.cursorImgY = cursorImgY_;
    s.effectiveSampleImage = cachedEffectiveImg_.isValid() ? &cachedEffectiveImg_ : nullptr;
    if (!doc_.empty()) {
        const Vec2 curImg = screenToImage(cursorScreenX_, cursorScreenY_);
        if (auto srcImg = tools_.cloneSourcePreviewPoint(curImg)) {
            const Vec2 srcScr = imageToScreen(*srcImg);
            s.hasCloneSourceScreen = true;
            s.cloneSourceScreenX = srcScr.x;
            s.cloneSourceScreenY = srcScr.y;
        }
    }
    if (hasFolderGallery_ && doc_.frameCount() <= 1) {
        s.galleryPosition = galleryPositionLabel_;
    }
    if (!toastText_.empty() && GetTickCount() <= toastExpireTick_) {
        s.toastText = toastText_;
    }
    s.shiftHeld = shiftHeld_;
    s.ctrlHeld = ctrlHeld_;
    s.altHeld = altHeld_;

    EditorModifierContext modCtx;
    modCtx.hasDocument = !doc_.empty();
    modCtx.activeTool = tools_.activeTool();
    modCtx.selectedAnnotationKind = tools_.selectedAnnotationKind(doc_);
    modCtx.hasAdjustableControlSize = modCtx.hasDocument && tools_.hasAdjustableControlSize(doc_);
    modCtx.freeTransformActive = freeTransform_.isActive();
    modCtx.freeTransformEditingField = freeTransform_.isEditingField();
    modCtx.freeTransformLockAspect = freeTransform_.isLockAspect();
    modCtx.freeTransformHandle = freeTransform_.isDraggingHandle()
        ? freeTransform_.activeHandle()
        : freeTransform_.hoveredHandle();
    modCtx.isDrawingOrReshaping = tools_.isDrawing();
    modCtx.shiftHeld = shiftHeld_;
    modCtx.ctrlHeld = ctrlHeld_;
    modCtx.altHeld = altHeld_;
    modCtx.spaceHeld = viewport_.isSpaceDown();
    s.activeModifiers = resolveEditorModifierBadges(modCtx);
    return s;
}

bool EditorWindow::syncModifierStates() noexcept {
    const bool s = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool c = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool a = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool changed = (s != shiftHeld_) || (c != ctrlHeld_) || (a != altHeld_);
    shiftHeld_ = s;
    ctrlHeld_ = c;
    altHeld_ = a;
    return changed;
}

bool EditorWindow::toggleRecentsPanel() {
    showRecentsPanel_ = !showRecentsPanel_;
    if (!doc_.empty()) {
        viewport_.onViewportResized(canvasViewport(), doc_.activeFrame().displayWidth(), doc_.activeFrame().displayHeight());
    }
    if (showRecentsPanel_ && onRequestRecentsRefresh_) onRequestRecentsRefresh_();
    render();
    return showRecentsPanel_;
}

bool EditorWindow::toggleLayersPanel() {
    showLayersPanel_ = !showLayersPanel_;
    if (!doc_.empty()) {
        viewport_.onViewportResized(canvasViewport(), doc_.activeFrame().displayWidth(), doc_.activeFrame().displayHeight());
    }
    render();
    return showLayersPanel_;
}

void EditorWindow::handleLayerPanelAction(const LayerPanelAction& action) {
    if (action.kind == LayerPanelActionKind::ClosePanel) {
        toggleLayersPanel();
        return;
    }
    if (doc_.empty() || action.kind == LayerPanelActionKind::None) return;

    commitActiveFreeTransformIfNeeded();
    applyOutcome(tools_.commitTextEdit(doc_));

    auto& fd = doc_.activeFrame();
    switch (action.kind) {
        case LayerPanelActionKind::SelectLayer:
            if (tools_.selectAnnotationById(doc_, action.layerId)) {
                render();
            }
            return;
        case LayerPanelActionKind::EditTransformLayer:
            if (freeTransform_.beginFromExistingAnnotation(fd, action.layerId)) {
                ToolEventOutcome out;
                tools_.setActiveTool(doc_, ToolKind::Transform, out);
                invalidateBitmapCache();
                showToast(L"Re-opened Free Transform on lossless original patch");
            }
            return;
        case LayerPanelActionKind::ToggleVisibility: {
            if (const Annotation* cur = fd.findAnnotation(action.layerId)) {
                const bool nextVis = !cur->visible;
                doc_.pushUndoSingleFrame(doc_.activeIndex());
                if (doc_.activeFrame().setAnnotationVisible(action.layerId, nextVis)) {
                    invalidateBitmapCache();
                    render();
                }
            }
            return;
        }
        case LayerPanelActionKind::DeleteLayer: {
            doc_.pushUndoSingleFrame(doc_.activeIndex());
            if (doc_.activeFrame().removeAnnotation(action.layerId)) {
                if (tools_.selectedAnnotationId().has_value() && *tools_.selectedAnnotationId() == action.layerId) {
                    tools_.clearSelectionAndTransientState();
                }
                invalidateBitmapCache();
                showToast(L"Deleted layer (Ctrl+Z to undo)");
            }
            return;
        }
        case LayerPanelActionKind::MoveUp:
        case LayerPanelActionKind::MoveDown: {
            const int delta = (action.kind == LayerPanelActionKind::MoveUp) ? +1 : -1;
            doc_.pushUndoSingleFrame(doc_.activeIndex());
            if (doc_.activeFrame().moveAnnotationLayer(action.layerId, delta)) {
                invalidateBitmapCache();
                render();
            }
            return;
        }
        case LayerPanelActionKind::ReorderLayer: {
            doc_.pushUndoSingleFrame(doc_.activeIndex());
            if (doc_.activeFrame().moveAnnotationToIndex(action.layerId, action.targetDocIndex)) {
                invalidateBitmapCache();
                render();
            }
            return;
        }
        case LayerPanelActionKind::DuplicateLayer: {
            doc_.pushUndoSingleFrame(doc_.activeIndex());
            if (auto newId = doc_.activeFrame().duplicateAnnotation(action.layerId)) {
                const CanvasExpansion exp = doc_.activeFrame().expandCanvasToFitAnnotations(8);
                if (exp.expanded()) {
                    viewport_.compensateCanvasExpansion(exp.padLeft, exp.padTop, exp.padRight, exp.padBottom);
                }
                tools_.selectAnnotationById(doc_, *newId);
                invalidateBitmapCache();
                showToast(L"Duplicated layer");
            }
            return;
        }
        default:
            return;
    }
}

void EditorWindow::openSettingsDialog() {
    if (onOpenSettings_) onOpenSettings_();
}

void EditorWindow::requestNewCapture() {
    if (onNewCapture_) onNewCapture_();
}

void EditorWindow::requestCheckUpdates() {
    if (onCheckUpdates_) onCheckUpdates_();
}

void EditorWindow::requestOpenDocumentPath(const std::wstring& path) {
    if (onSelectRecent_) {
        showToast(L"Loading document...");
        onSelectRecent_(path, false);
    }
}

void EditorWindow::loadPastedDocument(CaptureDocument doc) {
    if (doc.empty()) return;
    openDocument(std::move(doc), false, L"");
    showToast(L"Pasted image from clipboard");
}

void EditorWindow::toggleFullscreen() {
    if (!hwnd_) return;
    menuBar_.dismiss();
    if (!isFullscreen_) {
        preFullscreenStyle_ = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE));
        preFullscreenExStyle_ = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_EXSTYLE));
        preFullscreenPlacement_.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(hwnd_, &preFullscreenPlacement_);
        HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        isFullscreen_ = true;
        SetWindowLongPtrW(hwnd_, GWL_STYLE, preFullscreenStyle_ & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(
            hwnd_, HWND_TOP,
            mi.rcMonitor.left, mi.rcMonitor.top,
            mi.rcMonitor.right - mi.rcMonitor.left,
            mi.rcMonitor.bottom - mi.rcMonitor.top,
            SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        isFullscreen_ = false;
        SetWindowLongPtrW(hwnd_, GWL_STYLE, preFullscreenStyle_);
        SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, preFullscreenExStyle_);
        SetWindowPlacement(hwnd_, &preFullscreenPlacement_);
        SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    if (!doc_.empty()) {
        viewport_.onViewportResized(canvasViewport(), doc_.activeFrame().displayWidth(), doc_.activeFrame().displayHeight());
    }
    render();
}

void EditorWindow::navigateGallery(int delta) {
    if (onGalleryNavigate_) onGalleryNavigate_(delta);
}

void EditorWindow::zoomStepCentered(float factor) {
    if (doc_.empty()) return;
    const auto vp = canvasViewport();
    viewport_.setZoomCentered(
        viewport_.zoom() * factor,
        (vp.left + vp.right) * 0.5f,
        (vp.top + vp.bottom) * 0.5f,
        vp,
        doc_.activeFrame().displayWidth(),
        doc_.activeFrame().displayHeight());
    render();
}

void EditorWindow::resetZoom100() {
    viewport_.reset100();
    render();
}

void EditorWindow::fitCanvasToWindow() {
    if (!doc_.empty()) {
        viewport_.zoomToFit(canvasViewport(), doc_.activeFrame().displayWidth(), doc_.activeFrame().displayHeight());
    }
    render();
}

void EditorWindow::togglePixelGrid() {
    showPixelGrid_ = !showPixelGrid_;
    render();
}

void EditorWindow::toggleOnionSkin() {
    onionSkin_ = !onionSkin_;
    cachedOnionBmp_.Reset();
    render();
}

void EditorWindow::togglePlayback() {
    isPlaying_ = !isPlaying_;
    updatePlaybackTimer();
    render();
}

void EditorWindow::setSpacePanHeld(bool down) {
    if (down) viewport_.setSpaceDown();
}

void EditorWindow::handleToolbarMenuAction(const ToolbarMenuAction& action) {
    auto persist = [&](const std::wstring& toast) {
        if (onToolbarConfigChanged_) onToolbarConfigChanged_(toolbarConfig_);
        showToast(toast);
    };
    switch (action.kind) {
        case ToolbarMenuActionKind::HideSlot:
            if (action.slot != ToolbarSlot::None) {
                toolbarConfig_.setSlotVisible(action.slot, false);
                const std::wstring name = ToolbarConfig::slotDisplayName(action.slot);
                persist(L"Hidden \"" + name + L"\" (right-click toolbar to restore)");
            }
            return;
        case ToolbarMenuActionKind::ToggleSlot:
            if (action.slot != ToolbarSlot::None) {
                const bool next = !toolbarConfig_.isSlotVisible(action.slot);
                toolbarConfig_.setSlotVisible(action.slot, next);
                const std::wstring name = ToolbarConfig::slotDisplayName(action.slot);
                persist((next ? L"Added \"" : L"Hidden \"") + name + L"\" on toolbar");
            }
            return;
        case ToolbarMenuActionKind::ShowAllEditingIcons:
            toolbarConfig_ = ToolbarConfig::allEditingVisible();
            persist(L"All editing icons shown on toolbar");
            return;
        case ToolbarMenuActionKind::RestoreDefaults:
            toolbarConfig_ = ToolbarConfig::defaults();
            persist(L"Toolbar restored to defaults");
            return;
        case ToolbarMenuActionKind::OpenCustomizeSettings:
            if (onOpenToolbarSettings_) onOpenToolbarSettings_();
            else if (onOpenSettings_) onOpenSettings_();
            return;
    }
}

void EditorWindow::startFreeTransform(bool wholeImageFallback) {
    if (doc_.empty()) return;
    applyOutcome(tools_.commitTextEdit(doc_));

    bool started = freeTransform_.isActive();
    if (!started) {
        if (auto selId = tools_.selectedAnnotationId()) {
            const Annotation* sel = doc_.activeFrame().findAnnotation(*selId);
            if (sel && sel->kind == AnnotationKind::TransformedRegion) {
                started = freeTransform_.beginFromExistingAnnotation(doc_.activeFrame(), *selId);
            }
        }
        if (!started && tools_.hasRegionSelection() && !tools_.regionSelection().isEmpty()) {
            started = freeTransform_.beginFromRegion(doc_.activeFrame(), tools_.regionSelection(), true);
        }
        if (!started && wholeImageFallback) {
            started = freeTransform_.beginFromWholeImage(doc_.activeFrame(), true);
        }
    }

    ToolEventOutcome out;
    tools_.setActiveTool(doc_, ToolKind::Transform, out);
    applyOutcome(out);
    invalidateBitmapCache();
    if (started) {
        if (freeTransform_.partialOverlapCount() > 0) {
            const size_t pc = freeTransform_.partialOverlapCount();
            showToast(L"⚠ Partial overlap: " + std::to_wstring(pc) +
                      (pc == 1 ? L" annotation kept untouched on top" : L" annotations kept untouched on top"));
        } else if (freeTransform_.includedAnnotationCount() > 0) {
            const size_t ic = freeTransform_.includedAnnotationCount();
            showToast(L"Free Transform + " + std::to_wstring(ic) +
                      (ic == 1 ? L" annotation included (Enter: Apply, Esc: Cancel)"
                               : L" annotations included (Enter: Apply, Esc: Cancel)"));
        } else {
            showToast(L"Free Transform — drag handles or click ∠/X/Y/W/H boxes (Enter: Apply, Esc: Cancel)");
        }
    } else {
        showToast(L"Drag a region to rotate/scale/move — or click Transform Whole Image");
    }
}

void EditorWindow::handleFreeTransformToolbarAction(ToolbarActionKind kind) {
    if (doc_.empty()) return;
    switch (kind) {
        case ToolbarActionKind::TransformApply:
            commitActiveFreeTransformIfNeeded();
            return;
        case ToolbarActionKind::TransformCancel:
            cancelActiveFreeTransform();
            return;
        case ToolbarActionKind::TransformToggleCutMode:
            freeTransform_.setCutSource(!freeTransform_.isCutSource());
            render();
            return;
        case ToolbarActionKind::TransformToggleLockAspect:
            freeTransform_.setLockAspect(!freeTransform_.isLockAspect());
            render();
            return;
        case ToolbarActionKind::TransformRotateMinus90:
            freeTransform_.nudgeAngleDeg(-90.0f);
            render();
            return;
        case ToolbarActionKind::TransformRotateZero:
            freeTransform_.setAngleDeg(0.0f);
            render();
            return;
        case ToolbarActionKind::TransformRotatePlus90:
            freeTransform_.nudgeAngleDeg(90.0f);
            render();
            return;
        case ToolbarActionKind::TransformReset:
            freeTransform_.resetTransformValues();
            render();
            return;
        case ToolbarActionKind::TransformWholeImage:
            if (freeTransform_.beginFromWholeImage(doc_.activeFrame(), freeTransform_.isCutSource())) {
                invalidateBitmapCache();
                if (freeTransform_.includedAnnotationCount() > 0) {
                    const size_t ic = freeTransform_.includedAnnotationCount();
                    showToast(L"Transforming whole image + " + std::to_wstring(ic) +
                              (ic == 1 ? L" annotation as live vector" : L" annotations as live vectors"));
                } else {
                    showToast(L"Transforming whole image — drag handles or edit ∠/X/Y/W/H boxes");
                }
            }
            return;
        default:
            return;
    }
}

bool EditorWindow::commitActiveFreeTransformIfNeeded() {
    if (!freeTransform_.isActive() || doc_.empty()) return false;
    doc_.pushUndoSingleFrame(doc_.activeIndex());
    freeTransform_.commit(doc_.activeFrame());
    KillTimer(hwnd_, kTimerCaret);

    const CanvasExpansion exp = doc_.activeFrame().expandCanvasToFitAnnotations(8);
    if (exp.expanded()) {
        viewport_.compensateCanvasExpansion(exp.padLeft, exp.padTop, exp.padRight, exp.padBottom);
    }

    ToolEventOutcome out;
    tools_.setActiveTool(doc_, ToolKind::Select, out);
    invalidateBitmapCache();
    updateWindowTitle();
    showToast(L"Free Transform applied (Ctrl+Z to undo)");
    return true;
}

bool EditorWindow::cancelActiveFreeTransform() {
    if (!freeTransform_.isActive() && !freeTransform_.isDraggingRegionPick()) return false;
    freeTransform_.cancel();
    KillTimer(hwnd_, kTimerCaret);
    invalidateBitmapCache();
    showToast(L"Transform cancelled");
    return true;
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
        case WM_SETTINGCHANGE:
            if (lParam != 0 && _wcsicmp(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0) {
                if (EditorPalette::refreshFromSystem()) {
                    applyTheme();
                }
            }
            return 0;
        case WM_CLOSE: hideAndReleaseMemory(); return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = viewerMode_ ? 520 : kMinWindowW;
            mmi->ptMinTrackSize.y = viewerMode_ ? 360 : kMinWindowH;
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
        case WM_DPICHANGED: {
            const auto* suggested = reinterpret_cast<const RECT*>(lParam);
            if (suggested) {
                SetWindowPos(
                    hwnd_,
                    nullptr,
                    suggested->left,
                    suggested->top,
                    suggested->right - suggested->left,
                    suggested->bottom - suggested->top,
                    SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        }
        case WM_SIZE: {
            if (wParam == SIZE_MINIMIZED) return 0;
            const int newW = static_cast<int>(LOWORD(lParam));
            const int newH = static_cast<int>(HIWORD(lParam));
            if (newW <= 0 || newH <= 0) return 0;
            clientW_ = newW;
            clientH_ = newH;
            if (rt_) rt_->Resize(D2D1::SizeU(static_cast<UINT32>(clientW_), static_cast<UINT32>(clientH_)));
            if (!doc_.empty()) {
                viewport_.onViewportResized(canvasViewport(), doc_.activeFrame().displayWidth(), doc_.activeFrame().displayHeight());
            }
            render();
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            render();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_TIMER:
            if (wParam == kTimerCaret) {
                if (tools_.editingTextId().has_value()) {
                    tools_.toggleCaretBlink();
                    render();
                } else if (freeTransform_.isEditingField()) {
                    transformCaretVisible_ = !transformCaretVisible_;
                    render();
                }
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
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                menuBar_.dismiss();
                toolbarMenu_.dismiss();
                isBrushSizingDrag_ = false;
                shiftHeld_ = false;
                ctrlHeld_ = false;
                altHeld_ = false;
                tools_.endContinuousStrokeEdit();
                viewport_.resetTransient();
                render();
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (reinterpret_cast<HWND>(lParam) != hwnd_) {
                isBrushSizingDrag_ = false;
                tools_.endContinuousStrokeEdit();
                freeTransform_.onMouseUp();
                viewport_.endPan();
            }
            return 0;
        case WM_MOUSEWHEEL: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd_, &pt);
            const float mx = static_cast<float>(pt.x);
            const float my = static_cast<float>(pt.y);
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (delta == 0) return 0;

            if (viewerMode_) {
                if (!doc_.empty()) {
                    const auto vp = canvasViewport();
                    const float ax = std::clamp(mx, vp.left, vp.right);
                    const float ay = std::clamp(my, vp.top, vp.bottom);
                    const float notches = static_cast<float>(delta) / static_cast<float>(WHEEL_DELTA);
                    const float factor = std::pow(1.18f, notches);
                    viewport_.setZoomCentered(
                        viewport_.zoom() * factor, ax, ay, vp,
                        doc_.activeFrame().displayWidth(),
                        doc_.activeFrame().displayHeight());
                    render();
                }
                return 0;
            }

            const auto recRect = recentsPanelRect();
            const auto layRect = layersPanelRect();
            const auto filmRect = filmstripRect();
            auto ptInRect = [](float x, float y, D2D1_RECT_F r) {
                return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
            };
            if (showLayersPanel_ && ptInRect(mx, my, layRect)) {
                if (layersPanel_.onMouseWheel(delta, mx, my, layRect, doc_.empty() ? nullptr : &doc_.activeFrame())) {
                    render();
                }
                return 0;
            }

            EditorWheelInput wi;
            wi.hasDocument = !doc_.empty();
            wi.wParamCtrlDown = (GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL) != 0;
            wi.asyncCtrlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            wi.toolHasControlSize = wi.hasDocument && tools_.hasAdjustableControlSize(doc_);
            wi.inRecentsPanel = showRecentsPanel_ && ptInRect(mx, my, recRect);
            wi.inFilmstripBar = (doc_.frameCount() > 1) && ptInRect(mx, my, filmRect);

            switch (resolveEditorWheelAction(wi)) {
                case EditorWheelAction::ResizeControl:
                    if (tools_.usesPixelateSlider(doc_)) {
                        tools_.setPixelateBlockSize(doc_, tools_.pixelateBlockSize() + (delta > 0 ? 2 : -2));
                        render();
                    } else if (tools_.usesTextSizing(doc_)) {
                        applyOutcome(tools_.adjustTextSize(doc_, delta > 0 ? 3.0f : -3.0f));
                    } else {
                        const float step = (tools_.strokeWidth() >= 16.0f) ? 3.0f : (tools_.strokeWidth() >= 8.0f ? 2.0f : 1.0f);
                        applyOutcome(tools_.setStrokeWidth(doc_, tools_.strokeWidth() + (delta > 0 ? step : -step)));
                        showBrushHudBriefly();
                    }
                    return 0;
                case EditorWheelAction::ScrollRecents:
                    recentsPanel_.onMouseWheel(delta, mx, my, recRect);
                    render();
                    return 0;
                case EditorWheelAction::ScrollFilmstrip:
                    filmstrip_.onMouseWheel(delta, mx, my, filmRect);
                    render();
                    return 0;
                case EditorWheelAction::ZoomCanvas: {
                    const auto vp = canvasViewport();
                    const float ax = std::clamp(mx, vp.left, vp.right);
                    const float ay = std::clamp(my, vp.top, vp.bottom);
                    const float notches = static_cast<float>(delta) / static_cast<float>(WHEEL_DELTA);
                    const float factor = std::pow(1.18f, notches);
                    viewport_.setZoomCentered(
                        viewport_.zoom() * factor, ax, ay, vp,
                        doc_.activeFrame().displayWidth(),
                        doc_.activeFrame().displayHeight());
                    render();
                    return 0;
                }
                case EditorWheelAction::None:
                    return 0;
            }
            return 0;
        }
        case WM_RBUTTONDOWN: {
            if (viewerMode_) return 0;
            const float mx = static_cast<float>(GET_X_LPARAM(lParam));
            const float my = static_cast<float>(GET_Y_LPARAM(lParam));
            if (menuBar_.isDropdownOpen()) {
                menuBar_.dismiss();
            }
            if (auto slot = toolbar_.hitTestPrimarySlot(mx, my)) {
                toolbarMenu_.openAt(mx, my, static_cast<float>(clientW_), static_cast<float>(clientH_), *slot, toolbarConfig_);
                render();
                return 0;
            }
            if (toolbarMenu_.isOpen()) {
                toolbarMenu_.dismiss();
                render();
                return 0;
            }
            // Ctrl + Right-Drag horizontal brush/control size resize (verified with live hardware Ctrl state)
            const bool ctrlDown = ((wParam & MK_CONTROL) != 0) && ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0);
            if (ctrlDown && !doc_.empty() && tools_.hasAdjustableControlSize(doc_)) {
                isBrushSizingDrag_ = true;
                brushDragAnchorX_ = mx;
                brushDragAnchorY_ = my;
                brushDragStartWidth_ = tools_.strokeWidth();
                tools_.beginContinuousStrokeEdit(doc_);
                SetCapture(hwnd_);
                render();
                return 0;
            }
            if (review_.isTileFlagModeForFrame(doc_.activeIndex()) && !doc_.empty()) {
                const auto vp = canvasViewport();
                if (mx >= vp.left && mx <= vp.right && my >= vp.top && my <= vp.bottom) {
                    if (auto tileIdx = review_.session()->grid->hitTestTile(screenToImage(mx, my))) {
                        if (review_.clearTileFlag(*tileIdx)) {
                            showToast(review_.session()->grid->labelFor(*tileIdx) + L": Cleared");
                            render();
                        }
                    }
                    return 0;
                }
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            const float mx = static_cast<float>(GET_X_LPARAM(lParam));
            const float my = static_cast<float>(GET_Y_LPARAM(lParam));
            if (viewerMode_) {
                if (!doc_.empty() && !viewerBar_.isPointOverControls(mx, my)) {
                    const auto vp = canvasViewport();
                    if (mx >= vp.left && mx <= vp.right && my >= vp.top && my <= vp.bottom) {
                        const int dw = doc_.activeFrame().displayWidth();
                        const int dh = doc_.activeFrame().displayHeight();
                        const bool fitsAt100 =
                            (static_cast<float>(dw) <= (vp.right - vp.left - 16.0f)) &&
                            (static_cast<float>(dh) <= (vp.bottom - vp.top - 16.0f));
                        if (std::abs(viewport_.zoom() - 1.0f) < 0.02f) {
                            if (fitsAt100) {
                                viewport_.setZoomCentered(2.0f, mx, my, vp, dw, dh);
                                render();
                            } else {
                                fitCanvasToWindow();
                            }
                        } else if (fitsAt100) {
                            resetZoom100();
                        } else {
                            viewport_.setZoomCentered(1.0f, mx, my, vp, dw, dh);
                            render();
                        }
                    }
                }
                return 0;
            }
            if (showLayersPanel_) {
                LayerPanelAction lAct;
                if (layersPanel_.onDoubleClick(mx, my, layersPanelRect(), doc_.empty() ? nullptr : &doc_.activeFrame(), lAct)) {
                    handleLayerPanelAction(lAct);
                    return 0;
                }
            }
            if (review_.isTileFlagModeForFrame(doc_.activeIndex()) && !doc_.empty()) {
                const auto vp = canvasViewport();
                if (mx >= vp.left && mx <= vp.right && my >= vp.top && my <= vp.bottom) {
                    if (auto tileIdx = review_.session()->grid->hitTestTile(screenToImage(mx, my))) {
                        promptTileNoteAt(*tileIdx);
                        return 0;
                    }
                }
            }
            if (!doc_.empty() && tools_.activeTool() == ToolKind::Select && !freeTransform_.isActive()) {
                const auto vp = canvasViewport();
                if (mx >= vp.left && mx <= vp.right && my >= vp.top && my <= vp.bottom) {
                    const Vec2 imgPt = screenToImage(mx, my);
                    if (auto hitId = doc_.activeFrame().hitTestTopAnnotation(imgPt, 7.0f / std::max(0.25f, viewport_.zoom()))) {
                        const Annotation* ann = doc_.activeFrame().findAnnotation(*hitId);
                        if (ann && ann->kind == AnnotationKind::TransformedRegion) {
                            if (freeTransform_.beginFromExistingAnnotation(doc_.activeFrame(), *hitId)) {
                                ToolEventOutcome out;
                                tools_.setActiveTool(doc_, ToolKind::Transform, out);
                                invalidateBitmapCache();
                                showToast(L"Re-opened Free Transform on lossless original patch");
                                return 0;
                            }
                        }
                    }
                }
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
            viewport_.beginPan(static_cast<float>(GET_X_LPARAM(lParam)), static_cast<float>(GET_Y_LPARAM(lParam)), false);
            SetCapture(hwnd_);
            return 0;
        case WM_MBUTTONUP:
            if (viewport_.endPan()) ReleaseCapture();
            return 0;
        case WM_LBUTTONDOWN: {
            const float mx = static_cast<float>(GET_X_LPARAM(lParam));
            const float my = static_cast<float>(GET_Y_LPARAM(lParam));
            if (viewerMode_) {
                if (activePausedReview() != nullptr && my <= reviewBannerRect().bottom) {
                    if (auto act = review_.onBannerMouseDown(mx, my)) {
                        handleReviewBannerAction(*act);
                    }
                    return 0;
                }
                if (auto vAct = viewerBar_.onMouseDown(mx, my)) {
                    if (*vAct != ViewerBarActionKind::None) {
                        handleViewerBarAction(*vAct);
                    }
                    return 0;
                }
                if (!doc_.empty()) {
                    viewport_.beginPan(mx, my, false);
                    SetCapture(hwnd_);
                }
                return 0;
            }
            if (toolbarMenu_.isOpen()) {
                bool tbMenuConsumed = false;
                if (auto tbAct = toolbarMenu_.onMouseDown(mx, my, tbMenuConsumed)) {
                    handleToolbarMenuAction(*tbAct);
                    render();
                    return 0;
                }
                if (tbMenuConsumed) {
                    render();
                    return 0;
                }
            }
            bool menuConsumed = false;
            if (auto mAct = menuBar_.onMouseDown(mx, my, menuConsumed)) {
                if (*mAct == MenuActionKind::Save && review_.isActive()) {
                    requestSendActiveReviewFeedback();
                    return 0;
                }
                commands_.handleMenuAction(*this, *mAct);
                render();
                return 0;
            }
            if (menuConsumed) {
                render();
                return 0;
            }
            if (my <= kChromeTopH) {
                if (auto act = toolbar_.onMouseDown(mx, my)) {
                    if (act->kind == ToolbarActionKind::Save && review_.isActive()) {
                        requestSendActiveReviewFeedback();
                        return 0;
                    }
                    if (act->kind == ToolbarActionKind::SelectTool && review_.isTileFlagModeForFrame(doc_.activeIndex())) {
                        review_.setTileFlagMode(false);
                    }
                    if (toolbar_.isDraggingSlider()) {
                        tools_.beginContinuousStrokeEdit(doc_);
                        SetCapture(hwnd_);
                    }
                    commands_.handleToolbarAction(*this, *act);
                }
                return 0;
            }
            if ((review_.isActive() || activePausedReview() != nullptr) && my <= reviewBannerRect().bottom) {
                if (auto act = review_.onBannerMouseDown(mx, my)) {
                    handleReviewBannerAction(*act);
                }
                return 0;
            }
            if (showRecentsPanel_ && mx <= RecentCapturesPanel::kWidth && my <= recentsPanelRect().bottom) {
                if (auto click = recentsPanel_.onClick(mx, my, recentsPanelRect())) {
                    if (click->kind == RecentActionKind::ClosePanel) {
                        toggleRecentsPanel();
                    } else if (click->kind == RecentActionKind::OpenFolder) {
                        if (onOpenAutoSaveFolder_) onOpenAutoSaveFolder_();
                    } else if (click->kind == RecentActionKind::DeleteCapture) {
                        if (onDeleteRecent_) onDeleteRecent_(click->path, click->isDirectory);
                    } else if (onSelectRecent_) {
                        showToast(L"Loading screenshot...");
                        onSelectRecent_(click->path, click->isDirectory);
                    }
                }
                return 0;
            }
            if (showLayersPanel_) {
                const auto lRect = layersPanelRect();
                if (mx >= lRect.left && mx <= lRect.right && my >= lRect.top && my <= lRect.bottom) {
                    LayerPanelAction lAct;
                    if (layersPanel_.onMouseDown(
                            mx, my, lRect,
                            doc_.empty() ? nullptr : &doc_.activeFrame(),
                            freeTransform_.isActive() ? freeTransform_.editingExistingId() : tools_.selectedAnnotationId(),
                            lAct)) {
                        if (lAct.kind != LayerPanelActionKind::None) {
                            handleLayerPanelAction(lAct);
                        }
                    }
                    return 0;
                }
            }
            if (doc_.frameCount() > 1 && my >= filmstripRect().top && my <= filmstripRect().bottom && mx >= filmstripRect().left) {
                if (auto act = filmstrip_.onClick(mx, my, doc_, filmstripRect())) {
                    if (act->kind == FilmstripActionKind::DeleteActiveFrame && review_.isActive()) {
                        showToast(L"Use Approve Sheet or Submit Sheet to close review sheets");
                    } else {
                        commands_.handleFilmstripAction(*this, *act);
                    }
                }
                return 0;
            }
            if (doc_.empty()) return 0;
            if (viewport_.isSpaceDown()) {
                viewport_.beginPan(mx, my, true);
                SetCapture(hwnd_);
                return 0;
            }
            if (review_.isSplitWipeActive() && doc_.frameCount() >= 2 && review_.hitTestWipeDivider(mx, currentSplitScreenX())) {
                review_.beginWipeDrag();
                SetCapture(hwnd_);
                render();
                return 0;
            }
            if (review_.isTileFlagModeForFrame(doc_.activeIndex()) && review_.session() && review_.session()->grid) {
                if (auto tileIdx = review_.session()->grid->hitTestTile(screenToImage(mx, my))) {
                    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) {
                        promptTileNoteAt(*tileIdx);
                    } else {
                        const TileFlagStatus next = review_.cycleTileFlag(*tileIdx);
                        const std::wstring lbl = review_.session()->grid->labelFor(*tileIdx);
                        const wchar_t* stName =
                            (next == TileFlagStatus::Fix) ? L"FIX" :
                            (next == TileFlagStatus::Minor) ? L"MINOR" :
                            (next == TileFlagStatus::Pass) ? L"OK" : L"Cleared";
                        showToast(lbl + L": " + stName);
                        render();
                    }
                    return 0;
                }
            }
            const bool shiftHeld = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            const bool altHeld = (GetKeyState(VK_MENU) & 0x8000) != 0;
            if (freeTransform_.isActive()) {
                if (freeTransform_.onMouseDown({mx, my}, buildTransformViewport(), shiftHeld)) {
                    if (freeTransform_.isDraggingHandle()) SetCapture(hwnd_);
                    if (freeTransform_.isEditingField()) {
                        transformCaretVisible_ = true;
                        SetTimer(hwnd_, kTimerCaret, 520, nullptr);
                    } else {
                        KillTimer(hwnd_, kTimerCaret);
                    }
                    render();
                } else {
                    commitActiveFreeTransformIfNeeded();
                }
                return 0;
            }
            if (tools_.activeTool() == ToolKind::Transform) {
                freeTransform_.beginRegionPick(screenToImage(mx, my));
                SetCapture(hwnd_);
                render();
                return 0;
            }
            applyOutcome(tools_.onPointerDown(doc_, screenToImage(mx, my), viewport_.zoom(), shiftHeld, altHeld));
            return 0;
        }
        case WM_MOUSEMOVE: {
            const float mx = static_cast<float>(GET_X_LPARAM(lParam));
            const float my = static_cast<float>(GET_Y_LPARAM(lParam));
            cursorScreenX_ = mx;
            cursorScreenY_ = my;
            const bool modChanged = syncModifierStates();

            if (review_.isDraggingWipe() && !doc_.empty()) {
                const Vec2 imgLeft = imageToScreen({0.0f, 0.0f});
                const float imgScreenW = static_cast<float>(doc_.activeFrame().displayWidth()) * viewport_.zoom();
                review_.updateWipeDrag(mx, imgLeft.x, imgScreenW);
                render();
                return 0;
            }
            if (isBrushSizingDrag_) {
                const float dx = mx - brushDragAnchorX_;
                applyOutcome(tools_.setStrokeWidth(doc_, brushDragStartWidth_ + dx * 0.16f, false));
                return 0;
            }
            if (viewport_.isPanning()) {
                viewport_.updatePan(mx, my);
                render();
                return 0;
            }
            if (viewerMode_) {
                const bool barChanged = viewerBar_.onMouseMove(mx, my);
                const bool revBannerChanged = (activePausedReview() != nullptr) && review_.onBannerMouseMove(mx, my);
                const auto vp = canvasViewport();
                cursorInCanvas_ = (!doc_.empty() && !viewerBar_.isPointOverControls(mx, my) &&
                                   mx >= vp.left && mx <= vp.right && my >= vp.top && my <= vp.bottom);
                if (barChanged || revBannerChanged) render();
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                return 0;
            }
            if (freeTransform_.isDraggingHandle() && !doc_.empty()) {
                const bool shiftHeld = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                const bool altHeld = (GetKeyState(VK_MENU) & 0x8000) != 0;
                if (freeTransform_.onMouseMove({mx, my}, buildTransformViewport(), shiftHeld, altHeld)) {
                    render();
                }
                return 0;
            }
            if (freeTransform_.isDraggingRegionPick() && !doc_.empty()) {
                freeTransform_.updateRegionPick(
                    screenToImage(mx, my),
                    doc_.activeFrame().displayWidth(),
                    doc_.activeFrame().displayHeight());
                render();
                return 0;
            }

            if (toolbarMenu_.isOpen()) {
                cursorInCanvas_ = false;
                if (toolbarMenu_.onMouseMove(mx, my)) render();
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                return 0;
            }
            const bool menuChanged = menuBar_.onMouseMove(mx, my);
            if (menuBar_.isDropdownOpen()) {
                cursorInCanvas_ = false;
                if (menuChanged) render();
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                return 0;
            }

            std::optional<ToolbarAction> draggedAction;
            const bool tbChanged = toolbar_.onMouseMove(mx, my, draggedAction);
            if (draggedAction.has_value()) {
                if (draggedAction->kind == ToolbarActionKind::SelectPixelateBlockSize) {
                    tools_.setPixelateBlockSize(doc_, draggedAction->pixelateBlockSize, false);
                    render();
                } else {
                    applyOutcome(tools_.setStrokeWidth(doc_, draggedAction->strokeWidth, false));
                    showBrushHudBriefly();
                }
                return 0;
            }

            const bool wasLayerDrag = layersPanel_.isDraggingReorder();
            const bool layersChanged = showLayersPanel_ &&
                                       layersPanel_.onMouseMove(mx, my, layersPanelRect(), doc_.empty() ? nullptr : &doc_.activeFrame());
            if (layersPanel_.isDraggingReorder()) {
                if (!wasLayerDrag) SetCapture(hwnd_);
                if (layersChanged) render();
                return 0;
            }
            const bool revBannerChanged = (review_.isActive() || activePausedReview() != nullptr) && review_.onBannerMouseMove(mx, my);
            const bool recChanged = showRecentsPanel_ && recentsPanel_.onMouseMove(mx, my, recentsPanelRect());
            const auto vp = canvasViewport();
            cursorInCanvas_ = (!doc_.empty() && mx >= vp.left && mx <= vp.right && my >= vp.top && my <= vp.bottom);
            const Vec2 imgPt = screenToImage(mx, my);
            if (cursorInCanvas_) {
                cursorImgX_ = static_cast<int>(std::floor(imgPt.x));
                cursorImgY_ = static_cast<int>(std::floor(imgPt.y));
            }
            const bool ftHoverChanged = freeTransform_.isActive() && cursorInCanvas_ &&
                                        freeTransform_.updateHover({mx, my}, buildTransformViewport());
            const bool tileModeNow = review_.isTileFlagModeForFrame(doc_.activeIndex());
            const bool tileHoverChanged = tileModeNow && cursorInCanvas_ && review_.updateHoveredTile(imgPt);
            const auto out = (tileModeNow || freeTransform_.isActive())
                ? ToolEventOutcome{}
                : tools_.onPointerMove(doc_, imgPt, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            if (out.needsRepaint || modChanged || menuChanged || tbChanged || revBannerChanged || recChanged || layersChanged || tileHoverChanged || ftHoverChanged || cursorInCanvas_) render();
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            menuBar_.onMouseLeave();
            toolbarMenu_.onMouseLeave();
            toolbar_.onMouseLeave();
            viewerBar_.onMouseLeave();
            recentsPanel_.onMouseLeave();
            layersPanel_.onMouseLeave();
            review_.onMouseLeave();
            cursorInCanvas_ = false;
            render();
            return 0;
        case WM_LBUTTONUP:
            if (viewerMode_) {
                if (viewport_.endPan()) {
                    ReleaseCapture();
                    render();
                }
                return 0;
            }
            if (showLayersPanel_) {
                const bool wasDraggingLayer = layersPanel_.isDraggingReorder();
                const float mxUp = static_cast<float>(GET_X_LPARAM(lParam));
                const float myUp = static_cast<float>(GET_Y_LPARAM(lParam));
                if (auto reorderAct = layersPanel_.onMouseUp(mxUp, myUp, layersPanelRect(), doc_.empty() ? nullptr : &doc_.activeFrame())) {
                    if (wasDraggingLayer) ReleaseCapture();
                    handleLayerPanelAction(*reorderAct);
                    return 0;
                }
                if (wasDraggingLayer) {
                    ReleaseCapture();
                    render();
                    return 0;
                }
            }
            if (review_.isDraggingWipe()) {
                review_.endWipeDrag();
                ReleaseCapture();
                render();
                return 0;
            }
            if (toolbar_.isDraggingSlider()) {
                toolbar_.onMouseUp();
                tools_.endContinuousStrokeEdit();
                ReleaseCapture();
                render();
                return 0;
            }
            if (viewport_.endPan()) { ReleaseCapture(); return 0; }
            if (freeTransform_.isDraggingHandle()) {
                freeTransform_.onMouseUp();
                ReleaseCapture();
                render();
                return 0;
            }
            if (freeTransform_.isDraggingRegionPick()) {
                ReleaseCapture();
                if (!doc_.empty() && freeTransform_.finishRegionPick(doc_.activeFrame())) {
                    invalidateBitmapCache();
                    if (freeTransform_.partialOverlapCount() > 0) {
                        const size_t pc = freeTransform_.partialOverlapCount();
                        showToast(L"⚠ Partial overlap: " + std::to_wstring(pc) +
                                  (pc == 1 ? L" annotation kept untouched on top" : L" annotations kept untouched on top"));
                    } else if (freeTransform_.includedAnnotationCount() > 0) {
                        const size_t ic = freeTransform_.includedAnnotationCount();
                        showToast(L"Free Transform + " + std::to_wstring(ic) +
                                  (ic == 1 ? L" annotation included (Enter: Apply, Esc: Cancel)"
                                           : L" annotations included (Enter: Apply, Esc: Cancel)"));
                    } else {
                        showToast(L"Drag handles or click ∠/X/Y/W/H boxes (Enter: Apply, Esc: Cancel)");
                    }
                } else {
                    render();
                }
                return 0;
            }
            applyOutcome(tools_.onPointerUp(doc_, GetTickCount()));
            return 0;
        case WM_CHAR:
            if (viewerMode_) return 0;
            if (freeTransform_.isEditingField()) {
                if (freeTransform_.onChar(static_cast<wchar_t>(wParam))) {
                    transformCaretVisible_ = true;
                    render();
                }
                return 0;
            }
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

                if (viewerMode_) {
                    if (viewport_.isPanning()) {
                        SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                        return TRUE;
                    }
                    if (auto vAct = viewerBar_.onMouseDown(mx, my)) {
                        SetCursor(LoadCursorW(nullptr, (*vAct != ViewerBarActionKind::None) ? IDC_HAND : IDC_ARROW));
                        return TRUE;
                    }
                    if (inCanvas && !doc_.empty()) {
                        const float imgScreenW = static_cast<float>(doc_.activeFrame().displayWidth()) * viewport_.zoom();
                        const float imgScreenH = static_cast<float>(doc_.activeFrame().displayHeight()) * viewport_.zoom();
                        const bool scrollable = (imgScreenW > (vp.right - vp.left) + 1.0f) ||
                                                (imgScreenH > (vp.bottom - vp.top) + 1.0f);
                        SetCursor(LoadCursorW(nullptr, scrollable ? IDC_SIZEALL : IDC_ARROW));
                        return TRUE;
                    }
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                    return TRUE;
                }

                if (review_.isDraggingWipe() ||
                    (inCanvas && review_.isSplitWipeActive() && doc_.frameCount() >= 2 &&
                     review_.hitTestWipeDivider(mx, currentSplitScreenX()))) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                    return TRUE;
                }
                if (isBrushSizingDrag_) {
                    SetCursor(nullptr); // Live circular brush overlay is the cursor
                    return TRUE;
                }
                if (viewport_.isPanning() || viewport_.isSpaceDown()) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                    return TRUE;
                }
                if (inCanvas && review_.isTileFlagModeForFrame(doc_.activeIndex())) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
                if (layersPanel_.isDraggingReorder()) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZENS));
                    return TRUE;
                }
                if (menuBar_.isDropdownOpen() || toolbarMenu_.isOpen()) {
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                    return TRUE;
                }
                if (inCanvas && freeTransform_.isActive()) {
                    if (freeTransform_.hoveredAspectLink()) {
                        SetCursor(LoadCursorW(nullptr, IDC_HAND));
                        return TRUE;
                    }
                    if (freeTransform_.hoveredField() != TransformField::None) {
                        SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                        return TRUE;
                    }
                    const TransformHandle h = freeTransform_.isDraggingHandle()
                        ? freeTransform_.activeHandle()
                        : freeTransform_.hoveredHandle();
                    LPCWSTR ftCur = IDC_ARROW;
                    switch (h) {
                        case TransformHandle::Rotate: ftCur = IDC_HAND; break;
                        case TransformHandle::Move: ftCur = IDC_SIZEALL; break;
                        case TransformHandle::ScaleTL:
                        case TransformHandle::ScaleBR: ftCur = IDC_SIZENWSE; break;
                        case TransformHandle::ScaleTR:
                        case TransformHandle::ScaleBL: ftCur = IDC_SIZENESW; break;
                        case TransformHandle::ScaleT:
                        case TransformHandle::ScaleB: ftCur = IDC_SIZENS; break;
                        case TransformHandle::ScaleL:
                        case TransformHandle::ScaleR: ftCur = IDC_SIZEWE; break;
                        default: break;
                    }
                    SetCursor(LoadCursorW(nullptr, ftCur));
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
                        const Vec2 imgPt = screenToImage(mx, my);
                        if (tools_.isHoveringControlHandle(doc_, imgPt, viewport_.zoom())) {
                            cur = IDC_HAND;
                        } else {
                            switch (tools_.hitTestRegionSelection(imgPt, viewport_.zoom())) {
                                case RegionDragMode::ResizeTL:
                                case RegionDragMode::ResizeBR: cur = IDC_SIZENWSE; break;
                                case RegionDragMode::ResizeTR:
                                case RegionDragMode::ResizeBL: cur = IDC_SIZENESW; break;
                                case RegionDragMode::ResizeL:
                                case RegionDragMode::ResizeR: cur = IDC_SIZEWE; break;
                                case RegionDragMode::ResizeT:
                                case RegionDragMode::ResizeB: cur = IDC_SIZENS; break;
                                case RegionDragMode::Moving: cur = IDC_SIZEALL; break;
                                default:
                                    cur = tools_.isHoveringAnnotation(doc_, imgPt, viewport_.zoom()) ? IDC_HAND : IDC_CROSS;
                                    break;
                            }
                        }
                    } else {
                        cur = IDC_CROSS;
                    }
                }
                SetCursor(LoadCursorW(nullptr, cur));
                return TRUE;
            }
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
        case WM_KEYUP:
            if (wParam == VK_SHIFT || wParam == VK_CONTROL || wParam == VK_MENU) {
                if (syncModifierStates()) render();
                return 0;
            }
            if (!viewerMode_ && wParam == VK_SPACE) {
                const bool wasDown = viewport_.isSpaceDown();
                if (viewport_.releaseSpace() && doc_.frameCount() > 1 && !tools_.editingTextId().has_value()) {
                    if (doc_.frameCount() == 2 && !review_.isSplitWipeActive()) {
                        commands_.handleFilmstripAction(*this, {FilmstripActionKind::NextFrame});
                    } else if (doc_.frameCount() > 2) {
                        commands_.handleFilmstripAction(*this, {FilmstripActionKind::TogglePlay});
                    }
                } else if (wasDown) {
                    render();
                }
            }
            return 0;
        case WM_SYSKEYUP:
            if (wParam == VK_MENU || wParam == VK_SHIFT || wParam == VK_CONTROL) {
                if (syncModifierStates()) render();
            }
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
        case WM_SYSKEYDOWN: {
            if (wParam == VK_MENU || wParam == VK_SHIFT || wParam == VK_CONTROL) {
                if (syncModifierStates()) render();
                return DefWindowProcW(hwnd_, msg, wParam, lParam);
            }
            const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (wParam == VK_RETURN || (ctrl && wParam == 'I')) {
                menuBar_.dismiss();
                commands_.handleKeyDown(*this, wParam, ctrl, shift, true);
                return 0;
            }
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
        }
        case WM_KEYDOWN: {
            if (wParam == VK_SHIFT || wParam == VK_CONTROL || wParam == VK_MENU) {
                if (syncModifierStates()) render();
                return 0;
            }
            const bool modChanged = syncModifierStates();
            const bool ctrl = ctrlHeld_;
            const bool shift = shiftHeld_;
            const bool alt = altHeld_;
            if (!viewerMode_ && wParam == VK_SPACE && !tools_.editingTextId().has_value() && !freeTransform_.isEditingField()) {
                const bool wasDown = viewport_.isSpaceDown();
                viewport_.setSpaceDown();
                if (!wasDown) render();
                return 0;
            }
            (void)modChanged;
            if (toolbarMenu_.isOpen() && wParam == VK_ESCAPE) {
                toolbarMenu_.dismiss();
                render();
                return 0;
            }
            if (menuBar_.isDropdownOpen() && wParam == VK_ESCAPE) {
                menuBar_.dismiss();
                render();
                return 0;
            }
            if (freeTransform_.isActive() && !(ctrl && wParam == 'Z')) {
                bool reqCommit = false;
                bool reqCancel = false;
                if (freeTransform_.onKeyDown(wParam, shift, ctrl, reqCommit, reqCancel)) {
                    if (reqCommit) {
                        commitActiveFreeTransformIfNeeded();
                    } else if (reqCancel) {
                        cancelActiveFreeTransform();
                    } else {
                        if (freeTransform_.isEditingField()) {
                            transformCaretVisible_ = true;
                            SetTimer(hwnd_, kTimerCaret, 520, nullptr);
                        } else {
                            KillTimer(hwnd_, kTimerCaret);
                        }
                        render();
                    }
                    return 0;
                }
            }
            if (!viewerMode_ && !tools_.editingTextId().has_value()) {
                if (review_.isActive() && ctrl && (wParam == VK_RETURN || (wParam == 'S' && !shift))) {
                    if (wParam == VK_RETURN && shift) {
                        requestApproveActiveReview();
                    } else {
                        requestSendActiveReviewFeedback();
                    }
                    return 0;
                }
                if (!ctrl && wParam == 'K' && review_.hasGridForFrame(doc_.activeIndex())) {
                    handleReviewBannerAction({ReviewBannerActionKind::ToggleTileFlagMode});
                    return 0;
                }
                if (!ctrl && wParam == 'W' && doc_.frameCount() >= 2) {
                    handleReviewBannerAction({ReviewBannerActionKind::ToggleSplitWipe});
                    return 0;
                }
            }
            const ToolKind prevTool = tools_.activeTool();
            commands_.handleKeyDown(*this, wParam, ctrl, shift, alt);
            if (review_.isTileFlagModeForFrame(doc_.activeIndex()) && tools_.activeTool() != prevTool) {
                review_.setTileFlagMode(false);
                render();
            }
            return 0;
        }
        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

} // namespace fastsnip
