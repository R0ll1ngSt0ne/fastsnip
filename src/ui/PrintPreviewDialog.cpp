#include "ui/PrintPreviewDialog.h"

#include "render/CanvasRenderer.h"
#include "render/Exporter.h"
#include "ui/EditorTheme.h"

#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <iomanip>
#include <sstream>
#include <uxtheme.h>
#include <vector>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {

constexpr int kIdPrinterCombo = 4101;
constexpr int kIdBtnProperties = 4102;
constexpr int kIdEditCopies = 4103;
constexpr int kIdBtnCopiesDown = 4104;
constexpr int kIdBtnCopiesUp = 4105;
constexpr int kIdRadioOrientAuto = 4110;
constexpr int kIdRadioOrientPortrait = 4111;
constexpr int kIdRadioOrientLandscape = 4112;
constexpr int kIdRadioScaleFit = 4120;
constexpr int kIdRadioScaleFill = 4121;
constexpr int kIdRadioScaleActual = 4122;
constexpr int kIdRadioScaleCustom = 4123;
constexpr int kIdEditCustomScale = 4124;
constexpr int kIdSliderCustomScale = 4125;
constexpr int kIdScalePresetBase = 4130; // 4 presets: 50, 75, 100, 125
constexpr int kIdEditMargin = 4140;
constexpr int kIdMarginPresetBase = 4145; // 4 presets: 0, 0.25, 0.5, 1.0
constexpr int kIdCheckCenter = 4150;
constexpr int kIdPreviewHost = 4160;

constexpr int kScalePresets[4] = {50, 75, 100, 125};
constexpr float kMarginPresets[4] = {0.0f, 0.25f, 0.50f, 1.00f};

struct PrintDialogTheme {
    bool darkMode = false;
    COLORREF bgColor = RGB(246, 248, 251);
    COLORREF editColor = RGB(255, 255, 255);
    COLORREF textColor = RGB(15, 23, 42);
    COLORREF mutedColor = RGB(75, 90, 114);
    HBRUSH bgBrush = nullptr;
    HBRUSH editBrush = nullptr;

    void init() {
        darkMode = EditorPalette::isDark();
        if (darkMode) {
            bgColor = RGB(28, 33, 43);
            editColor = RGB(20, 24, 33);
            textColor = RGB(236, 241, 248);
            mutedColor = RGB(164, 178, 198);
        } else {
            bgColor = RGB(246, 248, 251);
            editColor = RGB(255, 255, 255);
            textColor = RGB(15, 23, 42);
            mutedColor = RGB(75, 90, 114);
        }
        bgBrush = CreateSolidBrush(bgColor);
        editBrush = CreateSolidBrush(editColor);
    }

    void destroy() {
        if (bgBrush) { DeleteObject(bgBrush); bgBrush = nullptr; }
        if (editBrush) { DeleteObject(editBrush); editBrush = nullptr; }
    }
};

std::wstring formatTwoDecimals(float val) {
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(2) << val;
    return oss.str();
}

struct PrintDlgState {
    D2DContext* d2d = nullptr;
    const FrameBuffer* rendered = nullptr;
    float imgDpiX = 96.0f;
    float imgDpiY = 96.0f;

    std::vector<std::wstring> printers;
    PrinterDevModeSession session;
    PrinterPaperMetrics paper;
    PrintJobSettings settings;
    int orientMode = 0; // 0=Auto, 1=Portrait, 2=Landscape

    HWND dlgHwnd = nullptr;
    HWND comboPrinter = nullptr;
    HWND lblDriverSummary = nullptr;
    HWND editCopies = nullptr;
    HWND radioOrientAuto = nullptr;
    HWND radioOrientPortrait = nullptr;
    HWND radioOrientLandscape = nullptr;
    HWND radioFit = nullptr;
    HWND radioFill = nullptr;
    HWND radioActual = nullptr;
    HWND radioCustom = nullptr;
    HWND editCustomScale = nullptr;
    HWND sliderCustomScale = nullptr;
    HWND btnScalePreset[4]{};
    HWND editMargin = nullptr;
    HWND btnMarginPreset[4]{};
    HWND chkCenter = nullptr;
    HWND previewHwnd = nullptr;

    ComPtr<ID2D1HwndRenderTarget> previewRt;
    ComPtr<ID2D1Bitmap> previewBmp;
    PrintDialogTheme theme;

    bool updating = false;
    bool accepted = false;
    bool done = false;

    short desiredAutoOrientation() const noexcept {
        if (!rendered || !rendered->isValid()) return DMORIENT_PORTRAIT;
        return (rendered->width > rendered->height) ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
    }

