#pragma once

#include "pdf/PdfDocument.h"

#include <optional>
#include <string>
#include <windows.h>

namespace fastsnip {

// Light/Dark/System-themed native Win32 modal dialogs for PdfReaderWindow:
//   - Open PDF file picker
//   - Encrypted PDF password prompt
//   - Go to Page (Ctrl+G) prompt
//   - Document Properties / Metadata viewer (Alt+Enter)
class PdfDialogs {
public:
    static std::optional<std::wstring> pickOpenPdfPath(HWND owner);

    static std::optional<std::string> promptPassword(
        HWND owner,
        const std::wstring& fileName,
        bool incorrectPreviousAttempt = false);

    static std::optional<int> promptGoToPage(
        HWND owner,
        int currentPage1Based,
        int totalPages);

    static void showDocumentInfo(
        HWND owner,
        const PdfDocument& doc,
        int currentPageIndex);
};

} // namespace fastsnip
