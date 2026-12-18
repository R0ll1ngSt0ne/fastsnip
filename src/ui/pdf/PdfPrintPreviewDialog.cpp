#include "ui/pdf/PdfPrintPreviewDialog.h"

#include "render/CanvasRenderer.h"
#include "ui/EditorTheme.h"
#include "ui/PrintPreviewDialog.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <uxtheme.h>
#include <vector>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {

constexpr int kIdPrinterCombo = 4401;
constexpr int kIdBtnProps = 4402;
constexpr int kIdRadioPagesAll = 4410;
constexpr int kIdRadioPagesCurrent = 4411;
constexpr int kIdRadioPagesCustom = 4412;
constexpr int kIdEditPageRange = 4413;
constexpr int kIdEditCopies = 4415;
constexpr int kIdRadioOrientAuto = 4420;
constexpr int kIdRadioOrientPort = 4421;
constexpr int kIdRadioOrientLand = 4422;
constexpr int kIdRadioScaleFit = 4430;
constexpr int kIdRadioScaleFill = 4431;
constexpr int kIdRadioScaleActual = 4432;
constexpr int kIdRadioScaleCustom = 4433;
constexpr int kIdEditCustomScale = 4434;
constexpr int kIdEditMargin = 4440;
constexpr int kIdChkCenter = 4445;
constexpr int kIdBtnPrevPage = 4450;
constexpr int kIdBtnNextPage = 4451;
constexpr int kIdPreviewHost = 4460;

struct PdfPrintTheme {
    bool dark = false;
    COLORREF bg = RGB(246, 248, 251);
    COLORREF editBg = RGB(255, 255, 255);
    COLORREF text = RGB(15, 23, 42);
    HBRUSH bgBrush = nullptr;
    HBRUSH editBrush = nullptr;

    void init() {
        dark = EditorPalette::isDark();
        if (dark) {
            bg = RGB(28, 33, 43);
            editBg = RGB(20, 24, 33);
            text = RGB(236, 241, 248);
        } else {
            bg = RGB(246, 248, 251);
            editBg = RGB(255, 255, 255);
            text = RGB(15, 23, 42);
        }
        bgBrush = CreateSolidBrush(bg);
        editBrush = CreateSolidBrush(editBg);
    }

    void destroy() {
        if (bgBrush) { DeleteObject(bgBrush); bgBrush = nullptr; }
        if (editBrush) { DeleteObject(editBrush); editBrush = nullptr; }
    }
};

std::wstring getEditText(HWND h) {
    if (!h) return {};
    const int n = GetWindowTextLengthW(h);
    if (n <= 0) return {};
    std::wstring s(static_cast<size_t>(n) + 1, L'\0');
    GetWindowTextW(h, s.data(), n + 1);
    s.resize(static_cast<size_t>(n));
    return s;
}

struct PdfPrintDlgState {
    D2DContext* d2d = nullptr;
    const PdfDocument* doc = nullptr;
    int currentPageIndex = 0;

    std::vector<std::wstring> printers;
    PrinterDevModeSession session;
    PrinterPaperMetrics paper;
    PdfPrintJobSettings settings;
    int orientMode = 0; // 0=Auto, 1=Portrait, 2=Landscape

    std::vector<int> resolvedPages;
    int previewSlot = 0; // index into resolvedPages
    int cachedPreviewPage = -1;
    int cachedPreviewRot = -1;
    FrameBuffer previewBuffer;
    float previewDpiX = 96.0f;
    float previewDpiY = 96.0f;

