#pragma once

#include "model/FrameDocument.h"
#include "render/D2DContext.h"

#include <cstdint>
#include <string>
#include <vector>
#include <windows.h>

namespace fastsnip {

enum class PrintScaleMode {
    FitToPage = 0,    // Full printable area (0" extra margin by default), preserve aspect ratio
    FillPage = 1,     // Scale to fill printable area edge-to-edge, center-cropped
    ActualSize = 2,   // Print at image's physical DPI, centered and cleanly clipped
    CustomScale = 3,  // Explicit percentage of Fit-to-Page size (10% - 200%), centered & clipped
};

struct PrintPlacement {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int srcX = 0;
    int srcY = 0;
    int srcWidth = 0;
    int srcHeight = 0;

    bool isValid() const noexcept {
        return width > 0 && height > 0 && srcWidth > 0 && srcHeight > 0;
    }
};

struct PrinterPaperMetrics {
    int pageW = 0;       // HORZRES (printable width in device px)
    int pageH = 0;       // VERTRES (printable height in device px)
    int physicalW = 0;   // PHYSICALWIDTH (full paper width in device px)
    int physicalH = 0;   // PHYSICALHEIGHT (full paper height in device px)
    int offsetX = 0;     // PHYSICALOFFSETX (left unprintable margin in device px)
    int offsetY = 0;     // PHYSICALOFFSETY (top unprintable margin in device px)
    int dpiX = 300;      // LOGPIXELSX
    int dpiY = 300;      // LOGPIXELSY
    short dmPaperSize = 0;
    short dmOrientation = DMORIENT_PORTRAIT;
    short dmCopies = 1;
    bool isBorderless = false;
    std::wstring formName;
    std::wstring paperLabel; // e.g. L"Letter (8.5\" × 11.0\")"

    bool isValid() const noexcept { return pageW > 0 && pageH > 0 && dpiX > 0 && dpiY > 0; }
    bool isLandscape() const noexcept { return physicalW > physicalH; }
};

struct PrintJobSettings {
    PrintScaleMode scaleMode = PrintScaleMode::FitToPage;
    float extraMarginInches = 0.0f; // Added inside printable area; 0.0" default avoids double-margins
    float customScalePercent = 100.0f; // Used when scaleMode == CustomScale (10% - 200% of fit size)
    int copies = 1;
    bool centerOnPhysicalPaper = true;
};

enum class PrintOutcome {
    Printed,
    Cancelled,
    Failed,
};

// RAII session owning a printer's REAL full-size driver DEVMODEW (sizeof(DEVMODEW) + dmDriverExtra).
// Preserves 100% of vendor-private settings (Canon Borderless/Media/Preview, Brother/HP/Epson extras)
// without ever truncating dmDriverExtra or passing bare stub DEVMODEWs through PrintDlgExW.
class PrinterDevModeSession {
public:
    static std::vector<std::wstring> enumeratePrinters();
    static std::wstring defaultPrinterName();
    static std::wstring paperSizeDisplayName(short dmPaperSize, const std::wstring& formName);
    static std::wstring formatPaperLabel(const PrinterPaperMetrics& m);
    static PrinterPaperMetrics readMetricsFromDc(HDC hdc, const DEVMODEW* dm);

    bool loadForPrinter(const std::wstring& printerName);
    bool applyOrientation(short dmOrientation);
    bool applyCopies(short copies);
    bool openDriverPreferencesDialog(HWND owner);

    PrinterPaperMetrics queryPaperMetrics() const;

    bool isValid() const noexcept { return !printerName_.empty() && devMode() != nullptr; }
    const std::wstring& printerName() const noexcept { return printerName_; }
    const DEVMODEW* devMode() const noexcept;
    size_t devModeByteSize() const noexcept { return devModeBuf_.size(); }
    WORD driverExtraBytes() const noexcept;
    short orientation() const noexcept;
    short copies() const noexcept;

private:
    bool validateWithDriver();

    std::wstring printerName_;
    std::vector<uint8_t> devModeBuf_;
};

// Native Win32 GDI printing engine for full composited FastSnip frames
// (non-destructive transforms + vector annotations + Clone Stamp + torn borders).
class PrintService {
public:
    // Legacy pure helper: fits (imgW x imgH) inside (pageW x pageH) with explicit pixel margins.
    static PrintPlacement computeFitPlacement(
        int imgW,
        int imgH,
        int pageW,
        int pageH,
        int marginX,
        int marginY) noexcept;

    // Full print layout helper supporting FitToPage, FillPage (center crop), ActualSize (DPI),
    // physical-paper centering, borderless sheets, and optional extra margins in inches.
    static PrintPlacement computePlacement(
        int imgW,
        int imgH,
        float imgDpiX,
        float imgDpiY,
        const PrinterPaperMetrics& paper,
        const PrintJobSettings& settings) noexcept;

    // Prints an already-rendered FrameBuffer directly to the printer using the exact full-size
    // DEVMODEW held by `session` (zero PrintDlgExW stub corruption, zero dmDriverExtra loss).
    static PrintOutcome printWithSession(
        const PrinterDevModeSession& session,
        const FrameBuffer& rendered,
        float imgDpiX,
        float imgDpiY,
        const PrintJobSettings& settings,
        const std::wstring& jobName = L"FastSnip Image");

    // Convenience fallback using default printer session + PrintDlgExW without stub DEVMODE corruption.
    static PrintOutcome printFrame(
        HWND owner,
        D2DContext& d2d,
        const FrameDocument& doc,
        const std::wstring& jobName = L"FastSnip Image");
};

} // namespace fastsnip
