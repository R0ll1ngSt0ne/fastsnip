#include "render/PrintService.h"

#include "render/Exporter.h"

#include <algorithm>
#include <cmath>
#include <commdlg.h>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <winspool.h>

namespace fastsnip {

namespace {

struct ScopedPrinterHandle {
    HANDLE handle = nullptr;
    ~ScopedPrinterHandle() {
        if (handle) ClosePrinter(handle);
    }
};

std::wstring trimWide(const wchar_t* raw, size_t maxLen) {
    if (!raw) return {};
    size_t len = wcsnlen(raw, maxLen);
    while (len > 0 && (raw[len - 1] == L' ' || raw[len - 1] == L'\t')) --len;
    return std::wstring(raw, len);
}

} // namespace

std::vector<std::wstring> PrinterDevModeSession::enumeratePrinters() {
    std::vector<std::wstring> names;
    DWORD needed = 0;
    DWORD count = 0;
    constexpr DWORD kFlags = PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS;
    EnumPrintersW(kFlags, nullptr, 2, nullptr, 0, &needed, &count);
    if (needed == 0) return names;

    std::vector<uint8_t> buf(needed, 0);
    if (!EnumPrintersW(kFlags, nullptr, 2, buf.data(), needed, &needed, &count)) {
        return names;
    }
    const auto* infos = reinterpret_cast<const PRINTER_INFO_2W*>(buf.data());
    names.reserve(count);
    for (DWORD i = 0; i < count; ++i) {
        if (infos[i].pPrinterName && infos[i].pPrinterName[0] != L'\0') {
            names.emplace_back(infos[i].pPrinterName);
        }
    }
    return names;
}

std::wstring PrinterDevModeSession::defaultPrinterName() {
    DWORD len = 0;
    GetDefaultPrinterW(nullptr, &len);
    if (len <= 1) return {};
    std::wstring name(len, L'\0');
    if (!GetDefaultPrinterW(name.data(), &len)) return {};
    if (!name.empty() && name.back() == L'\0') name.pop_back();
    return name;
}

std::wstring PrinterDevModeSession::paperSizeDisplayName(short dmPaperSize, const std::wstring& formName) {
    switch (dmPaperSize) {
        case DMPAPER_LETTER: return L"Letter";
        case DMPAPER_LEGAL: return L"Legal";
        case DMPAPER_TABLOID: return L"Tabloid";
        case DMPAPER_LEDGER: return L"Ledger";
        case DMPAPER_STATEMENT: return L"Statement";
        case DMPAPER_EXECUTIVE: return L"Executive";
        case DMPAPER_A3: return L"A3";
        case DMPAPER_A4: return L"A4";
        case DMPAPER_A5: return L"A5";
        case DMPAPER_B4: return L"B4";
        case DMPAPER_B5: return L"B5";
        case DMPAPER_ENV_10: return L"Envelope #10";
        default: break;
    }
    if (!formName.empty()) return formName;
    return L"Custom";
}

std::wstring PrinterDevModeSession::formatPaperLabel(const PrinterPaperMetrics& m) {
    const std::wstring baseName = paperSizeDisplayName(m.dmPaperSize, m.formName);
    const int pw = (m.physicalW > 0) ? m.physicalW : m.pageW;
    const int ph = (m.physicalH > 0) ? m.physicalH : m.pageH;
    if (pw <= 0 || ph <= 0 || m.dpiX <= 0 || m.dpiY <= 0) return baseName;

    const double wIn = static_cast<double>(pw) / static_cast<double>(m.dpiX);
    const double hIn = static_cast<double>(ph) / static_cast<double>(m.dpiY);
    std::wostringstream oss;
    oss << baseName << L" (" << std::fixed << std::setprecision(1) << wIn << L"\" × " << hIn << L"\")";
    return oss.str();
}

PrinterPaperMetrics PrinterDevModeSession::readMetricsFromDc(HDC hdc, const DEVMODEW* dm) {
    PrinterPaperMetrics m;
    if (!hdc) return m;
    m.pageW = GetDeviceCaps(hdc, HORZRES);
    m.pageH = GetDeviceCaps(hdc, VERTRES);
    m.physicalW = GetDeviceCaps(hdc, PHYSICALWIDTH);
    m.physicalH = GetDeviceCaps(hdc, PHYSICALHEIGHT);
    if (m.physicalW <= 0) m.physicalW = m.pageW;
    if (m.physicalH <= 0) m.physicalH = m.pageH;
    m.offsetX = GetDeviceCaps(hdc, PHYSICALOFFSETX);
    m.offsetY = GetDeviceCaps(hdc, PHYSICALOFFSETY);
    m.dpiX = std::max(72, GetDeviceCaps(hdc, LOGPIXELSX));
    m.dpiY = std::max(72, GetDeviceCaps(hdc, LOGPIXELSY));
    if (dm) {
        m.dmPaperSize = dm->dmPaperSize;
        m.dmOrientation = (dm->dmOrientation == DMORIENT_LANDSCAPE) ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
        m.dmCopies = std::clamp<short>(dm->dmCopies > 0 ? dm->dmCopies : 1, 1, 99);
        m.formName = trimWide(dm->dmFormName, CCHFORMNAME);
    } else {
        m.dmOrientation = (m.physicalW > m.physicalH) ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
    }
    // Borderless printers report printable extent >= physical sheet (or <= 2 px physical offset covering >= 99% sheet)
    const bool fillsFullSheet = (m.pageW >= m.physicalW - 4 && m.pageH >= m.physicalH - 4);
    const bool zeroOffsetFull = (m.offsetX <= 2 && m.offsetY <= 2 &&
                                 m.pageW >= m.physicalW - 16 && m.pageH >= m.physicalH - 16);
    m.isBorderless = fillsFullSheet || zeroOffsetFull;
    m.paperLabel = formatPaperLabel(m);
    return m;
}

const DEVMODEW* PrinterDevModeSession::devMode() const noexcept {
    if (devModeBuf_.size() < sizeof(DEVMODEW)) return nullptr;
    return reinterpret_cast<const DEVMODEW*>(devModeBuf_.data());
}

WORD PrinterDevModeSession::driverExtraBytes() const noexcept {
    const DEVMODEW* dm = devMode();
    return dm ? dm->dmDriverExtra : 0;
}

short PrinterDevModeSession::orientation() const noexcept {
    const DEVMODEW* dm = devMode();
    if (!dm) return DMORIENT_PORTRAIT;
    return (dm->dmOrientation == DMORIENT_LANDSCAPE) ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
}

short PrinterDevModeSession::copies() const noexcept {
    const DEVMODEW* dm = devMode();
    if (!dm || dm->dmCopies < 1) return 1;
    return std::clamp<short>(dm->dmCopies, 1, 99);
}

bool PrinterDevModeSession::loadForPrinter(const std::wstring& printerName) {
    printerName_.clear();
    devModeBuf_.clear();
    if (printerName.empty()) return false;

    std::wstring mutableName = printerName;
    ScopedPrinterHandle sp;
    if (!OpenPrinterW(mutableName.data(), &sp.handle, nullptr) || !sp.handle) {
        return false;
    }

    const LONG needed = DocumentPropertiesW(nullptr, sp.handle, mutableName.data(), nullptr, nullptr, 0);
    if (needed < static_cast<LONG>(sizeof(DEVMODEW))) {
        return false;
    }

    std::vector<uint8_t> buf(static_cast<size_t>(needed), 0);
    auto* dm = reinterpret_cast<DEVMODEW*>(buf.data());
    if (DocumentPropertiesW(nullptr, sp.handle, mutableName.data(), dm, nullptr, DM_OUT_BUFFER) != IDOK) {
        return false;
    }

    printerName_ = printerName;
    devModeBuf_ = std::move(buf);
    return true;
}

bool PrinterDevModeSession::validateWithDriver() {
    if (printerName_.empty() || devModeBuf_.size() < sizeof(DEVMODEW)) return false;

    std::wstring mutableName = printerName_;
    ScopedPrinterHandle sp;
    if (!OpenPrinterW(mutableName.data(), &sp.handle, nullptr) || !sp.handle) {
        return false;
    }

    auto* dm = reinterpret_cast<DEVMODEW*>(devModeBuf_.data());
    return DocumentPropertiesW(
               nullptr,
               sp.handle,
               mutableName.data(),
               dm,
               dm,
               DM_IN_BUFFER | DM_OUT_BUFFER) == IDOK;
}

bool PrinterDevModeSession::applyOrientation(short dmOrientation) {
    if (devModeBuf_.size() < sizeof(DEVMODEW)) return false;
    const short orient = (dmOrientation == DMORIENT_LANDSCAPE) ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
    auto* dm = reinterpret_cast<DEVMODEW*>(devModeBuf_.data());
    dm->dmFields |= DM_ORIENTATION;
    dm->dmOrientation = orient;
    return validateWithDriver();
}

bool PrinterDevModeSession::applyCopies(short copies) {
    if (devModeBuf_.size() < sizeof(DEVMODEW)) return false;
    const short clamped = std::clamp<short>(copies, 1, 99);
    auto* dm = reinterpret_cast<DEVMODEW*>(devModeBuf_.data());
    dm->dmFields |= DM_COPIES;
    dm->dmCopies = clamped;
    return validateWithDriver();
}

bool PrinterDevModeSession::openDriverPreferencesDialog(HWND owner) {
    if (printerName_.empty() || devModeBuf_.size() < sizeof(DEVMODEW)) return false;

    std::wstring mutableName = printerName_;
    ScopedPrinterHandle sp;
    if (!OpenPrinterW(mutableName.data(), &sp.handle, nullptr) || !sp.handle) {
        return false;
    }

    const LONG needed = DocumentPropertiesW(owner, sp.handle, mutableName.data(), nullptr, nullptr, 0);
    if (needed < static_cast<LONG>(sizeof(DEVMODEW))) {
        return false;
    }

    std::vector<uint8_t> outBuf(static_cast<size_t>(std::max<size_t>(static_cast<size_t>(needed), devModeBuf_.size())), 0);
    std::memcpy(outBuf.data(), devModeBuf_.data(), devModeBuf_.size());
    auto* inDm = reinterpret_cast<DEVMODEW*>(devModeBuf_.data());
    auto* outDm = reinterpret_cast<DEVMODEW*>(outBuf.data());
    const LONG res = DocumentPropertiesW(
        owner,
        sp.handle,
        mutableName.data(),
        outDm,
        inDm,
        DM_IN_PROMPT | DM_IN_BUFFER | DM_OUT_BUFFER);
    if (res != IDOK) {
        return false;
    }

    devModeBuf_ = std::move(outBuf);
    return true;
}

PrinterPaperMetrics PrinterDevModeSession::queryPaperMetrics() const {
    if (!isValid()) return {};
    HDC ic = CreateICW(L"WINSPOOL", printerName_.c_str(), nullptr, devMode());
    if (!ic) return {};
    const PrinterPaperMetrics m = readMetricsFromDc(ic, devMode());
    DeleteDC(ic);
    return m;
}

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
    out.srcX = 0;
    out.srcY = 0;
    out.srcWidth = imgW;
    out.srcHeight = imgH;
    return out;
}

