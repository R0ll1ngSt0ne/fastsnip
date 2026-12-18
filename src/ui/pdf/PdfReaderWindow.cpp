#include "ui/pdf/PdfReaderWindow.h"

#include "app/ResourceIds.h"
#include "render/CanvasRenderer.h"
#include "render/Exporter.h"
#include "ui/EditorTheme.h"
#include "ui/pdf/PdfDialogs.h"
#include "ui/pdf/PdfPrintPreviewDialog.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <shellapi.h>
#include <windowsx.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kPdfWindowClass[] = L"FastSnipPdfReaderWindowClass";
constexpr float kScrollbarW = PdfCanvasRenderer::kScrollbarW;

constexpr UINT kCtxCopyText = 7101;
constexpr UINT kCtxCopyPageImg = 7102;
constexpr UINT kCtxSnipToEditor = 7103;
constexpr UINT kCtxFitWidth = 7104;
constexpr UINT kCtxFitPage = 7105;
constexpr UINT kCtxRotateCW = 7106;
constexpr UINT kCtxRotateCCW = 7107;
constexpr UINT kCtxDarkPaper = 7108;
constexpr UINT kCtxPrint = 7109;
constexpr UINT kCtxInfo = 7110;
constexpr UINT kCtxToggleSidebar = 7111;
constexpr UINT kCtxToggleSearch = 7112;

bool isSafeExternalUri(const std::wstring& uri) {
    auto startsWithI = [&](const wchar_t* prefix) {
        const size_t n = wcslen(prefix);
        return uri.size() >= n && _wcsnicmp(uri.c_str(), prefix, n) == 0;
    };
    return startsWithI(L"https://") || startsWithI(L"http://") || startsWithI(L"mailto:");
}

} // namespace

PdfReaderWindow::PdfReaderWindow(HINSTANCE hInstance, D2DContext& d2d)
    : hInstance_(hInstance),
      d2d_(d2d),
      canvasRenderer_(d2d),
      sidebar_(d2d),
      searchBar_(d2d),
      chrome_(d2d) {}

PdfReaderWindow::~PdfReaderWindow() {
    destroy();
}

