#include "render/PrintService.h"

#include "render/Exporter.h"

#include <algorithm>
#include <cmath>
#include <commdlg.h>
#include <vector>

namespace fastsnip {

PrintPlacement PrintService::computeFitPlacement(
    int imgW,
    int imgH,
    int pageW,
    int pageH,
    int marginX,
    int marginY) noexcept {
    PrintPlacement out;
    if (imgW <= 0 || imgH <= 0 || pageW <= 0 || pageH <= 0) return out;

    const int safeMarginX = std::clamp(marginX, 0, std::max(0, pageW / 4));
    const int safeMarginY = std::clamp(marginY, 0, std::max(0, pageH / 4));
    const int availW = std::max(1, pageW - safeMarginX * 2);
    const int availH = std::max(1, pageH - safeMarginY * 2);

    const double sx = static_cast<double>(availW) / static_cast<double>(imgW);
    const double sy = static_cast<double>(availH) / static_cast<double>(imgH);
    const double scale = std::min(sx, sy);

    out.width = std::max(1, static_cast<int>(std::round(static_cast<double>(imgW) * scale)));
    out.height = std::max(1, static_cast<int>(std::round(static_cast<double>(imgH) * scale)));
    out.x = safeMarginX + (availW - out.width) / 2;
    out.y = safeMarginY + (availH - out.height) / 2;
    return out;
}

PrintOutcome PrintService::printFrame(
    HWND owner,
    D2DContext& d2d,
    const FrameDocument& doc,
    const std::wstring& jobName) {
    if (!doc.image().isValid()) return PrintOutcome::Failed;

    Exporter exporter(d2d);
    const FrameBuffer rendered = exporter.renderFrame(doc);
    if (!rendered.isValid()) return PrintOutcome::Failed;

    // Pre-seed DEVMODE orientation suggestion matching image aspect ratio
    HGLOBAL hDevMode = GlobalAlloc(GHND, sizeof(DEVMODEW));
    if (hDevMode) {
        if (auto* dm = static_cast<DEVMODEW*>(GlobalLock(hDevMode))) {
            dm->dmSize = sizeof(DEVMODEW);
            dm->dmFields = DM_ORIENTATION;
            dm->dmOrientation = (rendered.width > rendered.height) ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
            GlobalUnlock(hDevMode);
        }
    }

    PRINTPAGERANGE pageRange{1, 1};
    PRINTDLGEXW pd{};
    pd.lStructSize = sizeof(pd);
    pd.hwndOwner = owner;
    pd.hDevMode = hDevMode;
    pd.Flags = PD_RETURNDC | PD_NOSELECTION | PD_NOCURRENTPAGE | PD_NOPAGENUMS | PD_USEDEVMODECOPIESANDCOLLATE;
    pd.nPageRanges = 1;
    pd.nMaxPageRanges = 1;
    pd.lpPageRanges = &pageRange;
    pd.nMinPage = 1;
    pd.nMaxPage = 1;
    pd.nCopies = 1;
    pd.nStartPage = START_PAGE_GENERAL;

    const HRESULT hr = PrintDlgExW(&pd);
    if (pd.hDevMode) GlobalFree(pd.hDevMode);
    if (pd.hDevNames) GlobalFree(pd.hDevNames);

    if (FAILED(hr) || pd.dwResultAction != PD_RESULT_PRINT || !pd.hDC) {
        if (pd.hDC) DeleteDC(pd.hDC);
        return (SUCCEEDED(hr) && pd.dwResultAction == PD_RESULT_CANCEL)
            ? PrintOutcome::Cancelled
            : PrintOutcome::Failed;
    }

    HDC hdc = pd.hDC;
    const int pageW = GetDeviceCaps(hdc, HORZRES);
    const int pageH = GetDeviceCaps(hdc, VERTRES);
    const int dpiX = std::max(72, GetDeviceCaps(hdc, LOGPIXELSX));
    const int dpiY = std::max(72, GetDeviceCaps(hdc, LOGPIXELSY));
    // Quarter-inch visual margin inside the printable area
    const PrintPlacement place = computeFitPlacement(
        rendered.width, rendered.height, pageW, pageH, dpiX / 4, dpiY / 4);
    if (!place.isValid()) {
        DeleteDC(hdc);
        return PrintOutcome::Failed;
    }

    // Composite premultiplied BGRA over pure white paper into a top-down 32-bit DIB
    const size_t totalPx = static_cast<size_t>(rendered.width) * static_cast<size_t>(rendered.height);
    std::vector<uint8_t> dibPixels(totalPx * 4u);
    for (size_t i = 0; i < totalPx; ++i) {
        const uint8_t* sp = rendered.pixels.data() + i * 4u;
        uint8_t* dp = dibPixels.data() + i * 4u;
        const uint8_t invA = static_cast<uint8_t>(255u - sp[3]);
        dp[0] = static_cast<uint8_t>(std::min<int>(255, sp[0] + invA));
        dp[1] = static_cast<uint8_t>(std::min<int>(255, sp[1] + invA));
        dp[2] = static_cast<uint8_t>(std::min<int>(255, sp[2] + invA));
        dp[3] = 255;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = rendered.width;
    bmi.bmiHeader.biHeight = -rendered.height; // Top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    DOCINFOW di{};
    di.cbSize = sizeof(di);
    di.lpszDocName = jobName.empty() ? L"FastSnip Image" : jobName.c_str();

    bool ok = false;
    if (StartDocW(hdc, &di) > 0) {
        if (StartPage(hdc) > 0) {
            SetStretchBltMode(hdc, HALFTONE);
            SetBrushOrgEx(hdc, 0, 0, nullptr);
            const int lines = StretchDIBits(
                hdc,
                place.x,
                place.y,
                place.width,
                place.height,
                0,
                0,
                rendered.width,
                rendered.height,
                dibPixels.data(),
                &bmi,
                DIB_RGB_COLORS,
                SRCCOPY);
            ok = (lines != GDI_ERROR && lines > 0);
            EndPage(hdc);
        }
        EndDoc(hdc);
    }

    DeleteDC(hdc);
    return ok ? PrintOutcome::Printed : PrintOutcome::Failed;
}

} // namespace fastsnip
