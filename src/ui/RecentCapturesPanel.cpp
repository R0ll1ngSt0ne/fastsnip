#include "ui/RecentCapturesPanel.h"

#include "render/CanvasRenderer.h"
#include "ui/EditorTheme.h"

#include <algorithm>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
bool ptInRect(float x, float y, D2D1_RECT_F r) noexcept {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}
} // namespace

RecentCapturesPanel::RecentCapturesPanel(D2DContext& d2d) : d2d_(d2d) {}

D2D1_RECT_F RecentCapturesPanel::folderButtonRect(D2D1_RECT_F bounds) noexcept {
    return D2D1::RectF(bounds.right - 30.0f, bounds.top + 4.0f, bounds.right - 6.0f, bounds.top + kHeaderH - 4.0f);
}

D2D1_RECT_F RecentCapturesPanel::cardDeleteButtonRect(D2D1_RECT_F card) noexcept {
    return D2D1::RectF(card.right - 24.0f, card.bottom - 22.0f, card.right - 4.0f, card.bottom - 4.0f);
}

D2D1_RECT_F RecentCapturesPanel::cardRectForIndex(size_t index, D2D1_RECT_F bounds) const noexcept {
    const float listTop = bounds.top + kHeaderH + 1.0f;
    const float cardX = bounds.left + ((bounds.right - bounds.left) - kCardW) * 0.5f;
    const float cy = listTop + 10.0f + static_cast<float>(index) * (kCardH + kCardGap) - scrollY_;
    return D2D1::RectF(cardX, cy, cardX + kCardW, cy + kCardH);
}

void RecentCapturesPanel::setEntries(std::vector<RecentCaptureEntry> entries, bool loading) {
    entries_ = std::move(entries);
    loading_ = loading;
    bitmaps_.clear();
    bitmaps_.resize(entries_.size());
    hoverIndex_ = -1;
    hoverDeleteIndex_ = -1;
}

void RecentCapturesPanel::clearBitmaps() {
    bitmaps_.clear();
    bitmaps_.resize(entries_.size());
}

void RecentCapturesPanel::ensureBitmaps(ID2D1RenderTarget* rt) {
    if (!rt) return;
    if (bitmaps_.size() != entries_.size()) {
        bitmaps_.resize(entries_.size());
    }
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (!bitmaps_[i] && entries_[i].thumbnail.isValid()) {
            bitmaps_[i] = CanvasRenderer::createBitmapFromBuffer(rt, entries_[i].thumbnail);
        }
    }
}