bool PdfReaderWindow::ensureCreated() {
    if (hwnd_) return true;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInstance_;
    wc.hIcon = static_cast<HICON>(LoadImageW(
        hInstance_, MAKEINTRESOURCEW(kIconIdPdf), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(
        hInstance_, MAKEINTRESOURCEW(kIconIdPdf), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kPdfWindowClass;
    RegisterClassExW(&wc);

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    const int workW = wa.right - wa.left;
    const int workH = wa.bottom - wa.top;
    const int winW = std::min(1260, std::max(860, (workW * 82) / 100));
    const int winH = std::min(920, std::max(640, (workH * 88) / 100));
    const int winX = wa.left + (workW - winW) / 2;
    const int winY = wa.top + (workH - winH) / 2;

    hwnd_ = CreateWindowExW(
        WS_EX_ACCEPTFILES,
        kPdfWindowClass,
        L"FastSnip PDF Reader",
        WS_OVERLAPPEDWINDOW,
        winX, winY, winW, winH,
        nullptr, nullptr, hInstance_, this);
    if (!hwnd_) return false;

    dpi_ = GetDpiForWindow(hwnd_);
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const float dpiScale = static_cast<float>(dpi_) / 96.0f;
    clientW_ = std::max(1, static_cast<int>(std::lround(static_cast<float>(rc.right - rc.left) / dpiScale)));
    clientH_ = std::max(1, static_cast<int>(std::lround(static_cast<float>(rc.bottom - rc.top) / dpiScale)));

    EditorPalette::applyWindowTitleBarTheme(hwnd_);

    PdfSearchBarCallbacks scb{};
    scb.onQueryChanged = [this](const std::wstring& q, bool mc, bool ww) {
        startLiveSearch(q, mc, ww);
    };
    scb.onFindNext = [this]() { stepSearchMatch(+1); };
    scb.onFindPrev = [this]() { stepSearchMatch(-1); };
    scb.onClose = [this]() {
        tileCache_.cancelSearch();
        searchSnap_ = {};
        activeMatchIndex_ = -1;
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    };
    searchBar_.attachToParent(hwnd_, hInstance_, std::move(scb));
    return true;
}

void PdfReaderWindow::destroy() {
    tileCache_.stop();
    doc_.close();
    canvasRenderer_.clearGpuCache();
    searchBar_.destroy();
    rt_.Reset();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

void PdfReaderWindow::hideAndReleaseMemory() {
    if (isFullscreen_) toggleFullscreen();
    searchBar_.close();
    tileCache_.stop();
    selection_.clear();
    hoverLink_ = {};
    searchSnap_ = {};
    activeMatchIndex_ = -1;
    navHistory_.clear();
    navHistoryPos_ = -1;
    sidebar_.clear();
    layout_.clear();
    doc_.close();
    canvasRenderer_.clearGpuCache();
    rt_.Reset();
    if (hwnd_) {
        KillTimer(hwnd_, kTimerToast);
        ShowWindow(hwnd_, SW_HIDE);
    }
}

void PdfReaderWindow::bringToFront() {
    if (!hwnd_) return;
    if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
    else ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
}

bool PdfReaderWindow::isVisible() const noexcept {
    return hwnd_ != nullptr && IsWindowVisible(hwnd_) != FALSE;
}

void PdfReaderWindow::applyTheme() {
    if (!hwnd_) return;
    EditorPalette::applyWindowTitleBarTheme(hwnd_);
    searchBar_.applyTheme();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool PdfReaderWindow::openFile(const std::wstring& path) {
    if (!ensureCreated()) return false;

    // Tear down any active PDF worker before loading the new file.
    tileCache_.stop();
    canvasRenderer_.clearGpuCache();
    selection_.clear();
    hoverLink_ = {};
    searchSnap_ = {};
    activeMatchIndex_ = -1;
    navHistory_.clear();
    navHistoryPos_ = -1;

    std::string password;
    PdfOpenStatus status = doc_.openFile(path, password);
    int attempts = 0;
    while ((status == PdfOpenStatus::PasswordRequired || status == PdfOpenStatus::IncorrectPassword) && attempts < 5) {
        bringToFront();
        const std::wstring fileName = std::filesystem::path(path).filename().wstring();
        auto entered = PdfDialogs::promptPassword(hwnd_, fileName, status == PdfOpenStatus::IncorrectPassword);
        if (!entered) {
            if (!doc_.isOpen()) hideAndReleaseMemory();
            return false;
        }
        password = *entered;
        status = doc_.openFile(path, password);
        ++attempts;
    }

    if (status != PdfOpenStatus::Ok) {
        std::wstring msg = L"Could not open PDF document.";
        if (status == PdfOpenStatus::LibraryUnavailable) {
            msg = PdfiumLibrary::instance().lastErrorMessage();
        } else if (status == PdfOpenStatus::FileNotFound) {
            msg = L"PDF file not found:\n" + path;
        } else if (status == PdfOpenStatus::InvalidFormat) {
            msg = L"The file is not a valid or supported PDF document:\n" + path;
        } else if (status == PdfOpenStatus::IncorrectPassword) {
            msg = L"Too many incorrect password attempts.";
        }
        MessageBoxW(hwnd_, msg.c_str(), L"FastSnip PDF Reader", MB_OK | MB_ICONWARNING);
        return false;
    }

    layout_.setPages(doc_.pages());
    layout_.setQuarterTurns(0, 1000.0f, 800.0f);
    layout_.setZoomMode(PdfZoomMode::FitWidth, 1000.0f, 800.0f);
    sidebar_.setDocument(&doc_);
    // Default to Bookmarks tab when the PDF has an outline, otherwise Thumbnails (only open sidebar for multi-page docs).
    sidebarOpen_ = (doc_.pageCount() > 1 || !doc_.bookmarks().empty());
    sidebar_.setActiveTab(!doc_.bookmarks().empty() ? PdfSidebarTab::Bookmarks : PdfSidebarTab::Thumbnails);

    tileCache_.attach(
        &doc_,
        [this]() {
            if (!tilePostPending_.exchange(true) && hwnd_) {
                PostMessageW(hwnd_, WM_PDF_TILE_READY, 0, 0);
            }
        },
        [this]() {
            if (!searchPostPending_.exchange(true) && hwnd_) {
                PostMessageW(hwnd_, WM_PDF_SEARCH_UPDATED, 0, 0);
            }
        });

    bringToFront();
    const D2D1_RECT_F vp = viewportRect();
    layout_.rebuild(vp.right - vp.left, vp.bottom - vp.top);
    layout_.jumpToPage(0, vp.right - vp.left, vp.top < vp.bottom ? (vp.bottom - vp.top) : 600.0f, 0.0f);
    if (searchBar_.isOpen()) searchBar_.updateLayout(vp);

    refreshWindowTitle();
    showToast(doc_.metadata().fileName + L"  •  " + std::to_wstring(doc_.pageCount()) +
              (doc_.pageCount() == 1 ? L" page" : L" pages"));
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

D2D1_RECT_F PdfReaderWindow::sidebarRect() const noexcept {
    if (!sidebarOpen_ || isFullscreen_ || !doc_.isOpen()) return D2D1::RectF(0, 0, 0, 0);
    const float top = PdfReaderChrome::kTopBarH;
    const float w = std::min(PdfNavigationSidebar::kWidth, static_cast<float>(clientW_) * 0.4f);
    return D2D1::RectF(0.0f, top, w, static_cast<float>(clientH_));
}

D2D1_RECT_F PdfReaderWindow::viewportRect() const noexcept {
    const float top = isFullscreen_ ? 0.0f : PdfReaderChrome::kTopBarH;
    const float left = (sidebarOpen_ && !isFullscreen_ && doc_.isOpen())
                           ? std::min(PdfNavigationSidebar::kWidth, static_cast<float>(clientW_) * 0.4f)
                           : 0.0f;
    return D2D1::RectF(left, top, static_cast<float>(clientW_), static_cast<float>(clientH_));
}

PdfChromeState PdfReaderWindow::buildChromeState() const noexcept {
    PdfChromeState st{};
    st.hasDocument = doc_.isOpen();
    st.sidebarOpen = sidebarOpen_;
    st.searchOpen = searchBar_.isOpen();
    st.darkPaper = darkPaper_;
    st.isFullscreen = isFullscreen_;
    st.canNavBack = (navHistoryPos_ > 0);
    st.canNavForward = (navHistoryPos_ >= 0 && navHistoryPos_ + 1 < static_cast<int>(navHistory_.size()));
    const D2D1_RECT_F vp = viewportRect();
    st.currentPage1Based = doc_.isOpen() ? (layout_.currentPageIndex(vp.bottom - vp.top) + 1) : 0;
    st.totalPages = doc_.pageCount();
    st.zoom = layout_.zoom();
    st.viewMode = layout_.viewMode();
    st.zoomMode = layout_.zoomMode();
    return st;
}

void PdfReaderWindow::refreshWindowTitle() {
    if (!hwnd_) return;
    if (!doc_.isOpen()) {
        SetWindowTextW(hwnd_, L"FastSnip PDF Reader");
        return;
    }
    const auto& meta = doc_.metadata();
    const std::wstring name = meta.displayTitle();
    const D2D1_RECT_F vp = viewportRect();
    const int pg = layout_.currentPageIndex(vp.bottom - vp.top) + 1;
    const std::wstring title = name + L"  [" + std::to_wstring(pg) + L"/" + std::to_wstring(doc_.pageCount()) + L"] — FastSnip";
    SetWindowTextW(hwnd_, title.c_str());
}

void PdfReaderWindow::showToast(const std::wstring& msg) {
    toastText_ = msg;
    toastExpireTick_ = GetTickCount() + 2600u;
    if (hwnd_) {
        SetTimer(hwnd_, kTimerToast, 2650u, nullptr);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void PdfReaderWindow::ensureRenderTarget() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const UINT pxW = static_cast<UINT>(std::max<LONG>(1, rc.right - rc.left));
    const UINT pxH = static_cast<UINT>(std::max<LONG>(1, rc.bottom - rc.top));
    if (!rt_) {
        auto props = D2D1::RenderTargetProperties();
        auto hprops = D2D1::HwndRenderTargetProperties(hwnd_, D2D1::SizeU(pxW, pxH), D2D1_PRESENT_OPTIONS_IMMEDIATELY);
        d2d_.d2dFactory()->CreateHwndRenderTarget(props, hprops, &rt_);
        if (rt_) {
            const float dpiF = static_cast<float>(dpi_);
            rt_->SetDpi(dpiF, dpiF);
        }
    } else {
        const D2D1_SIZE_U cur = rt_->GetPixelSize();
        if (cur.width != pxW || cur.height != pxH) {
            rt_->Resize(D2D1::SizeU(pxW, pxH));
        }
        const float dpiF = static_cast<float>(dpi_);
        rt_->SetDpi(dpiF, dpiF);
    }
}

void PdfReaderWindow::render() {
    ensureRenderTarget();
    if (!rt_) return;

    const float winW = static_cast<float>(clientW_);
    const float winH = static_cast<float>(clientH_);
    const float dpiScale = static_cast<float>(dpi_) / 96.0f;
    const UiPalette& pal = EditorPalette::current();

    const D2D1_RECT_F vp = viewportRect();
    const D2D1_RECT_F sb = sidebarRect();
    const PdfChromeState chromeState = buildChromeState();
    chrome_.layout(winW, winH, chromeState);
    if (searchBar_.isOpen()) searchBar_.updateLayout(vp);

    PdfCanvasRenderParams rp{};
    rp.viewport = vp;
    rp.dpiScale = dpiScale;
    rp.darkPaper = darkPaper_;
    rp.isFullscreen = isFullscreen_;
    rp.searchSnap = &searchSnap_;
    rp.activeMatchIndex = activeMatchIndex_;
    rp.hoverLink = &hoverLink_;
    if (!toastText_.empty() && GetTickCount() < toastExpireTick_) {
        rp.activeToast = toastText_;
    }

    rt_->BeginDraw();
    rt_->Clear(pal.windowBg);

    canvasRenderer_.renderCanvas(rt_.Get(), doc_, layout_, tileCache_, selection_, rp);

    if (sidebarOpen_ && !isFullscreen_ && doc_.isOpen()) {
        const int curPage = layout_.currentPageIndex(vp.bottom - vp.top);
        const auto visThumbs = sidebar_.visibleThumbnailPages(sb);
        if (!visThumbs.empty()) {
            tileCache_.setVisibleThumbnails(visThumbs, layout_.quarterTurns(), darkPaper_);
        }
        sidebar_.render(
            rt_.Get(),
            sb,
            curPage,
            layout_.quarterTurns(),
            darkPaper_,
            tileCache_,
            [this](const std::shared_ptr<const PdfRenderedSurface>& surf) {
                return canvasRenderer_.bitmapForSurface(rt_.Get(), surf);
            });
    }

    if (searchBar_.isOpen()) {
        searchBar_.render(rt_.Get());
    }

    chrome_.render(rt_.Get(), winW, winH, chromeState);
    canvasRenderer_.renderStatusBadges(rt_.Get(), rp);
    chrome_.renderTooltip(rt_.Get(), winW);
    if (sidebarOpen_ && !isFullscreen_ && doc_.isOpen()) {
        sidebar_.renderTooltip(rt_.Get(), sb, winW);
    }

    const HRESULT hr = rt_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        canvasRenderer_.clearGpuCache();
        rt_.Reset();
    } else {
        canvasRenderer_.pruneGpuCacheIfNeeded();
    }
}

void PdfReaderWindow::pushNavHistory() {
    if (!doc_.isOpen()) return;
    const D2D1_RECT_F vp = viewportRect();
    const NavHistoryPoint cur{layout_.currentPageIndex(vp.bottom - vp.top), layout_.scrollY()};
    if (navHistoryPos_ >= 0 && navHistoryPos_ + 1 < static_cast<int>(navHistory_.size())) {
        navHistory_.resize(static_cast<size_t>(navHistoryPos_ + 1));
    }
    if (!navHistory_.empty() && navHistory_.back().pageIndex == cur.pageIndex &&
        std::abs(navHistory_.back().scrollY - cur.scrollY) < 20.0f) {
        return;
    }
    navHistory_.push_back(cur);
    if (navHistory_.size() > 64) navHistory_.erase(navHistory_.begin());
    navHistoryPos_ = static_cast<int>(navHistory_.size()) - 1;
}

void PdfReaderWindow::navBack() {
    if (navHistoryPos_ <= 0 || !doc_.isOpen()) return;
    const D2D1_RECT_F vp = viewportRect();
    if (navHistoryPos_ == static_cast<int>(navHistory_.size()) - 1) {
        // Save current spot so Forward returns here
        const NavHistoryPoint cur{layout_.currentPageIndex(vp.bottom - vp.top), layout_.scrollY()};
        if (std::abs(cur.scrollY - navHistory_.back().scrollY) > 24.0f || cur.pageIndex != navHistory_.back().pageIndex) {
            navHistory_.push_back(cur);
            navHistoryPos_ = static_cast<int>(navHistory_.size()) - 1;
        }
    }
    --navHistoryPos_;
    const auto pt = navHistory_[static_cast<size_t>(navHistoryPos_)];
    if (layout_.viewMode() == PdfViewMode::SinglePage) {
        layout_.jumpToPage(pt.pageIndex, vp.right - vp.left, vp.bottom - vp.top, 0.0f);
    } else {
        layout_.setScroll(layout_.scrollX(), pt.scrollY, vp.right - vp.left, vp.bottom - vp.top);
    }
    refreshWindowTitle();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PdfReaderWindow::navForward() {
    if (navHistoryPos_ < 0 || navHistoryPos_ + 1 >= static_cast<int>(navHistory_.size()) || !doc_.isOpen()) return;
    ++navHistoryPos_;
    const D2D1_RECT_F vp = viewportRect();
    const auto pt = navHistory_[static_cast<size_t>(navHistoryPos_)];
    if (layout_.viewMode() == PdfViewMode::SinglePage) {
        layout_.jumpToPage(pt.pageIndex, vp.right - vp.left, vp.bottom - vp.top, 0.0f);
    } else {
        layout_.setScroll(layout_.scrollX(), pt.scrollY, vp.right - vp.left, vp.bottom - vp.top);
    }
    refreshWindowTitle();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PdfReaderWindow::jumpToPageWithHistory(int pageIndex, float yFrac) {
    if (!doc_.isOpen()) return;
    pushNavHistory();
    const D2D1_RECT_F vp = viewportRect();
    layout_.jumpToPage(pageIndex, vp.right - vp.left, vp.bottom - vp.top, yFrac);
    pushNavHistory();
    sidebar_.ensurePageVisibleInThumbs(pageIndex, sidebarRect());
    refreshWindowTitle();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PdfReaderWindow::startLiveSearch(const std::wstring& query, bool matchCase, bool wholeWord) {
    if (!doc_.isOpen()) return;
    activeMatchIndex_ = -1;
    searchScrolledFirst_ = false;
    if (query.empty()) {
        tileCache_.cancelSearch();
        searchSnap_ = {};
        searchBar_.setStatus(0, 0, false);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const D2D1_RECT_F vp = viewportRect();
    const int curPage = layout_.currentPageIndex(vp.bottom - vp.top);
    tileCache_.startSearch(query, matchCase, wholeWord, curPage);
    searchBar_.setStatus(0, 0, true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PdfReaderWindow::stepSearchMatch(int delta) {
    if (searchSnap_.matches.empty()) return;
    const int n = static_cast<int>(searchSnap_.matches.size());
    if (activeMatchIndex_ < 0) {
        activeMatchIndex_ = (delta >= 0) ? 0 : (n - 1);
    } else {
        activeMatchIndex_ = (activeMatchIndex_ + delta + n) % n;
    }
    searchBar_.setStatus(activeMatchIndex_ + 1, n, searchSnap_.inProgress);
    scrollToActiveSearchMatch();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PdfReaderWindow::scrollToActiveSearchMatch() {
    if (activeMatchIndex_ < 0 || activeMatchIndex_ >= static_cast<int>(searchSnap_.matches.size())) return;
    const auto& m = searchSnap_.matches[static_cast<size_t>(activeMatchIndex_)];
    const D2D1_RECT_F vp = viewportRect();
    const float vpW = vp.right - vp.left;
    const float vpH = vp.bottom - vp.top;

    if (!m.rects.empty()) {
        const auto [pw, ph] = layout_.pageDisplaySizeDip(m.pageIndex);
        float l = 0, t = 0, r = 0, b = 0;
        if (doc_.pageRectToDeviceRect(m.pageIndex, pw, ph, layout_.quarterTurns(), m.rects[0], l, t, r, b)) {
            layout_.scrollRectIntoView(m.pageIndex, l, t, r, b, vpW, vpH);
            sidebar_.ensurePageVisibleInThumbs(m.pageIndex, sidebarRect());
            refreshWindowTitle();
            return;
        }
    }
    layout_.jumpToPage(m.pageIndex, vpW, vpH, 0.0f);
    sidebar_.ensurePageVisibleInThumbs(m.pageIndex, sidebarRect());
    refreshWindowTitle();
}

void PdfReaderWindow::copySelectionToClipboard() {
    if (!selection_.hasSelection() || !doc_.isOpen()) return;
    const std::wstring text = selection_.extractText(doc_);
    if (text.empty()) return;
    if (!OpenClipboard(hwnd_)) return;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        if (void* ptr = GlobalLock(hg)) {
            memcpy(ptr, text.c_str(), bytes);
            GlobalUnlock(hg);
            SetClipboardData(CF_UNICODETEXT, hg);
        } else {
            GlobalFree(hg);
        }
    }
    CloseClipboard();
    showToast(L"Copied text to clipboard");
}

void PdfReaderWindow::copyActivePageImageToClipboard() {
    if (!doc_.isOpen()) return;
    const D2D1_RECT_F vp = viewportRect();
    const int pageIdx = layout_.currentPageIndex(vp.bottom - vp.top);
    const auto [wPts, hPts] = layout_.rotatedPageSizePts(pageIdx);
    const float scale = 3.0f; // Crisp 216 DPI
    PdfRenderOptions opts{};
    opts.quarterTurns = layout_.quarterTurns();
    opts.invertColors = darkPaper_;
    FrameBuffer fb = doc_.renderFullPage(
        pageIdx,
        std::max(1, static_cast<int>(std::lround(wPts * scale))),
        std::max(1, static_cast<int>(std::lround(hPts * scale))),
        opts);
    if (!fb.isValid()) return;
    Exporter exporter(d2d_);
    FrameDocument fd(std::move(fb));
    if (exporter.copyFrameToClipboard(hwnd_, fd)) {
        showToast(L"Copied Page " + std::to_wstring(pageIdx + 1) + L" image to clipboard");
    }
}

void PdfReaderWindow::sendCurrentPageToEditor() {
    if (!doc_.isOpen() || !onSnipPageToEditor_) return;
    const D2D1_RECT_F vp = viewportRect();
    const int pageIdx = layout_.currentPageIndex(vp.bottom - vp.top);
    const auto [wPts, hPts] = layout_.rotatedPageSizePts(pageIdx);
    const float scale = 3.0f; // Crisp 216 DPI for sharp FastSnip annotation
    PdfRenderOptions opts{};
    opts.quarterTurns = layout_.quarterTurns();
    opts.invertColors = false;
    FrameBuffer fb = doc_.renderFullPage(
        pageIdx,
        std::max(1, static_cast<int>(std::lround(wPts * scale))),
        std::max(1, static_cast<int>(std::lround(hPts * scale))),
        opts);
    if (!fb.isValid()) return;

    CaptureDocument cdoc;
    std::vector<FrameBuffer> frames;
    frames.push_back(std::move(fb));
    cdoc.loadFrames(std::move(frames), 30);
    cdoc.mutableMetadata().dpiX = 216.0f;
    cdoc.mutableMetadata().dpiY = 216.0f;
    const std::wstring stem = std::filesystem::path(doc_.metadata().fileName).stem().wstring();
    const std::wstring label = stem + L"_page" + std::to_wstring(pageIdx + 1) + L".png";
    onSnipPageToEditor_(std::move(cdoc), label);
}

void PdfReaderWindow::toggleFullscreen() {
    if (!hwnd_) return;
    if (!isFullscreen_) {
        savedStyle_ = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE));
        savedPlacement_.length = sizeof(savedPlacement_);
        GetWindowPlacement(hwnd_, &savedPlacement_);
        HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(mon, &mi)) {
            isFullscreen_ = true;
            SetWindowLongPtrW(hwnd_, GWL_STYLE, savedStyle_ & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(
                hwnd_, HWND_TOP,
                mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
    } else {
        isFullscreen_ = false;
        SetWindowLongPtrW(hwnd_, GWL_STYLE, savedStyle_);
        SetWindowPlacement(hwnd_, &savedPlacement_);
        SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    const D2D1_RECT_F vp = viewportRect();
    layout_.rebuild(vp.right - vp.left, vp.bottom - vp.top);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PdfReaderWindow::openExternalUriSafely(const std::wstring& uri) {
    if (!isSafeExternalUri(uri)) {
        showToast(L"Blocked non-web link scheme for safety");
        return;
    }
    ShellExecuteW(hwnd_, L"open", uri.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void PdfReaderWindow::dispatchChromeAction(PdfChromeActionKind action) {
    const D2D1_RECT_F vp = viewportRect();
    const float vpW = vp.right - vp.left;
    const float vpH = vp.bottom - vp.top;

    switch (action) {
        case PdfChromeActionKind::ToggleSidebar:
            sidebarOpen_ = !sidebarOpen_;
            {
                const D2D1_RECT_F nextVp = viewportRect();
                layout_.rebuild(nextVp.right - nextVp.left, nextVp.bottom - nextVp.top);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case PdfChromeActionKind::OpenPdf:
            if (auto picked = PdfDialogs::pickOpenPdfPath(hwnd_)) {
                openFile(*picked);
            }
            break;
        case PdfChromeActionKind::NavBack: navBack(); break;
        case PdfChromeActionKind::NavForward: navForward(); break;
        case PdfChromeActionKind::PrevPage:
            layout_.stepPage(-1, vpW, vpH);
            sidebar_.ensurePageVisibleInThumbs(layout_.currentPageIndex(vpH), sidebarRect());
            refreshWindowTitle();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case PdfChromeActionKind::NextPage:
            layout_.stepPage(+1, vpW, vpH);
            sidebar_.ensurePageVisibleInThumbs(layout_.currentPageIndex(vpH), sidebarRect());
            refreshWindowTitle();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case PdfChromeActionKind::GoToPage:
            if (doc_.isOpen()) {
                const int cur1 = layout_.currentPageIndex(vpH) + 1;
                if (auto target1 = PdfDialogs::promptGoToPage(hwnd_, cur1, doc_.pageCount())) {
                    jumpToPageWithHistory(*target1 - 1, 0.0f);
                }
            }
            break;
        case PdfChromeActionKind::ZoomOut:
            layout_.setCustomZoom(layout_.zoom() / 1.25f, vpW, vpH);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case PdfChromeActionKind::Zoom100:
            layout_.setCustomZoom(1.0f, vpW, vpH);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case PdfChromeActionKind::ZoomIn:
            layout_.setCustomZoom(layout_.zoom() * 1.25f, vpW, vpH);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case PdfChromeActionKind::FitWidth:
            layout_.setZoomMode(PdfZoomMode::FitWidth, vpW, vpH);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case PdfChromeActionKind::FitPage:
            layout_.setZoomMode(PdfZoomMode::FitPage, vpW, vpH);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case PdfChromeActionKind::CycleViewMode: {
            const int next = (static_cast<int>(layout_.viewMode()) + 1) % 3;
            const auto mode = static_cast<PdfViewMode>(next);
            layout_.setViewMode(mode, vpW, vpH);
            const wchar_t* names[] = {L"Continuous Scroll", L"Single Page", L"Two-Page Spread"};
            showToast(std::wstring(L"View: ") + names[next]);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        }
        case PdfChromeActionKind::RotateCCW:
            layout_.rotateBy(-1, vpW, vpH);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case PdfChromeActionKind::RotateCW:
            layout_.rotateBy(+1, vpW, vpH);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case PdfChromeActionKind::ToggleDarkPaper:
            darkPaper_ = !darkPaper_;
            showToast(darkPaper_ ? L"Dark reading paper ON" : L"Original paper color");
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case PdfChromeActionKind::ToggleSearch:
            if (searchBar_.isOpen()) {
                searchBar_.close();
            } else if (doc_.isOpen()) {
                searchBar_.open(vp);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case PdfChromeActionKind::PrintPdf:
            if (doc_.isOpen()) {
                const int curPage = layout_.currentPageIndex(vpH);
                const PrintOutcome res = PdfPrintPreviewDialog::showAndPrint(
                    hwnd_, d2d_, doc_, curPage, layout_.quarterTurns(), doc_.metadata().fileName);
                if (res == PrintOutcome::Printed) showToast(L"Sent PDF to printer");
                else if (res == PrintOutcome::Failed) showToast(L"Printing failed — check printer status");
            }
            break;
        case PdfChromeActionKind::DocumentInfo:
            if (doc_.isOpen()) {
                PdfDialogs::showDocumentInfo(hwnd_, doc_, layout_.currentPageIndex(vpH));
            }
            break;
        case PdfChromeActionKind::ToggleFullscreen:
            toggleFullscreen();
            break;
        case PdfChromeActionKind::OpenSettings:
            if (onOpenSettings_) onOpenSettings_();
            break;
        case PdfChromeActionKind::SnipPageToEditor:
            sendCurrentPageToEditor();
            break;
        default:
            break;
    }
}

void PdfReaderWindow::showCanvasContextMenu(int screenX, int screenY) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, selection_.hasSelection() ? MF_STRING : MF_STRING | MF_GRAYED, kCtxCopyText, L"Copy Selected Text\tCtrl+C");
    AppendMenuW(menu, doc_.isOpen() ? MF_STRING : MF_STRING | MF_GRAYED, kCtxCopyPageImg, L"Copy Current Page Image");
    AppendMenuW(menu, doc_.isOpen() ? MF_STRING : MF_STRING | MF_GRAYED, kCtxSnipToEditor, L"Markup Page in FastSnip Editor\tE");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCtxFitWidth, L"Fit Page Width\tCtrl+0");
    AppendMenuW(menu, MF_STRING, kCtxFitPage, L"Fit Whole Page\tCtrl+2");
    AppendMenuW(menu, MF_STRING, kCtxRotateCW, L"Rotate Clockwise\tCtrl+R");
    AppendMenuW(menu, MF_STRING, kCtxRotateCCW, L"Rotate Counter-Clockwise\tCtrl+Shift+R");
    AppendMenuW(menu, darkPaper_ ? (MF_STRING | MF_CHECKED) : MF_STRING, kCtxDarkPaper, L"Dark Reading Paper\tCtrl+I");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, doc_.isOpen() ? (sidebarOpen_ ? (MF_STRING | MF_CHECKED) : MF_STRING) : (MF_STRING | MF_GRAYED),
                kCtxToggleSidebar, L"Pages & Bookmarks Sidebar\tCtrl+B");
    AppendMenuW(menu, doc_.isOpen() ? (searchBar_.isOpen() ? (MF_STRING | MF_CHECKED) : MF_STRING) : (MF_STRING | MF_GRAYED),
                kCtxToggleSearch, L"Find in PDF…\tCtrl+F");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, doc_.isOpen() ? MF_STRING : MF_STRING | MF_GRAYED, kCtxPrint, L"Print PDF…\tCtrl+P");
    AppendMenuW(menu, doc_.isOpen() ? MF_STRING : MF_STRING | MF_GRAYED, kCtxInfo, L"Document Properties…\tAlt+Enter");

    const UINT cmd = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD, screenX, screenY, 0, hwnd_, nullptr);
    DestroyMenu(menu);

    switch (cmd) {
        case kCtxCopyText: copySelectionToClipboard(); break;
        case kCtxCopyPageImg: copyActivePageImageToClipboard(); break;
        case kCtxSnipToEditor: dispatchChromeAction(PdfChromeActionKind::SnipPageToEditor); break;
        case kCtxFitWidth: dispatchChromeAction(PdfChromeActionKind::FitWidth); break;
        case kCtxFitPage: dispatchChromeAction(PdfChromeActionKind::FitPage); break;
        case kCtxRotateCW: dispatchChromeAction(PdfChromeActionKind::RotateCW); break;
        case kCtxRotateCCW: dispatchChromeAction(PdfChromeActionKind::RotateCCW); break;
        case kCtxDarkPaper: dispatchChromeAction(PdfChromeActionKind::ToggleDarkPaper); break;
        case kCtxToggleSidebar: dispatchChromeAction(PdfChromeActionKind::ToggleSidebar); break;
        case kCtxToggleSearch: dispatchChromeAction(PdfChromeActionKind::ToggleSearch); break;
        case kCtxPrint: dispatchChromeAction(PdfChromeActionKind::PrintPdf); break;
        case kCtxInfo: dispatchChromeAction(PdfChromeActionKind::DocumentInfo); break;
        default: break;
    }
}

bool PdfReaderWindow::hitScrollbarTrack(float x, float y, D2D1_RECT_F vp) const noexcept {
    if (layout_.maxScrollY(vp.bottom - vp.top) <= 1.0f) return false;
    return x >= vp.right - kScrollbarW - 2.0f && x <= vp.right && y >= vp.top && y <= vp.bottom;
}

void PdfReaderWindow::updateScrollFromThumbDrag(float y, D2D1_RECT_F vp) {
    const float vpW = vp.right - vp.left;
    const float vpH = vp.bottom - vp.top;
    const float maxSy = layout_.maxScrollY(vpH);
    if (maxSy <= 1.0f) return;
    const float trackH = std::max(1.0f, vpH - 8.0f);
    const float thumbH = std::max(32.0f, trackH * (vpH / (vpH + maxSy)));
    const float usable = std::max(1.0f, trackH - thumbH);
    const float frac = std::clamp((y - vp.top - 4.0f - scrollbarGrabOffsetY_) / usable, 0.0f, 1.0f);
    layout_.setScroll(layout_.scrollX(), frac * maxSy, vpW, vpH);
    refreshWindowTitle();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PdfReaderWindow::onMouseDown(float x, float y, bool doubleClick) {
    SetFocus(hwnd_);

    // 1. Search bar eats clicks inside itself
    if (searchBar_.isOpen() && searchBar_.onMouseDown(x, y)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    // 2. Top chrome bar / Fullscreen pill
    if (auto act = chrome_.onMouseDown(x, y)) {
        if (*act != PdfChromeActionKind::None) dispatchChromeAction(*act);
        return;
    }

    // 3. Left Navigation Sidebar
    if (sidebarOpen_ && !isFullscreen_ && doc_.isOpen()) {
        PdfSidebarAction sa{};
        if (sidebar_.onMouseDown(x, y, sidebarRect(), sa)) {
            if (sa.kind == PdfSidebarActionKind::JumpToPage) {
                float yFrac = 0.0f;
                if (sa.hasY) {
                    const auto pm = doc_.pageMetrics(sa.pageIndex);
                    if (pm.heightPts > 1.0f) {
                        yFrac = std::clamp(1.0f - (sa.destY / pm.heightPts), 0.0f, 1.0f);
                    }
                }
                jumpToPageWithHistory(sa.pageIndex, yFrac);
            } else if (sa.kind == PdfSidebarActionKind::OpenUri) {
                openExternalUriSafely(sa.uri);
            } else if (sa.kind == PdfSidebarActionKind::CloseSidebar) {
                dispatchChromeAction(PdfChromeActionKind::ToggleSidebar);
            } else {
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return;
        }
    }

    const D2D1_RECT_F vp = viewportRect();
    if (!doc_.isOpen() || x < vp.left || x > vp.right || y < vp.top || y > vp.bottom) return;

    // 4. Vertical scrollbar drag
    if (hitScrollbarTrack(x, y, vp)) {
        const float vpH = vp.bottom - vp.top;
        const float maxSy = layout_.maxScrollY(vpH);
        const float trackH = std::max(1.0f, vpH - 8.0f);
        const float thumbH = std::max(32.0f, trackH * (vpH / (vpH + maxSy)));
        const float thumbTop = vp.top + 4.0f + (trackH - thumbH) * (layout_.scrollY() / maxSy);
        draggingScrollbar_ = true;
        scrollbarGrabOffsetY_ = (y >= thumbTop && y <= thumbTop + thumbH) ? (y - thumbTop) : (thumbH * 0.5f);
        SetCapture(hwnd_);
        updateScrollFromThumbDrag(y, vp);
        return;
    }

    // 5. Space-pan hand drag
    if (spaceDown_) {
        isPanning_ = true;
        panLastX_ = x;
        panLastY_ = y;
        SetCapture(hwnd_);
        return;
    }

    // Track multi-click (single / double / triple) for word & line selection
    const DWORD now = GetTickCount();
    if ((now - lastClickTick_) <= GetDoubleClickTime() &&
        std::abs(x - lastClickX_) < 6.0f && std::abs(y - lastClickY_) < 6.0f) {
        clickCount_ = std::min(3, clickCount_ + 1);
    } else {
        clickCount_ = doubleClick ? 2 : 1;
    }
    lastClickTick_ = now;
    lastClickX_ = x;
    lastClickY_ = y;

    const float localVx = x - vp.left;
    const float localVy = y - vp.top;
    const auto hit = layout_.hitTest(localVx, localVy, vp.right - vp.left, vp.bottom - vp.top);
    if (!hit) {
        selection_.clear();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    float pdfX = 0.0f, pdfY = 0.0f;
    if (!doc_.deviceToPagePoint(hit->pageIndex, hit->pageW, hit->pageH, layout_.quarterTurns(), hit->localX, hit->localY, pdfX, pdfY)) {
        return;
    }

    // 6. Single-click on hyperlink opens/jumps immediately
    if (clickCount_ == 1) {
        const PdfLinkTarget link = doc_.hitTestLink(hit->pageIndex, pdfX, pdfY);
        if (link.isValid()) {
            if (link.kind == PdfLinkKind::InternalDest) {
                float yFrac = 0.0f;
                if (link.hasY) {
                    const auto pm = doc_.pageMetrics(link.pageIndex);
                    if (pm.heightPts > 1.0f) yFrac = std::clamp(1.0f - (link.destY / pm.heightPts), 0.0f, 1.0f);
                }
                jumpToPageWithHistory(link.pageIndex, yFrac);
            } else if (link.kind == PdfLinkKind::ExternalUri) {
                openExternalUriSafely(link.uri);
            }
            return;
        }
    }

    // 7. Text selection (single drag, double-click word, triple-click line)
    const int chIdx = doc_.charIndexAtPoint(hit->pageIndex, pdfX, pdfY, 10.0f);
    if (chIdx >= 0) {
        if (clickCount_ == 2) {
            const auto [w0, w1] = doc_.wordRangeAtChar(hit->pageIndex, chIdx);
            selection_.selectRange(hit->pageIndex, w0, w1);
        } else if (clickCount_ >= 3) {
            const auto [l0, l1] = doc_.lineRangeAtChar(hit->pageIndex, chIdx);
            selection_.selectRange(hit->pageIndex, l0, l1);
        } else {
            selection_.beginDrag(hit->pageIndex, chIdx);
            SetCapture(hwnd_);
        }
    } else {
        selection_.clear();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PdfReaderWindow::onMouseMove(float x, float y) {
    if (!mouseTracked_) {
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
        TrackMouseEvent(&tme);
        mouseTracked_ = true;
    }

    const D2D1_RECT_F vp = viewportRect();
    if (draggingScrollbar_) {
        updateScrollFromThumbDrag(y, vp);
        return;
    }
    if (isPanning_) {
        layout_.scrollBy(panLastX_ - x, panLastY_ - y, vp.right - vp.left, vp.bottom - vp.top);
        panLastX_ = x;
        panLastY_ = y;
        refreshWindowTitle();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (selection_.isDragging() && doc_.isOpen()) {
        const float localVx = x - vp.left;
        const float localVy = y - vp.top;
        if (auto hit = layout_.hitTest(localVx, localVy, vp.right - vp.left, vp.bottom - vp.top)) {
            float pdfX = 0.0f, pdfY = 0.0f;
            if (doc_.deviceToPagePoint(hit->pageIndex, hit->pageW, hit->pageH, layout_.quarterTurns(), hit->localX, hit->localY, pdfX, pdfY)) {
                const int chIdx = doc_.charIndexAtPoint(hit->pageIndex, pdfX, pdfY, 14.0f);
                if (chIdx >= 0) {
                    selection_.updateDrag(hit->pageIndex, chIdx);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
            }
        }
        return;
    }

    bool dirty = chrome_.onMouseMove(x, y);
    if (searchBar_.isOpen()) dirty = searchBar_.onMouseMove(x, y) || dirty;
    if (sidebarOpen_ && !isFullscreen_ && doc_.isOpen()) {
        dirty = sidebar_.onMouseMove(x, y, sidebarRect()) || dirty;
    }

    // Update hover link & text cursor state inside canvas
    PdfLinkTarget nextLink{};
    bool overText = false;
    if (doc_.isOpen() && !chrome_.isPointOverChrome(x, y) && !searchBar_.isPointInside(x, y) &&
        x >= vp.left && x <= vp.right - kScrollbarW && y >= vp.top && y <= vp.bottom) {
        if (auto hit = layout_.hitTest(x - vp.left, y - vp.top, vp.right - vp.left, vp.bottom - vp.top)) {
            float pdfX = 0.0f, pdfY = 0.0f;
            if (doc_.deviceToPagePoint(hit->pageIndex, hit->pageW, hit->pageH, layout_.quarterTurns(), hit->localX, hit->localY, pdfX, pdfY)) {
                nextLink = doc_.hitTestLink(hit->pageIndex, pdfX, pdfY);
                if (!nextLink.isValid()) {
                    overText = (doc_.charIndexAtPoint(hit->pageIndex, pdfX, pdfY, 6.0f) >= 0);
                }
            }
        }
    }

    if (nextLink.kind != hoverLink_.kind || nextLink.pageIndex != hoverLink_.pageIndex || nextLink.uri != hoverLink_.uri) {
        hoverLink_ = std::move(nextLink);
        dirty = true;
    }
    hoverOverText_ = overText;

    if (dirty) InvalidateRect(hwnd_, nullptr, FALSE);
}

void PdfReaderWindow::onMouseUp(float /*x*/, float /*y*/) {
    if (draggingScrollbar_) {
        draggingScrollbar_ = false;
        ReleaseCapture();
    }
    if (isPanning_) {
        isPanning_ = false;
        ReleaseCapture();
    }
    if (selection_.isDragging()) {
        selection_.endDrag();
        ReleaseCapture();
    }
}

void PdfReaderWindow::onMouseWheel(int delta, bool horizontal, float x, float y) {
    if (sidebarOpen_ && !isFullscreen_ && doc_.isOpen() &&
        sidebar_.onMouseWheel(delta, x, y, sidebarRect())) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (!doc_.isOpen()) return;

    const D2D1_RECT_F vp = viewportRect();
    const float vpW = vp.right - vp.left;
    const float vpH = vp.bottom - vp.top;
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

    if (ctrl) {
        const float factor = (delta > 0) ? 1.15f : (1.0f / 1.15f);
        layout_.setZoomAroundPoint(layout_.zoom() * factor, x - vp.left, y - vp.top, vpW, vpH);
    } else if (horizontal || shift) {
        const float step = (horizontal ? 1.0f : -1.0f) * static_cast<float>(delta) * 0.75f;
        layout_.scrollBy(step, 0.0f, vpW, vpH);
    } else {
        if (layout_.viewMode() == PdfViewMode::SinglePage && layout_.maxScrollY(vpH) <= 1.0f) {
            layout_.stepPage(delta < 0 ? +1 : -1, vpW, vpH);
        } else {
            layout_.scrollBy(0.0f, -static_cast<float>(delta) * 0.85f, vpW, vpH);
        }
    }

    sidebar_.ensurePageVisibleInThumbs(layout_.currentPageIndex(vpH), sidebarRect());
    refreshWindowTitle();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PdfReaderWindow::onKeyDown(WPARAM key, bool ctrl, bool shift, bool alt) {
    const D2D1_RECT_F vp = viewportRect();
    const float vpW = vp.right - vp.left;
    const float vpH = vp.bottom - vp.top;

    if (key == VK_SPACE && !spaceDown_) {
        spaceDown_ = true;
        return;
    }
    if (alt && key == VK_LEFT) { navBack(); return; }
    if (alt && key == VK_RIGHT) { navForward(); return; }
    if (alt && key == VK_RETURN) { dispatchChromeAction(PdfChromeActionKind::DocumentInfo); return; }

    if (ctrl) {
        if (key == 'O') { dispatchChromeAction(PdfChromeActionKind::OpenPdf); return; }
        if (key == 'F') {
            if (doc_.isOpen()) {
                searchBar_.open(vp);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return;
        }
        if (key == 'G') { dispatchChromeAction(PdfChromeActionKind::GoToPage); return; }
        if (key == 'P') { dispatchChromeAction(PdfChromeActionKind::PrintPdf); return; }
        if (key == 'B') { dispatchChromeAction(PdfChromeActionKind::ToggleSidebar); return; }
        if (key == 'I') { dispatchChromeAction(PdfChromeActionKind::ToggleDarkPaper); return; }
        if (key == 'C') { copySelectionToClipboard(); return; }
        if (key == 'A' && doc_.isOpen()) {
            const int pg = layout_.currentPageIndex(vpH);
            selection_.selectAllOnPage(pg, doc_.charCount(pg));
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (key == 'R') {
            dispatchChromeAction(shift ? PdfChromeActionKind::RotateCCW : PdfChromeActionKind::RotateCW);
            return;
        }
        if (key == VK_OEM_PLUS || key == VK_ADD) { dispatchChromeAction(PdfChromeActionKind::ZoomIn); return; }
        if (key == VK_OEM_MINUS || key == VK_SUBTRACT) { dispatchChromeAction(PdfChromeActionKind::ZoomOut); return; }
        if (key == '0' || key == VK_NUMPAD0) { dispatchChromeAction(PdfChromeActionKind::FitWidth); return; }
        if (key == '1' || key == VK_NUMPAD1) { dispatchChromeAction(PdfChromeActionKind::Zoom100); return; }
        if (key == '2' || key == VK_NUMPAD2) { dispatchChromeAction(PdfChromeActionKind::FitPage); return; }
        if (key == 'W') { hideAndReleaseMemory(); return; }
        return;
    }

    switch (key) {
        case VK_F3:
            if (searchBar_.isOpen()) stepSearchMatch(shift ? -1 : +1);
            break;
        case VK_F11:
            toggleFullscreen();
            break;
        case 'E':
            if (doc_.isOpen()) sendCurrentPageToEditor();
            break;
        case VK_ESCAPE:
            if (searchBar_.isOpen()) {
                searchBar_.close();
            } else if (selection_.hasSelection()) {
                selection_.clear();
                InvalidateRect(hwnd_, nullptr, FALSE);
            } else if (isFullscreen_) {
                toggleFullscreen();
            } else {
                hideAndReleaseMemory();
            }
            break;
        case VK_PRIOR: // PageUp
            layout_.stepPage(-1, vpW, vpH);
            sidebar_.ensurePageVisibleInThumbs(layout_.currentPageIndex(vpH), sidebarRect());
            refreshWindowTitle();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case VK_NEXT: // PageDown
            layout_.stepPage(+1, vpW, vpH);
            sidebar_.ensurePageVisibleInThumbs(layout_.currentPageIndex(vpH), sidebarRect());
            refreshWindowTitle();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case VK_HOME:
            jumpToPageWithHistory(0, 0.0f);
            break;
        case VK_END:
            if (doc_.pageCount() > 0) jumpToPageWithHistory(doc_.pageCount() - 1, 0.0f);
            break;
        case VK_UP:
            layout_.scrollBy(0.0f, -72.0f, vpW, vpH);
            refreshWindowTitle();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case VK_DOWN:
            layout_.scrollBy(0.0f, +72.0f, vpW, vpH);
            refreshWindowTitle();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case VK_LEFT:
            if (layout_.maxScrollX(vpW) > 1.0f) layout_.scrollBy(-72.0f, 0.0f, vpW, vpH);
            else layout_.stepPage(-1, vpW, vpH);
            refreshWindowTitle();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case VK_RIGHT:
            if (layout_.maxScrollX(vpW) > 1.0f) layout_.scrollBy(+72.0f, 0.0f, vpW, vpH);
            else layout_.stepPage(+1, vpW, vpH);
            refreshWindowTitle();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        default:
            break;
    }
}

LRESULT CALLBACK PdfReaderWindow::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    PdfReaderWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<PdfReaderWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<PdfReaderWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->handleMessage(msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT PdfReaderWindow::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    const float dpiScale = static_cast<float>(dpi_) / 96.0f;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            render();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                const int pxW = std::max(1, static_cast<int>(LOWORD(lParam)));
                const int pxH = std::max(1, static_cast<int>(HIWORD(lParam)));
                clientW_ = std::max(1, static_cast<int>(std::lround(static_cast<float>(pxW) / dpiScale)));
                clientH_ = std::max(1, static_cast<int>(std::lround(static_cast<float>(pxH) / dpiScale)));
                const D2D1_RECT_F vp = viewportRect();
                layout_.rebuild(vp.right - vp.left, vp.bottom - vp.top);
                if (searchBar_.isOpen()) searchBar_.updateLayout(vp);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        case WM_DPICHANGED: {
            dpi_ = HIWORD(wParam);
            const auto* suggested = reinterpret_cast<const RECT*>(lParam);
            if (suggested) {
                SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left, suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            canvasRenderer_.clearGpuCache();
            searchBar_.applyTheme();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_PDF_TILE_READY:
            tilePostPending_.store(false);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_PDF_SEARCH_UPDATED: {
            searchPostPending_.store(false);
            searchSnap_ = tileCache_.searchSnapshot();
            const int total = static_cast<int>(searchSnap_.matches.size());
            if (total > 0 && !searchScrolledFirst_) {
                searchScrolledFirst_ = true;
                activeMatchIndex_ = 0;
                scrollToActiveSearchMatch();
            } else if (activeMatchIndex_ >= total) {
                activeMatchIndex_ = total > 0 ? 0 : -1;
            }
            searchBar_.setStatus(activeMatchIndex_ >= 0 ? (activeMatchIndex_ + 1) : 0, total, searchSnap_.inProgress);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_TIMER:
            if (wParam == kTimerToast) {
                KillTimer(hwnd_, kTimerToast);
                toastText_.clear();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;
        case WM_COMMAND:
            if (searchBar_.handleParentCommand(wParam, lParam)) return 0;
            break;
        case WM_CTLCOLOREDIT:
            if (HBRUSH br = searchBar_.handleCtlColorEdit(reinterpret_cast<HDC>(wParam), reinterpret_cast<HWND>(lParam))) {
                return reinterpret_cast<LRESULT>(br);
            }
            break;
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                if (isPanning_ || spaceDown_) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                } else if (hoverLink_.isValid()) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                } else if (hoverOverText_) {
                    SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                } else {
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                }
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN:
            onMouseDown(static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale,
                        static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale, false);
            return 0;
        case WM_LBUTTONDBLCLK:
            onMouseDown(static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale,
                        static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale, true);
            return 0;
        case WM_MBUTTONDOWN:
            isPanning_ = true;
            panLastX_ = static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale;
            panLastY_ = static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale;
            SetCapture(hwnd_);
            return 0;
        case WM_MBUTTONUP:
            if (isPanning_) {
                isPanning_ = false;
                ReleaseCapture();
            }
            return 0;
        case WM_RBUTTONUP: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ClientToScreen(hwnd_, &pt);
            showCanvasContextMenu(pt.x, pt.y);
            return 0;
        }
        case WM_MOUSEMOVE:
            onMouseMove(static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale,
                        static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale);
            return 0;
        case WM_LBUTTONUP:
            onMouseUp(static_cast<float>(GET_X_LPARAM(lParam)) / dpiScale,
                      static_cast<float>(GET_Y_LPARAM(lParam)) / dpiScale);
            return 0;
        case WM_MOUSELEAVE:
            mouseTracked_ = false;
            chrome_.onMouseLeave();
            sidebar_.onMouseLeave();
            searchBar_.onMouseLeave();
            hoverLink_ = {};
            hoverOverText_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd_, &pt);
            onMouseWheel(GET_WHEEL_DELTA_WPARAM(wParam), msg == WM_MOUSEHWHEEL,
                         static_cast<float>(pt.x) / dpiScale, static_cast<float>(pt.y) / dpiScale);
            return 0;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            onKeyDown(wParam, ctrl, shift, alt);
            if (msg == WM_SYSKEYDOWN && (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_RETURN)) {
                return 0;
            }
            break;
        }
        case WM_KEYUP:
            if (wParam == VK_SPACE) {
                spaceDown_ = false;
            }
            return 0;
        case WM_DROPFILES: {
            HDROP drop = reinterpret_cast<HDROP>(wParam);
            wchar_t pathBuf[MAX_PATH * 2] = {};
            if (DragQueryFileW(drop, 0, pathBuf, static_cast<UINT>(std::size(pathBuf))) > 0) {
                const std::wstring dropped(pathBuf);
                if (PdfDocument::isPdfExtension(dropped)) {
                    openFile(dropped);
                } else if (onOpenOtherFile_) {
                    onOpenOtherFile_(dropped);
                }
            }
            DragFinish(drop);
            return 0;
        }
        case WM_CLOSE:
            hideAndReleaseMemory();
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace fastsnip
