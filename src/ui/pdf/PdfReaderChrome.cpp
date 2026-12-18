#include "ui/pdf/PdfReaderChrome.h"

#include <algorithm>
#include <cmath>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

PdfReaderChrome::PdfReaderChrome(D2DContext& d2d) : d2d_(d2d) {}

void PdfReaderChrome::layout(float windowW, float windowH, const PdfChromeState& state) {
    items_.clear();
    dividerXs_.clear();
    isFullscreenPill_ = state.isFullscreen;

    const int zoomPct = std::max(1, static_cast<int>(std::lround(state.zoom * 100.0f)));
    const std::wstring zoomLabel = std::to_wstring(zoomPct) + L"%";
    const std::wstring pageLabel = state.hasDocument
                                       ? (std::to_wstring(state.currentPage1Based) + L" / " + std::to_wstring(state.totalPages))
                                       : L"— / —";

    IconId viewModeIcon = IconId::ContinuousScroll;
    std::wstring viewModeTip = L"View Mode: Continuous Scroll (click to switch)";
    if (state.viewMode == PdfViewMode::SinglePage) {
        viewModeIcon = IconId::SinglePage;
        viewModeTip = L"View Mode: Single Page (click to switch)";
    } else if (state.viewMode == PdfViewMode::TwoPageFacing) {
        viewModeIcon = IconId::TwoPageSpread;
        viewModeTip = L"View Mode: Two-Page Spread (click to switch)";
    }

    if (state.isFullscreen) {
        // Minimal floating bottom HUD pill in Fullscreen mode
        constexpr float kBtnH = 30.0f;
        constexpr float kPadX = 10.0f;
        constexpr float kGap = 4.0f;

        struct Spec {
            PdfChromeActionKind action;
            std::optional<IconId> icon;
            std::wstring label;
            std::wstring tip;
            float w;
            bool enabled;
            bool active;
            bool primary;
        };

        std::vector<Spec> specs = {
            {PdfChromeActionKind::PrevPage, IconId::ArrowLeft, L"", L"Previous Page (PageUp)", 30.0f, state.hasDocument && state.currentPage1Based > 1, false, false},
            {PdfChromeActionKind::GoToPage, std::nullopt, pageLabel, L"Go to Page (Ctrl+G)", 74.0f, state.hasDocument, false, false},
            {PdfChromeActionKind::NextPage, IconId::ArrowRight, L"", L"Next Page (PageDown)", 30.0f, state.hasDocument && state.currentPage1Based < state.totalPages, false, false},
            {PdfChromeActionKind::ZoomOut, IconId::ZoomOut, L"", L"Zoom Out (Ctrl+-)", 30.0f, state.hasDocument, false, false},
            {PdfChromeActionKind::Zoom100, std::nullopt, zoomLabel, L"Reset 100% (Ctrl+1)", 48.0f, state.hasDocument, false, false},
            {PdfChromeActionKind::ZoomIn, IconId::ZoomIn, L"", L"Zoom In (Ctrl++)", 30.0f, state.hasDocument, false, false},
            {PdfChromeActionKind::FitWidth, IconId::FitWidth, L"", L"Fit Width (Ctrl+0)", 30.0f, state.hasDocument, state.zoomMode == PdfZoomMode::FitWidth, false},
            {PdfChromeActionKind::ToggleSearch, IconId::Search, L"", L"Find in PDF (Ctrl+F)", 30.0f, state.hasDocument, state.searchOpen, false},
            {PdfChromeActionKind::ToggleFullscreen, IconId::Fullscreen, L"", L"Exit Fullscreen (F11 / Esc)", 30.0f, true, true, false},
        };

        float totalW = kPadX * 2.0f;
        for (size_t i = 0; i < specs.size(); ++i) {
            totalW += specs[i].w;
            if (i + 1 < specs.size()) totalW += kGap;
        }
        const float pillH = 42.0f;
        const float left = std::max(12.0f, (windowW - totalW) * 0.5f);
        const float top = std::max(12.0f, windowH - pillH - 16.0f);
        barRect_ = D2D1::RectF(left, top, left + totalW, top + pillH);

        float x = left + kPadX;
        const float by = top + (pillH - kBtnH) * 0.5f;
        for (const auto& sp : specs) {
            items_.push_back({D2D1::RectF(x, by, x + sp.w, by + kBtnH), sp.action, sp.icon, sp.label, sp.tip, sp.enabled, sp.active, sp.primary});
            x += sp.w + kGap;
        }
        if (hoverIdx_ >= static_cast<int>(items_.size())) hoverIdx_ = -1;
        return;
    }

    // Standard 42 px Full Top Bar
    barRect_ = D2D1::RectF(0.0f, 0.0f, windowW, kTopBarH);
    constexpr float kBtnH = 28.0f;
    const float by = (kTopBarH - kBtnH) * 0.5f;
    constexpr float kGap = 3.0f;

    auto addBtn = [&](float& x, float w, PdfChromeActionKind act, std::optional<IconId> icon,
                      std::wstring label, std::wstring tip, bool enabled, bool active = false, bool primary = false) {
        items_.push_back({D2D1::RectF(x, by, x + w, by + kBtnH), act, icon, std::move(label), std::move(tip), enabled, active, primary});
        x += w + kGap;
    };
    auto addDiv = [&](float& x) {
        x += 3.0f;
        dividerXs_.push_back(x);
        x += 7.0f;
    };

    // Left cluster: Sidebar, Open, Back/Forward, Page Stepper & Jump
    float lx = 8.0f;
    addBtn(lx, 30.0f, PdfChromeActionKind::ToggleSidebar, IconId::Sidebar, L"", L"Toggle Pages & Bookmarks Sidebar (Ctrl+B)", state.hasDocument, state.sidebarOpen);
    addBtn(lx, 30.0f, PdfChromeActionKind::OpenPdf, IconId::Folder, L"", L"Open PDF… (Ctrl+O)", true);
    addDiv(lx);
    addBtn(lx, 26.0f, PdfChromeActionKind::NavBack, IconId::ArrowLeft, L"", L"Back to Previous View (Alt+Left)", state.canNavBack);
    addBtn(lx, 26.0f, PdfChromeActionKind::NavForward, IconId::ArrowRight, L"", L"Forward (Alt+Right)", state.canNavForward);
    addDiv(lx);
    addBtn(lx, 26.0f, PdfChromeActionKind::PrevPage, IconId::MoveUp, L"", L"Previous Page (PageUp)", state.hasDocument && state.currentPage1Based > 1);
    addBtn(lx, 74.0f, PdfChromeActionKind::GoToPage, std::nullopt, pageLabel, L"Go to Page… (Ctrl+G)", state.hasDocument);
    addBtn(lx, 26.0f, PdfChromeActionKind::NextPage, IconId::MoveDown, L"", L"Next Page (PageDown)", state.hasDocument && state.currentPage1Based < state.totalPages);

    // Right cluster (placed right-to-left)
    float rx = windowW - 8.0f;
    auto addRightBtn = [&](float w, PdfChromeActionKind act, std::optional<IconId> icon,
                           std::wstring label, std::wstring tip, bool enabled, bool active = false, bool primary = false) {
        rx -= w;
        items_.push_back({D2D1::RectF(rx, by, rx + w, by + kBtnH), act, icon, std::move(label), std::move(tip), enabled, active, primary});
        rx -= kGap;
    };

    addRightBtn(84.0f, PdfChromeActionKind::SnipPageToEditor, IconId::Pen, L"Markup", L"Send Current Page to FastSnip Editor (E)", state.hasDocument, false, true);
    addRightBtn(30.0f, PdfChromeActionKind::OpenSettings, IconId::Settings, L"", L"FastSnip Settings", true);
    addRightBtn(30.0f, PdfChromeActionKind::ToggleFullscreen, IconId::Fullscreen, L"", L"Fullscreen Reader (F11)", state.hasDocument, state.isFullscreen);
    addRightBtn(30.0f, PdfChromeActionKind::DocumentInfo, IconId::Info, L"", L"Document Properties (Alt+Enter)", state.hasDocument);
    addRightBtn(30.0f, PdfChromeActionKind::PrintPdf, IconId::Print, L"", L"Print PDF… (Ctrl+P)", state.hasDocument);
    addRightBtn(30.0f, PdfChromeActionKind::ToggleSearch, IconId::Search, L"", L"Find in PDF (Ctrl+F)", state.hasDocument, state.searchOpen);

    // Center cluster: Zoom, Fit, ViewMode, Rotate, Dark Paper (centered in remaining space if wide enough)
    struct CenterSpec {
        float w;
        PdfChromeActionKind act;
        std::optional<IconId> icon;
        std::wstring label;
        std::wstring tip;
        bool active;
        bool dividerBefore;
    };
    std::vector<CenterSpec> centerSpecs = {
        {28.0f, PdfChromeActionKind::ZoomOut, IconId::ZoomOut, L"", L"Zoom Out (Ctrl+-)", false, false},
        {48.0f, PdfChromeActionKind::Zoom100, std::nullopt, zoomLabel, L"Actual Size 100% (Ctrl+1)", state.zoomMode == PdfZoomMode::Custom && std::abs(state.zoom - 1.0f) < 0.02f, false},
        {28.0f, PdfChromeActionKind::ZoomIn, IconId::ZoomIn, L"", L"Zoom In (Ctrl++)", false, false},
        {28.0f, PdfChromeActionKind::FitWidth, IconId::FitWidth, L"", L"Fit Page Width (Ctrl+0)", state.zoomMode == PdfZoomMode::FitWidth, true},
        {28.0f, PdfChromeActionKind::FitPage, IconId::ZoomFit, L"", L"Fit Whole Page (Ctrl+2)", state.zoomMode == PdfZoomMode::FitPage, false},
        {28.0f, PdfChromeActionKind::CycleViewMode, viewModeIcon, L"", viewModeTip, false, true},
        {28.0f, PdfChromeActionKind::RotateCCW, IconId::RotateCCW, L"", L"Rotate Counter-Clockwise (Ctrl+Shift+R)", false, true},
        {28.0f, PdfChromeActionKind::RotateCW, IconId::RotateCW, L"", L"Rotate Clockwise (Ctrl+R)", false, false},
        {28.0f, PdfChromeActionKind::ToggleDarkPaper, IconId::Moon, L"", L"Toggle Dark Reading Paper (Ctrl+I)", state.darkPaper, true},
    };

    float centerW = 0.0f;
    for (size_t i = 0; i < centerSpecs.size(); ++i) {
        if (centerSpecs[i].dividerBefore) centerW += 10.0f;
        centerW += centerSpecs[i].w;
        if (i + 1 < centerSpecs.size()) centerW += kGap;
    }

    const float gapLeft = lx + 8.0f;
    const float gapRight = rx - 8.0f;
    if (gapRight - gapLeft >= 120.0f) {
        float cx = std::max(gapLeft, (windowW - centerW) * 0.5f);
        if (cx + centerW > gapRight) {
            cx = gapLeft;
        }
        for (const auto& sp : centerSpecs) {
            if (sp.dividerBefore) {
                if (cx + 10.0f + sp.w > gapRight) break;
                addDiv(cx);
            }
            if (cx + sp.w > gapRight) break;
            addBtn(cx, sp.w, sp.act, sp.icon, sp.label, sp.tip, state.hasDocument, sp.active);
        }
    }

    if (hoverIdx_ >= static_cast<int>(items_.size())) hoverIdx_ = -1;
}

