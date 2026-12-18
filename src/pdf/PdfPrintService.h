#pragma once

#include "pdf/PdfDocument.h"
#include "render/PrintService.h"

#include <string>
#include <vector>

namespace fastsnip {

enum class PdfPrintRangeMode : int {
    AllPages = 0,
    CurrentPage = 1,
    CustomRange = 2,
};

struct PdfPrintJobSettings {
    PdfPrintRangeMode rangeMode = PdfPrintRangeMode::AllPages;
    std::wstring customRangeText; // e.g. L"1-3, 5, 8-10"
    PrintScaleMode scaleMode = PrintScaleMode::FitToPage;
    float extraMarginInches = 0.0f;
    float customScalePercent = 100.0f;
    int copies = 1;
    int quarterTurns = 0; // Additional user view rotation
    bool autoOrientPerPage = true;
    bool centerOnPhysicalPaper = true;
};

// Native multi-page PDF printing engine built on FastSnip's PrinterDevModeSession
// (preserving 100% of vendor dmDriverExtra preferences) + PDFium vector HDC rendering.
class PdfPrintService {
public:
    // Parses 1-based user page ranges ("1-3, 5, 10-8") into sorted, deduplicated 0-based page indices.
    // Returns empty vector if the expression is invalid or selects no valid pages.
    static std::vector<int> parsePageRange(const std::wstring& expr, int totalPages);

    // Resolves the concrete list of 0-based pages to print for `settings`.
    static std::vector<int> resolvePagesToPrint(
        const PdfPrintJobSettings& settings,
        int currentPageIndex,
        int totalPages);

    // Prints all resolved pages directly to the printer using the full-size DEVMODEW in `session`.
    static PrintOutcome printDocumentWithSession(
        const PrinterDevModeSession& session,
        const PdfDocument& doc,
        const PdfPrintJobSettings& settings,
        int currentPageIndex,
        const std::wstring& jobName = L"FastSnip PDF");
};

} // namespace fastsnip
