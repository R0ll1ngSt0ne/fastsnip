#include "ui/pdf/PdfNavigationSidebar.h"

#include <algorithm>
#include <cmath>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

PdfNavigationSidebar::PdfNavigationSidebar(D2DContext& d2d) : d2d_(d2d) {}

void PdfNavigationSidebar::setDocument(const PdfDocument* doc) {
    doc_ = doc;
    thumbScrollY_ = 0.0f;
    bookmarkScrollY_ = 0.0f;
    hoverThumbPage_ = -1;
    hoverBookmarkRow_ = -1;

    bookmarkExpanded_.clear();
    if (doc_ && !doc_->bookmarks().empty()) {
        bookmarkExpanded_.resize(doc_->bookmarks().size(), false);
        for (size_t i = 0; i < doc_->bookmarks().size(); ++i) {
            const auto& bm = doc_->bookmarks()[i];
            bookmarkExpanded_[i] = bm.initiallyOpen || (bm.depth == 0);
        }
    }
    rebuildVisibleBookmarks();
}

void PdfNavigationSidebar::clear() {
    doc_ = nullptr;
    thumbScrollY_ = 0.0f;
    bookmarkScrollY_ = 0.0f;
    hoverThumbPage_ = -1;
    hoverBookmarkRow_ = -1;
    bookmarkExpanded_.clear();
    visibleBookmarks_.clear();
}

void PdfNavigationSidebar::setActiveTab(PdfSidebarTab tab) noexcept {
    activeTab_ = tab;
    hoverThumbPage_ = -1;
    hoverBookmarkRow_ = -1;
}

void PdfNavigationSidebar::rebuildVisibleBookmarks() {
    visibleBookmarks_.clear();
    if (!doc_) return;
    const auto& all = doc_->bookmarks();
    if (all.empty()) return;

    std::vector<bool> ancestorVisible(all.size(), true);
    for (size_t i = 0; i < all.size(); ++i) {
        const auto& bm = all[i];
        bool visible = true;
        if (bm.parentIndex >= 0 && static_cast<size_t>(bm.parentIndex) < all.size()) {
            const size_t pi = static_cast<size_t>(bm.parentIndex);
            visible = ancestorVisible[pi] && bookmarkExpanded_[pi];
        }
        ancestorVisible[i] = visible;
        if (visible) {
            visibleBookmarks_.push_back({
                static_cast<int>(i),
                bm.depth,
                bm.hasChildren,
                bookmarkExpanded_[i],
            });
        }
    }
}

D2D1_RECT_F PdfNavigationSidebar::contentRect(D2D1_RECT_F bounds) const noexcept {
    return D2D1::RectF(bounds.left, bounds.top + kHeaderH, bounds.right, bounds.bottom);
}

D2D1_RECT_F PdfNavigationSidebar::tabButtonRect(D2D1_RECT_F bounds, int tabIndex) const noexcept {
    const float pad = 8.0f;
    const float closeW = 28.0f;
    const float availW = std::max(80.0f, (bounds.right - bounds.left) - pad * 2.0f - closeW - 4.0f);
    const float w = availW * 0.5f;
    const float x = bounds.left + pad + static_cast<float>(tabIndex) * w;
    return D2D1::RectF(x, bounds.top + 6.0f, x + w - 2.0f, bounds.top + kHeaderH - 6.0f);
}

D2D1_RECT_F PdfNavigationSidebar::closeButtonRect(D2D1_RECT_F bounds) const noexcept {
    const float cy = bounds.top + kHeaderH * 0.5f;
    return D2D1::RectF(bounds.right - 30.0f, cy - 12.0f, bounds.right - 6.0f, cy + 12.0f);
}

float PdfNavigationSidebar::maxScrollForActiveTab(D2D1_RECT_F bounds) const noexcept {
    const D2D1_RECT_F cr = contentRect(bounds);
    const float viewH = std::max(1.0f, cr.bottom - cr.top);
    if (!doc_) return 0.0f;
    if (activeTab_ == PdfSidebarTab::Thumbnails) {
        const float totalH = static_cast<float>(doc_->pageCount()) * (kThumbCardH + kThumbGap) + 16.0f;
        return std::max(0.0f, totalH - viewH);
    }
    const float totalH = static_cast<float>(visibleBookmarks_.size()) * kBookmarkRowH + 16.0f;
    return std::max(0.0f, totalH - viewH);
}