    void refreshPaperAndPreview() {
        paper = session.queryPaperMetrics();
        if (lblDriverSummary) {
            std::wstring summary;
            if (paper.isValid()) {
                summary = L"Driver paper: " + paper.paperLabel + L"  •  " +
                          std::to_wstring(paper.dpiX) + L" DPI  •  " +
                          (paper.isBorderless ? L"Borderless" : L"Standard margins");
            } else {
                summary = L"Unable to query printer metrics (check Properties…)";
            }
            SetWindowTextW(lblDriverSummary, summary.c_str());
        }
        if (previewHwnd) {
            InvalidateRect(previewHwnd, nullptr, FALSE);
        }
    }

    void syncControlsEnablement() {
        const bool isCustom = (settings.scaleMode == PrintScaleMode::CustomScale);
        const bool usesMargin = (settings.scaleMode != PrintScaleMode::ActualSize);
        if (editCustomScale) EnableWindow(editCustomScale, isCustom ? TRUE : FALSE);
        if (sliderCustomScale) EnableWindow(sliderCustomScale, isCustom ? TRUE : FALSE);
        for (HWND b : btnScalePreset) {
            if (b) EnableWindow(b, isCustom ? TRUE : FALSE);
        }
        if (editMargin) EnableWindow(editMargin, usesMargin ? TRUE : FALSE);
        for (HWND b : btnMarginPreset) {
            if (b) EnableWindow(b, usesMargin ? TRUE : FALSE);
        }
    }

