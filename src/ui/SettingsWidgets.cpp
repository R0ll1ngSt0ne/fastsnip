#include "ui/SettingsWidgets.h"

#include "ui/EditorTheme.h"

#include <algorithm>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

SettingsWidgets::SettingsWidgets(D2DContext& d2d) : d2d_(d2d) {}

void SettingsWidgets::beginLayout(std::vector<SettingsHitItem>& hitList, int hoveredId) noexcept {
    hits_ = &hitList;
    hits_->clear();
    hoveredId_ = hoveredId;
}

float SettingsWidgets::drawPageHeader(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    const std::wstring& title,
    const std::wstring& subtitle) const {
    if (rt) {
        ComPtr<ID2D1SolidColorBrush> fg, muted, border;
        rt->CreateSolidColorBrush(EditorPalette::kText, &fg);
        rt->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
        rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);

        if (auto fmt = d2d_.createTextFormat(19.0f, true)) {
            rt->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()), fmt.Get(),
                          D2D1::RectF(x, y, x + w, y + 25.0f), fg.Get());
        }
        if (auto subFmt = d2d_.createTextFormat(12.0f, false)) {
            rt->DrawTextW(subtitle.c_str(), static_cast<UINT32>(subtitle.size()), subFmt.Get(),
                          D2D1::RectF(x, y + 27.0f, x + w, y + 45.0f), muted.Get());
        }
        rt->DrawLine(D2D1::Point2F(x, y + 52.0f), D2D1::Point2F(x + w, y + 52.0f), border.Get(), 1.0f);
    }
    return y + 52.0f;
}

void SettingsWidgets::drawSectionCardFrame(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    float h,
    const std::wstring& label) const {
    if (!rt) return;
    ComPtr<ID2D1SolidColorBrush> bg, border, subtleLine, accent;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.115f, 0.135f, 0.175f, 1.0f), &bg);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.20f, 0.23f, 0.30f, 0.60f), &subtleLine);
    rt->CreateSolidColorBrush(EditorPalette::kAccent, &accent);

    const D2D1_ROUNDED_RECT card = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), 8.0f, 8.0f);
    rt->FillRoundedRectangle(card, bg.Get());
    rt->DrawRoundedRectangle(card, border.Get(), 1.0f);

    if (!label.empty()) {
        if (auto fmt = d2d_.createTextFormat(11.0f, true)) {
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rt->DrawTextW(
                label.c_str(),
                static_cast<UINT32>(label.size()),
                fmt.Get(),
                D2D1::RectF(x + kCardPadX, y + 7.0f, x + w - kCardPadX, y + 26.0f),
                accent.Get());
        }
        rt->DrawLine(
            D2D1::Point2F(x + kCardPadX, y + 30.5f),
            D2D1::Point2F(x + w - kCardPadX, y + 30.5f),
            subtleLine.Get(),
            1.0f);
    }
}

float SettingsWidgets::drawCard(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    const std::wstring& title,
    const std::function<float(ID2D1RenderTarget* target, float innerX, float innerY, float innerW)>& contentFn) const {
    const float innerX = x + kCardPadX;
    const float innerW = std::max(80.0f, w - kCardPadX * 2.0f);
    const float headerH = title.empty() ? kCardPadBottom : kCardHeaderH;

    // Pass 1: measure exact content height without drawing or mutating hit list
    const float measuredEndY = contentFn ? contentFn(nullptr, innerX, 0.0f, innerW) : 0.0f;
    const float cardH = headerH + std::max(0.0f, measuredEndY) + kCardPadBottom;

    // Pass 2: draw card frame and render controls aligned strictly to [innerX .. innerX + innerW]
    if (rt) {
        drawSectionCardFrame(rt, x, y, w, cardH, title);
        if (contentFn) {
            contentFn(rt, innerX, y + headerH, innerW);
        }
    }
    return y + cardH + kCardGap;
}

float SettingsWidgets::drawDivider(ID2D1RenderTarget* rt, float x, float y, float w) const {
    if (rt) {
        ComPtr<ID2D1SolidColorBrush> line;
        rt->CreateSolidColorBrush(D2D1::ColorF(0.20f, 0.23f, 0.30f, 0.55f), &line);
        const float ly = y + 4.5f;
        rt->DrawLine(D2D1::Point2F(x, ly), D2D1::Point2F(x + w, ly), line.Get(), 1.0f);
    }
    return y + 9.0f;
}