    HWND dlgHwnd = nullptr;
    HWND comboPrinter = nullptr;
    HWND lblDriver = nullptr;
    HWND radioPagesAll = nullptr;
    HWND radioPagesCur = nullptr;
    HWND radioPagesCustom = nullptr;
    HWND editRange = nullptr;
    HWND editCopies = nullptr;
    HWND radioOrientAuto = nullptr;
    HWND radioOrientPort = nullptr;
    HWND radioOrientLand = nullptr;
    HWND radioFit = nullptr;
    HWND radioFill = nullptr;
    HWND radioActual = nullptr;
    HWND radioCustom = nullptr;
    HWND editCustomScale = nullptr;
    HWND editMargin = nullptr;
    HWND chkCenter = nullptr;
    HWND lblPreviewPager = nullptr;
    HWND btnPrevPage = nullptr;
    HWND btnNextPage = nullptr;
    HWND btnPrint = nullptr;
    HWND previewHwnd = nullptr;

    ComPtr<ID2D1HwndRenderTarget> previewRt;
    ComPtr<ID2D1Bitmap> previewBmp;
    PdfPrintTheme theme;
    bool updating = false;
    bool accepted = false;
    bool done = false;

    void refreshResolvedPages() {
        settings.customRangeText = getEditText(editRange);
        resolvedPages = PdfPrintService::resolvePagesToPrint(settings, currentPageIndex, doc ? doc->pageCount() : 0);
        if (resolvedPages.empty()) {
            previewSlot = 0;
        } else {
            previewSlot = std::clamp(previewSlot, 0, static_cast<int>(resolvedPages.size()) - 1);
        }

        if (lblPreviewPager) {
            std::wstring label;
            if (resolvedPages.empty()) {
                label = L"Invalid page range";
            } else {
                const int pdfPage1 = resolvedPages[static_cast<size_t>(previewSlot)] + 1;
                label = L"Sheet " + std::to_wstring(previewSlot + 1) + L" / " +
                        std::to_wstring(resolvedPages.size()) + L"  (Page " + std::to_wstring(pdfPage1) + L")";
            }
            SetWindowTextW(lblPreviewPager, label.c_str());
        }
        if (btnPrevPage) EnableWindow(btnPrevPage, previewSlot > 0 ? TRUE : FALSE);
        if (btnNextPage) EnableWindow(btnNextPage, (previewSlot + 1 < static_cast<int>(resolvedPages.size())) ? TRUE : FALSE);
        if (btnPrint) EnableWindow(btnPrint, (!resolvedPages.empty() && session.isValid()) ? TRUE : FALSE);
        invalidatePreviewBitmap();
    }

    void invalidatePreviewBitmap() {
        cachedPreviewPage = -1;
        cachedPreviewRot = -1;
        previewBmp.Reset();
        if (previewHwnd) InvalidateRect(previewHwnd, nullptr, FALSE);
    }

    void ensurePreviewPageRendered() {
        if (!doc || resolvedPages.empty()) return;
        const int pageIdx = resolvedPages[static_cast<size_t>(std::clamp(previewSlot, 0, static_cast<int>(resolvedPages.size()) - 1))];
        const PdfPageMetrics pm = doc->pageMetrics(pageIdx);
        int rot = ((settings.quarterTurns % 4) + 4) % 4;
        float wPts = (rot == 1 || rot == 3) ? pm.heightPts : pm.widthPts;
        float hPts = (rot == 1 || rot == 3) ? pm.widthPts : pm.heightPts;
        if (settings.autoOrientPerPage && paper.isValid()) {
            if ((wPts > hPts * 1.02f) != paper.isLandscape()) {
                rot = (rot + 1) % 4;
                std::swap(wPts, hPts);
            }
        }
        if (cachedPreviewPage == pageIdx && cachedPreviewRot == rot && previewBuffer.isValid()) {
            return;
        }
        const float renderScale = 1.5f; // 108 DPI crisp preview
        const int rw = std::max(32, static_cast<int>(std::lround(wPts * renderScale)));
        const int rh = std::max(32, static_cast<int>(std::lround(hPts * renderScale)));
        PdfRenderOptions ro{};
        ro.quarterTurns = rot;
        ro.invertColors = false;
        ro.lcdText = false;
        previewBuffer = doc->renderFullPage(pageIdx, rw, rh, ro);
        previewDpiX = 72.0f * renderScale;
        previewDpiY = 72.0f * renderScale;
        cachedPreviewPage = pageIdx;
        cachedPreviewRot = rot;
        previewBmp.Reset();
    }

