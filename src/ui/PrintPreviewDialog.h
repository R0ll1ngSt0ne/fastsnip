#pragma once

#include "model/FrameDocument.h"
#include "render/D2DContext.h"
#include "render/PrintService.h"

#include <d2d1.h>
#include <string>
#include <windows.h>

namespace fastsnip {

// Native Light/Dark/System-themed Print Preview & Setup dialog (Adobe-style WYSIWYG preview).
// Owns a real full-size PrinterDevModeSession (preserving 100% of vendor dmDriverExtra bytes
// such as Canon Borderless/Photo Paper/Preview settings), displays the exact live paper aspect
// & image placement before printing, and prints directly via CreateDCW(printerName, fullDevMode).
class PrintPreviewDialog {
public:
    // Opens the modal Print Preview dialog and prints the composited frame if confirmed.
    static PrintOutcome showAndPrint(
        HWND owner,
        D2DContext& d2d,
        const FrameDocument& doc,
        float imgDpiX = 96.0f,
        float imgDpiY = 96.0f,
        const std::wstring& jobName = L"FastSnip Image");

    // Pure Direct2D preview renderer (used live in the dialog and verified in Light/Dark unit tests).
    static void renderPreview(
        D2DContext& d2d,
        ID2D1RenderTarget* rt,
        ID2D1Bitmap* imageBmp,
        D2D1_RECT_F bounds,
        int imgW,
        int imgH,
        float imgDpiX,
        float imgDpiY,
        const PrinterPaperMetrics& paper,
        const PrintJobSettings& settings);
};

} // namespace fastsnip