float SettingsWidgets::drawToggleRow(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    int hitId,
    const std::wstring& title,
    const std::wstring& subtitle,
    bool checked,
    std::function<void()> onToggle) {
    const float rowH = subtitle.empty() ? 32.0f : 40.0f;
    if (!rt) return y + rowH;

    // Subtle symmetric hover highlight bleeds 6px outside text/switch column while staying inside card border
    const D2D1_RECT_F hoverRect = D2D1::RectF(x - 6.0f, y - 2.0f, x + w + 6.0f, y + rowH + 2.0f);
    const bool hovered = (hoveredId_ == hitId);

    if (hovered) {
        ComPtr<ID2D1SolidColorBrush> hoverBg;
        rt->CreateSolidColorBrush(D2D1::ColorF(0.16f, 0.19f, 0.25f, 0.85f), &hoverBg);
        rt->FillRoundedRectangle(D2D1::RoundedRect(hoverRect, 6.0f, 6.0f), hoverBg.Get());
    }

    ComPtr<ID2D1SolidColorBrush> fg, muted, trackOn, trackOff, thumb;
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
    rt->CreateSolidColorBrush(EditorPalette::kPrimaryBtn, &trackOn);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.24f, 0.27f, 0.34f, 1.0f), &trackOff);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), &thumb);

    const float swW = 42.0f;
    const float swH = 22.0f;
    const float swX = x + w - swW;
    const float swY = y + (rowH - swH) * 0.5f;
    const float textRight = swX - 14.0f;

    if (auto fmt = d2d_.createTextFormat(13.0f, true)) {
        fmt->SetParagraphAlignment(subtitle.empty() ? DWRITE_PARAGRAPH_ALIGNMENT_CENTER : DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        rt->DrawTextW(
            title.c_str(),
            static_cast<UINT32>(title.size()),
            fmt.Get(),
            D2D1::RectF(x, subtitle.empty() ? y : y + 1.0f, textRight, subtitle.empty() ? y + rowH : y + 20.0f),
            fg.Get());
    }
    if (!subtitle.empty()) {
        if (auto subFmt = d2d_.createTextFormat(11.5f, false)) {
            rt->DrawTextW(
                subtitle.c_str(),
                static_cast<UINT32>(subtitle.size()),
                subFmt.Get(),
                D2D1::RectF(x, y + 20.5f, textRight, y + rowH),
                muted.Get());
        }
    }

    const D2D1_ROUNDED_RECT track = D2D1::RoundedRect(D2D1::RectF(swX, swY, swX + swW, swY + swH), 11.0f, 11.0f);
    rt->FillRoundedRectangle(track, checked ? trackOn.Get() : trackOff.Get());

    const float thumbCx = checked ? (swX + swW - 11.0f) : (swX + 11.0f);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumbCx, swY + swH * 0.5f), 8.0f, 8.0f), thumb.Get());

    if (hits_) {
        hits_->push_back({hoverRect, hitId, std::move(onToggle)});
    }
    return y + rowH;
}

float SettingsWidgets::drawSegmentedRow(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    int baseHitId,
    const std::wstring& label,
    const std::vector<std::wstring>& options,
    int selectedIndex,
    std::function<void(int)> onSelect,
    int columnsPerRow) {
    const int n = static_cast<int>(options.size());
    const int cols = (columnsPerRow > 0) ? std::min(columnsPerRow, std::max(1, n)) : std::max(1, n);
    const int rows = (n + cols - 1) / cols;
    const float labelH = label.empty() ? 0.0f : 20.0f;
    const float btnH = 29.0f;
    const float gap = kControlGap;
    const float gridH = static_cast<float>(rows) * btnH + static_cast<float>(std::max(0, rows - 1)) * gap;
    const float endY = y + labelH + gridH;
    if (!rt) return endY;

    ComPtr<ID2D1SolidColorBrush> fg, pillBg, pillHover, pillActive, border, activeBorder;
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.15f, 0.175f, 0.225f, 1.0f), &pillBg);
    rt->CreateSolidColorBrush(EditorPalette::kBtnHover, &pillHover);
    rt->CreateSolidColorBrush(EditorPalette::kBtnActive, &pillActive);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);
    rt->CreateSolidColorBrush(EditorPalette::kAccent, &activeBorder);

    if (!label.empty()) {
        if (auto fmt = d2d_.createTextFormat(12.5f, true)) {
            rt->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()), fmt.Get(),
                          D2D1::RectF(x, y, x + w, y + 18.0f), fg.Get());
        }
    }

    const float gridTop = y + labelH;
    const float btnW = (w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);

    auto optFmt = d2d_.createTextFormat(12.0f, true);
    if (optFmt) {
        optFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        optFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    for (int i = 0; i < n; ++i) {
        const int r = i / cols;
        const int c = i % cols;
        const float bx = x + static_cast<float>(c) * (btnW + gap);
        const float by = gridTop + static_cast<float>(r) * (btnH + gap);
        // Clamp last column cleanly to x + w to avoid 0.5px float drift
        const float bxRight = (c == cols - 1) ? (x + w) : (bx + btnW);
        const D2D1_RECT_F rect = D2D1::RectF(bx, by, bxRight, by + btnH);
        const int hitId = baseHitId + i;
        const bool isSel = (i == selectedIndex);
        const bool isHov = (hoveredId_ == hitId);

        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 6.0f, 6.0f);
        rt->FillRoundedRectangle(rr, isSel ? pillActive.Get() : (isHov ? pillHover.Get() : pillBg.Get()));
        rt->DrawRoundedRectangle(rr, isSel ? activeBorder.Get() : border.Get(), 1.0f);

        if (optFmt) {
            rt->DrawTextW(options[static_cast<size_t>(i)].c_str(),
                          static_cast<UINT32>(options[static_cast<size_t>(i)].size()),
                          optFmt.Get(), rect, fg.Get());
        }
        if (hits_) {
            hits_->push_back({rect, hitId, [onSelect, i]() { if (onSelect) onSelect(i); }});
        }
    }
    return endY;
}

