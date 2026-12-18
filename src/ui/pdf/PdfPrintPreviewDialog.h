#pragma once

#include "pdf/PdfDocument.h"
#include "pdf/PdfPrintService.h"
#include "render/D2DContext.h"
#include "render/PrintService.h"

#include <string>
#include <windows.h>

namespace fastsnip {

// Native Light/Dark/System-themed multi-page PDF Print Preview & Setup dialog.
// Preserves full vendor printer DEVMODEW settings via PrinterDevModeSession,
// renders a live Direct2D WYSIWYG page preview with page stepping, and prints
// directly to the printer HDC at full PDF vector resolution via PdfPrintService.
class PdfPrintPreviewDialog {
public:
    static PrintOutcome showAndPrint(
        HWND owner,
        D2DContext& d2d,
        const PdfDocument& doc,
        int currentPageIndex,
        int quarterTurns = 0,
        const std::wstring& jobName = L"FastSnip PDF");
};

} // namespace fastsnip