void PdfNavigationSidebar::clampScroll(D2D1_RECT_F bounds) noexcept {
    const float maxS = maxScrollForActiveTab(bounds);
    if (activeTab_ == PdfSidebarTab::Thumbnails) {
        thumbScrollY_ = std::clamp(thumbScrollY_, 0.0f, maxS);
    } else {
        bookmarkScrollY_ = std::clamp(bookmarkScrollY_, 0.0f, maxS);
    }
}

void PdfNavigationSidebar::ensurePageVisibleInThumbs(int pageIndex, D2D1_RECT_F bounds) {
    if (!doc_ || activeTab_ != PdfSidebarTab::Thumbnails) return;
    if (pageIndex < 0 || pageIndex >= doc_->pageCount()) return;
    const D2D1_RECT_F cr = contentRect(bounds);
    const float viewH = cr.bottom - cr.top;
    if (viewH <= 16.0f) return;

    const float stride = kThumbCardH + kThumbGap;
    const float topY = 8.0f + static_cast<float>(pageIndex) * stride;
    const float botY = topY + kThumbCardH;
    if (topY < thumbScrollY_) {
        thumbScrollY_ = std::max(0.0f, topY - 8.0f);
    } else if (botY > thumbScrollY_ + viewH) {
        thumbScrollY_ = botY - viewH + 8.0f;
    }
    clampScroll(bounds);
}

std::vector<int> PdfNavigationSidebar::visibleThumbnailPages(D2D1_RECT_F bounds) const {
    std::vector<int> out;
    if (!doc_ || doc_->pageCount() <= 0 || activeTab_ != PdfSidebarTab::Thumbnails) return out;

    const D2D1_RECT_F cr = contentRect(bounds);
    const float viewH = cr.bottom - cr.top;
    if (viewH <= 0.0f) return out;

    const float stride = kThumbCardH + kThumbGap;
    const int first = std::max(0, static_cast<int>(std::floor((thumbScrollY_ - 8.0f) / stride)) - 1);
    const int last = std::min(doc_->pageCount() - 1, static_cast<int>(std::ceil((thumbScrollY_ + viewH) / stride)) + 1);
    for (int i = first; i <= last; ++i) {
        out.push_back(i);
    }
    return out;
}

