#include "ui/EditorToolbar.h"

#include <algorithm>
#include <cmath>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

EditorToolbar::EditorToolbar(D2DContext& d2d) : d2d_(d2d) {}

void EditorToolbar::layout(float windowWidth, const ToolbarState& state) {
    width_ = windowWidth;
    items_.clear();

    // --- Row 1: Primary Tools (Left) + Export Actions (Right) ---
    float x = 10.0f;
    const float btnW = 34.0f;
    const float btnH = 32.0f;
    const float btnY = (kPrimaryH - btnH) * 0.5f;

    auto addTool = [&](ToolKind t, IconId icon, const wchar_t* tip) {
        ButtonItem b;
        b.rect = D2D1::RectF(x, btnY, x + btnW, btnY + btnH);
        b.action = {ToolbarActionKind::SelectTool, t};
        b.icon = icon;
        b.tooltip = tip;
        b.active = (state.activeTool == t) ||
                   (t == ToolKind::EraseAnnotation && state.activeTool == ToolKind::ErasePixel);
        items_.push_back(std::move(b));
        x += btnW + 3.0f;
    };

    addTool(ToolKind::Select, IconId::Select, L"Select / Move (V)");
    addTool(ToolKind::Arrow, IconId::Arrow, L"Arrow (A)");
    addTool(ToolKind::Pen, IconId::Pen, L"Freehand Pen (P)");
    addTool(ToolKind::Highlighter, IconId::Highlighter, L"Highlighter (H)");
    addTool(ToolKind::Line, IconId::Line, L"Line (L)");
    addTool(ToolKind::Rect, IconId::Rect, L"Rectangle (R)");
    addTool(ToolKind::Ellipse, IconId::Ellipse, L"Ellipse (E)");
    addTool(ToolKind::Text, IconId::Text, L"Text (T)");
    addTool(ToolKind::StepBadge, IconId::StepBadge, L"Step Number Badge (N)");
    addTool(ToolKind::Pixelate, IconId::Pixelate, L"Pixelate / Redact (B)");
    addTool(state.erasePixelsMode ? ToolKind::ErasePixel : ToolKind::EraseAnnotation,
            IconId::Eraser,
            L"Eraser — Annotations or Image Pixels (X)");

    x += 8.0f;
    addTool(ToolKind::Crop, IconId::Crop, L"Crop Canvas (C)");
    addTool(ToolKind::Tear, IconId::Tear, L"Jagged Edge Tear & Split Cut (J)");

    x += 10.0f;
    {
        ButtonItem undo;
        undo.rect = D2D1::RectF(x, btnY, x + btnW, btnY + btnH);
        undo.action = {ToolbarActionKind::Undo};
        undo.icon = IconId::Undo;
        undo.tooltip = L"Undo (Ctrl+Z)";
        undo.enabled = state.canUndo;
        items_.push_back(std::move(undo));
        x += btnW + 3.0f;

        ButtonItem redo;
        redo.rect = D2D1::RectF(x, btnY, x + btnW, btnY + btnH);
        redo.action = {ToolbarActionKind::Redo};
        redo.icon = IconId::Redo;
        redo.tooltip = L"Redo (Ctrl+Y)";
        redo.enabled = state.canRedo;
        items_.push_back(std::move(redo));
    }

    // Right-aligned export controls
    float rx = std::max(x + 48.0f, windowWidth - 10.0f);
    auto addRightPill = [&](ToolbarActionKind kind, IconId icon, const wchar_t* label, const wchar_t* tip, float w, bool primary) {
        rx -= w;
        ButtonItem b;
        b.rect = D2D1::RectF(rx, btnY, rx + w, btnY + btnH);
        b.action = {kind};
        b.icon = icon;
        b.label = label;
        b.tooltip = tip;
        b.primary = primary;
        items_.push_back(std::move(b));
        rx -= 6.0f;
    };

    if (state.isMultiFrame) {
        addRightPill(ToolbarActionKind::SaveGif, IconId::Gif, L"GIF", L"Export Looping Animated GIF", 58.0f, false);
        addRightPill(ToolbarActionKind::SaveAllPng, IconId::SaveAll, L"All PNG", L"Save All Frames as PNG Sequence (Ctrl+Shift+S)", 78.0f, false);
        addRightPill(ToolbarActionKind::CopyContactSheet, IconId::ContactSheet, L"Strip", L"Copy Multi-Frame Contact Sheet to Clipboard (Ctrl+Shift+C)", 66.0f, false);
    }
    addRightPill(ToolbarActionKind::Save, IconId::Save, L"Save", L"Save Current Frame (Ctrl+S)", 68.0f, false);
    addRightPill(ToolbarActionKind::Copy, IconId::Copy, L"Copy", L"Copy to Clipboard (Ctrl+C)", 74.0f, true);

    // --- Row 2: Contextual Options + Swatches + Stroke Width + Zoom ---
    const float subTop = kPrimaryH + 5.0f;
    const float subH = kSubH - 10.0f;
    float sx = 12.0f;

    auto addSubPill = [&](ToolbarActionKind kind, const wchar_t* lbl, const wchar_t* tip, float w, bool active = false, bool primary = false) {
        ButtonItem b;
        b.rect = D2D1::RectF(sx, subTop, sx + w, subTop + subH);
        b.action = {kind};
        b.label = lbl;
        b.tooltip = tip;
        b.active = active;
        b.primary = primary;
        items_.push_back(std::move(b));
        sx += w + 4.0f;
    };

    if (state.activeTool == ToolKind::Tear) {
        addSubPill(ToolbarActionKind::TearToggleTop, L"Top", L"Toggle Jagged Top Edge", 40.0f, state.tearBorder.top);
        addSubPill(ToolbarActionKind::TearToggleBottom, L"Bot", L"Toggle Jagged Bottom Edge", 40.0f, state.tearBorder.bottom);
        addSubPill(ToolbarActionKind::TearToggleLeft, L"Left", L"Toggle Jagged Left Edge", 42.0f, state.tearBorder.left);
        addSubPill(ToolbarActionKind::TearToggleRight, L"Right", L"Toggle Jagged Right Edge", 46.0f, state.tearBorder.right);
        addSubPill(ToolbarActionKind::TearToggleAll, L"All 4", L"Tear All 4 Edges", 44.0f,
                   state.tearBorder.top && state.tearBorder.bottom && state.tearBorder.left && state.tearBorder.right);
        addSubPill(ToolbarActionKind::TearClear, L"None", L"Clear Torn Borders", 46.0f, false);
        sx += 6.0f;
        addSubPill(ToolbarActionKind::TearToggleShadow, L"Shadow", L"Toggle Torn Paper Drop Shadow", 58.0f, state.tearBorder.dropShadow);
        addSubPill(ToolbarActionKind::TearRandomizeSeed, L"Re-Tear", L"Randomize Jagged Tear Pattern", 60.0f, false);
        addSubPill(ToolbarActionKind::TearDepthDown, L"Depth-", L"Shallower Tear Teeth", 54.0f, false);
        addSubPill(ToolbarActionKind::TearDepthUp, L"Depth+", L"Deeper Tear Teeth", 56.0f, false);
        if (state.isMultiFrame) {
            sx += 6.0f;
            addSubPill(ToolbarActionKind::ToggleApplyAllFrames,
                       state.applyAllFrames ? L"All Frames: ON" : L"All Frames: OFF",
                       L"Apply tear borders & split-tear cuts across every frame",
                       104.0f,
                       state.applyAllFrames);
        }
    } else if (state.activeTool == ToolKind::Crop) {
        addSubPill(ToolbarActionKind::CropApply, L"Apply Crop (Enter)", L"Crop canvas to selection", 124.0f, false, state.hasPendingCrop);
        addSubPill(ToolbarActionKind::CropCancel, L"Cancel", L"Cancel crop selection", 58.0f, false);
        if (state.isMultiFrame) {
            sx += 6.0f;
            addSubPill(ToolbarActionKind::ToggleApplyAllFrames,
                       state.applyAllFrames ? L"Crop All Frames: ON" : L"Crop All Frames: OFF",
                       L"Keep all captured frames identically cropped",
                       136.0f,
                       state.applyAllFrames);
        }
    } else {
        // Color swatches
        for (const auto& col : EditorPalette::kSwatches) {
            ButtonItem b;
            b.rect = D2D1::RectF(sx, subTop + 2.0f, sx + 22.0f, subTop + subH - 2.0f);
            b.action = {ToolbarActionKind::SelectColor, ToolKind::Select, col};
            b.isSwatch = true;
            b.swatchColor = col;
            b.active = (state.activeColor == col);
            b.tooltip = L"Select Color";
            items_.push_back(std::move(b));
            sx += 25.0f;
        }
        addSubPill(ToolbarActionKind::PickCustomColor, L"...", L"Custom Color Picker", 28.0f, false);
        sx += 8.0f;

        // Stroke width presets
        for (float sw : EditorPalette::kStrokeWidths) {
            ButtonItem b;
            b.rect = D2D1::RectF(sx, subTop, sx + 30.0f, subTop + subH);
            b.action = {ToolbarActionKind::SelectStrokeWidth, ToolKind::Select, {}, sw};
            b.label = std::to_wstring(static_cast<int>(sw));
            b.tooltip = L"Stroke Width ([ / ])";
            b.active = std::abs(state.strokeWidth - sw) < 0.5f;
            items_.push_back(std::move(b));
            sx += 33.0f;
        }

        // Tool-specific toggles
        if (state.activeTool == ToolKind::Rect || state.activeTool == ToolKind::Ellipse) {
            sx += 8.0f;
            addSubPill(ToolbarActionKind::ToggleFilled, state.shapeFilled ? L"Filled: ON" : L"Filled: OFF", L"Toggle Translucent Fill", 76.0f, state.shapeFilled);
        } else if (state.activeTool == ToolKind::Text) {
            sx += 8.0f;
            addSubPill(ToolbarActionKind::TextSizeDown, L"A-", L"Decrease Font Size", 32.0f);
            addSubPill(ToolbarActionKind::TextSizeUp, L"A+", L"Increase Font Size", 32.0f);
            addSubPill(ToolbarActionKind::ToggleTextBold, L"Bold", L"Toggle Bold Text", 44.0f, state.textBold);
            addSubPill(ToolbarActionKind::ToggleTextBackdrop, L"Pill BG", L"Toggle Dark Text Backdrop Pill", 54.0f, state.textBackdrop);
        } else if (state.activeTool == ToolKind::EraseAnnotation || state.activeTool == ToolKind::ErasePixel) {
            sx += 8.0f;
            addSubPill(ToolbarActionKind::ToggleEraseMode,
                       state.erasePixelsMode ? L"Mode: Erase Image Pixels" : L"Mode: Erase Annotations",
                       L"Switch between erasing vector annotations vs painting transparent holes in the image",
                       168.0f,
                       state.erasePixelsMode);
        }
    }

    // Right-aligned Zoom + Pixel Grid controls on Row 2
    float zrx = std::max(sx + 16.0f, windowWidth - 10.0f);
    auto addZoomBtn = [&](ToolbarActionKind kind, const wchar_t* lbl, const wchar_t* tip, float w, bool active = false, std::optional<IconId> icon = std::nullopt) {
        zrx -= w;
        ButtonItem b;
        b.rect = D2D1::RectF(zrx, subTop, zrx + w, subTop + subH);
        b.action = {kind};
        b.icon = icon;
        b.label = lbl;
        b.tooltip = tip;
        b.active = active;
        items_.push_back(std::move(b));
        zrx -= 4.0f;
    };

    addZoomBtn(ToolbarActionKind::TogglePixelGrid, L"", L"Toggle Pixel Grid at >=400% Zoom (G)", 28.0f, state.showPixelGrid, IconId::Grid);
    addZoomBtn(ToolbarActionKind::ZoomFit, L"Fit", L"Zoom to Fit Window (0)", 34.0f);
    addZoomBtn(ToolbarActionKind::ZoomIn, L"+", L"Zoom In (+)", 26.0f);
    const std::wstring pct = std::to_wstring(static_cast<int>(std::round(state.zoom * 100.0f))) + L"%";
    addZoomBtn(ToolbarActionKind::Zoom100, pct.c_str(), L"Reset Zoom to 100% (1)", 48.0f);
    addZoomBtn(ToolbarActionKind::ZoomOut, L"-", L"Zoom Out (-)", 26.0f);
}