void PdfReaderChrome::render(ID2D1RenderTarget* rt, float windowW, float /*windowH*/, const PdfChromeState& /*state*/) const {
    if (!rt) return;

    const UiPalette& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> bgBrush, pillBrush, shadowBrush, borderBrush, subtleBrush,
        btnHoverBrush, btnActiveBrush, primaryBrush, primaryHoverBrush, textBrush, mutedBrush, onAccentBrush, accentBrush;
    rt->CreateSolidColorBrush(pal.barBg, &bgBrush);
    rt->CreateSolidColorBrush(pal.pillBg, &pillBrush);
    rt->CreateSolidColorBrush(pal.canvasShadow, &shadowBrush);
    rt->CreateSolidColorBrush(pal.border, &borderBrush);
    rt->CreateSolidColorBrush(pal.subtleLine, &subtleBrush);
    rt->CreateSolidColorBrush(pal.btnHover, &btnHoverBrush);
    rt->CreateSolidColorBrush(pal.btnActive, &btnActiveBrush);
    rt->CreateSolidColorBrush(pal.primaryBtn, &primaryBrush);
    rt->CreateSolidColorBrush(pal.primaryBtnHover, &primaryHoverBrush);
    rt->CreateSolidColorBrush(pal.text, &textBrush);
    rt->CreateSolidColorBrush(pal.mutedText, &mutedBrush);
    rt->CreateSolidColorBrush(pal.textOnAccent, &onAccentBrush);
    rt->CreateSolidColorBrush(pal.accent, &accentBrush);

    if (isFullscreenPill_) {
        D2D1_RECT_F shadowR = barRect_;
        shadowR.top += 2.0f;
        shadowR.bottom += 4.0f;
        rt->FillRoundedRectangle(D2D1::RoundedRect(shadowR, 12.0f, 12.0f), shadowBrush.Get());
        rt->FillRoundedRectangle(D2D1::RoundedRect(barRect_, 11.0f, 11.0f), pillBrush.Get());
        rt->DrawRoundedRectangle(D2D1::RoundedRect(barRect_, 11.0f, 11.0f), borderBrush.Get(), 1.0f);
    } else {
        rt->FillRectangle(barRect_, bgBrush.Get());
        rt->DrawLine(D2D1::Point2F(0.0f, kTopBarH - 0.5f), D2D1::Point2F(windowW, kTopBarH - 0.5f), borderBrush.Get(), 1.0f);
        for (float dx : dividerXs_) {
            rt->DrawLine(D2D1::Point2F(dx, 9.0f), D2D1::Point2F(dx, kTopBarH - 9.0f), subtleBrush.Get(), 1.0f);
        }
    }

    ComPtr<IDWriteTextFormat> lblFmt = d2d_.createTextFormat(12.0f, true);
    lblFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    lblFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& it = items_[i];
        const bool hovered = (static_cast<int>(i) == hoverIdx_) && it.enabled;
        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(it.rect, 6.0f, 6.0f);

        if (it.primary) {
            if (it.enabled) {
                rt->FillRoundedRectangle(rr, hovered ? primaryHoverBrush.Get() : primaryBrush.Get());
            } else {
                rt->FillRoundedRectangle(rr, btnHoverBrush.Get());
            }
        } else if (it.active) {
            rt->FillRoundedRectangle(rr, btnActiveBrush.Get());
            rt->DrawRoundedRectangle(rr, accentBrush.Get(), 1.0f);
        } else if (hovered) {
            rt->FillRoundedRectangle(rr, btnHoverBrush.Get());
        } else if (!it.icon.has_value() && !it.label.empty()) {
            // Subtle pill outline around clickable page & zoom readouts
            rt->DrawRoundedRectangle(rr, subtleBrush.Get(), 1.0f);
        }

        ID2D1Brush* fg = !it.enabled
                             ? mutedBrush.Get()
                             : (it.primary ? onAccentBrush.Get() : (it.active ? accentBrush.Get() : textBrush.Get()));

        if (it.icon.has_value() && !it.label.empty()) {
            const float iconLeft = it.rect.left + 8.0f;
            const float iconTop = (it.rect.top + it.rect.bottom) * 0.5f - 7.0f;
            drawVectorIcon(rt, d2d_.d2dFactory(), *it.icon,
                           D2D1::RectF(iconLeft, iconTop, iconLeft + 14.0f, iconTop + 14.0f), fg);
            rt->DrawText(it.label.c_str(), static_cast<UINT32>(it.label.size()), lblFmt.Get(),
                         D2D1::RectF(iconLeft + 16.0f, it.rect.top, it.rect.right - 6.0f, it.rect.bottom), fg);
        } else if (it.icon.has_value()) {
            const float cx = (it.rect.left + it.rect.right) * 0.5f;
            const float cy = (it.rect.top + it.rect.bottom) * 0.5f;
            drawVectorIcon(rt, d2d_.d2dFactory(), *it.icon,
                           D2D1::RectF(cx - 7.5f, cy - 7.5f, cx + 7.5f, cy + 7.5f), fg);
        } else if (!it.label.empty()) {
            rt->DrawText(it.label.c_str(), static_cast<UINT32>(it.label.size()), lblFmt.Get(), it.rect, fg);
        }
    }
}