void PdfNavigationSidebar::render(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F bounds,
    int activePageIndex,
    int quarterTurns,
    bool invertColors,
    PdfTileCache& tileCache,
    const BitmapLookupFn& bitmapForSurface) {
    if (!rt) return;
    clampScroll(bounds);

    const UiPalette& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> bgBrush, cardBrush, hoverBrush, activeBrush, accentBrush, borderBrush, textBrush, mutedBrush, whitePaperBrush, scrollBrush;
    rt->CreateSolidColorBrush(pal.subBarBg, &bgBrush);
    rt->CreateSolidColorBrush(pal.cardBg, &cardBrush);
    rt->CreateSolidColorBrush(pal.rowHoverBg, &hoverBrush);
    rt->CreateSolidColorBrush(pal.sidebarActiveBg, &activeBrush);
    rt->CreateSolidColorBrush(pal.accent, &accentBrush);
    rt->CreateSolidColorBrush(pal.border, &borderBrush);
    rt->CreateSolidColorBrush(pal.text, &textBrush);
    rt->CreateSolidColorBrush(pal.mutedText, &mutedBrush);
    rt->CreateSolidColorBrush(invertColors ? D2D1::ColorF(0.11f, 0.12f, 0.15f, 1.0f) : D2D1::ColorF(0.99f, 0.99f, 1.0f, 1.0f), &whitePaperBrush);
    rt->CreateSolidColorBrush(pal.scrollbarThumb, &scrollBrush);

    // Sidebar surface + right border
    rt->FillRectangle(bounds, bgBrush.Get());
    rt->DrawLine(D2D1::Point2F(bounds.right - 0.5f, bounds.top), D2D1::Point2F(bounds.right - 0.5f, bounds.bottom), borderBrush.Get(), 1.0f);

    // Header segmented tabs
    ComPtr<IDWriteTextFormat> tabFmt = d2d_.createTextFormat(12.0f, true);
    tabFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    tabFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    const wchar_t* tabLabels[2] = {L"Pages", L"Bookmarks"};
    for (int t = 0; t < 2; ++t) {
        const D2D1_RECT_F tr = tabButtonRect(bounds, t);
        const bool isActive = (static_cast<int>(activeTab_) == t);
        if (isActive || hoverTab_ == t) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(tr, 6.0f, 6.0f), isActive ? activeBrush.Get() : hoverBrush.Get());
        }
        if (isActive) {
            rt->DrawRoundedRectangle(D2D1::RoundedRect(tr, 6.0f, 6.0f), accentBrush.Get(), 1.0f);
        }
        rt->DrawText(
            tabLabels[t],
            static_cast<UINT32>(wcslen(tabLabels[t])),
            tabFmt.Get(),
            tr,
            isActive ? accentBrush.Get() : textBrush.Get());
    }

    // Close sidebar icon
    const D2D1_RECT_F closeR = closeButtonRect(bounds);
    if (hoverClose_) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(closeR, 5.0f, 5.0f), hoverBrush.Get());
    }
    drawVectorIcon(rt, d2d_.d2dFactory(), IconId::CloseIcon,
                   centeredIconBox(closeR, IconSize::kSmall),
                   hoverClose_ ? textBrush.Get() : mutedBrush.Get());

    rt->DrawLine(D2D1::Point2F(bounds.left, bounds.top + kHeaderH - 0.5f),
                 D2D1::Point2F(bounds.right, bounds.top + kHeaderH - 0.5f), borderBrush.Get(), 1.0f);

    const D2D1_RECT_F cr = contentRect(bounds);
    rt->PushAxisAlignedClip(cr, D2D1_ANTIALIAS_MODE_ALIASED);

    if (!doc_ || doc_->pageCount() <= 0) {
        rt->PopAxisAlignedClip();
        return;
    }

    if (activeTab_ == PdfSidebarTab::Thumbnails) {
        ComPtr<IDWriteTextFormat> lblFmt = d2d_.createTextFormat(11.5f, false);
        lblFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        lblFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

        const float stride = kThumbCardH + kThumbGap;
        const float viewH = cr.bottom - cr.top;
        const int first = std::max(0, static_cast<int>(std::floor((thumbScrollY_ - 8.0f) / stride)));
        const int last = std::min(doc_->pageCount() - 1, static_cast<int>(std::ceil((thumbScrollY_ + viewH) / stride)));

        for (int i = first; i <= last; ++i) {
            const float top = cr.top + 8.0f + static_cast<float>(i) * stride - thumbScrollY_;
            const D2D1_RECT_F cardR = D2D1::RectF(cr.left + 12.0f, top, cr.right - 16.0f, top + kThumbCardH);
            const bool isActive = (i == activePageIndex);
            const bool isHover = (i == hoverThumbPage_);

            if (isActive || isHover) {
                rt->FillRoundedRectangle(D2D1::RoundedRect(cardR, 8.0f, 8.0f), isActive ? activeBrush.Get() : hoverBrush.Get());
            }

            // Compute centered page thumbnail rect inside upper portion of card.
            const PdfPageMetrics pm = doc_->pageMetrics(i);
            const int rot = ((quarterTurns % 4) + 4) % 4;
            const float pw = (rot == 1 || rot == 3) ? pm.heightPts : pm.widthPts;
            const float ph = (rot == 1 || rot == 3) ? pm.widthPts : pm.heightPts;
            const float maxThumbW = (cardR.right - cardR.left) - 24.0f;
            const float maxThumbH = kThumbCardH - 36.0f;
            const float scale = std::min(maxThumbW / std::max(1.0f, pw), maxThumbH / std::max(1.0f, ph));
            const float tw = std::max(20.0f, pw * scale);
            const float th = std::max(20.0f, ph * scale);
            const float tx = (cardR.left + cardR.right - tw) * 0.5f;
            const float ty = cardR.top + 8.0f + (maxThumbH - th) * 0.5f;
            const D2D1_RECT_F thumbR = D2D1::RectF(tx, ty, tx + tw, ty + th);

            rt->FillRectangle(thumbR, whitePaperBrush.Get());
            if (auto surf = tileCache.findThumbnail(i, quarterTurns, invertColors)) {
                if (ID2D1Bitmap* bmp = bitmapForSurface ? bitmapForSurface(surf) : nullptr) {
                    rt->DrawBitmap(bmp, thumbR, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                }
            }
            rt->DrawRectangle(thumbR, isActive ? accentBrush.Get() : borderBrush.Get(), isActive ? 2.0f : 1.0f);

            const std::wstring pageText = pm.label.empty()
                                              ? std::to_wstring(i + 1)
                                              : (pm.label + L" (" + std::to_wstring(i + 1) + L")");
            const D2D1_RECT_F labelR = D2D1::RectF(cardR.left + 4.0f, cardR.bottom - 24.0f, cardR.right - 4.0f, cardR.bottom - 4.0f);
            rt->DrawText(
                pageText.c_str(),
                static_cast<UINT32>(pageText.size()),
                lblFmt.Get(),
                labelR,
                isActive ? accentBrush.Get() : mutedBrush.Get());
        }
    } else {
        if (visibleBookmarks_.empty()) {
            ComPtr<IDWriteTextFormat> emptyFmt = d2d_.createTextFormat(12.5f, false);
            emptyFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            emptyFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            const wchar_t* msg = L"No bookmarks in this PDF";
            rt->DrawText(msg, static_cast<UINT32>(wcslen(msg)), emptyFmt.Get(),
                         D2D1::RectF(cr.left + 14.0f, cr.top + 36.0f, cr.right - 14.0f, cr.top + 96.0f),
                         mutedBrush.Get());
        } else {
            ComPtr<IDWriteTextFormat> rowFmt = d2d_.createTextFormat(12.0f, false);
            rowFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rowFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            ComPtr<IDWriteInlineObject> ellipsis;
            d2d_.dwriteFactory()->CreateEllipsisTrimmingSign(rowFmt.Get(), &ellipsis);
            rowFmt->SetTrimming(&trim, ellipsis.Get());

            ComPtr<IDWriteTextFormat> pgFmt = d2d_.createTextFormat(11.0f, false);
            pgFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            pgFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

            const float viewH = cr.bottom - cr.top;
            const int first = std::max(0, static_cast<int>(std::floor((bookmarkScrollY_ - 6.0f) / kBookmarkRowH)));
            const int last = std::min(static_cast<int>(visibleBookmarks_.size()) - 1,
                                      static_cast<int>(std::ceil((bookmarkScrollY_ + viewH) / kBookmarkRowH)));

            for (int r = first; r <= last; ++r) {
                const auto& vr = visibleBookmarks_[static_cast<size_t>(r)];
                const auto& bm = doc_->bookmarks()[static_cast<size_t>(vr.bookmarkIndex)];
                const float top = cr.top + 6.0f + static_cast<float>(r) * kBookmarkRowH - bookmarkScrollY_;
                const D2D1_RECT_F rowR = D2D1::RectF(cr.left + 6.0f, top, cr.right - 12.0f, top + kBookmarkRowH - 2.0f);
                const bool isActive = (bm.pageIndex >= 0 && bm.pageIndex == activePageIndex);
                const bool isHover = (r == hoverBookmarkRow_);

                if (isActive || isHover) {
                    rt->FillRoundedRectangle(D2D1::RoundedRect(rowR, 5.0f, 5.0f),
                                             isActive ? activeBrush.Get() : hoverBrush.Get());
                }

                const float indent = std::min(5.0f, static_cast<float>(vr.depth)) * 12.0f;
                const float chevX = rowR.left + 6.0f + indent;
                const float midY = (rowR.top + rowR.bottom) * 0.5f;
                if (vr.hasChildren) {
                    if (vr.expanded) {
                        rt->DrawLine(D2D1::Point2F(chevX, midY - 2.0f), D2D1::Point2F(chevX + 4.0f, midY + 2.5f), mutedBrush.Get(), 1.4f);
                        rt->DrawLine(D2D1::Point2F(chevX + 4.0f, midY + 2.5f), D2D1::Point2F(chevX + 8.0f, midY - 2.0f), mutedBrush.Get(), 1.4f);
                    } else {
                        rt->DrawLine(D2D1::Point2F(chevX + 2.0f, midY - 4.0f), D2D1::Point2F(chevX + 6.5f, midY), mutedBrush.Get(), 1.4f);
                        rt->DrawLine(D2D1::Point2F(chevX + 6.5f, midY), D2D1::Point2F(chevX + 2.0f, midY + 4.0f), mutedBrush.Get(), 1.4f);
                    }
                }

                const float pageLabelW = (bm.pageIndex >= 0) ? 34.0f : 0.0f;
                const D2D1_RECT_F textR = D2D1::RectF(chevX + 13.0f, rowR.top, rowR.right - pageLabelW - 4.0f, rowR.bottom);
                rt->DrawText(
                    bm.title.c_str(),
                    static_cast<UINT32>(bm.title.size()),
                    rowFmt.Get(),
                    textR,
                    isActive ? accentBrush.Get() : textBrush.Get());

                if (bm.pageIndex >= 0) {
                    const std::wstring pg = std::to_wstring(bm.pageIndex + 1);
                    rt->DrawText(
                        pg.c_str(),
                        static_cast<UINT32>(pg.size()),
                        pgFmt.Get(),
                        D2D1::RectF(rowR.right - pageLabelW, rowR.top, rowR.right - 6.0f, rowR.bottom),
                        mutedBrush.Get());
                }
            }
        }
    }

    // Subtle slim scrollbar
    const float maxS = maxScrollForActiveTab(bounds);
    if (maxS > 1.0f) {
        const float viewH = cr.bottom - cr.top;
        const float curS = (activeTab_ == PdfSidebarTab::Thumbnails) ? thumbScrollY_ : bookmarkScrollY_;
        const float thumbH = std::max(28.0f, viewH * (viewH / (viewH + maxS)));
        const float thumbY = cr.top + 4.0f + (viewH - thumbH - 8.0f) * (curS / maxS);
        rt->FillRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(cr.right - 7.0f, thumbY, cr.right - 2.0f, thumbY + thumbH), 2.5f, 2.5f),
            scrollBrush.Get());
    }

    rt->PopAxisAlignedClip();
}

