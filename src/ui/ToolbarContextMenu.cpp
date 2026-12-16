#include "ui/ToolbarContextMenu.h"

#include <algorithm>
#include <cmath>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
constexpr float kMinPopupW = 220.0f;
constexpr float kItemH = 26.0f;
constexpr float kSepH = 9.0f;
constexpr float kPadY = 5.0f;
constexpr float kIconBox = 18.0f;
constexpr float kIconLeftPad = 6.0f;
constexpr float kLabelLeftPad = 30.0f;
constexpr float kRightPad = 14.0f;
} // namespace

ToolbarContextMenu::ToolbarContextMenu(D2DContext& d2d) : d2d_(d2d) {}

void ToolbarContextMenu::dismiss() noexcept {
    open_ = false;
    items_.clear();
    hoveredIndex_ = -1;
    popupRect_ = {};
}

float ToolbarContextMenu::measureTextWidth(const std::wstring& text, IDWriteTextFormat* fmt) const {
    if (text.empty()) return 0.0f;
    if (d2d_.dwriteFactory() && fmt) {
        ComPtr<IDWriteTextLayout> layout;
        if (SUCCEEDED(d2d_.dwriteFactory()->CreateTextLayout(
                text.c_str(), static_cast<UINT32>(text.size()), fmt, 2000.0f, 32.0f, &layout)) &&
            layout) {
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(layout->GetMetrics(&m))) {
                return std::ceil(m.widthIncludingTrailingWhitespace);
            }
        }
    }
    return static_cast<float>(text.size()) * 7.2f;
}

void ToolbarContextMenu::openAt(
    float x,
    float y,
    float windowW,
    float windowH,
    ToolbarSlot clickedSlot,
    const ToolbarConfig& cfg) {
    items_.clear();
    hoveredIndex_ = -1;

    auto addItem = [&](const std::wstring& label, ToolbarMenuAction act, IconId icon, bool checked = false) {
        Item it;
        it.label = label;
        it.action = act;
        it.icon = icon;
        it.checked = checked;
        items_.push_back(std::move(it));
    };
    auto addSep = [&]() {
        Item it;
        it.isSeparator = true;
        items_.push_back(std::move(it));
    };

    if (clickedSlot != ToolbarSlot::None && cfg.isSlotVisible(clickedSlot)) {
        const wchar_t* name = ToolbarConfig::slotDisplayName(clickedSlot);
        if (name && name[0] != L'\0') {
            addItem(
                std::wstring(L"Hide \"") + name + L"\"",
                {ToolbarMenuActionKind::HideSlot, clickedSlot},
                IconId::CloseIcon,
                false);
            addSep();
        }
    }

    struct ToggleEntry {
        ToolbarSlot slot;
        const wchar_t* label;
        IconId icon;
    };
    static constexpr ToggleEntry kQuickToggles[] = {
        {ToolbarSlot::FreeTransform, L"Free Transform (Q)", IconId::TransformRegion},
        {ToolbarSlot::CloneStamp, L"Clone Stamp (S)", IconId::CloneStamp},
        {ToolbarSlot::LayersBtn, L"Layers Panel (Ctrl+L)", IconId::Layers},
        {ToolbarSlot::ResizeBtn, L"Resize Image", IconId::Resize},
        {ToolbarSlot::RotateButtons, L"Rotate 90° ↻ / ↺", IconId::RotateCW},
        {ToolbarSlot::FlipButtons, L"Flip Horizontal / Vertical", IconId::FlipH},
        {ToolbarSlot::ResetTransformBtn, L"Reset Transforms", IconId::ResetTransform},
        {ToolbarSlot::PasteBtn, L"Paste Image", IconId::Paste},
        {ToolbarSlot::PrintBtn, L"Print", IconId::Print},
        {ToolbarSlot::ImageInfoBtn, L"Image Info", IconId::Info},
        {ToolbarSlot::FullscreenBtn, L"Fullscreen", IconId::Fullscreen},
    };
    for (const auto& entry : kQuickToggles) {
        addItem(entry.label, {ToolbarMenuActionKind::ToggleSlot, entry.slot}, entry.icon, cfg.isSlotVisible(entry.slot));
    }

    addSep();
    addItem(L"Show All Editing Icons", {ToolbarMenuActionKind::ShowAllEditingIcons}, IconId::SelectAllIcon, false);
    addItem(L"Restore Default Toolbar", {ToolbarMenuActionKind::RestoreDefaults}, IconId::Undo, false);
    addSep();
    addItem(L"Customize Toolbar Icons...", {ToolbarMenuActionKind::OpenCustomizeSettings}, IconId::Settings, false);

    auto lblFmt = d2d_.createTextFormat(12.0f, false);
    if (lblFmt) lblFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    float maxLblW = 0.0f;
    float totalH = kPadY * 2.0f;
    for (const auto& it : items_) {
        totalH += it.isSeparator ? kSepH : kItemH;
        if (!it.isSeparator) {
            maxLblW = std::max(maxLblW, measureTextWidth(it.label, lblFmt.Get()));
        }
    }

    const float w = std::max(kMinPopupW, std::ceil(kLabelLeftPad + maxLblW + kRightPad + 8.0f));
    const float left = std::clamp(x, 6.0f, std::max(6.0f, windowW - w - 6.0f));
    const float top = std::clamp(y, 6.0f, std::max(6.0f, windowH - totalH - 6.0f));
    popupRect_ = D2D1::RectF(left, top, left + w, top + totalH);

    float cy = top + kPadY;
    for (auto& it : items_) {
        const float h = it.isSeparator ? kSepH : kItemH;
        it.rect = D2D1::RectF(left + 4.0f, cy, left + w - 4.0f, cy + h);
        if (!it.isSeparator) {
            const float iconTop = cy + (h - kIconBox) * 0.5f;
            it.iconRect = D2D1::RectF(
                it.rect.left + kIconLeftPad,
                iconTop,
                it.rect.left + kIconLeftPad + kIconBox,
                iconTop + kIconBox);
            it.labelRect = D2D1::RectF(it.rect.left + kLabelLeftPad, cy, it.rect.right - kRightPad, cy + h);
        }
        cy += h;
    }
    open_ = true;
}