void PdfReaderChrome::renderTooltip(ID2D1RenderTarget* rt, float windowW) const {
    if (!rt || hoverIdx_ < 0 || hoverIdx_ >= static_cast<int>(items_.size())) return;
    const auto& it = items_[static_cast<size_t>(hoverIdx_)];
    if (it.tooltip.empty()) return;

    const UiPalette& pal = EditorPalette::current();
    ComPtr<IDWriteTextFormat> fmt = d2d_.createTextFormat(11.5f, false);
    fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    ComPtr<IDWriteTextLayout> layout;
    d2d_.dwriteFactory()->CreateTextLayout(
        it.tooltip.c_str(), static_cast<UINT32>(it.tooltip.size()), fmt.Get(), 400.0f, 24.0f, &layout);
    DWRITE_TEXT_METRICS tm{};
    float tipW = 140.0f;
    if (layout && SUCCEEDED(layout->GetMetrics(&tm))) {
        tipW = tm.width + 18.0f;
    }

    const float tipH = 24.0f;
    const float cx = (it.rect.left + it.rect.right) * 0.5f;
    float left = std::clamp(cx - tipW * 0.5f, 8.0f, std::max(8.0f, windowW - tipW - 8.0f));
    const float top = isFullscreenPill_ ? (it.rect.top - tipH - 8.0f) : (it.rect.bottom + 7.0f);
    const D2D1_RECT_F tipR = D2D1::RectF(left, top, left + tipW, top + tipH);

    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(pal.tooltipBg, &bg);
    rt->CreateSolidColorBrush(pal.border, &border);
    rt->CreateSolidColorBrush(pal.tooltipText, &fg);
    rt->FillRoundedRectangle(D2D1::RoundedRect(tipR, 5.0f, 5.0f), bg.Get());
    rt->DrawRoundedRectangle(D2D1::RoundedRect(tipR, 5.0f, 5.0f), border.Get(), 1.0f);
    rt->DrawText(it.tooltip.c_str(), static_cast<UINT32>(it.tooltip.size()), fmt.Get(), tipR, fg.Get());
}

