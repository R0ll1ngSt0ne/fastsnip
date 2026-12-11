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

void SettingsWidgets::drawPageHeader(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    const std::wstring& title,
    const std::wstring& subtitle) const {
    ComPtr<ID2D1SolidColorBrush> fg, muted, border;
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);

    if (auto fmt = d2d_.createTextFormat(20.0f, true)) {
        rt->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()), fmt.Get(), D2D1::RectF(x, y, x + w, y + 28.0f), fg.Get());
    }
    if (auto subFmt = d2d_.createTextFormat(12.5f, false)) {
        rt->DrawTextW(subtitle.c_str(), static_cast<UINT32>(subtitle.size()), subFmt.Get(), D2D1::RectF(x, y + 30.0f, x + w, y + 50.0f), muted.Get());
    }
    rt->DrawLine(D2D1::Point2F(x, y + 56.0f), D2D1::Point2F(x + w, y + 56.0f), border.Get(), 1.0f);
}

void SettingsWidgets::drawSectionCard(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    float h,
    const std::wstring& label) const {
    ComPtr<ID2D1SolidColorBrush> bg, border, accent;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.115f, 0.135f, 0.175f, 1.0f), &bg);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);
    rt->CreateSolidColorBrush(EditorPalette::kAccent, &accent);

    const D2D1_ROUNDED_RECT card = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), 8.0f, 8.0f);
    rt->FillRoundedRectangle(card, bg.Get());
    rt->DrawRoundedRectangle(card, border.Get(), 1.0f);

    if (!label.empty()) {
        if (auto fmt = d2d_.createTextFormat(11.5f, true)) {
            rt->DrawTextW(
                label.c_str(),
                static_cast<UINT32>(label.size()),
                fmt.Get(),
                D2D1::RectF(x + 14.0f, y + 10.0f, x + w - 14.0f, y + 26.0f),
                accent.Get());
        }
    }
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
    const float rowH = subtitle.empty() ? 34.0f : 44.0f;
    const D2D1_RECT_F rowRect = D2D1::RectF(x, y, x + w, y + rowH);
    const bool hovered = (hoveredId_ == hitId);

    if (hovered) {
        ComPtr<ID2D1SolidColorBrush> hoverBg;
        rt->CreateSolidColorBrush(D2D1::ColorF(0.16f, 0.19f, 0.25f, 0.85f), &hoverBg);
        rt->FillRoundedRectangle(D2D1::RoundedRect(rowRect, 6.0f, 6.0f), hoverBg.Get());
    }

    ComPtr<ID2D1SolidColorBrush> fg, muted, trackOn, trackOff, thumb;
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
    rt->CreateSolidColorBrush(EditorPalette::kPrimaryBtn, &trackOn);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.24f, 0.27f, 0.34f, 1.0f), &trackOff);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), &thumb);

    const float textRight = x + w - 62.0f;
    if (auto fmt = d2d_.createTextFormat(13.0f, true)) {
        rt->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()), fmt.Get(),
                      D2D1::RectF(x + 8.0f, y + (subtitle.empty() ? 8.0f : 4.0f), textRight, y + 24.0f), fg.Get());
    }
    if (!subtitle.empty()) {
        if (auto subFmt = d2d_.createTextFormat(11.5f, false)) {
            rt->DrawTextW(subtitle.c_str(), static_cast<UINT32>(subtitle.size()), subFmt.Get(),
                          D2D1::RectF(x + 8.0f, y + 23.0f, textRight, y + rowH - 2.0f), muted.Get());
        }
    }

    // Modern pill switch
    const float swW = 42.0f;
    const float swH = 22.0f;
    const float swX = x + w - swW - 8.0f;
    const float swY = y + (rowH - swH) * 0.5f;
    const D2D1_ROUNDED_RECT track = D2D1::RoundedRect(D2D1::RectF(swX, swY, swX + swW, swY + swH), 11.0f, 11.0f);
    rt->FillRoundedRectangle(track, checked ? trackOn.Get() : trackOff.Get());

    const float thumbCx = checked ? (swX + swW - 11.0f) : (swX + 11.0f);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumbCx, swY + swH * 0.5f), 8.0f, 8.0f), thumb.Get());

    if (hits_) {
        hits_->push_back({rowRect, hitId, std::move(onToggle)});
    }
    return y + rowH + 6.0f;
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
    ComPtr<ID2D1SolidColorBrush> fg, pillBg, pillHover, pillActive, border;
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.15f, 0.175f, 0.225f, 1.0f), &pillBg);
    rt->CreateSolidColorBrush(EditorPalette::kBtnHover, &pillHover);
    rt->CreateSolidColorBrush(EditorPalette::kBtnActive, &pillActive);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);

    if (auto fmt = d2d_.createTextFormat(12.5f, true)) {
        rt->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()), fmt.Get(),
                      D2D1::RectF(x + 8.0f, y, x + w - 8.0f, y + 20.0f), fg.Get());
    }
    y += 24.0f;

    const int n = static_cast<int>(options.size());
    const int cols = (columnsPerRow > 0) ? std::min(columnsPerRow, std::max(1, n)) : std::max(1, n);
    const int rows = (n + cols - 1) / cols;
    const float gap = 6.0f;
    const float btnW = (w - 16.0f - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    const float btnH = 30.0f;

    auto optFmt = d2d_.createTextFormat(12.0f, true);
    if (optFmt) {
        optFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        optFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    for (int i = 0; i < n; ++i) {
        const int r = i / cols;
        const int c = i % cols;
        const float bx = x + 8.0f + static_cast<float>(c) * (btnW + gap);
        const float by = y + static_cast<float>(r) * (btnH + gap);
        const D2D1_RECT_F rect = D2D1::RectF(bx, by, bx + btnW, by + btnH);
        const int hitId = baseHitId + i;
        const bool isSel = (i == selectedIndex);
        const bool isHov = (hoveredId_ == hitId);

        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 6.0f, 6.0f);
        rt->FillRoundedRectangle(rr, isSel ? pillActive.Get() : (isHov ? pillHover.Get() : pillBg.Get()));
        rt->DrawRoundedRectangle(rr, border.Get(), 1.0f);

        if (optFmt) {
            rt->DrawTextW(options[static_cast<size_t>(i)].c_str(),
                          static_cast<UINT32>(options[static_cast<size_t>(i)].size()),
                          optFmt.Get(), rect, fg.Get());
        }
        if (hits_) {
            hits_->push_back({rect, hitId, [onSelect, i]() { if (onSelect) onSelect(i); }});
        }
    }

    return y + static_cast<float>(rows) * (btnH + gap) + 4.0f;
}