void RecentCapturesPanel::render(ID2D1RenderTarget* rt, D2D1_RECT_F bounds) {
    if (!rt) return;
    ensureBitmaps(rt);

    ComPtr<ID2D1SolidColorBrush> bg, border, cardBg, hoverBorder, btnHover, text, muted, badgeBg, accentBg, dangerBg;
    rt->CreateSolidColorBrush(EditorPalette::kBarBg, &bg);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.10f, 0.14f, 1.0f), &cardBg);
    rt->CreateSolidColorBrush(EditorPalette::kAccent, &hoverBorder);
    rt->CreateSolidColorBrush(EditorPalette::kBtnHover, &btnHover);
    rt->CreateSolidColorBrush(EditorPalette::kText, &text);
    rt->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.07f, 0.11f, 0.85f), &badgeBg);
    rt->CreateSolidColorBrush(EditorPalette::kBtnActive, &accentBg);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.84f, 0.22f, 0.24f, 0.94f), &dangerBg);

    rt->FillRectangle(bounds, bg.Get());
    rt->DrawLine(D2D1::Point2F(bounds.right, bounds.top), D2D1::Point2F(bounds.right, bounds.bottom), border.Get(), 1.0f);

    // Header bar with direct Open Auto-Save Folder button on the right
    const D2D1_RECT_F folderBtn = folderButtonRect(bounds);
    const D2D1_RECT_F hdrRect = D2D1::RectF(bounds.left + 10.0f, bounds.top + 4.0f, folderBtn.left - 4.0f, bounds.top + kHeaderH);
    if (auto hFmt = d2d_.createTextFormat(11.5f, true)) {
        hFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const std::wstring hdr = loading_ ? L"RECENT  (...)" : (L"RECENT  (" + std::to_wstring(entries_.size()) + L")");
        rt->DrawTextW(hdr.c_str(), static_cast<UINT32>(hdr.size()), hFmt.Get(), hdrRect, muted.Get());
    }
    if (hoverFolderBtn_) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(folderBtn, 4.0f, 4.0f), btnHover.Get());
        rt->DrawRoundedRectangle(D2D1::RoundedRect(folderBtn, 4.0f, 4.0f), hoverBorder.Get(), 1.0f);
    }
    const float fcx = (folderBtn.left + folderBtn.right) * 0.5f;
    const float fcy = (folderBtn.top + folderBtn.bottom) * 0.5f;
    drawVectorIcon(rt, d2d_.d2dFactory(), IconId::Folder,
                   D2D1::RectF(fcx - 7.5f, fcy - 7.5f, fcx + 7.5f, fcy + 7.5f),
                   hoverFolderBtn_ ? text.Get() : muted.Get());

    rt->DrawLine(D2D1::Point2F(bounds.left, bounds.top + kHeaderH), D2D1::Point2F(bounds.right, bounds.top + kHeaderH), border.Get(), 1.0f);

    const D2D1_RECT_F listRect = D2D1::RectF(bounds.left, bounds.top + kHeaderH + 1.0f, bounds.right, bounds.bottom);
    if (entries_.empty()) {
        if (auto emptyFmt = d2d_.createTextFormat(11.5f, false)) {
            emptyFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            const std::wstring msg = loading_ ? L"Loading recent\ncaptures..." : L"No recent captures\nin auto-save folder";
            rt->DrawTextW(msg.c_str(), static_cast<UINT32>(msg.size()), emptyFmt.Get(),
                          D2D1::RectF(bounds.left + 10.0f, listRect.top + 24.0f, bounds.right - 10.0f, listRect.top + 84.0f), muted.Get());
        }
        return;
    }

    const float viewH = std::max(1.0f, listRect.bottom - listRect.top);
    const float totalH = 10.0f + static_cast<float>(entries_.size()) * (kCardH + kCardGap);
    scrollY_ = std::clamp(scrollY_, 0.0f, std::max(0.0f, totalH - viewH));

    auto labelFmt = d2d_.createTextFormat(10.5f, true, L"Consolas");
    if (labelFmt) {
        labelFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        labelFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    rt->PushAxisAlignedClip(listRect, D2D1_ANTIALIAS_MODE_ALIASED);
    for (size_t i = 0; i < entries_.size(); ++i) {
        const D2D1_RECT_F card = cardRectForIndex(i, bounds);
        if (card.bottom < listRect.top || card.top > listRect.bottom) continue;

        rt->FillRectangle(card, cardBg.Get());

        if (i < bitmaps_.size() && bitmaps_[i]) {
            const float bw = static_cast<float>(std::max(1, entries_[i].thumbnail.width));
            const float bh = static_cast<float>(std::max(1, entries_[i].thumbnail.height));
            const float scale = std::min(kCardW / bw, kCardH / bh);
            const float dw = bw * scale;
            const float dh = bh * scale;
            const float dx = card.left + (kCardW - dw) * 0.5f;
            const float dy = card.top + (kCardH - dh) * 0.5f;
            rt->DrawBitmap(bitmaps_[i].Get(), D2D1::RectF(dx, dy, dx + dw, dy + dh));
        } else if (labelFmt) {
            const wchar_t* pend = L"...";
            rt->DrawTextW(pend, 3, labelFmt.Get(), card, muted.Get());
        }

        const bool isHov = (static_cast<int>(i) == hoverIndex_);
        const bool isDelHov = (static_cast<int>(i) == hoverDeleteIndex_);
        rt->DrawRectangle(card, isHov ? hoverBorder.Get() : border.Get(), isHov ? 2.0f : 1.0f);

        // Timestamp pill bottom-left
        const D2D1_RECT_F timePill = D2D1::RectF(card.left + 4.0f, card.bottom - 20.0f, card.left + 68.0f, card.bottom - 4.0f);
        rt->FillRoundedRectangle(D2D1::RoundedRect(timePill, 3.0f, 3.0f), badgeBg.Get());
        if (labelFmt) {
            rt->DrawTextW(entries_[i].displayTime.c_str(), static_cast<UINT32>(entries_[i].displayTime.size()), labelFmt.Get(), timePill, text.Get());
        }

        // Delete (Recycle Bin) icon button bottom-right
        const D2D1_RECT_F delRect = cardDeleteButtonRect(card);
        rt->FillRoundedRectangle(D2D1::RoundedRect(delRect, 4.0f, 4.0f), isDelHov ? dangerBg.Get() : badgeBg.Get());
        const float dcx = (delRect.left + delRect.right) * 0.5f;
        const float dcy = (delRect.top + delRect.bottom) * 0.5f;
        drawVectorIcon(rt, d2d_.d2dFactory(), IconId::Trash,
                       D2D1::RectF(dcx - 5.5f, dcy - 5.5f, dcx + 5.5f, dcy + 5.5f),
                       (isDelHov || isHov) ? text.Get() : muted.Get());

        // Optional burst/GIF/EDIT badge top-right
        if (!entries_[i].badge.empty()) {
            const D2D1_RECT_F bPill = D2D1::RectF(card.right - 44.0f, card.top + 4.0f, card.right - 4.0f, card.top + 20.0f);
            rt->FillRoundedRectangle(D2D1::RoundedRect(bPill, 3.0f, 3.0f), accentBg.Get());
            if (labelFmt) {
                rt->DrawTextW(entries_[i].badge.c_str(), static_cast<UINT32>(entries_[i].badge.size()), labelFmt.Get(), bPill, text.Get());
            }
        }
    }
    rt->PopAxisAlignedClip();
}

