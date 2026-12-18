#include "ui/ViewerOverlayBar.h"

#include <algorithm>
#include <cmath>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
constexpr float kBarH = 42.0f;
constexpr float kBarBottomMargin = 16.0f;
constexpr float kBtnH = 30.0f;
constexpr float kIconBtnW = 30.0f;
constexpr float kBtnGap = 3.0f;
constexpr float kSepGap = 11.0f;
constexpr float kBarPadX = 10.0f;
} // namespace

ViewerOverlayBar::ViewerOverlayBar(D2DContext& d2d) : d2d_(d2d) {}

void ViewerOverlayBar::layout(D2D1_RECT_F viewport, const ViewerBarState& state) {
    viewport_ = viewport;
    items_.clear();
    positionText_.clear();
    positionRect_ = {};

    const float vpW = std::max(120.0f, viewport.right - viewport.left);
    const float vpH = std::max(80.0f, viewport.bottom - viewport.top);
    const bool canStep = state.hasDocument && (state.hasGallery || state.isMultiFrame);
    const bool compact = vpW < 700.0f;

    // 1. Subtle Left/Right edge chevrons for effortless photo flipping with mouse
    if (canStep && vpW >= 260.0f && vpH >= 160.0f) {
        const float barTopApprox = viewport.bottom - kBarBottomMargin - kBarH;
        const float cy = (viewport.top + std::max(viewport.top + 80.0f, barTopApprox)) * 0.5f;
        constexpr float kChevW = 38.0f;
        constexpr float kChevH = 58.0f;

        ButtonItem leftChev;
        leftChev.rect = D2D1::RectF(viewport.left + 12.0f, cy - kChevH * 0.5f, viewport.left + 12.0f + kChevW, cy + kChevH * 0.5f);
        leftChev.action = ViewerBarActionKind::PrevImage;
        leftChev.icon = IconId::ArrowLeft;
        leftChev.tooltip = state.isMultiFrame ? L"Previous Frame (Left)" : L"Previous Photo (Left)";
        leftChev.isEdgeChevron = true;
        items_.push_back(std::move(leftChev));

        ButtonItem rightChev;
        rightChev.rect = D2D1::RectF(viewport.right - 12.0f - kChevW, cy - kChevH * 0.5f, viewport.right - 12.0f, cy + kChevH * 0.5f);
        rightChev.action = ViewerBarActionKind::NextImage;
        rightChev.icon = IconId::ArrowRight;
        rightChev.tooltip = state.isMultiFrame ? L"Next Frame (Right)" : L"Next Photo (Right)";
        rightChev.isEdgeChevron = true;
        items_.push_back(std::move(rightChev));
    }

    // 2. Measure centered bottom floating pill bar contents
    struct SlotSpec {
        bool isSep = false;
        bool isPosText = false;
        ViewerBarActionKind action = ViewerBarActionKind::None;
        std::optional<IconId> icon;
        std::wstring label;
        std::wstring tooltip;
        float width = kIconBtnW;
        bool enabled = true;
        bool primary = false;
        bool active = false;
    };

    std::vector<SlotSpec> slots;
    auto pushIcon = [&](ViewerBarActionKind act, IconId ic, const wchar_t* tip, bool en = true, bool active = false) {
        SlotSpec s;
        s.action = act;
        s.icon = ic;
        s.tooltip = tip;
        s.width = kIconBtnW;
        s.enabled = en;
        s.active = active;
        slots.push_back(std::move(s));
    };
    auto pushPill = [&](ViewerBarActionKind act, std::optional<IconId> ic, std::wstring lbl, const wchar_t* tip, float w, bool en = true, bool primary = false) {
        SlotSpec s;
        s.action = act;
        s.icon = ic;
        s.label = std::move(lbl);
        s.tooltip = tip;
        s.width = w;
        s.enabled = en;
        s.primary = primary;
        slots.push_back(std::move(s));
    };
    auto pushSep = [&]() {
        SlotSpec s;
        s.isSep = true;
        s.width = kSepGap;
        slots.push_back(std::move(s));
    };

    if (canStep) {
        pushIcon(
            ViewerBarActionKind::PrevImage,
            IconId::ArrowLeft,
            state.isMultiFrame ? L"Previous Frame (Left)" : L"Previous Photo (Left / Backspace)",
            true);
        if (!state.positionLabel.empty()) {
            SlotSpec pos;
            pos.isPosText = true;
            pos.label = state.positionLabel;
            pos.width = std::clamp(static_cast<float>(state.positionLabel.size()) * 7.2f + 14.0f, 48.0f, 118.0f);
            slots.push_back(std::move(pos));
        }
        pushIcon(
            ViewerBarActionKind::NextImage,
            IconId::ArrowRight,
            state.isMultiFrame ? L"Next Frame (Right)" : L"Next Photo (Right / Space)",
            true);
        pushSep();
    }

    pushIcon(ViewerBarActionKind::ZoomOut, IconId::ZoomOut, L"Zoom Out (-)", state.hasDocument);
    const std::wstring pct = state.hasDocument
        ? (std::to_wstring(static_cast<int>(std::round(state.zoom * 100.0f))) + L"%")
        : L"--";
    pushPill(ViewerBarActionKind::Zoom100, std::nullopt, pct, L"Actual Size 100% (1)", 46.0f, state.hasDocument);
    pushIcon(ViewerBarActionKind::ZoomIn, IconId::ZoomIn, L"Zoom In (+)", state.hasDocument);
    pushIcon(ViewerBarActionKind::ZoomFit, IconId::ZoomFit, L"Fit to Window (0)", state.hasDocument);

    if (!compact) {
        pushSep();
        pushIcon(ViewerBarActionKind::RotateCCW, IconId::RotateCCW, L"Rotate 90° ↺ (Ctrl+Left)", state.hasDocument);
        pushIcon(ViewerBarActionKind::RotateCW, IconId::RotateCW, L"Rotate 90° ↻ (Ctrl+Right)", state.hasDocument);
        pushSep();
        pushIcon(ViewerBarActionKind::CopyImage, IconId::Copy, L"Copy Image (Ctrl+C)", state.hasDocument);
        pushIcon(ViewerBarActionKind::PrintImage, IconId::Print, L"Print (Ctrl+P)", state.hasDocument);
        pushIcon(ViewerBarActionKind::ImageInfo, IconId::Info, L"Image Info & EXIF (Alt+Enter / I)", state.hasDocument);
        pushIcon(ViewerBarActionKind::ToggleFullscreen, IconId::Fullscreen, L"Fullscreen (F11)", true, state.isFullscreen);
    }

    pushSep();
    pushPill(ViewerBarActionKind::EnterEditMode, IconId::Pen, L"Edit", L"Switch to Full Editor (E / Ctrl+E)", 68.0f, state.hasDocument, true);

    float contentW = 0.0f;
    for (size_t i = 0; i < slots.size(); ++i) {
        contentW += slots[i].width;
        if (i + 1 < slots.size() && !slots[i].isSep && !slots[i + 1].isSep) {
            contentW += kBtnGap;
        }
    }

    const float barW = std::min(vpW - 24.0f, contentW + kBarPadX * 2.0f);
    const float barL = viewport.left + (vpW - barW) * 0.5f;
    const float barB = viewport.bottom - kBarBottomMargin;
    const float barT = barB - kBarH;
    barRect_ = D2D1::RectF(barL, barT, barL + barW, barB);

    float x = barL + kBarPadX;
    const float btnY = barT + (kBarH - kBtnH) * 0.5f;
    for (size_t i = 0; i < slots.size(); ++i) {
        const auto& s = slots[i];
        if (s.isSep) {
            x += s.width;
            continue;
        }
        if (s.isPosText) {
            positionText_ = s.label;
            positionRect_ = D2D1::RectF(x, barT, x + s.width, barB);
            x += s.width;
            if (i + 1 < slots.size() && !slots[i + 1].isSep) x += kBtnGap;
            continue;
        }
        ButtonItem item;
        item.rect = D2D1::RectF(x, btnY, x + s.width, btnY + kBtnH);
        item.action = s.action;
        item.icon = s.icon;
        item.label = s.label;
        item.tooltip = s.tooltip;
        item.enabled = s.enabled;
        item.primary = s.primary && s.enabled;
        item.active = s.active && s.enabled;
        items_.push_back(std::move(item));
        x += s.width;
        if (i + 1 < slots.size() && !slots[i + 1].isSep) x += kBtnGap;
    }

    if (hoverIndex_ >= static_cast<int>(items_.size())) {
        hoverIndex_ = -1;
    }
}

