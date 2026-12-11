#include "ui/RecentCapturesPanel.h"

#include "render/CanvasRenderer.h"
#include "ui/EditorTheme.h"

#include <algorithm>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

RecentCapturesPanel::RecentCapturesPanel(D2DContext& d2d) : d2d_(d2d) {}

void RecentCapturesPanel::setEntries(std::vector<RecentCaptureEntry> entries, bool loading) {
    entries_ = std::move(entries);
    loading_ = loading;
    bitmaps_.clear();
    bitmaps_.resize(entries_.size());
    hoverIndex_ = -1;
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

    ComPtr<ID2D1SolidColorBrush> bg, border, cardBg, hoverBorder, text, muted, badgeBg, accentBg;
    rt->CreateSolidColorBrush(EditorPalette::kBarBg, &bg);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.10f, 0.14f, 1.0f), &cardBg);
    rt->CreateSolidColorBrush(EditorPalette::kAccent, &hoverBorder);
    rt->CreateSolidColorBrush(EditorPalette::kText, &text);
    rt->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.07f, 0.11f, 0.85f), &badgeBg);
    rt->CreateSolidColorBrush(EditorPalette::kBtnActive, &accentBg);

    rt->FillRectangle(bounds, bg.Get());
    rt->DrawLine(D2D1::Point2F(bounds.right, bounds.top), D2D1::Point2F(bounds.right, bounds.bottom), border.Get(), 1.0f);

    // Header bar
    const D2D1_RECT_F hdrRect = D2D1::RectF(bounds.left + 10.0f, bounds.top + 4.0f, bounds.right - 8.0f, bounds.top + kHeaderH);
    if (auto hFmt = d2d_.createTextFormat(11.5f, true)) {
        hFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const std::wstring hdr = loading_ ? L"RECENT  (syncing...)" : (L"RECENT  (" + std::to_wstring(entries_.size()) + L")");
        rt->DrawTextW(hdr.c_str(), static_cast<UINT32>(hdr.size()), hFmt.Get(), hdrRect, muted.Get());
    }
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
    const float cardX = bounds.left + ((bounds.right - bounds.left) - kCardW) * 0.5f;
    for (size_t i = 0; i < entries_.size(); ++i) {
        const float cy = listRect.top + 10.0f + static_cast<float>(i) * (kCardH + kCardGap) - scrollY_;
        if (cy + kCardH < listRect.top || cy > listRect.bottom) continue;

        const D2D1_RECT_F card = D2D1::RectF(cardX, cy, cardX + kCardW, cy + kCardH);
        rt->FillRectangle(card, cardBg.Get());

        if (i < bitmaps_.size() && bitmaps_[i]) {
            const float bw = static_cast<float>(std::max(1, entries_[i].thumbnail.width));
            const float bh = static_cast<float>(std::max(1, entries_[i].thumbnail.height));
            const float scale = std::min(kCardW / bw, kCardH / bh);
            const float dw = bw * scale;
            const float dh = bh * scale;
            const float dx = cardX + (kCardW - dw) * 0.5f;
            const float dy = cy + (kCardH - dh) * 0.5f;
            rt->DrawBitmap(bitmaps_[i].Get(), D2D1::RectF(dx, dy, dx + dw, dy + dh));
        } else if (labelFmt) {
            const wchar_t* pend = L"...";
            rt->DrawTextW(pend, 3, labelFmt.Get(), card, muted.Get());
        }

        const bool isHov = (static_cast<int>(i) == hoverIndex_);
        rt->DrawRectangle(card, isHov ? hoverBorder.Get() : border.Get(), isHov ? 2.0f : 1.0f);

        // Timestamp pill bottom-left
        const D2D1_RECT_F timePill = D2D1::RectF(card.left + 4.0f, card.bottom - 20.0f, card.left + 68.0f, card.bottom - 4.0f);
        rt->FillRoundedRectangle(D2D1::RoundedRect(timePill, 3.0f, 3.0f), badgeBg.Get());
        if (labelFmt) {
            rt->DrawTextW(entries_[i].displayTime.c_str(), static_cast<UINT32>(entries_[i].displayTime.size()), labelFmt.Get(), timePill, text.Get());
        }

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

bool RecentCapturesPanel::onMouseMove(float x, float y, D2D1_RECT_F bounds) {
    int hit = -1;
    if (x >= bounds.left && x <= bounds.right && y >= bounds.top + kHeaderH && y <= bounds.bottom) {
        const float relY = (y - (bounds.top + kHeaderH + 10.0f)) + scrollY_;
        if (relY >= 0.0f) {
            const int idx = static_cast<int>(relY / (kCardH + kCardGap));
            const float inCardY = relY - static_cast<float>(idx) * (kCardH + kCardGap);
            if (idx >= 0 && static_cast<size_t>(idx) < entries_.size() && inCardY <= kCardH) {
                hit = idx;
            }
        }
    }
    if (hit != hoverIndex_) {
        hoverIndex_ = hit;
        return true;
    }
    return false;
}

void RecentCapturesPanel::onMouseLeave() {
    hoverIndex_ = -1;
}

bool RecentCapturesPanel::onMouseWheel(int delta, float x, float y, D2D1_RECT_F bounds) {
    if (x < bounds.left || x > bounds.right || y < bounds.top || y > bounds.bottom) return false;
    scrollY_ = std::max(0.0f, scrollY_ - static_cast<float>(delta) * 0.45f);
    return true;
}

std::optional<RecentClickAction> RecentCapturesPanel::onClick(float x, float y, D2D1_RECT_F bounds) const {
    if (x < bounds.left || x > bounds.right || y < bounds.top + kHeaderH || y > bounds.bottom) {
        return std::nullopt;
    }
    const float relY = (y - (bounds.top + kHeaderH + 10.0f)) + scrollY_;
    if (relY < 0.0f) return std::nullopt;
    const int idx = static_cast<int>(relY / (kCardH + kCardGap));
    const float inCardY = relY - static_cast<float>(idx) * (kCardH + kCardGap);
    if (idx >= 0 && static_cast<size_t>(idx) < entries_.size() && inCardY <= kCardH) {
        return RecentClickAction{entries_[static_cast<size_t>(idx)].path, entries_[static_cast<size_t>(idx)].isDirectory};
    }
    return std::nullopt;
}

} // namespace fastsnip