void SettingsWidgets::drawButton(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F rect,
    int hitId,
    const std::wstring& label,
    bool primary,
    std::function<void()> onClick) {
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
    ComPtr<ID2D1SolidColorBrush> fg, muted, pillBg, border;
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.10f, 0.14f, 1.0f), &pillBg);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);

    const float rowH = 28.0f;
    if (auto fmt = d2d_.createTextFormat(12.0f, false)) {
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()), fmt.Get(),
                      D2D1::RectF(x + 8.0f, y, x + w - 190.0f, y + rowH), muted.Get());
    }
    const D2D1_RECT_F pill = D2D1::RectF(x + w - 184.0f, y + 2.0f, x + w - 8.0f, y + rowH - 2.0f);
    rt->FillRoundedRectangle(D2D1::RoundedRect(pill, 5.0f, 5.0f), pillBg.Get());
    rt->DrawRoundedRectangle(D2D1::RoundedRect(pill, 5.0f, 5.0f), border.Get(), 1.0f);
    if (auto kfmt = d2d_.createTextFormat(11.5f, true, L"Consolas")) {
        kfmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        kfmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt->DrawTextW(pillText.c_str(), static_cast<UINT32>(pillText.size()), kfmt.Get(), pill, fg.Get());
    }
    return y + rowH + 4.0f;
}

void SettingsWidgets::drawPathBox(ID2D1RenderTarget* rt, D2D1_RECT_F rect, const std::wstring& pathText) const {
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