bool PdfReaderChrome::onMouseMove(float x, float y) {
    const int old = hoverIdx_;
    hoverIdx_ = -1;
    if (ptInRect(barRect_, x, y)) {
        for (size_t i = 0; i < items_.size(); ++i) {
            if (ptInRect(items_[i].rect, x, y)) {
                hoverIdx_ = static_cast<int>(i);
                break;
            }
        }
    }
    return old != hoverIdx_;
}

void PdfReaderChrome::onMouseLeave() {
    hoverIdx_ = -1;
}

std::optional<PdfChromeActionKind> PdfReaderChrome::onMouseDown(float x, float y) const {
    if (!ptInRect(barRect_, x, y)) return std::nullopt;
    for (const auto& it : items_) {
        if (ptInRect(it.rect, x, y)) {
            if (it.enabled) return it.action;
            return PdfChromeActionKind::None;
        }
    }
    return PdfChromeActionKind::None;
}

bool PdfReaderChrome::isPointOverChrome(float x, float y) const noexcept {
    return ptInRect(barRect_, x, y);
}

bool PdfReaderChrome::hasAction(PdfChromeActionKind kind) const noexcept {
    for (const auto& it : items_) {
        if (it.action == kind) return true;
    }
    return false;
}

D2D1_RECT_F PdfReaderChrome::rectForAction(PdfChromeActionKind kind) const noexcept {
    for (const auto& it : items_) {
        if (it.action == kind) return it.rect;
    }
    return D2D1::RectF(0, 0, 0, 0);
}

} // namespace fastsnip
