#include "pdf/PdfTextSelection.h"

#include <algorithm>

namespace fastsnip {

void PdfTextSelection::clear() noexcept {
    active_ = false;
    dragging_ = false;
    anchorPage_ = -1;
    anchorChar_ = -1;
    focusPage_ = -1;
    focusChar_ = -1;
}

void PdfTextSelection::beginDrag(int pageIndex, int charIndex) noexcept {
    if (pageIndex < 0 || charIndex < 0) {
        clear();
        return;
    }
    active_ = true;
    dragging_ = true;
    anchorPage_ = pageIndex;
    anchorChar_ = charIndex;
    focusPage_ = pageIndex;
    focusChar_ = charIndex;
}

void PdfTextSelection::updateDrag(int pageIndex, int charIndex) noexcept {
    if (!dragging_ || pageIndex < 0 || charIndex < 0) return;
    focusPage_ = pageIndex;
    focusChar_ = charIndex;
}

void PdfTextSelection::selectRange(int pageIndex, int startChar, int endCharInclusive) noexcept {
    if (pageIndex < 0 || startChar < 0 || endCharInclusive < startChar) {
        clear();
        return;
    }
    active_ = true;
    dragging_ = false;
    anchorPage_ = pageIndex;
    anchorChar_ = startChar;
    focusPage_ = pageIndex;
    focusChar_ = endCharInclusive;
}

void PdfTextSelection::selectAllOnPage(int pageIndex, int charCount) noexcept {
    if (pageIndex < 0 || charCount <= 0) {
        clear();
        return;
    }
    selectRange(pageIndex, 0, charCount - 1);
}

int PdfTextSelection::startPage() const noexcept {
    if (!active_) return -1;
    return std::min(anchorPage_, focusPage_);
}

int PdfTextSelection::endPage() const noexcept {
    if (!active_) return -1;
    return std::max(anchorPage_, focusPage_);
}

std::optional<std::pair<int, int>> PdfTextSelection::rangeForPage(
    int pageIndex,
    int pageCharCount) const noexcept {
    if (!active_ || pageCharCount <= 0) return std::nullopt;

    int sp = anchorPage_;
    int sc = anchorChar_;
    int ep = focusPage_;
    int ec = focusChar_;
    if (sp > ep || (sp == ep && sc > ec)) {
        std::swap(sp, ep);
        std::swap(sc, ec);
    }

    if (pageIndex < sp || pageIndex > ep) return std::nullopt;

    const int lo = (pageIndex == sp) ? std::clamp(sc, 0, pageCharCount - 1) : 0;
    const int hi = (pageIndex == ep) ? std::clamp(ec, 0, pageCharCount - 1) : (pageCharCount - 1);
    if (hi < lo) return std::nullopt;
    return std::make_pair(lo, hi);
}

std::wstring PdfTextSelection::extractText(const PdfDocument& doc) const {
    if (!active_ || !doc.isOpen()) return {};

    const int first = std::clamp(startPage(), 0, std::max(0, doc.pageCount() - 1));
    const int last = std::clamp(endPage(), first, std::max(0, doc.pageCount() - 1));

    std::wstring out;
    for (int p = first; p <= last; ++p) {
        const int count = doc.charCount(p);
        const auto range = rangeForPage(p, count);
        if (!range) continue;
        std::wstring piece = doc.extractTextRange(p, range->first, range->second);
        if (!piece.empty()) {
            if (!out.empty()) out += L"\r\n";
            out += piece;
        }
    }
    return out;
}

} // namespace fastsnip
