#pragma once

#include "pdf/PdfDocument.h"

#include <optional>
#include <string>
#include <utility>

namespace fastsnip {

// Manages single-page and cross-page PDF text selection (anchor/focus tracking,
// word/line selection, normalized per-page character ranges, and clipboard text extraction).
class PdfTextSelection {
public:
    void clear() noexcept;

    void beginDrag(int pageIndex, int charIndex) noexcept;
    void updateDrag(int pageIndex, int charIndex) noexcept;
    void endDrag() noexcept { dragging_ = false; }

    void selectRange(int pageIndex, int startChar, int endCharInclusive) noexcept;
    void selectAllOnPage(int pageIndex, int charCount) noexcept;

    bool hasSelection() const noexcept { return active_; }
    bool isDragging() const noexcept { return dragging_; }

    // Returns inclusive [startChar, endChar] selected on `pageIndex`, or nullopt if unselected.
    std::optional<std::pair<int, int>> rangeForPage(int pageIndex, int pageCharCount) const noexcept;

    // Extracts the full selected text across all spanned pages (CRLF normalized for Windows clipboard).
    std::wstring extractText(const PdfDocument& doc) const;

    int startPage() const noexcept;
    int endPage() const noexcept;

private:
    bool active_ = false;
    bool dragging_ = false;
    int anchorPage_ = -1;
    int anchorChar_ = -1;
    int focusPage_ = -1;
    int focusChar_ = -1;
};

} // namespace fastsnip