void RecentCapturesPanel::renderTooltip(ID2D1RenderTarget* rt, D2D1_RECT_F bounds, float windowWidth) const {
    if (!rt) return;
    std::wstring tipText;
    D2D1_RECT_F anchor{};

    if (hoverFolderBtn_) {
        tipText = L"Open Auto-Save Folder in Explorer";
        anchor = folderButtonRect(bounds);
    } else if (hoverDeleteIndex_ >= 0 && static_cast<size_t>(hoverDeleteIndex_) < entries_.size()) {
        tipText = L"Delete Capture (Move to Recycle Bin)";
        anchor = cardDeleteButtonRect(cardRectForIndex(static_cast<size_t>(hoverDeleteIndex_), bounds));
    } else {
        return;
    }

    auto fmt = d2d_.createTextFormat(11.5f, false);
    if (!fmt) return;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(d2d_.dwriteFactory()->CreateTextLayout(
            tipText.c_str(), static_cast<UINT32>(tipText.size()), fmt.Get(), 420.0f, 28.0f, &layout))) {
        return;
    }
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);

    const float tipW = m.width + 16.0f;
    const float tipH = 22.0f;
    const float tx = std::clamp(anchor.right + 6.0f, 8.0f, std::max(8.0f, windowWidth - tipW - 8.0f));
    const float ty = std::max(bounds.top + 4.0f, anchor.top);
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(tx, ty, tx + tipW, ty + tipH), 5.0f, 5.0f);

    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.07f, 0.11f, 0.96f), &bg);
    rt->CreateSolidColorBrush(EditorPalette::kAccent, &border);
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt->FillRoundedRectangle(rr, bg.Get());
    rt->DrawRoundedRectangle(rr, border.Get(), 1.0f);
    rt->DrawTextLayout(D2D1::Point2F(tx + 8.0f, ty + 3.0f), layout.Get(), fg.Get());
}

bool RecentCapturesPanel::onMouseMove(float x, float y, D2D1_RECT_F bounds) {
    const bool overFolder = ptInRect(x, y, folderButtonRect(bounds));
    int hitCard = -1;
    int hitDel = -1;

    if (!overFolder && x >= bounds.left && x <= bounds.right && y >= bounds.top + kHeaderH && y <= bounds.bottom) {
        const float relY = (y - (bounds.top + kHeaderH + 11.0f)) + scrollY_;
        if (relY >= 0.0f) {
            const int idx = static_cast<int>(relY / (kCardH + kCardGap));
            const float inCardY = relY - static_cast<float>(idx) * (kCardH + kCardGap);
            if (idx >= 0 && static_cast<size_t>(idx) < entries_.size() && inCardY <= kCardH) {
                const D2D1_RECT_F card = cardRectForIndex(static_cast<size_t>(idx), bounds);
                if (ptInRect(x, y, card)) {
                    hitCard = idx;
                    if (ptInRect(x, y, cardDeleteButtonRect(card))) {
                        hitDel = idx;
                    }
                }
            }
        }
    }

    const bool changed = (hitCard != hoverIndex_) || (hitDel != hoverDeleteIndex_) || (overFolder != hoverFolderBtn_);
    hoverIndex_ = hitCard;
    hoverDeleteIndex_ = hitDel;
    hoverFolderBtn_ = overFolder;
    return changed;
}

void RecentCapturesPanel::onMouseLeave() {
    hoverIndex_ = -1;
    hoverDeleteIndex_ = -1;
    hoverFolderBtn_ = false;
}

bool RecentCapturesPanel::onMouseWheel(int delta, float x, float y, D2D1_RECT_F bounds) {
    if (x < bounds.left || x > bounds.right || y < bounds.top || y > bounds.bottom) return false;
    scrollY_ = std::max(0.0f, scrollY_ - static_cast<float>(delta) * 0.45f);
    return true;
}

std::optional<RecentClickAction> RecentCapturesPanel::onClick(float x, float y, D2D1_RECT_F bounds) const {
    if (ptInRect(x, y, folderButtonRect(bounds))) {
        return RecentClickAction{RecentActionKind::OpenFolder, L"", false};
    }
    if (x < bounds.left || x > bounds.right || y < bounds.top + kHeaderH || y > bounds.bottom) {
        return std::nullopt;
    }
    const float relY = (y - (bounds.top + kHeaderH + 11.0f)) + scrollY_;
    if (relY < 0.0f) return std::nullopt;
    const int idx = static_cast<int>(relY / (kCardH + kCardGap));
    const float inCardY = relY - static_cast<float>(idx) * (kCardH + kCardGap);
    if (idx >= 0 && static_cast<size_t>(idx) < entries_.size() && inCardY <= kCardH) {
        const D2D1_RECT_F card = cardRectForIndex(static_cast<size_t>(idx), bounds);
        if (!ptInRect(x, y, card)) return std::nullopt;
        const auto& entry = entries_[static_cast<size_t>(idx)];
        if (ptInRect(x, y, cardDeleteButtonRect(card))) {
            return RecentClickAction{RecentActionKind::DeleteCapture, entry.path, entry.isDirectory};
        }
        return RecentClickAction{RecentActionKind::OpenCapture, entry.path, entry.isDirectory};
    }
    return std::nullopt;
}

} // namespace fastsnip