PrintPlacement PrintService::computePlacement(
    int imgW,
    int imgH,
    float imgDpiX,
    float imgDpiY,
    const PrinterPaperMetrics& paper,
    const PrintJobSettings& settings) noexcept {
    PrintPlacement out;
    if (imgW <= 0 || imgH <= 0 || !paper.isValid()) return out;

    const double marginIn = std::clamp(static_cast<double>(settings.extraMarginInches), 0.0, 3.0);
    const int marginX = std::clamp(
        static_cast<int>(std::round(marginIn * static_cast<double>(paper.dpiX))),
        0,
        std::max(0, paper.pageW / 3));
    const int marginY = std::clamp(
        static_cast<int>(std::round(marginIn * static_cast<double>(paper.dpiY))),
        0,
        std::max(0, paper.pageH / 3));

    const int availW = std::max(1, paper.pageW - marginX * 2);
    const int availH = std::max(1, paper.pageH - marginY * 2);

    const double centerX = (settings.centerOnPhysicalPaper && paper.physicalW > 0)
        ? (static_cast<double>(paper.physicalW) * 0.5 - static_cast<double>(paper.offsetX))
        : (static_cast<double>(paper.pageW) * 0.5);
    const double centerY = (settings.centerOnPhysicalPaper && paper.physicalH > 0)
        ? (static_cast<double>(paper.physicalH) * 0.5 - static_cast<double>(paper.offsetY))
        : (static_cast<double>(paper.pageH) * 0.5);

    auto placeCentered = [&](int dstW, int dstH) {
        const int maxLeft = std::max(marginX, paper.pageW - marginX - dstW);
        const int maxTop = std::max(marginY, paper.pageH - marginY - dstH);
        out.width = dstW;
        out.height = dstH;
        out.x = std::clamp(static_cast<int>(std::round(centerX - static_cast<double>(dstW) * 0.5)), marginX, maxLeft);
        out.y = std::clamp(static_cast<int>(std::round(centerY - static_cast<double>(dstH) * 0.5)), marginY, maxTop);
    };

    if (settings.scaleMode == PrintScaleMode::FitToPage) {
        const double sx = static_cast<double>(availW) / static_cast<double>(imgW);
        const double sy = static_cast<double>(availH) / static_cast<double>(imgH);
        const double scale = std::min(sx, sy);
        const int dstW = std::clamp(static_cast<int>(std::round(static_cast<double>(imgW) * scale)), 1, availW);
        const int dstH = std::clamp(static_cast<int>(std::round(static_cast<double>(imgH) * scale)), 1, availH);
        placeCentered(dstW, dstH);
        out.srcX = 0;
        out.srcY = 0;
        out.srcWidth = imgW;
        out.srcHeight = imgH;
        return out;
    }

    if (settings.scaleMode == PrintScaleMode::FillPage) {
        const double sx = static_cast<double>(availW) / static_cast<double>(imgW);
        const double sy = static_cast<double>(availH) / static_cast<double>(imgH);
        const double scale = std::max(sx, sy);
        out.x = marginX;
        out.y = marginY;
        out.width = availW;
        out.height = availH;
        out.srcWidth = std::clamp(static_cast<int>(std::round(static_cast<double>(availW) / scale)), 1, imgW);
        out.srcHeight = std::clamp(static_cast<int>(std::round(static_cast<double>(availH) / scale)), 1, imgH);
        out.srcX = std::max(0, (imgW - out.srcWidth) / 2);
        out.srcY = std::max(0, (imgH - out.srcHeight) / 2);
        return out;
    }

    if (settings.scaleMode == PrintScaleMode::CustomScale) {
        const double sx = static_cast<double>(availW) / static_cast<double>(imgW);
        const double sy = static_cast<double>(availH) / static_cast<double>(imgH);
        const double pct = std::clamp(static_cast<double>(settings.customScalePercent), 10.0, 200.0) / 100.0;
        const double scale = std::min(sx, sy) * pct;
        const double fullW = static_cast<double>(imgW) * scale;
        const double fullH = static_cast<double>(imgH) * scale;
        const int dstW = std::clamp(static_cast<int>(std::round(std::min<double>(fullW, availW))), 1, availW);
        const int dstH = std::clamp(static_cast<int>(std::round(std::min<double>(fullH, availH))), 1, availH);
        placeCentered(dstW, dstH);
        out.srcWidth = (fullW > static_cast<double>(availW))
            ? std::clamp(static_cast<int>(std::round(static_cast<double>(dstW) / scale)), 1, imgW)
            : imgW;
        out.srcHeight = (fullH > static_cast<double>(availH))
            ? std::clamp(static_cast<int>(std::round(static_cast<double>(dstH) / scale)), 1, imgH)
            : imgH;
        out.srcX = std::max(0, (imgW - out.srcWidth) / 2);
        out.srcY = std::max(0, (imgH - out.srcHeight) / 2);
        return out;
    }

    // ActualSize: scale by ratio of printer DPI to image physical DPI, center, and cleanly crop if oversized.
    const double srcDpiX = (imgDpiX >= 10.0f && imgDpiX <= 4800.0f) ? static_cast<double>(imgDpiX) : 96.0;
    const double srcDpiY = (imgDpiY >= 10.0f && imgDpiY <= 4800.0f) ? static_cast<double>(imgDpiY) : 96.0;
    const double scaleX = static_cast<double>(paper.dpiX) / srcDpiX;
    const double scaleY = static_cast<double>(paper.dpiY) / srcDpiY;
    const double fullW = static_cast<double>(imgW) * scaleX;
    const double fullH = static_cast<double>(imgH) * scaleY;

    const int dstW = std::clamp(static_cast<int>(std::round(std::min<double>(fullW, availW))), 1, availW);
    const int dstH = std::clamp(static_cast<int>(std::round(std::min<double>(fullH, availH))), 1, availH);
    placeCentered(dstW, dstH);

    out.srcWidth = (fullW > static_cast<double>(availW))
        ? std::clamp(static_cast<int>(std::round(static_cast<double>(dstW) / scaleX)), 1, imgW)
        : imgW;
    out.srcHeight = (fullH > static_cast<double>(availH))
        ? std::clamp(static_cast<int>(std::round(static_cast<double>(dstH) / scaleY)), 1, imgH)
        : imgH;
    out.srcX = std::max(0, (imgW - out.srcWidth) / 2);
    out.srcY = std::max(0, (imgH - out.srcHeight) / 2);
    return out;
}