    void refreshPaper() {
        paper = session.queryPaperMetrics();
        if (lblDriver) {
            std::wstring summary;
            if (paper.isValid()) {
                summary = paper.paperLabel + L"  •  " + std::to_wstring(paper.dpiX) + L" DPI  •  " +
                          (paper.isBorderless ? L"Borderless" : L"Standard margins");
            } else {
                summary = L"Unable to query printer metrics";
            }
            SetWindowTextW(lblDriver, summary.c_str());
        }
        invalidatePreviewBitmap();
    }

    void syncEnablement() {
        if (editRange) EnableWindow(editRange, settings.rangeMode == PdfPrintRangeMode::CustomRange ? TRUE : FALSE);
        if (editCustomScale) EnableWindow(editCustomScale, settings.scaleMode == PrintScaleMode::CustomScale ? TRUE : FALSE);
        if (editMargin) EnableWindow(editMargin, settings.scaleMode != PrintScaleMode::ActualSize ? TRUE : FALSE);
    }
};

LRESULT CALLBACK pdfPreviewHostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<PdfPrintDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT && st && st->d2d) {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        const UINT w = static_cast<UINT>(std::max<LONG>(1, rc.right - rc.left));
        const UINT h = static_cast<UINT>(std::max<LONG>(1, rc.bottom - rc.top));
        if (!st->previewRt) {
            auto props = D2D1::RenderTargetProperties();
            auto hprops = D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(w, h), D2D1_PRESENT_OPTIONS_IMMEDIATELY);
            st->d2d->d2dFactory()->CreateHwndRenderTarget(props, hprops, &st->previewRt);
            if (st->previewRt) st->previewRt->SetDpi(96.0f, 96.0f);
        } else {
            const D2D1_SIZE_U sz = st->previewRt->GetPixelSize();
            if (sz.width != w || sz.height != h) st->previewRt->Resize(D2D1::SizeU(w, h));
        }

        if (st->previewRt) {
            st->ensurePreviewPageRendered();
            if (!st->previewBmp && st->previewBuffer.isValid()) {
                st->previewBmp = CanvasRenderer::createBitmapFromBuffer(st->previewRt.Get(), st->previewBuffer);
            }
            PrintJobSettings previewJob{};
            previewJob.scaleMode = st->settings.scaleMode;
            previewJob.extraMarginInches = st->settings.extraMarginInches;
            previewJob.customScalePercent = st->settings.customScalePercent;
            previewJob.copies = st->settings.copies;
            previewJob.centerOnPhysicalPaper = st->settings.centerOnPhysicalPaper;

            st->previewRt->BeginDraw();
            PrintPreviewDialog::renderPreview(
                *st->d2d,
                st->previewRt.Get(),
                st->previewBmp.Get(),
                D2D1::RectF(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)),
                st->previewBuffer.width,
                st->previewBuffer.height,
                st->previewDpiX,
                st->previewDpiY,
                st->paper,
                previewJob);
            if (st->previewRt->EndDraw() == D2DERR_RECREATE_TARGET) {
                st->previewBmp.Reset();
                st->previewRt.Reset();
            }
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK pdfPrintDlgWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<PdfPrintDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            if (st) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetBkColor(hdc, st->theme.bg);
                SetTextColor(hdc, st->theme.text);
                return reinterpret_cast<LRESULT>(st->theme.bgBrush);
            }
            break;
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            if (st) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetBkColor(hdc, st->theme.editBg);
                SetTextColor(hdc, st->theme.text);
                return reinterpret_cast<LRESULT>(st->theme.editBrush);
            }
            break;
        case WM_COMMAND:
            if (st && !st->updating) {
                const int id = LOWORD(wParam);
                const int code = HIWORD(wParam);
                if (id == IDOK) {
                    if (!st->resolvedPages.empty() && st->session.isValid()) {
                        st->accepted = true;
                        st->done = true;
                    }
                    return 0;
                }
                if (id == IDCANCEL) {
                    st->accepted = false;
                    st->done = true;
                    return 0;
                }
                if (id == kIdPrinterCombo && code == CBN_SELCHANGE) {
                    const int idx = static_cast<int>(SendMessageW(st->comboPrinter, CB_GETCURSEL, 0, 0));
                    if (idx >= 0 && idx < static_cast<int>(st->printers.size())) {
                        st->session.loadForPrinter(st->printers[static_cast<size_t>(idx)]);
                        if (st->orientMode == 1) st->session.applyOrientation(DMORIENT_PORTRAIT);
                        else if (st->orientMode == 2) st->session.applyOrientation(DMORIENT_LANDSCAPE);
                        st->refreshPaper();
                        st->refreshResolvedPages();
                    }
                    return 0;
                }
                if (id == kIdBtnProps && code == BN_CLICKED) {
                    if (st->session.openDriverPreferencesDialog(hwnd)) {
                        st->refreshPaper();
                    }
                    return 0;
                }
                if (id == kIdRadioPagesAll || id == kIdRadioPagesCurrent || id == kIdRadioPagesCustom) {
                    if (id == kIdRadioPagesAll) st->settings.rangeMode = PdfPrintRangeMode::AllPages;
                    else if (id == kIdRadioPagesCurrent) st->settings.rangeMode = PdfPrintRangeMode::CurrentPage;
                    else st->settings.rangeMode = PdfPrintRangeMode::CustomRange;
                    st->syncEnablement();
                    st->refreshResolvedPages();
                    return 0;
                }
                if (id == kIdEditPageRange && code == EN_CHANGE) {
                    st->refreshResolvedPages();
                    return 0;
                }
                if (id == kIdEditCopies && code == EN_CHANGE) {
                    try {
                        const int c = std::stoi(getEditText(st->editCopies));
                        st->settings.copies = std::clamp(c, 1, 99);
                    } catch (...) {}
                    return 0;
                }
                if (id == kIdRadioOrientAuto || id == kIdRadioOrientPort || id == kIdRadioOrientLand) {
                    if (id == kIdRadioOrientAuto) {
                        st->orientMode = 0;
                        st->settings.autoOrientPerPage = true;
                        st->session.applyOrientation(DMORIENT_PORTRAIT);
                    } else if (id == kIdRadioOrientPort) {
                        st->orientMode = 1;
                        st->settings.autoOrientPerPage = false;
                        st->session.applyOrientation(DMORIENT_PORTRAIT);
                    } else {
                        st->orientMode = 2;
                        st->settings.autoOrientPerPage = false;
                        st->session.applyOrientation(DMORIENT_LANDSCAPE);
                    }
                    st->refreshPaper();
                    return 0;
                }
                if (id == kIdRadioScaleFit || id == kIdRadioScaleFill || id == kIdRadioScaleActual || id == kIdRadioScaleCustom) {
                    if (id == kIdRadioScaleFit) st->settings.scaleMode = PrintScaleMode::FitToPage;
                    else if (id == kIdRadioScaleFill) st->settings.scaleMode = PrintScaleMode::FillPage;
                    else if (id == kIdRadioScaleActual) st->settings.scaleMode = PrintScaleMode::ActualSize;
                    else st->settings.scaleMode = PrintScaleMode::CustomScale;
                    st->syncEnablement();
                    if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                    return 0;
                }
                if (id == kIdEditCustomScale && code == EN_CHANGE) {
                    try {
                        const float v = std::stof(getEditText(st->editCustomScale));
                        st->settings.customScalePercent = std::clamp(v, 10.0f, 200.0f);
                        if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                    } catch (...) {}
                    return 0;
                }
                if (id == kIdEditMargin && code == EN_CHANGE) {
                    try {
                        const float v = std::stof(getEditText(st->editMargin));
                        st->settings.extraMarginInches = std::clamp(v, 0.0f, 3.0f);
                        if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                    } catch (...) {}
                    return 0;
                }
                if (id == kIdChkCenter && code == BN_CLICKED) {
                    st->settings.centerOnPhysicalPaper = (SendMessageW(st->chkCenter, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                    return 0;
                }
                if (id == kIdBtnPrevPage && code == BN_CLICKED) {
                    if (st->previewSlot > 0) {
                        --st->previewSlot;
                        st->refreshResolvedPages();
                    }
                    return 0;
                }
                if (id == kIdBtnNextPage && code == BN_CLICKED) {
                    if (st->previewSlot + 1 < static_cast<int>(st->resolvedPages.size())) {
                        ++st->previewSlot;
                        st->refreshResolvedPages();
                    }
                    return 0;
                }
            }
            break;
        case WM_CLOSE:
            if (st) {
                st->accepted = false;
                st->done = true;
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

PrintOutcome PdfPrintPreviewDialog::showAndPrint(
    HWND owner,
    D2DContext& d2d,
    const PdfDocument& doc,
    int currentPageIndex,
    int quarterTurns,
    const std::wstring& jobName) {
    if (!doc.isOpen() || doc.pageCount() <= 0) return PrintOutcome::Failed;

    static bool registered = false;
    constexpr wchar_t kDlgClass[] = L"FastSnipPdfPrintPreviewClass";
    constexpr wchar_t kHostClass[] = L"FastSnipPdfPrintPreviewHostClass";
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = pdfPrintDlgWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kDlgClass;
        RegisterClassExW(&wc);

        WNDCLASSEXW hc{};
        hc.cbSize = sizeof(hc);
        hc.lpfnWndProc = pdfPreviewHostWndProc;
        hc.hInstance = hInst;
        hc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        hc.lpszClassName = kHostClass;
        RegisterClassExW(&hc);
        registered = true;
    }

    PdfPrintDlgState st{};
    st.d2d = &d2d;
    st.doc = &doc;
    st.currentPageIndex = std::clamp(currentPageIndex, 0, doc.pageCount() - 1);
    st.settings.quarterTurns = quarterTurns;
    st.printers = PrinterDevModeSession::enumeratePrinters();
    const std::wstring defPrinter = PrinterDevModeSession::defaultPrinterName();
    if (!defPrinter.empty()) {
        st.session.loadForPrinter(defPrinter);
    } else if (!st.printers.empty()) {
        st.session.loadForPrinter(st.printers[0]);
    }
    st.paper = st.session.queryPaperMetrics();
    st.theme.init();

    const UINT dpi = owner ? GetDpiForWindow(owner) : 96u;
    const auto sc = [dpi](int v) { return MulDiv(v, static_cast<int>(dpi), 96); };
    HFONT font = CreateFontW(-MulDiv(10, static_cast<int>(dpi), 72), 0, 0, 0, FW_NORMAL,
                             FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT boldFont = CreateFontW(-MulDiv(10, static_cast<int>(dpi), 72), 0, 0, 0, FW_SEMIBOLD,
                                 FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT wr{0, 0, sc(820), sc(560)};
    AdjustWindowRectExForDpi(&wr, style, FALSE, WS_EX_DLGMODALFRAME, dpi);

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, kDlgClass, L"Print PDF — FastSnip", style,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        owner, nullptr, hInst, &st);
    if (!dlg) {
        if (font) DeleteObject(font);
        if (boldFont) DeleteObject(boldFont);
        st.theme.destroy();
        return PrintOutcome::Failed;
    }

    st.dlgHwnd = dlg;
    SetClassLongPtrW(dlg, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(st.theme.bgBrush));
    EditorPalette::applyWindowTitleBarTheme(dlg);

    auto makeCtrl = [&](const wchar_t* cls, const wchar_t* text, DWORD s, int x, int y, int w, int h, int id, bool isBold = false) {
        HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | s,
                                 sc(x), sc(y), sc(w), sc(h), dlg,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst, nullptr);
        if (c) {
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(isBold ? boldFont : font), FALSE);
            SetWindowTheme(c, st.theme.dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
        }
        return c;
    };

    int y = 14;
    makeCtrl(L"STATIC", L"Printer", 0, 16, y, 220, 20, 0, true);
    y += 22;
    st.comboPrinter = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 16, y, 240, 220, kIdPrinterCombo);
    makeCtrl(L"BUTTON", L"Properties…", BS_PUSHBUTTON | WS_TABSTOP, 264, y - 1, 96, 26, kIdBtnProps);
    y += 30;
    st.lblDriver = makeCtrl(L"STATIC", L"", 0, 16, y, 344, 20, 0);
    y += 28;

    makeCtrl(L"STATIC", L"Pages to Print", 0, 16, y, 200, 20, 0, true);
    y += 22;
    const std::wstring allLbl = L"All pages (1 – " + std::to_wstring(doc.pageCount()) + L")";
    const std::wstring curLbl = L"Current page (" + std::to_wstring(st.currentPageIndex + 1) + L")";
    st.radioPagesAll = makeCtrl(L"BUTTON", allLbl.c_str(), BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 16, y, 260, 22, kIdRadioPagesAll);
    y += 24;
    st.radioPagesCur = makeCtrl(L"BUTTON", curLbl.c_str(), BS_AUTORADIOBUTTON, 16, y, 260, 22, kIdRadioPagesCurrent);
    y += 24;
    st.radioPagesCustom = makeCtrl(L"BUTTON", L"Pages:", BS_AUTORADIOBUTTON, 16, y, 72, 22, kIdRadioPagesCustom);
    st.editRange = makeCtrl(L"EDIT", L"1", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 92, y - 1, 268, 24, kIdEditPageRange);
    y += 32;

    makeCtrl(L"STATIC", L"Copies:", 0, 16, y + 3, 64, 20, 0, true);
    st.editCopies = makeCtrl(L"EDIT", L"1", WS_BORDER | WS_TABSTOP | ES_NUMBER, 84, y, 60, 24, kIdEditCopies);
    y += 34;

    makeCtrl(L"STATIC", L"Orientation", 0, 16, y, 200, 20, 0, true);
    y += 22;
    st.radioOrientAuto = makeCtrl(L"BUTTON", L"Auto (Match Page)", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 16, y, 150, 22, kIdRadioOrientAuto);
    st.radioOrientPort = makeCtrl(L"BUTTON", L"Portrait", BS_AUTORADIOBUTTON, 170, y, 86, 22, kIdRadioOrientPort);
    st.radioOrientLand = makeCtrl(L"BUTTON", L"Landscape", BS_AUTORADIOBUTTON, 260, y, 100, 22, kIdRadioOrientLand);
    y += 30;

    makeCtrl(L"STATIC", L"Page Sizing & Handling", 0, 16, y, 220, 20, 0, true);
    y += 22;
    st.radioFit = makeCtrl(L"BUTTON", L"Fit to printable area", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 16, y, 240, 22, kIdRadioScaleFit);
    y += 24;
    st.radioFill = makeCtrl(L"BUTTON", L"Fill page (crop edges)", BS_AUTORADIOBUTTON, 16, y, 240, 22, kIdRadioScaleFill);
    y += 24;
    st.radioActual = makeCtrl(L"BUTTON", L"Actual size (100%)", BS_AUTORADIOBUTTON, 16, y, 240, 22, kIdRadioScaleActual);
    y += 24;
    st.radioCustom = makeCtrl(L"BUTTON", L"Custom scale (%):", BS_AUTORADIOBUTTON, 16, y, 148, 22, kIdRadioScaleCustom);
    st.editCustomScale = makeCtrl(L"EDIT", L"100", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 170, y - 1, 68, 24, kIdEditCustomScale);
    y += 32;

    makeCtrl(L"STATIC", L"Extra margin (in):", 0, 16, y + 3, 128, 20, 0);
    st.editMargin = makeCtrl(L"EDIT", L"0.00", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 148, y, 68, 24, kIdEditMargin);
    y += 30;
    st.chkCenter = makeCtrl(L"BUTTON", L"Center on physical paper", BS_AUTOCHECKBOX | WS_TABSTOP, 16, y, 240, 22, kIdChkCenter);

    // Right preview host + sheet stepper
    st.previewHwnd = CreateWindowExW(
        0, kHostClass, L"", WS_CHILD | WS_VISIBLE | WS_BORDER,
        sc(380), sc(14), sc(424), sc(456), dlg,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdPreviewHost)), hInst, &st);

    st.btnPrevPage = makeCtrl(L"BUTTON", L"‹ Prev", BS_PUSHBUTTON | WS_TABSTOP, 380, 478, 72, 26, kIdBtnPrevPage);
    st.lblPreviewPager = makeCtrl(L"STATIC", L"", SS_CENTER, 458, 482, 268, 20, 0);
    st.btnNextPage = makeCtrl(L"BUTTON", L"Next ›", BS_PUSHBUTTON | WS_TABSTOP, 732, 478, 72, 26, kIdBtnNextPage);

    st.btnPrint = makeCtrl(L"BUTTON", L"Print", BS_DEFPUSHBUTTON | WS_TABSTOP, 616, 518, 90, 30, IDOK, true);
    makeCtrl(L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, 714, 518, 90, 30, IDCANCEL);

    // Populate controls
    st.updating = true;
    int selIdx = 0;
    for (size_t i = 0; i < st.printers.size(); ++i) {
        SendMessageW(st.comboPrinter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(st.printers[i].c_str()));
        if (_wcsicmp(st.printers[i].c_str(), st.session.printerName().c_str()) == 0) {
            selIdx = static_cast<int>(i);
        }
    }
    if (!st.printers.empty()) SendMessageW(st.comboPrinter, CB_SETCURSEL, selIdx, 0);
    SendMessageW(st.radioPagesAll, BM_SETCHECK, BST_CHECKED, 0);
    SendMessageW(st.radioOrientAuto, BM_SETCHECK, BST_CHECKED, 0);
    SendMessageW(st.radioFit, BM_SETCHECK, BST_CHECKED, 0);
    SendMessageW(st.chkCenter, BM_SETCHECK, BST_CHECKED, 0);
    st.updating = false;

    st.syncEnablement();
    st.refreshPaper();
    st.refreshResolvedPages();

    RECT ref{};
    if (owner && IsWindow(owner) && IsWindowVisible(owner)) GetWindowRect(owner, &ref);
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &ref, 0);
    RECT dlgRc{};
    GetWindowRect(dlg, &dlgRc);
    SetWindowPos(dlg, nullptr,
                 ref.left + ((ref.right - ref.left) - (dlgRc.right - dlgRc.left)) / 2,
                 ref.top + ((ref.bottom - ref.top) - (dlgRc.bottom - dlgRc.top)) / 2,
                 0, 0, SWP_NOSIZE | SWP_NOZORDER);

    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetFocus(st.btnPrint);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            st.accepted = false;
            st.done = true;
            break;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    st.previewBmp.Reset();
    st.previewRt.Reset();
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    DestroyWindow(dlg);
    if (font) DeleteObject(font);
    if (boldFont) DeleteObject(boldFont);
    st.theme.destroy();

    if (!st.accepted) return PrintOutcome::Cancelled;
    return PdfPrintService::printDocumentWithSession(st.session, doc, st.settings, st.currentPageIndex, jobName);
}

} // namespace fastsnip
