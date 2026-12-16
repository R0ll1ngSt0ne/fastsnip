#include "ui/TransformOverlayRenderer.h"

#include "ui/EditorTheme.h"

#include <algorithm>
#include <cmath>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

TransformOverlayRenderer::TransformOverlayRenderer(D2DContext& d2d) : d2d_(d2d) {}

void TransformOverlayRenderer::render(
    ID2D1RenderTarget* rt,
    const FreeTransformController& ctrl,
    const TransformViewport& vp,
    bool showCaret) const {
    if (!rt) return;

    const auto& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> accent, accentSoft, white, darkStroke, boxBg, boxBorder, boxText, boxMuted;
    rt->CreateSolidColorBrush(pal.accent, &accent);
    rt->CreateSolidColorBrush(D2D1::ColorF(pal.accent.r, pal.accent.g, pal.accent.b, 0.22f), &accentSoft);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.98f), &white);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.08f, 0.14f, 0.72f), &darkStroke);
    rt->CreateSolidColorBrush(pal.cardBg, &boxBg);
    rt->CreateSolidColorBrush(pal.border, &boxBorder);
    rt->CreateSolidColorBrush(pal.text, &boxText);
    rt->CreateSolidColorBrush(pal.mutedText, &boxMuted);

    // 1. If dragging a region-pick box to initiate Free Transform
    if (ctrl.isDraggingRegionPick()) {
        const PixelRect r = ctrl.pendingPickRect();
        if (r.width >= 1 && r.height >= 1) {
            const Vec2 p0 = vp.canvasToScreen({static_cast<float>(r.x), static_cast<float>(r.y)});
            const Vec2 p1 = vp.canvasToScreen({static_cast<float>(r.right()), static_cast<float>(r.bottom())});
            const D2D1_RECT_F sr = D2D1::RectF(p0.x, p0.y, p1.x, p1.y);
            rt->FillRectangle(sr, accentSoft.Get());
            rt->DrawRectangle(sr, accent.Get(), 1.8f);
        }
        return;
    }

    if (!ctrl.isActive()) return;

    // 2. Oriented bounding wireframe (double-stroked for crisp visibility on any light/dark screenshot)
    const auto corners = ctrl.cornersCanvas();
    std::array<D2D1_POINT_2F, 4> scrCorners{};
    for (size_t i = 0; i < 4; ++i) {
        const Vec2 sc = vp.canvasToScreen(corners[i]);
        scrCorners[i] = D2D1::Point2F(sc.x, sc.y);
    }
    for (size_t i = 0; i < 4; ++i) {
        const auto& a = scrCorners[i];
        const auto& b = scrCorners[(i + 1) % 4];
        rt->DrawLine(a, b, darkStroke.Get(), 3.2f);
        rt->DrawLine(a, b, accent.Get(), 1.6f);
    }

    // 3. Center pivot crosshair
    const Vec2 ctrScr = vp.canvasToScreen(ctrl.center());
    rt->DrawLine(D2D1::Point2F(ctrScr.x - 6.0f, ctrScr.y), D2D1::Point2F(ctrScr.x + 6.0f, ctrScr.y), darkStroke.Get(), 2.4f);
    rt->DrawLine(D2D1::Point2F(ctrScr.x, ctrScr.y - 6.0f), D2D1::Point2F(ctrScr.x, ctrScr.y + 6.0f), darkStroke.Get(), 2.4f);
    rt->DrawLine(D2D1::Point2F(ctrScr.x - 5.5f, ctrScr.y), D2D1::Point2F(ctrScr.x + 5.5f, ctrScr.y), accent.Get(), 1.3f);
    rt->DrawLine(D2D1::Point2F(ctrScr.x, ctrScr.y - 5.5f), D2D1::Point2F(ctrScr.x, ctrScr.y + 5.5f), accent.Get(), 1.3f);

    // 4. Top Rotation Stem + Circular Knob
    const Vec2 topMidScr = vp.canvasToScreen(ctrl.topCenterCanvas());
    const Vec2 rotScr = vp.canvasToScreen(ctrl.rotateKnobCanvas(vp.zoom));
    rt->DrawLine(D2D1::Point2F(topMidScr.x, topMidScr.y), D2D1::Point2F(rotScr.x, rotScr.y), darkStroke.Get(), 3.0f);
    rt->DrawLine(D2D1::Point2F(topMidScr.x, topMidScr.y), D2D1::Point2F(rotScr.x, rotScr.y), accent.Get(), 1.6f);

    const bool rotActive = (ctrl.activeHandle() == TransformHandle::Rotate || ctrl.hoveredHandle() == TransformHandle::Rotate);
    const float rotR = rotActive ? 9.5f : 8.0f;
    const D2D1_ELLIPSE rotEl = D2D1::Ellipse(D2D1::Point2F(rotScr.x, rotScr.y), rotR, rotR);
    rt->FillEllipse(rotEl, rotActive ? accent.Get() : white.Get());
    rt->DrawEllipse(rotEl, rotActive ? white.Get() : accent.Get(), 2.0f);
    if (d2d_.d2dFactory()) {
        const float ir = rotR * 0.55f;
        drawVectorIcon(
            rt,
            d2d_.d2dFactory(),
            IconId::RotateCW,
            D2D1::RectF(rotScr.x - ir, rotScr.y - ir, rotScr.x + ir, rotScr.y + ir),
            rotActive ? white.Get() : accent.Get());
    }

    // 5. 8 Scale Handles (squares at corners, pills/squares at edge midpoints)
    static constexpr TransformHandle kHandleOrder[8] = {
        TransformHandle::ScaleTL,
        TransformHandle::ScaleT,
        TransformHandle::ScaleTR,
        TransformHandle::ScaleR,
        TransformHandle::ScaleBR,
        TransformHandle::ScaleB,
        TransformHandle::ScaleBL,
        TransformHandle::ScaleL,
    };
    const auto handles = ctrl.scaleHandlesCanvas();
    for (size_t i = 0; i < 8; ++i) {
        const Vec2 hs = vp.canvasToScreen(handles[i]);
        const bool isCorner = (i % 2 == 0);
        const bool isHot = (ctrl.activeHandle() == kHandleOrder[i] || ctrl.hoveredHandle() == kHandleOrder[i]);
        const float half = isCorner ? (isHot ? 5.5f : 4.5f) : (isHot ? 4.8f : 3.8f);
        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(
            D2D1::RectF(hs.x - half, hs.y - half, hs.x + half, hs.y + half),
            isCorner ? 2.0f : 3.5f,
            isCorner ? 2.0f : 3.5f);
        rt->FillRoundedRectangle(rr, isHot ? accent.Get() : white.Get());
        rt->DrawRoundedRectangle(rr, isHot ? white.Get() : accent.Get(), 1.8f);
    }

    // 6. Floating Light/Dark-themed Editable Numeric Boxes right near the handles
    const auto boxes = ctrl.computeFieldBoxes(vp);
    auto lblFmt = d2d_.createTextFormat(10.5f, true, L"Segoe UI");
    auto valFmt = d2d_.createTextFormat(11.5f, true, L"Consolas");
    if (lblFmt) {
        lblFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        lblFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        lblFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    if (valFmt) {
        valFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        valFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        valFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    ComPtr<ID2D1SolidColorBrush> shadowBrush, selBg;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, pal.isDark ? 0.42f : 0.16f), &shadowBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(pal.accent.r, pal.accent.g, pal.accent.b, 0.28f), &selBg);

    for (const auto& box : boxes) {
        const bool isEditing = (ctrl.editingField() == box.field);
        const bool isHover = (ctrl.hoveredField() == box.field);

        const D2D1_ROUNDED_RECT sh = D2D1::RoundedRect(
            D2D1::RectF(box.rect.left + 1.0f, box.rect.top + 2.0f, box.rect.right + 1.5f, box.rect.bottom + 2.5f),
            5.0f, 5.0f);
        const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(box.rect, 5.0f, 5.0f);
        rt->FillRoundedRectangle(sh, shadowBrush.Get());
        rt->FillRoundedRectangle(pill, boxBg.Get());
        rt->DrawRoundedRectangle(
            pill,
            (isEditing || isHover) ? accent.Get() : boxBorder.Get(),
            isEditing ? 1.8f : 1.1f);

        const float prefixW = 18.0f;
        const D2D1_RECT_F prefixRect = D2D1::RectF(box.rect.left + 2.0f, box.rect.top, box.rect.left + prefixW, box.rect.bottom);
        const D2D1_RECT_F valueRect = D2D1::RectF(box.rect.left + prefixW + 2.0f, box.rect.top, box.rect.right - 4.0f, box.rect.bottom);

        if (lblFmt) {
            rt->DrawTextW(
                box.prefix.c_str(),
                static_cast<UINT32>(box.prefix.size()),
                lblFmt.Get(),
                prefixRect,
                isEditing ? accent.Get() : boxMuted.Get());
        }

        const std::wstring text = isEditing ? box.displayValue : (box.displayValue + box.suffix);
        if (isEditing && ctrl.editSelectAll() && !text.empty()) {
            const D2D1_RECT_F hi = D2D1::RectF(valueRect.left - 1.0f, valueRect.top + 3.0f, valueRect.right - 1.0f, valueRect.bottom - 3.0f);
            rt->FillRoundedRectangle(D2D1::RoundedRect(hi, 3.0f, 3.0f), selBg.Get());
        }

        if (valFmt && !text.empty()) {
            rt->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), valFmt.Get(), valueRect, boxText.Get());
        }

        if (isEditing && !ctrl.editSelectAll() && showCaret && d2d_.dwriteFactory() && valFmt) {
            float caretOff = 0.0f;
            if (!text.empty()) {
                ComPtr<IDWriteTextLayout> layout;
                if (SUCCEEDED(d2d_.dwriteFactory()->CreateTextLayout(
                        text.c_str(), static_cast<UINT32>(text.size()), valFmt.Get(), 120.0f, 24.0f, &layout)) &&
                    layout) {
                    DWRITE_TEXT_METRICS tm{};
                    layout->GetMetrics(&tm);
                    caretOff = tm.widthIncludingTrailingWhitespace;
                }
            }
            const float cx = std::min(valueRect.right - 2.0f, valueRect.left + caretOff + 1.0f);
            rt->DrawLine(D2D1::Point2F(cx, box.rect.top + 4.0f), D2D1::Point2F(cx, box.rect.bottom - 4.0f), accent.Get(), 1.6f);
        }
    }
}

} // namespace fastsnip