void ViewerOverlayBar::render(ID2D1RenderTarget* rt, const ViewerBarState& /*state*/) const {
    if (!rt) return;
    const auto& pal = EditorPalette::current();

    ComPtr<ID2D1SolidColorBrush> barBg, shadowBr, border, hoverBr, activeBr, primaryBr, primaryHoverBr, textBr, mutedBr, onAccentBr, chevBg, chevHoverBg;
    rt->CreateSolidColorBrush(
        D2D1::ColorF(pal.barBg.r, pal.barBg.g, pal.barBg.b, pal.isDark ? 0.92f : 0.94f), &barBg);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, pal.isDark ? 0.42f : 0.16f), &shadowBr);
    rt->CreateSolidColorBrush(pal.border, &border);
    rt->CreateSolidColorBrush(pal.btnHover, &hoverBr);
    rt->CreateSolidColorBrush(pal.btnActive, &activeBr);
    rt->CreateSolidColorBrush(pal.primaryBtn, &primaryBr);
    rt->CreateSolidColorBrush(pal.primaryBtnHover, &primaryHoverBr);
    rt->CreateSolidColorBrush(pal.text, &textBr);
    rt->CreateSolidColorBrush(pal.mutedText, &mutedBr);
    rt->CreateSolidColorBrush(pal.textOnAccent, &onAccentBr);
    rt->CreateSolidColorBrush(
        D2D1::ColorF(pal.barBg.r, pal.barBg.g, pal.barBg.b, pal.isDark ? 0.62f : 0.72f), &chevBg);
    rt->CreateSolidColorBrush(
        D2D1::ColorF(pal.barBg.r, pal.barBg.g, pal.barBg.b, pal.isDark ? 0.92f : 0.96f), &chevHoverBg);

    // 1. Floating bottom bar shadow + pill container
    const D2D1_ROUNDED_RECT sh = D2D1::RoundedRect(
        D2D1::RectF(barRect_.left + 1.0f, barRect_.top + 3.0f, barRect_.right + 2.0f, barRect_.bottom + 4.0f),
        10.0f, 10.0f);
    const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(barRect_, 10.0f, 10.0f);
    rt->FillRoundedRectangle(sh, shadowBr.Get());
    rt->FillRoundedRectangle(pill, barBg.Get());
    rt->DrawRoundedRectangle(pill, border.Get(), 1.0f);

    auto lblFmt = d2d_.createTextFormat(12.0f, true);
    auto posFmt = d2d_.createTextFormat(11.5f, true, L"Consolas");
    if (lblFmt) {
        lblFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        lblFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        lblFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    if (posFmt) {
        posFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        posFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        posFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    if (!positionText_.empty() && posFmt) {
        rt->DrawTextW(
            positionText_.c_str(),
            static_cast<UINT32>(positionText_.size()),
            posFmt.Get(),
            positionRect_,
            mutedBr.Get());
    }

    // 2. Render all buttons (including left/right edge chevrons)
    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        const bool isHov = (static_cast<int>(i) == hoverIndex_) && item.enabled;

        if (item.isEdgeChevron) {
            const D2D1_ROUNDED_RECT cr = D2D1::RoundedRect(item.rect, 9.0f, 9.0f);
            rt->FillRoundedRectangle(cr, isHov ? chevHoverBg.Get() : chevBg.Get());
            rt->DrawRoundedRectangle(cr, border.Get(), isHov ? 1.2f : 0.8f);
            if (item.icon.has_value() && d2d_.d2dFactory()) {
                const float cx = (item.rect.left + item.rect.right) * 0.5f;
                const float cy = (item.rect.top + item.rect.bottom) * 0.5f;
                drawVectorIcon(
                    rt, d2d_.d2dFactory(), *item.icon,
                    D2D1::RectF(cx - 8.5f, cy - 8.5f, cx + 8.5f, cy + 8.5f),
                    isHov ? textBr.Get() : mutedBr.Get());
            }
            continue;
        }

        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(item.rect, 6.0f, 6.0f);
        if (item.primary) {
            rt->FillRoundedRectangle(rr, isHov ? primaryHoverBr.Get() : primaryBr.Get());
        } else if (item.active) {
            rt->FillRoundedRectangle(rr, activeBr.Get());
        } else if (isHov) {
            rt->FillRoundedRectangle(rr, hoverBr.Get());
        }

        ID2D1SolidColorBrush* fg = (item.primary || item.active)
            ? onAccentBr.Get()
            : (item.enabled ? textBr.Get() : mutedBr.Get());

        if (item.icon.has_value() && item.label.empty() && d2d_.d2dFactory()) {
            const float cx = (item.rect.left + item.rect.right) * 0.5f;
            const float cy = (item.rect.top + item.rect.bottom) * 0.5f;
            drawVectorIcon(
                rt, d2d_.d2dFactory(), *item.icon,
                D2D1::RectF(cx - 8.0f, cy - 8.0f, cx + 8.0f, cy + 8.0f),
                fg);
        } else if (item.icon.has_value() && !item.label.empty()) {
            const float cy = (item.rect.top + item.rect.bottom) * 0.5f;
            if (d2d_.d2dFactory()) {
                drawVectorIcon(
                    rt, d2d_.d2dFactory(), *item.icon,
                    D2D1::RectF(item.rect.left + 9.0f, cy - 6.5f, item.rect.left + 22.0f, cy + 6.5f),
                    fg);
            }
            if (lblFmt) {
                rt->DrawTextW(
                    item.label.c_str(),
                    static_cast<UINT32>(item.label.size()),
                    lblFmt.Get(),
                    D2D1::RectF(item.rect.left + 24.0f, item.rect.top, item.rect.right - 6.0f, item.rect.bottom),
                    fg);
            }
        } else if (!item.label.empty() && lblFmt) {
            rt->DrawTextW(item.label.c_str(), static_cast<UINT32>(item.label.size()), lblFmt.Get(), item.rect, fg);
        }
    }
}