bool PdfNavigationSidebar::onMouseMove(float x, float y, D2D1_RECT_F bounds) {
    const int oldTab = hoverTab_;
    const bool oldClose = hoverClose_;
    const int oldThumb = hoverThumbPage_;
    const int oldBm = hoverBookmarkRow_;

    hoverTab_ = -1;
    hoverClose_ = false;
    hoverThumbPage_ = -1;
    hoverBookmarkRow_ = -1;

    if (ptInRect(bounds, x, y)) {
        for (int t = 0; t < 2; ++t) {
            if (ptInRect(tabButtonRect(bounds, t), x, y)) {
                hoverTab_ = t;
                break;
            }
        }
        if (ptInRect(closeButtonRect(bounds), x, y)) {
            hoverClose_ = true;
        }
        const D2D1_RECT_F cr = contentRect(bounds);
        if (doc_ && ptInRect(cr, x, y)) {
            if (activeTab_ == PdfSidebarTab::Thumbnails) {
                const float stride = kThumbCardH + kThumbGap;
                const int idx = static_cast<int>(std::floor((y - cr.top - 8.0f + thumbScrollY_) / stride));
                if (idx >= 0 && idx < doc_->pageCount()) {
                    hoverThumbPage_ = idx;
                }
            } else {
                const int r = static_cast<int>(std::floor((y - cr.top - 6.0f + bookmarkScrollY_) / kBookmarkRowH));
                if (r >= 0 && r < static_cast<int>(visibleBookmarks_.size())) {
                    hoverBookmarkRow_ = r;
                }
            }
        }
    }

    return oldTab != hoverTab_ || oldClose != hoverClose_ || oldThumb != hoverThumbPage_ || oldBm != hoverBookmarkRow_;
}