void EditorToolbar::render(ID2D1RenderTarget* rt, const ToolbarState&) const {
    if (!rt) return;

    ComPtr<ID2D1SolidColorBrush> barBg, subBg, border, hover, active, primary, primaryHover, text, muted, white;
    rt->CreateSolidColorBrush(EditorPalette::kBarBg, &barBg);
    rt->CreateSolidColorBrush(EditorPalette::kSubBarBg, &subBg);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);
    rt->CreateSolidColorBrush(EditorPalette::kBtnHover, &hover);
    rt->CreateSolidColorBrush(EditorPalette::kBtnActive, &active);
    rt->CreateSolidColorBrush(EditorPalette::kPrimaryBtn, &primary);
    rt->CreateSolidColorBrush(EditorPalette::kPrimaryBtnHover, &primaryHover);
    rt->CreateSolidColorBrush(EditorPalette::kText, &text);
    rt->CreateSolidColorBrush(EditorPalette::kMutedText, &muted);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), &white);

    rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, width_, kPrimaryH), barBg.Get());
    rt->FillRectangle(D2D1::RectF(0.0f, kPrimaryH, width_, kTotalH), subBg.Get());
    rt->DrawLine(D2D1::Point2F(0.0f, kPrimaryH), D2D1::Point2F(width_, kPrimaryH), border.Get(), 1.0f);
    rt->DrawLine(D2D1::Point2F(0.0f, kTotalH), D2D1::Point2F(width_, kTotalH), border.Get(), 1.0f);

    auto lblFmt = d2d_.createTextFormat(12.0f, true);
    if (lblFmt) {
        lblFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        lblFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        const bool isHover = (static_cast<int>(i) == hoverIndex_) && item.enabled;

        if (item.isSwatch) {
            const float cx = (item.rect.left + item.rect.right) * 0.5f;
            const float cy = (item.rect.top + item.rect.bottom) * 0.5f;
            const float r = item.active ? 9.0f : 7.5f;
            ComPtr<ID2D1SolidColorBrush> swBrush;
            rt->CreateSolidColorBrush(D2D1::ColorF(item.swatchColor.rf(), item.swatchColor.gf(), item.swatchColor.bf(), 1.0f), &swBrush);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), swBrush.Get());
            rt->DrawEllipse(
                D2D1::Ellipse(D2D1::Point2F(cx, cy), r + (item.active ? 1.5f : 0.5f), r + (item.active ? 1.5f : 0.5f)),
                item.active ? white.Get() : border.Get(),
                item.active ? 2.0f : 1.0f);
            continue;
        }

        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(item.rect, 6.0f, 6.0f);
        if (item.primary) {
            rt->FillRoundedRectangle(rr, isHover ? primaryHover.Get() : primary.Get());
        } else if (item.active) {
            rt->FillRoundedRectangle(rr, active.Get());
        } else if (isHover) {
            rt->FillRoundedRectangle(rr, hover.Get());
        }

        ID2D1SolidColorBrush* fg = item.enabled ? text.Get() : muted.Get();
        if (item.icon.has_value() && item.label.empty()) {
            const float cx = (item.rect.left + item.rect.right) * 0.5f;
            const float cy = (item.rect.top + item.rect.bottom) * 0.5f;
            drawVectorIcon(rt, d2d_.d2dFactory(), *item.icon, D2D1::RectF(cx - 9.0f, cy - 9.0f, cx + 9.0f, cy + 9.0f), fg);
        } else if (item.icon.has_value() && !item.label.empty()) {
            const float cy = (item.rect.top + item.rect.bottom) * 0.5f;
            drawVectorIcon(rt, d2d_.d2dFactory(), *item.icon, D2D1::RectF(item.rect.left + 8.0f, cy - 7.5f, item.rect.left + 23.0f, cy + 7.5f), fg);
            if (lblFmt) {
                rt->DrawTextW(
                    item.label.c_str(),
                    static_cast<UINT32>(item.label.size()),
                    lblFmt.Get(),
                    D2D1::RectF(item.rect.left + 24.0f, item.rect.top, item.rect.right - 4.0f, item.rect.bottom),
                    fg);
            }
        } else if (!item.label.empty() && lblFmt) {
            rt->DrawTextW(item.label.c_str(), static_cast<UINT32>(item.label.size()), lblFmt.Get(), item.rect, fg);
        }
    }
}