void ViewerOverlayBar::renderTooltip(ID2D1RenderTarget* rt, float windowWidth) const {
    if (!rt || hoverIndex_ < 0 || static_cast<size_t>(hoverIndex_) >= items_.size()) return;
    const auto& item = items_[static_cast<size_t>(hoverIndex_)];
    if (item.tooltip.empty()) return;

    auto fmt = d2d_.createTextFormat(11.5f, false);
    if (!fmt || !d2d_.dwriteFactory()) return;
    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(d2d_.dwriteFactory()->CreateTextLayout(
            item.tooltip.c_str(), static_cast<UINT32>(item.tooltip.size()), fmt.Get(), 420.0f, 24.0f, &layout)) ||
        !layout) {
        return;
    }
    DWRITE_TEXT_METRICS tm{};
    layout->GetMetrics(&tm);

    const float tw = std::ceil(tm.widthIncludingTrailingWhitespace) + 16.0f;
    const float th = 24.0f;
    const float anchorX = (item.rect.left + item.rect.right) * 0.5f;
    const float tx = std::clamp(anchorX - tw * 0.5f, 8.0f, std::max(8.0f, windowWidth - tw - 8.0f));
    const float ty = item.isEdgeChevron ? (item.rect.bottom + 8.0f) : (barRect_.top - th - 8.0f);

    const auto& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(pal.tooltipBg, &bg);
    rt->CreateSolidColorBrush(pal.border, &border);
    rt->CreateSolidColorBrush(pal.tooltipText, &fg);

    const D2D1_RECT_F tr = D2D1::RectF(tx, ty, tx + tw, ty + th);
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(tr, 5.0f, 5.0f);
    rt->FillRoundedRectangle(rr, bg.Get());
    rt->DrawRoundedRectangle(rr, border.Get(), 1.0f);
    rt->DrawTextW(item.tooltip.c_str(), static_cast<UINT32>(item.tooltip.size()), fmt.Get(), tr, fg.Get());
}