void ToolbarContextMenu::render(ID2D1RenderTarget* rt) const {
    if (!rt || !open_) return;
    const auto& pal = EditorPalette::current();

    ComPtr<ID2D1SolidColorBrush> shadow, bg, border, sep, hover, text, onAccent, accent;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, pal.isDark ? 0.48f : 0.18f), &shadow);
    rt->CreateSolidColorBrush(pal.cardBg, &bg);
    rt->CreateSolidColorBrush(pal.border, &border);
    rt->CreateSolidColorBrush(pal.subtleLine, &sep);
    rt->CreateSolidColorBrush(pal.btnActive, &hover);
    rt->CreateSolidColorBrush(pal.text, &text);
    rt->CreateSolidColorBrush(pal.textOnAccent, &onAccent);
    rt->CreateSolidColorBrush(pal.accent, &accent);

    const D2D1_ROUNDED_RECT sh = D2D1::RoundedRect(
        D2D1::RectF(popupRect_.left + 2.0f, popupRect_.top + 4.0f, popupRect_.right + 3.0f, popupRect_.bottom + 5.0f),
        7.0f, 7.0f);
    const D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(popupRect_, 7.0f, 7.0f);
    rt->FillRoundedRectangle(sh, shadow.Get());
    rt->FillRoundedRectangle(panel, bg.Get());
    rt->DrawRoundedRectangle(panel, border.Get(), 1.0f);

    auto lblFmt = d2d_.createTextFormat(12.0f, false);
    if (lblFmt) {
        lblFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        lblFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        lblFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& it = items_[i];
        if (it.isSeparator) {
            const float midY = (it.rect.top + it.rect.bottom) * 0.5f;
            rt->DrawLine(
                D2D1::Point2F(popupRect_.left + 10.0f, midY),
                D2D1::Point2F(popupRect_.right - 10.0f, midY),
                sep.Get(), 1.0f);
            continue;
        }

        const bool isHov = (static_cast<int>(i) == hoveredIndex_);
        if (isHov) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(it.rect, 4.0f, 4.0f), hover.Get());
        }

        ID2D1SolidColorBrush* fg = isHov ? onAccent.Get() : text.Get();
        if (it.checked) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(it.iconRect, 4.0f, 4.0f), isHov ? onAccent.Get() : accent.Get());
        }
        if (it.icon.has_value()) {
            const D2D1_RECT_F g = D2D1::RectF(
                it.iconRect.left + 2.0f, it.iconRect.top + 2.0f,
                it.iconRect.right - 2.0f, it.iconRect.bottom - 2.0f);
            ID2D1SolidColorBrush* ib = it.checked ? (isHov ? accent.Get() : onAccent.Get()) : fg;
            drawVectorIcon(rt, d2d_.d2dFactory(), *it.icon, g, ib);
        }
        if (lblFmt) {
            rt->DrawTextW(it.label.c_str(), static_cast<UINT32>(it.label.size()), lblFmt.Get(), it.labelRect, fg);
        }
    }
}

bool ToolbarContextMenu::onMouseMove(float x, float y) {
    if (!open_) return false;
    int hit = -1;
    if (ptInRect(x, y, popupRect_)) {
        for (size_t i = 0; i < items_.size(); ++i) {
            if (!items_[i].isSeparator && ptInRect(x, y, items_[i].rect)) {
                hit = static_cast<int>(i);
                break;
            }
        }
    }
    if (hit != hoveredIndex_) {
        hoveredIndex_ = hit;
        return true;
    }
    return false;
}

void ToolbarContextMenu::onMouseLeave() {
    hoveredIndex_ = -1;
}

std::optional<ToolbarMenuAction> ToolbarContextMenu::onMouseDown(float x, float y, bool& consumed) {
    consumed = false;
    if (!open_) return std::nullopt;
    consumed = true;
    if (ptInRect(x, y, popupRect_)) {
        for (const auto& it : items_) {
            if (!it.isSeparator && ptInRect(x, y, it.rect)) {
                const ToolbarMenuAction act = it.action;
                dismiss();
                return act;
            }
        }
        return std::nullopt;
    }
    dismiss();
    return std::nullopt;
}

bool ToolbarContextMenu::hasAction(ToolbarMenuActionKind kind, ToolbarSlot slot) const noexcept {
    return rectForAction(kind, slot).has_value();
}

std::optional<D2D1_RECT_F> ToolbarContextMenu::rectForAction(ToolbarMenuActionKind kind, ToolbarSlot slot) const noexcept {
    for (const auto& it : items_) {
        if (!it.isSeparator && it.action.kind == kind &&
            (slot == ToolbarSlot::None || it.action.slot == slot)) {
            return it.rect;
        }
    }
    return std::nullopt;
}

bool ToolbarContextMenu::allItemsFitSingleLine() const {
    auto lblFmt = d2d_.createTextFormat(12.0f, false);
    if (lblFmt) lblFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    for (const auto& it : items_) {
        if (it.isSeparator) continue;
        const float need = measureTextWidth(it.label, lblFmt.Get());
        const float avail = it.labelRect.right - it.labelRect.left;
        if (need > avail + 1.0f) return false;
    }
    return true;
}

} // namespace fastsnip