void PdfNavigationSidebar::onMouseLeave() {
    hoverTab_ = -1;
    hoverClose_ = false;
    hoverThumbPage_ = -1;
    hoverBookmarkRow_ = -1;
}

bool PdfNavigationSidebar::onMouseDown(float x, float y, D2D1_RECT_F bounds, PdfSidebarAction& outAction) {
    outAction = {};
    if (!ptInRect(bounds, x, y)) return false;

    for (int t = 0; t < 2; ++t) {
        if (ptInRect(tabButtonRect(bounds, t), x, y)) {
            setActiveTab(static_cast<PdfSidebarTab>(t));
            return true;
        }
    }
    if (ptInRect(closeButtonRect(bounds), x, y)) {
        outAction.kind = PdfSidebarActionKind::CloseSidebar;
        return true;
    }

    const D2D1_RECT_F cr = contentRect(bounds);
    if (!doc_ || !ptInRect(cr, x, y)) return true;

    if (activeTab_ == PdfSidebarTab::Thumbnails) {
        const float stride = kThumbCardH + kThumbGap;
        const int idx = static_cast<int>(std::floor((y - cr.top - 8.0f + thumbScrollY_) / stride));
        if (idx >= 0 && idx < doc_->pageCount()) {
            outAction.kind = PdfSidebarActionKind::JumpToPage;
            outAction.pageIndex = idx;
        }
        return true;
    }

    const int r = static_cast<int>(std::floor((y - cr.top - 6.0f + bookmarkScrollY_) / kBookmarkRowH));
    if (r >= 0 && r < static_cast<int>(visibleBookmarks_.size())) {
        const auto& vr = visibleBookmarks_[static_cast<size_t>(r)];
        const auto& bm = doc_->bookmarks()[static_cast<size_t>(vr.bookmarkIndex)];
        const float indent = std::min(5.0f, static_cast<float>(vr.depth)) * 12.0f;
        const float chevRight = cr.left + 6.0f + 6.0f + indent + 14.0f;
        if (vr.hasChildren && x <= chevRight) {
            bookmarkExpanded_[static_cast<size_t>(vr.bookmarkIndex)] = !bookmarkExpanded_[static_cast<size_t>(vr.bookmarkIndex)];
            rebuildVisibleBookmarks();
            clampScroll(bounds);
            return true;
        }
        if (bm.pageIndex >= 0) {
            outAction.kind = PdfSidebarActionKind::JumpToPage;
            outAction.pageIndex = bm.pageIndex;
            outAction.hasY = bm.hasY;
            outAction.destY = bm.destY;
        } else if (!bm.uri.empty()) {
            outAction.kind = PdfSidebarActionKind::OpenUri;
            outAction.uri = bm.uri;
        }
    }
    return true;
}

void PdfNavigationSidebar::renderTooltip(ID2D1RenderTarget* rt, D2D1_RECT_F bounds, float windowWidth) const {
    if (!rt || !hoverClose_) return;
    const D2D1_RECT_F closeR = closeButtonRect(bounds);
    drawTooltipBubble(
        rt, d2d_.dwriteFactory(), L"Close Sidebar (Ctrl+B)",
        closeR.right + 6.0f,
        std::max(bounds.top + 4.0f, closeR.top),
        windowWidth);
}

bool PdfNavigationSidebar::onMouseWheel(int delta, float x, float y, D2D1_RECT_F bounds) {
    if (!ptInRect(bounds, x, y)) return false;
    const float step = -static_cast<float>(delta) * 0.55f;
    if (activeTab_ == PdfSidebarTab::Thumbnails) {
        thumbScrollY_ += step;
    } else {
        bookmarkScrollY_ += step;
    }
    clampScroll(bounds);
    return true;
}

} // namespace fastsnip