bool ViewerOverlayBar::onMouseMove(float x, float y) {
    int next = -1;
    for (size_t i = 0; i < items_.size(); ++i) {
        if (containsPt(items_[i].rect, x, y)) {
            next = static_cast<int>(i);
            break;
        }
    }
    const bool changed = (next != hoverIndex_);
    hoverIndex_ = next;
    return changed;
}

void ViewerOverlayBar::onMouseLeave() {
    hoverIndex_ = -1;
}

std::optional<ViewerBarActionKind> ViewerOverlayBar::onMouseDown(float x, float y) const {
    for (const auto& item : items_) {
        if (containsPt(item.rect, x, y)) {
            if (item.enabled) return item.action;
            return ViewerBarActionKind::None;
        }
    }
    if (containsPt(barRect_, x, y)) {
        return ViewerBarActionKind::None; // Swallow stray clicks inside pill bar background
    }
    return std::nullopt;
}

bool ViewerOverlayBar::isPointOverControls(float x, float y) const noexcept {
    if (containsPt(barRect_, x, y)) return true;
    for (const auto& item : items_) {
        if (containsPt(item.rect, x, y)) return true;
    }
    return false;
}

bool ViewerOverlayBar::hasAction(ViewerBarActionKind kind) const noexcept {
    for (const auto& item : items_) {
        if (item.action == kind) return true;
    }
    return false;
}

D2D1_RECT_F ViewerOverlayBar::rectForAction(ViewerBarActionKind kind) const noexcept {
    for (const auto& item : items_) {
        if (item.action == kind) return item.rect;
    }
    return {};
}

} // namespace fastsnip