void SettingsWidgets::drawButton(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F rect,
    int hitId,
    const std::wstring& label,
    bool primary,
    std::function<void()> onClick) {
    if (!rt) return;
    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    const bool hovered = (hoveredId_ == hitId);
    if (primary) {
        rt->CreateSolidColorBrush(hovered ? EditorPalette::kPrimaryBtnHover : EditorPalette::kPrimaryBtn, &bg);
    } else {
        rt->CreateSolidColorBrush(hovered ? EditorPalette::kBtnHover : D2D1::ColorF(0.16f, 0.185f, 0.24f, 1.0f), &bg);
    }
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);

    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 6.0f, 6.0f);
    rt->FillRoundedRectangle(rr, bg.Get());
    if (!primary) rt->DrawRoundedRectangle(rr, border.Get(), 1.0f);

    if (auto fmt = d2d_.createTextFormat(12.5f, true)) {
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()), fmt.Get(), rect, fg.Get());
    }
    if (hits_) {
        hits_->push_back({rect, hitId, std::move(onClick)});
    }
}

float SettingsWidgets::drawKeyValueRow(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    const std::wstring& label,
    const std::wstring& pillText) const {
    const float rowH = 26.0f;
    if (!rt) return y + rowH;

    ComPtr<ID2D1SolidColorBrush> fg, muted, pillBg, border;
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.10f, 0.14f, 1.0f), &pillBg);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);

    const float pillW = std::min(196.0f, w * 0.45f);
    const D2D1_RECT_F pill = D2D1::RectF(x + w - pillW, y + 2.0f, x + w, y + rowH - 2.0f);

    if (auto fmt = d2d_.createTextFormat(12.5f, false)) {
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()), fmt.Get(),
                      D2D1::RectF(x, y, pill.left - 12.0f, y + rowH), muted.Get());
    }

    rt->FillRoundedRectangle(D2D1::RoundedRect(pill, 5.0f, 5.0f), pillBg.Get());
    rt->DrawRoundedRectangle(D2D1::RoundedRect(pill, 5.0f, 5.0f), border.Get(), 1.0f);
    if (auto kfmt = d2d_.createTextFormat(11.5f, true, L"Consolas")) {
        kfmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        kfmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt->DrawTextW(pillText.c_str(), static_cast<UINT32>(pillText.size()), kfmt.Get(), pill, fg.Get());
    }
    return y + rowH;
}

void SettingsWidgets::drawPathBox(ID2D1RenderTarget* rt, D2D1_RECT_F rect, const std::wstring& pathText) const {
    if (!rt) return;
    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.10f, 0.14f, 1.0f), &bg);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);

    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 6.0f, 6.0f);
    rt->FillRoundedRectangle(rr, bg.Get());
    rt->DrawRoundedRectangle(rr, border.Get(), 1.0f);

    if (auto fmt = d2d_.createTextFormat(12.0f, false, L"Consolas")) {
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        fmt->SetTrimming(&trim, nullptr);
        rt->DrawTextW(
            pathText.c_str(),
            static_cast<UINT32>(pathText.size()),
            fmt.Get(),
            D2D1::RectF(rect.left + 10.0f, rect.top, rect.right - 10.0f, rect.bottom),
            fg.Get());
    }
}

} // namespace fastsnip