    void syncOrientationRadios() {
        updating = true;
        SendMessageW(radioOrientAuto, BM_SETCHECK, (orientMode == 0) ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(radioOrientPortrait, BM_SETCHECK, (orientMode == 1) ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(radioOrientLandscape, BM_SETCHECK, (orientMode == 2) ? BST_CHECKED : BST_UNCHECKED, 0);
        updating = false;
    }

    void syncScaleRadios() {
        updating = true;
        SendMessageW(radioFit, BM_SETCHECK, (settings.scaleMode == PrintScaleMode::FitToPage) ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(radioFill, BM_SETCHECK, (settings.scaleMode == PrintScaleMode::FillPage) ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(radioActual, BM_SETCHECK, (settings.scaleMode == PrintScaleMode::ActualSize) ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(radioCustom, BM_SETCHECK, (settings.scaleMode == PrintScaleMode::CustomScale) ? BST_CHECKED : BST_UNCHECKED, 0);
        updating = false;
        syncControlsEnablement();
    }

    void selectPrinterByIndex(int idx) {
        if (idx < 0 || static_cast<size_t>(idx) >= printers.size()) return;
        if (!session.loadForPrinter(printers[static_cast<size_t>(idx)])) {
            paper = {};
            refreshPaperAndPreview();
            return;
        }
        if (orientMode == 0) {
            session.applyOrientation(desiredAutoOrientation());
        } else {
            session.applyOrientation(orientMode == 2 ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT);
        }
        settings.copies = std::clamp<int>(session.copies(), 1, 99);
        updating = true;
        if (editCopies) SetWindowTextW(editCopies, std::to_wstring(settings.copies).c_str());
        updating = false;
        refreshPaperAndPreview();
    }

    void paintPreview() {
        if (!previewHwnd || !d2d || !d2d->d2dFactory()) return;
        RECT rc{};
        GetClientRect(previewHwnd, &rc);
        const UINT w = static_cast<UINT>(std::max<LONG>(16, rc.right - rc.left));
        const UINT h = static_cast<UINT>(std::max<LONG>(16, rc.bottom - rc.top));
        if (!previewRt) {
            D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.0f, 96.0f);
            D2D1_HWND_RENDER_TARGET_PROPERTIES hprops = D2D1::HwndRenderTargetProperties(
                previewHwnd, D2D1::SizeU(w, h));
            if (FAILED(d2d->d2dFactory()->CreateHwndRenderTarget(props, hprops, &previewRt)) || !previewRt) {
                return;
            }
            previewBmp.Reset();
        }
        if (!previewBmp && rendered && rendered->isValid()) {
            previewBmp = CanvasRenderer::createBitmapFromBuffer(previewRt.Get(), *rendered);
        }

        previewRt->BeginDraw();
        PrintPreviewDialog::renderPreview(
            *d2d,
            previewRt.Get(),
            previewBmp.Get(),
            D2D1::RectF(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)),
            rendered ? rendered->width : 0,
            rendered ? rendered->height : 0,
            imgDpiX,
            imgDpiY,
            paper,
            settings);
        if (previewRt->EndDraw() == D2DERR_RECREATE_TARGET) {
            previewBmp.Reset();
            previewRt.Reset();
        }
    }
};

LRESULT CALLBACK previewHostProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<PrintDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            if (st) st->paintPreview();
            EndPaint(hwnd, &ps);
            return 0;
        }
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

LRESULT CALLBACK printDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<PrintDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_ERASEBKGND:
            if (st && st->theme.bgBrush) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                FillRect(reinterpret_cast<HDC>(wParam), &rc, st->theme.bgBrush);
                return 1;
            }
            break;
        case WM_CTLCOLORDLG:
            if (st && st->theme.bgBrush) return reinterpret_cast<LRESULT>(st->theme.bgBrush);
            break;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            if (st && st->theme.bgBrush) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                HWND ctrl = reinterpret_cast<HWND>(lParam);
                const bool muted = (ctrl == st->lblDriverSummary);
                SetTextColor(hdc, muted ? st->theme.mutedColor : st->theme.textColor);
                SetBkColor(hdc, st->theme.bgColor);
                return reinterpret_cast<LRESULT>(st->theme.bgBrush);
            }
            break;
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            if (st && st->theme.editBrush) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, st->theme.textColor);
                SetBkColor(hdc, st->theme.editColor);
                return reinterpret_cast<LRESULT>(st->theme.editBrush);
            }
            break;
        case WM_HSCROLL:
            if (st && !st->updating && reinterpret_cast<HWND>(lParam) == st->sliderCustomScale) {
                const int pos = static_cast<int>(SendMessageW(st->sliderCustomScale, TBM_GETPOS, 0, 0));
                st->settings.customScalePercent = static_cast<float>(std::clamp(pos, 10, 200));
                st->updating = true;
                SetWindowTextW(st->editCustomScale, std::to_wstring(pos).c_str());
                st->updating = false;
                if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                return 0;
            }
            break;
        case WM_COMMAND: {
            if (!st) return 0;
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);

            if (id == kIdPrinterCombo && code == CBN_SELCHANGE) {
                const int sel = static_cast<int>(SendMessageW(st->comboPrinter, CB_GETCURSEL, 0, 0));
                st->selectPrinterByIndex(sel);
                return 0;
            }
            if (!st->updating && code == EN_CHANGE) {
                wchar_t buf[32] = {};
                if (id == kIdEditCopies) {
                    GetWindowTextW(st->editCopies, buf, 32);
                    if (buf[0] != L'\0') {
                        try {
                            const int c = std::clamp(std::stoi(buf), 1, 99);
                            st->settings.copies = c;
                            st->session.applyCopies(static_cast<short>(c));
                            if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                        } catch (...) {}
                    }
                    return 0;
                }
                if (id == kIdEditCustomScale) {
                    GetWindowTextW(st->editCustomScale, buf, 32);
                    if (buf[0] != L'\0') {
                        try {
                            const int p = std::clamp(std::stoi(buf), 10, 200);
                            st->settings.customScalePercent = static_cast<float>(p);
                            st->updating = true;
                            SendMessageW(st->sliderCustomScale, TBM_SETPOS, TRUE, p);
                            st->updating = false;
                            if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                        } catch (...) {}
                    }
                    return 0;
                }
                if (id == kIdEditMargin) {
                    GetWindowTextW(st->editMargin, buf, 32);
                    if (buf[0] != L'\0') {
                        try {
                            const float m = std::clamp(std::stof(buf), 0.0f, 3.0f);
                            st->settings.extraMarginInches = m;
                            if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                        } catch (...) {}
                    }
                    return 0;
                }
            }
            if (code == BN_CLICKED || code == 0) {
                if (id == kIdBtnProperties) {
                    if (st->session.openDriverPreferencesDialog(hwnd)) {
                        // Sync UI FROM driver's newly saved full DEVMODE — NEVER overwrite user's Properties choices!
                        st->orientMode = (st->session.orientation() == DMORIENT_LANDSCAPE) ? 2 : 1;
                        st->syncOrientationRadios();
                        st->settings.copies = std::clamp<int>(st->session.copies(), 1, 99);
                        st->updating = true;
                        SetWindowTextW(st->editCopies, std::to_wstring(st->settings.copies).c_str());
                        st->updating = false;
                        st->refreshPaperAndPreview();
                    }
                    return 0;
                }
                if (id == kIdBtnCopiesDown || id == kIdBtnCopiesUp) {
                    const int next = std::clamp(st->settings.copies + (id == kIdBtnCopiesUp ? 1 : -1), 1, 99);
                    st->settings.copies = next;
                    st->session.applyCopies(static_cast<short>(next));
                    st->updating = true;
                    SetWindowTextW(st->editCopies, std::to_wstring(next).c_str());
                    st->updating = false;
                    if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                    return 0;
                }
                if (id == kIdRadioOrientAuto || id == kIdRadioOrientPortrait || id == kIdRadioOrientLandscape) {
                    st->orientMode = (id == kIdRadioOrientPortrait) ? 1 : (id == kIdRadioOrientLandscape ? 2 : 0);
                    st->syncOrientationRadios();
                    const short dmOrient = (st->orientMode == 0)
                        ? st->desiredAutoOrientation()
                        : ((st->orientMode == 2) ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT);
                    st->session.applyOrientation(dmOrient);
                    st->refreshPaperAndPreview();
                    return 0;
                }
                if (id == kIdRadioScaleFit || id == kIdRadioScaleFill ||
                    id == kIdRadioScaleActual || id == kIdRadioScaleCustom) {
                    if (id == kIdRadioScaleFit) st->settings.scaleMode = PrintScaleMode::FitToPage;
                    else if (id == kIdRadioScaleFill) st->settings.scaleMode = PrintScaleMode::FillPage;
                    else if (id == kIdRadioScaleActual) st->settings.scaleMode = PrintScaleMode::ActualSize;
                    else st->settings.scaleMode = PrintScaleMode::CustomScale;
                    st->syncScaleRadios();
                    if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                    return 0;
                }
                if (id >= kIdScalePresetBase && id < kIdScalePresetBase + 4) {
                    const int pct = kScalePresets[id - kIdScalePresetBase];
                    st->settings.scaleMode = PrintScaleMode::CustomScale;
                    st->settings.customScalePercent = static_cast<float>(pct);
                    st->syncScaleRadios();
                    st->updating = true;
                    SetWindowTextW(st->editCustomScale, std::to_wstring(pct).c_str());
                    SendMessageW(st->sliderCustomScale, TBM_SETPOS, TRUE, pct);
                    st->updating = false;
                    if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                    return 0;
                }
                if (id >= kIdMarginPresetBase && id < kIdMarginPresetBase + 4) {
                    const float m = kMarginPresets[id - kIdMarginPresetBase];
                    st->settings.extraMarginInches = m;
                    st->updating = true;
                    SetWindowTextW(st->editMargin, formatTwoDecimals(m).c_str());
                    st->updating = false;
                    if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                    return 0;
                }
                if (id == kIdCheckCenter) {
                    st->settings.centerOnPhysicalPaper = (SendMessageW(st->chkCenter, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    if (st->previewHwnd) InvalidateRect(st->previewHwnd, nullptr, FALSE);
                    return 0;
                }
                if (id == IDOK) {
                    st->accepted = true;
                    st->done = true;
                    return 0;
                }
                if (id == IDCANCEL) {
                    st->accepted = false;
                    st->done = true;
                    return 0;
                }
            }
            break;
        }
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

void PrintPreviewDialog::renderPreview(
    D2DContext& d2d,
    ID2D1RenderTarget* rt,
    ID2D1Bitmap* imageBmp,
    D2D1_RECT_F bounds,
    int imgW,
    int imgH,
    float imgDpiX,
    float imgDpiY,
    const PrinterPaperMetrics& paper,
    const PrintJobSettings& settings) {
    if (!rt) return;
    const auto& pal = EditorPalette::current();

    ComPtr<ID2D1SolidColorBrush> matBg, borderBr, textBr, mutedBr, accentBr, paperBr, shadowBr, guideBr;
    rt->CreateSolidColorBrush(pal.cardBg, &matBg);
    rt->CreateSolidColorBrush(pal.border, &borderBr);
    rt->CreateSolidColorBrush(pal.text, &textBr);
    rt->CreateSolidColorBrush(pal.mutedText, &mutedBr);
    rt->CreateSolidColorBrush(pal.accent, &accentBr);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), &paperBr);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, pal.isDark ? 0.50f : 0.18f), &shadowBr);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.15f, 0.48f, 0.88f, 0.45f), &guideBr);

    const D2D1_ROUNDED_RECT matRect = D2D1::RoundedRect(
        D2D1::RectF(bounds.left + 0.5f, bounds.top + 0.5f, bounds.right - 0.5f, bounds.bottom - 0.5f),
        8.0f, 8.0f);
    rt->FillRoundedRectangle(matRect, matBg.Get());
    rt->DrawRoundedRectangle(matRect, borderBr.Get(), 1.0f);

    const float headerH = 30.0f;
    const float footerH = 28.0f;
    const D2D1_RECT_F headerRect = D2D1::RectF(bounds.left + 12.0f, bounds.top + 6.0f, bounds.right - 12.0f, bounds.top + headerH);
    const D2D1_RECT_F footerRect = D2D1::RectF(bounds.left + 12.0f, bounds.bottom - footerH, bounds.right - 12.0f, bounds.bottom - 4.0f);

    auto hdrFmt = d2d.createTextFormat(12.5f, true);
    auto ftrFmt = d2d.createTextFormat(11.0f, false, L"Consolas");
    if (hdrFmt) {
        hdrFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        hdrFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        hdrFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    if (ftrFmt) {
        ftrFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        ftrFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        ftrFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    if (!paper.isValid()) {
        if (hdrFmt) {
            const std::wstring msg = L"No printer selected or metrics unavailable";
            rt->DrawTextW(msg.c_str(), static_cast<UINT32>(msg.size()), hdrFmt.Get(), bounds, mutedBr.Get());
        }
        return;
    }

    const std::wstring hdr =
        paper.paperLabel + L"  •  " +
        (paper.isLandscape() ? L"Landscape" : L"Portrait") + L"  •  " +
        (paper.isBorderless ? L"Borderless" : L"Standard Margins");
    if (hdrFmt) {
        rt->DrawTextW(hdr.c_str(), static_cast<UINT32>(hdr.size()), hdrFmt.Get(), headerRect, textBr.Get());
    }

    const float stageL = bounds.left + 22.0f;
    const float stageT = bounds.top + headerH + 8.0f;
    const float stageR = bounds.right - 22.0f;
    const float stageB = bounds.bottom - footerH - 8.0f;
    const float stageW = std::max(40.0f, stageR - stageL);
    const float stageH = std::max(40.0f, stageB - stageT);

    const float physW = static_cast<float>(std::max(1, paper.physicalW > 0 ? paper.physicalW : paper.pageW));
    const float physH = static_cast<float>(std::max(1, paper.physicalH > 0 ? paper.physicalH : paper.pageH));
    const float sheetScale = std::min(stageW / physW, stageH / physH);
    const float sheetW = std::max(20.0f, physW * sheetScale);
    const float sheetH = std::max(20.0f, physH * sheetScale);
    const float sheetL = stageL + (stageW - sheetW) * 0.5f;
    const float sheetT = stageT + (stageH - sheetH) * 0.5f;
    const D2D1_RECT_F sheetRect = D2D1::RectF(sheetL, sheetT, sheetL + sheetW, sheetT + sheetH);

    // Paper elevation shadow + crisp pure-white physical sheet
    rt->FillRectangle(
        D2D1::RectF(sheetL + 4.0f, sheetT + 5.0f, sheetL + sheetW + 4.0f, sheetT + sheetH + 5.0f),
        shadowBr.Get());
    rt->FillRectangle(sheetRect, paperBr.Get());

    const PrintPlacement place = PrintService::computePlacement(imgW, imgH, imgDpiX, imgDpiY, paper, settings);
    if (place.isValid() && imgW > 0 && imgH > 0) {
        const float pxToSheetX = sheetW / physW;
        const float pxToSheetY = sheetH / physH;
        const float dstL = sheetL + static_cast<float>(paper.offsetX + place.x) * pxToSheetX;
        const float dstT = sheetT + static_cast<float>(paper.offsetY + place.y) * pxToSheetY;
        const float dstR = dstL + static_cast<float>(place.width) * pxToSheetX;
        const float dstB = dstT + static_cast<float>(place.height) * pxToSheetY;

        rt->PushAxisAlignedClip(sheetRect, D2D1_ANTIALIAS_MODE_ALIASED);
        if (imageBmp) {
            const D2D1_RECT_F srcRect = D2D1::RectF(
                static_cast<float>(place.srcX),
                static_cast<float>(place.srcY),
                static_cast<float>(place.srcX + place.srcWidth),
                static_cast<float>(place.srcY + place.srcHeight));
            rt->DrawBitmap(
                imageBmp,
                D2D1::RectF(dstL, dstT, dstR, dstB),
                1.0f,
                D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
                srcRect);
        } else {
            rt->FillRectangle(D2D1::RectF(dstL, dstT, dstR, dstB), accentBr.Get());
        }
        rt->PopAxisAlignedClip();

        // Subtle printable-area dashed outline (only when non-borderless so margins are crystal clear)
        if (!paper.isBorderless && d2d.d2dFactory()) {
            const float prL = sheetL + static_cast<float>(paper.offsetX) * pxToSheetX;
            const float prT = sheetT + static_cast<float>(paper.offsetY) * pxToSheetY;
            const float prR = prL + static_cast<float>(paper.pageW) * pxToSheetX;
            const float prB = prT + static_cast<float>(paper.pageH) * pxToSheetY;
            ComPtr<ID2D1StrokeStyle> dashStyle;
            const float dashes[] = {4.0f, 3.0f};
            D2D1_STROKE_STYLE_PROPERTIES ssp = D2D1::StrokeStyleProperties();
            ssp.dashStyle = D2D1_DASH_STYLE_CUSTOM;
            d2d.d2dFactory()->CreateStrokeStyle(ssp, dashes, 2, &dashStyle);
            rt->DrawRectangle(D2D1::RectF(prL, prT, prR, prB), guideBr.Get(), 1.0f, dashStyle.Get());
        }

        if (ftrFmt) {
            const double printedWIn = static_cast<double>(place.width) / static_cast<double>(paper.dpiX);
            const double printedHIn = static_cast<double>(place.height) / static_cast<double>(paper.dpiY);
            const int effDpi = static_cast<int>(std::round(
                static_cast<double>(place.srcWidth) / std::max(0.05, printedWIn)));
            std::wostringstream fss;
            fss << L"Output: " << std::fixed << std::setprecision(2) << printedWIn << L"\" × " << printedHIn
                << L"\"  •  ~" << effDpi << L" DPI  •  " << settings.copies
                << (settings.copies == 1 ? L" copy" : L" copies");
            const std::wstring ftr = fss.str();
            rt->DrawTextW(ftr.c_str(), static_cast<UINT32>(ftr.size()), ftrFmt.Get(), footerRect, mutedBr.Get());
        }
    }

    rt->DrawRectangle(sheetRect, borderBr.Get(), 1.0f);
}

PrintOutcome PrintPreviewDialog::showAndPrint(
    HWND owner,
    D2DContext& d2d,
    const FrameDocument& doc,
    float imgDpiX,
    float imgDpiY,
    const std::wstring& jobName) {
    if (!doc.image().isValid()) return PrintOutcome::Failed;

    Exporter exporter(d2d);
    const FrameBuffer rendered = exporter.renderFrame(doc);
    if (!rendered.isValid()) return PrintOutcome::Failed;

    static constexpr wchar_t kDlgClass[] = L"FastSnipPrintPreviewDlgClass";
    static constexpr wchar_t kPreviewClass[] = L"FastSnipPrintPreviewHostClass";
    static bool registered = false;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!registered) {
        INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_BAR_CLASSES};
        InitCommonControlsEx(&icc);

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = printDlgProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = kDlgClass;
        RegisterClassExW(&wc);

        WNDCLASSEXW pwc{};
        pwc.cbSize = sizeof(pwc);
        pwc.lpfnWndProc = previewHostProc;
        pwc.hInstance = hInst;
        pwc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        pwc.lpszClassName = kPreviewClass;
        RegisterClassExW(&pwc);
        registered = true;
    }

    PrintDlgState st;
    st.d2d = &d2d;
    st.rendered = &rendered;
    st.imgDpiX = imgDpiX;
    st.imgDpiY = imgDpiY;
    st.printers = PrinterDevModeSession::enumeratePrinters();
    const std::wstring defPrinter = PrinterDevModeSession::defaultPrinterName();
    if (st.printers.empty() && !defPrinter.empty()) {
        st.printers.push_back(defPrinter);
    }
    if (st.printers.empty()) {
        return PrintService::printFrame(owner, d2d, doc, jobName);
    }

    int initialPrinterIdx = 0;
    for (size_t i = 0; i < st.printers.size(); ++i) {
        if (_wcsicmp(st.printers[i].c_str(), defPrinter.c_str()) == 0) {
            initialPrinterIdx = static_cast<int>(i);
            break;
        }
    }

    constexpr int kDlgW = 860;
    constexpr int kDlgH = 590;
    RECT refRect{};
    if (!owner || !GetWindowRect(owner, &refRect)) {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &refRect, 0);
    }
    const int x = refRect.left + std::max(0, static_cast<int>(refRect.right - refRect.left) - kDlgW) / 2;
    const int y = refRect.top + std::max(0, static_cast<int>(refRect.bottom - refRect.top) - kDlgH) / 2;

    const std::wstring title = jobName.empty() ? L"Print — FastSnip" : (L"Print — " + jobName);
    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kDlgClass,
        title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, kDlgW, kDlgH,
        owner, nullptr, hInst, &st);
    if (!dlg) return PrintOutcome::Failed;
    st.dlgHwnd = dlg;

    st.theme.init();
    EditorPalette::applyWindowTitleBarTheme(dlg);

    HFONT font = CreateFontW(
        -14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT boldFont = CreateFontW(
        -14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT smallFont = CreateFontW(
        -12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    RECT cr{};
    GetClientRect(dlg, &cr);
    const int cw = std::max(640, static_cast<int>(cr.right - cr.left));
    const int ch = std::max(440, static_cast<int>(cr.bottom - cr.top));

    constexpr int kPad = 16;
    constexpr int kLeftW = 348;
    const int previewX = kPad + kLeftW + 16;
    const int previewW = cw - previewX - kPad;
    const int btnRowY = ch - 44;

    std::vector<HWND> normalCtrls;
    std::vector<HWND> headerCtrls;
    std::vector<HWND> themeableCtrls;

    auto mkStatic = [&](const wchar_t* txt, int cx, int cy, int w, int h, bool isHeader = false) {
        HWND c = CreateWindowExW(0, L"STATIC", txt, WS_CHILD | WS_VISIBLE, cx, cy, w, h, dlg, nullptr, hInst, nullptr);
        (isHeader ? headerCtrls : normalCtrls).push_back(c);
        return c;
    };
    auto mkBtn = [&](const wchar_t* txt, DWORD style, int cx, int cy, int w, int h, int id) {
        HWND c = CreateWindowExW(
            0, L"BUTTON", txt, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style,
            cx, cy, w, h, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst, nullptr);
        normalCtrls.push_back(c);
        themeableCtrls.push_back(c);
        return c;
    };

    int cy = kPad;
    mkStatic(L"Printer", kPad, cy, kLeftW, 20, true);
    cy += 22;

    st.comboPrinter = CreateWindowExW(
        0, L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
        kPad, cy, kLeftW - 102, 240, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdPrinterCombo)), hInst, nullptr);
    normalCtrls.push_back(st.comboPrinter);
    themeableCtrls.push_back(st.comboPrinter);
    for (const auto& p : st.printers) {
        SendMessageW(st.comboPrinter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(p.c_str()));
    }
    SendMessageW(st.comboPrinter, CB_SETCURSEL, initialPrinterIdx, 0);

    mkBtn(L"Properties…", BS_PUSHBUTTON, kPad + kLeftW - 96, cy - 1, 96, 26, kIdBtnProperties);
    cy += 32;

    st.lblDriverSummary = CreateWindowExW(
        0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, kPad, cy, kLeftW, 34, dlg, nullptr, hInst, nullptr);
    cy += 40;

    // Copies row
    mkStatic(L"Copies:", kPad, cy + 3, 60, 22, true);
    st.editCopies = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", L"1",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_CENTER,
        kPad + 66, cy, 48, 24, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEditCopies)), hInst, nullptr);
    normalCtrls.push_back(st.editCopies);
    themeableCtrls.push_back(st.editCopies);
    mkBtn(L"-", BS_PUSHBUTTON, kPad + 118, cy, 26, 24, kIdBtnCopiesDown);
    mkBtn(L"+", BS_PUSHBUTTON, kPad + 146, cy, 26, 24, kIdBtnCopiesUp);
    cy += 36;

    // Orientation section
    mkStatic(L"Orientation", kPad, cy, kLeftW, 20, true);
    cy += 22;
    st.radioOrientAuto = mkBtn(L"Auto", BS_RADIOBUTTON, kPad + 2, cy, 74, 22, kIdRadioOrientAuto);
    st.radioOrientPortrait = mkBtn(L"Portrait", BS_RADIOBUTTON, kPad + 86, cy, 86, 22, kIdRadioOrientPortrait);
    st.radioOrientLandscape = mkBtn(L"Landscape", BS_RADIOBUTTON, kPad + 182, cy, 100, 22, kIdRadioOrientLandscape);
    cy += 34;

    // Page Sizing & Handling
    mkStatic(L"Page Sizing & Handling", kPad, cy, kLeftW, 20, true);
    cy += 22;
    st.radioFit = mkBtn(L"Fit to Page (full printable area)", BS_RADIOBUTTON, kPad + 2, cy, kLeftW - 4, 22, kIdRadioScaleFit);
    cy += 25;
    st.radioFill = mkBtn(L"Fill Page (edge-to-edge crop)", BS_RADIOBUTTON, kPad + 2, cy, kLeftW - 4, 22, kIdRadioScaleFill);
    cy += 25;
    st.radioActual = mkBtn(L"Actual Size (100% physical DPI)", BS_RADIOBUTTON, kPad + 2, cy, kLeftW - 4, 22, kIdRadioScaleActual);
    cy += 25;
    st.radioCustom = mkBtn(L"Custom Scale (% of page):", BS_RADIOBUTTON, kPad + 2, cy + 1, 188, 22, kIdRadioScaleCustom);
    st.editCustomScale = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", L"100",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_CENTER,
        kPad + 196, cy, 52, 24, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEditCustomScale)), hInst, nullptr);
    normalCtrls.push_back(st.editCustomScale);
    themeableCtrls.push_back(st.editCustomScale);
    mkStatic(L"%", kPad + 252, cy + 3, 18, 20);
    cy += 28;

    st.sliderCustomScale = CreateWindowExW(
        0, TRACKBAR_CLASSW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_AUTOTICKS,
        kPad + 12, cy, kLeftW - 18, 26, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSliderCustomScale)), hInst, nullptr);
    SendMessageW(st.sliderCustomScale, TBM_SETRANGE, FALSE, MAKELPARAM(10, 200));
    SendMessageW(st.sliderCustomScale, TBM_SETTICFREQ, 25, 0);
    SendMessageW(st.sliderCustomScale, TBM_SETPOS, TRUE, 100);
    themeableCtrls.push_back(st.sliderCustomScale);
    cy += 28;

    const wchar_t* scaleLbls[4] = {L"50%", L"75%", L"100%", L"125%"};
    for (int i = 0; i < 4; ++i) {
        st.btnScalePreset[i] = mkBtn(
            scaleLbls[i], BS_PUSHBUTTON,
            kPad + 16 + i * 74, cy, 68, 24, kIdScalePresetBase + i);
    }
    cy += 36;

    // Extra Margin section
    mkStatic(L"Extra Margin (in):", kPad, cy + 3, 120, 22, true);
    st.editMargin = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", L"0.00",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_CENTER,
        kPad + 124, cy, 56, 24, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEditMargin)), hInst, nullptr);
    normalCtrls.push_back(st.editMargin);
    themeableCtrls.push_back(st.editMargin);
    cy += 29;

    const wchar_t* marginLbls[4] = {L"0\"", L"0.25\"", L"0.5\"", L"1.0\""};
    for (int i = 0; i < 4; ++i) {
        st.btnMarginPreset[i] = mkBtn(
            marginLbls[i], BS_PUSHBUTTON,
            kPad + 16 + i * 74, cy, 68, 24, kIdMarginPresetBase + i);
    }
    cy += 34;

    st.chkCenter = mkBtn(L"Center on physical paper", BS_AUTOCHECKBOX, kPad + 2, cy, kLeftW - 4, 22, kIdCheckCenter);
    SendMessageW(st.chkCenter, BM_SETCHECK, BST_CHECKED, 0);

    // Right live Direct2D preview panel
    st.previewHwnd = CreateWindowExW(
        0, kPreviewClass, L"",
        WS_CHILD | WS_VISIBLE,
        previewX, kPad, previewW, btnRowY - kPad - 12,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdPreviewHost)), hInst, &st);

    // Bottom Print / Cancel buttons
    mkBtn(L"Print", BS_DEFPUSHBUTTON, cw - kPad - 96 - 10 - 110, btnRowY, 110, 30, IDOK);
    mkBtn(L"Cancel", BS_PUSHBUTTON, cw - kPad - 96, btnRowY, 96, 30, IDCANCEL);

    if (smallFont) SendMessageW(st.lblDriverSummary, WM_SETFONT, reinterpret_cast<WPARAM>(smallFont), FALSE);
    for (HWND c : normalCtrls) {
        if (font) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    }
    for (HWND c : headerCtrls) {
        if (boldFont) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(boldFont), FALSE);
    }
    for (HWND c : themeableCtrls) {
        SetWindowTheme(c, st.theme.darkMode ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    }

    st.syncOrientationRadios();
    st.syncScaleRadios();
    st.selectPrinterByIndex(initialPrinterIdx);

    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
            continue;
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
        SetFocus(owner);
    }
    DestroyWindow(dlg);
    if (font) DeleteObject(font);
    if (boldFont) DeleteObject(boldFont);
    if (smallFont) DeleteObject(smallFont);
    st.theme.destroy();

    if (!st.accepted) return PrintOutcome::Cancelled;
    return PrintService::printWithSession(st.session, rendered, imgDpiX, imgDpiY, st.settings, jobName);
}

} // namespace fastsnip
