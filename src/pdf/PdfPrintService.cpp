#include "pdf/PdfPrintService.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <set>

namespace fastsnip {

namespace {

bool parsePositiveInt(const std::wstring& s, int& out) noexcept {
    if (s.empty()) return false;
    long long val = 0;
    for (wchar_t ch : s) {
        if (ch < L'0' || ch > L'9') return false;
        val = val * 10 + (ch - L'0');
        if (val > 1000000) return false;
    }
    if (val <= 0) return false;
    out = static_cast<int>(val);
    return true;
}

std::wstring trimSpaces(std::wstring s) {
    size_t a = 0;
    while (a < s.size() && std::iswspace(s[a])) ++a;
    size_t b = s.size();
    while (b > a && std::iswspace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

} // namespace

std::vector<int> PdfPrintService::parsePageRange(const std::wstring& expr, int totalPages) {
    std::vector<int> out;
    if (totalPages <= 0) return out;

    const std::wstring trimmed = trimSpaces(expr);
    if (trimmed.empty()) return out;

    std::set<int> selected;
    size_t pos = 0;
    while (pos <= trimmed.size()) {
        size_t comma = trimmed.find(L',', pos);
        if (comma == std::wstring::npos) comma = trimmed.size();
        const std::wstring token = trimSpaces(trimmed.substr(pos, comma - pos));
        if (!token.empty()) {
            const size_t dash = token.find(L'-');
            if (dash == std::wstring::npos) {
                int page1 = 0;
                if (!parsePositiveInt(token, page1)) return {};
                if (page1 >= 1 && page1 <= totalPages) {
                    selected.insert(page1 - 1);
                }
            } else {
                const std::wstring lhs = trimSpaces(token.substr(0, dash));
                const std::wstring rhs = trimSpaces(token.substr(dash + 1));
                int a = 1;
                int b = totalPages;
                if (!lhs.empty() && !parsePositiveInt(lhs, a)) return {};
                if (!rhs.empty() && !parsePositiveInt(rhs, b)) return {};
                if (lhs.empty() && rhs.empty()) return {};
                if (a > b) std::swap(a, b);
                const int lo = std::clamp(a, 1, totalPages);
                const int hi = std::clamp(b, 1, totalPages);
                for (int p = lo; p <= hi; ++p) {
                    selected.insert(p - 1);
                }
            }
        }
        if (comma == trimmed.size()) break;
        pos = comma + 1;
    }

    out.assign(selected.begin(), selected.end());
    return out;
}

std::vector<int> PdfPrintService::resolvePagesToPrint(
    const PdfPrintJobSettings& settings,
    int currentPageIndex,
    int totalPages) {
    std::vector<int> pages;
    if (totalPages <= 0) return pages;

    switch (settings.rangeMode) {
        case PdfPrintRangeMode::AllPages:
            pages.reserve(static_cast<size_t>(totalPages));
            for (int i = 0; i < totalPages; ++i) pages.push_back(i);
            break;
        case PdfPrintRangeMode::CurrentPage:
            pages.push_back(std::clamp(currentPageIndex, 0, totalPages - 1));
            break;
        case PdfPrintRangeMode::CustomRange:
            pages = parsePageRange(settings.customRangeText, totalPages);
            break;
    }
    return pages;
}

PrintOutcome PdfPrintService::printDocumentWithSession(
    const PrinterDevModeSession& session,
    const PdfDocument& doc,
    const PdfPrintJobSettings& settings,
    int currentPageIndex,
    const std::wstring& jobName) {
    if (!session.isValid() || !doc.isOpen()) return PrintOutcome::Failed;

    const std::vector<int> pages = resolvePagesToPrint(settings, currentPageIndex, doc.pageCount());
    if (pages.empty()) return PrintOutcome::Failed;

    // Make a mutable copy of the full driver DEVMODEW so we can update copies or per-page orientation safely.
    PrinterDevModeSession working = session;
    working.applyCopies(static_cast<short>(std::clamp(settings.copies, 1, 99)));

    HDC hdc = CreateDCW(L"WINSPOOL", working.printerName().c_str(), nullptr, working.devMode());
    if (!hdc) return PrintOutcome::Failed;

    DOCINFOW di{};
    di.cbSize = sizeof(di);
    di.lpszDocName = jobName.empty() ? L"FastSnip PDF" : jobName.c_str();

    if (StartDocW(hdc, &di) <= 0) {
        DeleteDC(hdc);
        return PrintOutcome::Failed;
    }

    bool allOk = true;
    const PrinterPaperMetrics paper = PrinterDevModeSession::readMetricsFromDc(hdc, working.devMode());

    PrintJobSettings imgSettings{};
    imgSettings.scaleMode = settings.scaleMode;
    imgSettings.extraMarginInches = settings.extraMarginInches;
    imgSettings.customScalePercent = settings.customScalePercent;
    imgSettings.copies = settings.copies;
    imgSettings.centerOnPhysicalPaper = settings.centerOnPhysicalPaper;

    for (int pageIdx : pages) {
        const PdfPageMetrics pm = doc.pageMetrics(pageIdx);
        int rot = ((settings.quarterTurns % 4) + 4) % 4;
        float wPts = (rot == 1 || rot == 3) ? pm.heightPts : pm.widthPts;
        float hPts = (rot == 1 || rot == 3) ? pm.widthPts : pm.heightPts;

        // If auto-orient is enabled and the page's aspect disagrees with the paper's orientation,
        // rotate the rendered page 90 degrees clockwise so landscape pages fill portrait sheets cleanly.
        if (settings.autoOrientPerPage) {
            const bool pageIsLandscape = wPts > hPts * 1.02f;
            const bool paperIsLandscape = paper.isLandscape();
            if (pageIsLandscape != paperIsLandscape) {
                rot = (rot + 1) % 4;
                std::swap(wPts, hPts);
            }
        }

        // Compute exact placement treating PDF points as 72 DPI physical dimensions.
        const int pseudoW = std::max(1, static_cast<int>(std::lround(wPts * 4.0f)));
        const int pseudoH = std::max(1, static_cast<int>(std::lround(hPts * 4.0f)));
        const PrintPlacement place = PrintService::computePlacement(
            pseudoW,
            pseudoH,
            288.0f, // 72 pt/in * 4 = 288 DPI
            288.0f,
            paper,
            imgSettings);
        if (!place.isValid()) {
            allOk = false;
            break;
        }

        if (StartPage(hdc) <= 0) {
            allOk = false;
            break;
        }

        // Clip cleanly to the printable area if ActualSize or CustomScale extends past margins.
        const int savedDc = SaveDC(hdc);
        IntersectClipRect(hdc, 0, 0, paper.pageW, paper.pageH);

        // Map cropped source sub-rectangle into full destination geometry for FPDF_RenderPage.
        const double scaleX = static_cast<double>(place.width) / static_cast<double>(place.srcWidth);
        const double scaleY = static_cast<double>(place.height) / static_cast<double>(place.srcHeight);
        const int fullDestW = std::max(1, static_cast<int>(std::lround(static_cast<double>(pseudoW) * scaleX)));
        const int fullDestH = std::max(1, static_cast<int>(std::lround(static_cast<double>(pseudoH) * scaleY)));
        const int destX = place.x - static_cast<int>(std::lround(static_cast<double>(place.srcX) * scaleX));
        const int destY = place.y - static_cast<int>(std::lround(static_cast<double>(place.srcY) * scaleY));

        const bool rendered = doc.renderPageToPrinterDc(hdc, pageIdx, destX, destY, fullDestW, fullDestH, rot);
        if (savedDc > 0) RestoreDC(hdc, savedDc);

        if (!rendered || EndPage(hdc) <= 0) {
            allOk = false;
            break;
        }
    }

    if (allOk) {
        if (EndDoc(hdc) <= 0) allOk = false;
    } else {
        AbortDoc(hdc);
    }
    DeleteDC(hdc);
    return allOk ? PrintOutcome::Printed : PrintOutcome::Failed;
}

} // namespace fastsnip