PrintOutcome PrintService::printWithSession(
    const PrinterDevModeSession& session,
    const FrameBuffer& rendered,
    float imgDpiX,
    float imgDpiY,
    const PrintJobSettings& settings,
    const std::wstring& jobName) {
    if (!session.isValid() || !rendered.isValid()) return PrintOutcome::Failed;

    // Create the printer DC directly from the FULL unmodified driver DEVMODEW (preserving all dmDriverExtra!)
    HDC hdc = CreateDCW(L"WINSPOOL", session.printerName().c_str(), nullptr, session.devMode());
    if (!hdc) return PrintOutcome::Failed;

    const PrinterPaperMetrics paper = PrinterDevModeSession::readMetricsFromDc(hdc, session.devMode());
    const PrintPlacement place = computePlacement(
        rendered.width, rendered.height, imgDpiX, imgDpiY, paper, settings);
    if (!place.isValid()) {
        DeleteDC(hdc);
        return PrintOutcome::Failed;
    }

    // Extract the exact [srcX..srcX+srcWidth) x [srcY..srcY+srcHeight) sub-region composited over pure
    // white paper into a tight top-down 32-bit DIB so StretchDIBits always uses xSrc=0, ySrc=0 (immune
    // to top-down/bottom-up ySrc coordinate quirks across printer drivers).
    const int subW = place.srcWidth;
    const int subH = place.srcHeight;
    std::vector<uint8_t> dibPixels(static_cast<size_t>(subW) * static_cast<size_t>(subH) * 4u);
    for (int row = 0; row < subH; ++row) {
        const int sy = std::clamp(place.srcY + row, 0, rendered.height - 1);
        const uint8_t* srcRow = rendered.pixels.data() + static_cast<size_t>(sy) * rendered.stride;
        uint8_t* dstRow = dibPixels.data() + static_cast<size_t>(row) * static_cast<size_t>(subW) * 4u;
        for (int col = 0; col < subW; ++col) {
            const int sx = std::clamp(place.srcX + col, 0, rendered.width - 1);
            const uint8_t* sp = srcRow + static_cast<size_t>(sx) * 4u;
            uint8_t* dp = dstRow + static_cast<size_t>(col) * 4u;
            const uint8_t invA = static_cast<uint8_t>(255u - sp[3]);
            dp[0] = static_cast<uint8_t>(std::min<int>(255, sp[0] + invA));
            dp[1] = static_cast<uint8_t>(std::min<int>(255, sp[1] + invA));
            dp[2] = static_cast<uint8_t>(std::min<int>(255, sp[2] + invA));
            dp[3] = 255;
        }
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = subW;
    bmi.bmiHeader.biHeight = -subH; // Top-down 32-bit DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    DOCINFOW di{};
    di.cbSize = sizeof(di);
    di.lpszDocName = jobName.empty() ? L"FastSnip Image" : jobName.c_str();

    // If the driver's DEVMODE already carries copies > 1, render 1 page; otherwise loop requested copies.
    const int reqCopies = std::clamp(settings.copies, 1, 99);
    const int driverCopies = std::max<int>(1, session.copies());
    const int pagePasses = (driverCopies >= reqCopies) ? 1 : reqCopies;

    bool ok = false;
    if (StartDocW(hdc, &di) > 0) {
        ok = true;
        for (int pass = 0; pass < pagePasses && ok; ++pass) {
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
                    subW,
                    subH,
                    dibPixels.data(),
                    &bmi,
                    DIB_RGB_COLORS,
                    SRCCOPY);
                if (lines == GDI_ERROR || lines <= 0) ok = false;
                if (EndPage(hdc) <= 0) ok = false;
            } else {
                ok = false;
            }
        }
        EndDoc(hdc);
    }

    DeleteDC(hdc);
    return ok ? PrintOutcome::Printed : PrintOutcome::Failed;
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

    // Fallback path when called without PrintPreviewDialog: NEVER pass a bare stub DEVMODEW!
    // Let PrintDlgExW allocate and manage the real full-size driver DEVMODE natively (pd.hDevMode = nullptr),
    // then create the printer DC directly from the returned full DEVMODEW + DEVNAMES.
    PRINTPAGERANGE pageRange{1, 1};
    PRINTDLGEXW pd{};
    pd.lStructSize = sizeof(pd);
    pd.hwndOwner = owner;
    pd.Flags = PD_NOSELECTION | PD_NOCURRENTPAGE | PD_NOPAGENUMS | PD_USEDEVMODECOPIESANDCOLLATE;
    pd.nPageRanges = 1;
    pd.nMaxPageRanges = 1;
    pd.lpPageRanges = &pageRange;
    pd.nMinPage = 1;
    pd.nMaxPage = 1;
    pd.nCopies = 1;
    pd.nStartPage = START_PAGE_GENERAL;

    const HRESULT hr = PrintDlgExW(&pd);
    if (FAILED(hr) || pd.dwResultAction != PD_RESULT_PRINT || !pd.hDevNames || !pd.hDevMode) {
        if (pd.hDevMode) GlobalFree(pd.hDevMode);
        if (pd.hDevNames) GlobalFree(pd.hDevNames);
        if (pd.hDC) DeleteDC(pd.hDC);
        return (SUCCEEDED(hr) && pd.dwResultAction == PD_RESULT_CANCEL)
            ? PrintOutcome::Cancelled
            : PrintOutcome::Failed;
    }

    std::wstring driverName, deviceName;
    if (const auto* dn = static_cast<const DEVNAMES*>(GlobalLock(pd.hDevNames))) {
        driverName = reinterpret_cast<const wchar_t*>(dn) + dn->wDriverOffset;
        deviceName = reinterpret_cast<const wchar_t*>(dn) + dn->wDeviceOffset;
        GlobalUnlock(pd.hDevNames);
    }
    const auto* dm = static_cast<const DEVMODEW*>(GlobalLock(pd.hDevMode));
    HDC hdc = (dm && !deviceName.empty())
        ? CreateDCW(driverName.empty() ? L"WINSPOOL" : driverName.c_str(), deviceName.c_str(), nullptr, dm)
        : nullptr;
    const PrinterPaperMetrics paper = hdc ? PrinterDevModeSession::readMetricsFromDc(hdc, dm) : PrinterPaperMetrics{};
    if (dm) GlobalUnlock(pd.hDevMode);
    GlobalFree(pd.hDevMode);
    GlobalFree(pd.hDevNames);
    if (pd.hDC) DeleteDC(pd.hDC);
    if (!hdc || !paper.isValid()) {
        if (hdc) DeleteDC(hdc);
        return PrintOutcome::Failed;
    }

    PrintJobSettings settings;
    settings.scaleMode = PrintScaleMode::FitToPage;
    settings.extraMarginInches = 0.0f;
    const PrintPlacement place = computePlacement(
        rendered.width, rendered.height, 96.0f, 96.0f, paper, settings);
    if (!place.isValid()) {
        DeleteDC(hdc);
        return PrintOutcome::Failed;
    }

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
    bmi.bmiHeader.biHeight = -rendered.height;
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
                hdc, place.x, place.y, place.width, place.height,
                0, 0, rendered.width, rendered.height,
                dibPixels.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
            ok = (lines != GDI_ERROR && lines > 0);
            EndPage(hdc);
        }
        EndDoc(hdc);
    }
    DeleteDC(hdc);
    return ok ? PrintOutcome::Printed : PrintOutcome::Failed;
}

} // namespace fastsnip