void EditorToolbar::renderTooltip(ID2D1RenderTarget* rt, float windowWidth) const {
    if (!rt || hoverIndex_ < 0 || static_cast<size_t>(hoverIndex_) >= items_.size()) return;
    const auto& item = items_[static_cast<size_t>(hoverIndex_)];
    if (item.tooltip.empty()) return;

    auto fmt = d2d_.createTextFormat(11.5f, false);
    if (!fmt) return;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(d2d_.dwriteFactory()->CreateTextLayout(
            item.tooltip.c_str(),
            static_cast<UINT32>(item.tooltip.size()),
            fmt.Get(),
            500.0f,
            30.0f,
            &layout))) {
        return;
    }
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);

    const float tipW = m.width + 18.0f;
    const float tipH = 24.0f;
    const float tx = std::clamp(item.rect.left, 8.0f, std::max(8.0f, windowWidth - tipW - 8.0f));
    const float ty = item.rect.bottom + 6.0f;
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(tx, ty, tx + tipW, ty + tipH), 5.0f, 5.0f);

    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.07f, 0.11f, 0.96f), &bg);
    rt->CreateSolidColorBrush(EditorPalette::kAccent, &border);
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt->FillRoundedRectangle(rr, bg.Get());
    rt->DrawRoundedRectangle(rr, border.Get(), 1.0f);
    rt->DrawTextLayout(D2D1::Point2F(tx + 9.0f, ty + 4.0f), layout.Get(), fg.Get());
}

bool EditorToolbar::onMouseMove(float x, float y) {
    int hit = -1;
    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& r = items_[i].rect;
        if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom) {
            hit = static_cast<int>(i);
            break;
        }
    }
    if (hit != hoverIndex_) {
        hoverIndex_ = hit;
        return true;
    }
    return false;
}

void EditorToolbar::onMouseLeave() {
    hoverIndex_ = -1;
}

std::optional<ToolbarAction> EditorToolbar::onClick(float x, float y) const {
    for (const auto& item : items_) {
        const auto& r = item.rect;
        if (item.enabled && x >= r.left && x <= r.right && y >= r.top && y <= r.bottom) {
            return item.action;
        }
    }
    return std::nullopt;
}

} // namespace fastsnip
