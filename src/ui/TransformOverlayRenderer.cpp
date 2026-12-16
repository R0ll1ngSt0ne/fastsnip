#include "ui/TransformOverlayRenderer.h"

#include "model/AnnotationTransform.h"
#include "ui/EditorTheme.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

TransformOverlayRenderer::TransformOverlayRenderer(D2DContext& d2d) : d2d_(d2d) {}

void TransformOverlayRenderer::render(
    ID2D1RenderTarget* rt,
    const FreeTransformController& ctrl,
    const TransformViewport& vp,
    bool showCaret,
    bool shiftHeld,
    bool altHeld,
    const FrameDocument* doc) const {
    if (!rt) return;

    const auto& pal = EditorPalette::current();
    const D2D1_COLOR_F amberCol = pal.isDark ? D2D1::ColorF(0.98f, 0.75f, 0.14f, 1.0f) : D2D1::ColorF(0.85f, 0.47f, 0.02f, 1.0f);
    const D2D1_COLOR_F emeraldCol = pal.isDark ? D2D1::ColorF(0.20f, 0.83f, 0.60f, 1.0f) : D2D1::ColorF(0.02f, 0.59f, 0.41f, 1.0f);
    const D2D1_COLOR_F darkOnAmber = D2D1::ColorF(0.08f, 0.09f, 0.12f, 1.0f);

    ComPtr<ID2D1SolidColorBrush> accent, accentSoft, amber, emerald, onAmber, white, darkStroke, boxBg, boxBorder, boxText, boxMuted;
    rt->CreateSolidColorBrush(pal.accent, &accent);
    rt->CreateSolidColorBrush(D2D1::ColorF(pal.accent.r, pal.accent.g, pal.accent.b, 0.22f), &accentSoft);
    rt->CreateSolidColorBrush(amberCol, &amber);
    rt->CreateSolidColorBrush(emeraldCol, &emerald);
    rt->CreateSolidColorBrush(pal.isDark ? darkOnAmber : D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), &onAmber);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.98f), &white);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.08f, 0.14f, 0.72f), &darkStroke);
    rt->CreateSolidColorBrush(pal.cardBg, &boxBg);
    rt->CreateSolidColorBrush(pal.border, &boxBorder);
    rt->CreateSolidColorBrush(pal.text, &boxText);
    rt->CreateSolidColorBrush(pal.mutedText, &boxMuted);

    ComPtr<ID2D1StrokeStyle> dashedStyle;
    if (d2d_.d2dFactory()) {
        const float dashes[] = {4.0f, 3.0f};
        D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties();
        sp.dashStyle = D2D1_DASH_STYLE_CUSTOM;
        d2d_.d2dFactory()->CreateStrokeStyle(sp, dashes, 2, &dashedStyle);
    }

    ComPtr<ID2D1SolidColorBrush> amberSoft;
    rt->CreateSolidColorBrush(D2D1::ColorF(amberCol.r, amberCol.g, amberCol.b, pal.isDark ? 0.16f : 0.14f), &amberSoft);

    auto drawWarningPill = [&](const std::wstring& msg, float anchorX, float anchorY, bool isWarning) {
        auto fmt = d2d_.createTextFormat(11.5f, true, L"Segoe UI");
        if (!fmt || !d2d_.dwriteFactory()) return;
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(d2d_.dwriteFactory()->CreateTextLayout(
                msg.c_str(), static_cast<UINT32>(msg.size()), fmt.Get(), 560.0f, 24.0f, &layout)) || !layout) {
            return;
        }
        DWRITE_TEXT_METRICS tm{};
        layout->GetMetrics(&tm);
        const float pw = tm.widthIncludingTrailingWhitespace + 20.0f;
        const float ph = 24.0f;
        const float px = std::clamp(anchorX - pw * 0.5f, vp.viewportRect.left + 8.0f, std::max(vp.viewportRect.left + 8.0f, vp.viewportRect.right - pw - 8.0f));
        const float py = std::clamp(anchorY, vp.viewportRect.top + 8.0f, std::max(vp.viewportRect.top + 8.0f, vp.viewportRect.bottom - ph - 8.0f));
        const D2D1_RECT_F pr = D2D1::RectF(px, py, px + pw, py + ph);
        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(pr, 6.0f, 6.0f);
        rt->FillRoundedRectangle(rr, isWarning ? amber.Get() : accent.Get());
        rt->DrawRoundedRectangle(rr, darkStroke.Get(), 1.0f);
        rt->DrawTextW(msg.c_str(), static_cast<UINT32>(msg.size()), fmt.Get(), pr, isWarning ? onAmber.Get() : white.Get());
    };

    // 1. If dragging a region-pick box to initiate Free Transform
    if (ctrl.isDraggingRegionPick()) {
        const PixelRect r = ctrl.pendingPickRect();
        if (r.width >= 1 && r.height >= 1) {
            bool hasPartial = false;
            size_t partialCount = 0;
            size_t includedCount = 0;
            if (doc) {
                const RegionOverlapReport rep = analyzeRegionOverlap(*doc, r, false);
                includedCount = rep.fullyContainedIds.size();
                partialCount = rep.partialOverlapIds.size();
                hasPartial = !rep.partialOverlapIds.empty();

                // Highlight fully-contained annotations in cyan (included in transform)
                for (uint64_t id : rep.fullyContainedIds) {
                    if (const Annotation* a = doc->findAnnotation(id)) {
                        const RectF bb = a->boundingBox().expanded(3.0f);
                        const Vec2 a0 = vp.canvasToScreen({bb.left, bb.top});
                        const Vec2 a1 = vp.canvasToScreen({bb.right, bb.bottom});
                        const D2D1_RECT_F ar = D2D1::RectF(a0.x, a0.y, a1.x, a1.y);
                        rt->FillRectangle(ar, accentSoft.Get());
                        rt->DrawRectangle(ar, accent.Get(), 1.6f, dashedStyle.Get());
                    }
                }
                // Highlight partially-overlapped annotations in vivid amber (warned & kept untouched on top)
                for (uint64_t id : rep.partialOverlapIds) {
                    if (const Annotation* a = doc->findAnnotation(id)) {
                        const RectF bb = a->boundingBox().expanded(4.0f);
                        const Vec2 a0 = vp.canvasToScreen({bb.left, bb.top});
                        const Vec2 a1 = vp.canvasToScreen({bb.right, bb.bottom});
                        const D2D1_RECT_F ar = D2D1::RectF(a0.x, a0.y, a1.x, a1.y);
                        rt->FillRectangle(ar, amberSoft.Get());
                        rt->DrawRectangle(ar, darkStroke.Get(), 3.0f, dashedStyle.Get());
                        rt->DrawRectangle(ar, amber.Get(), 1.8f, dashedStyle.Get());
                    }
                }
            }

            const Vec2 p0 = vp.canvasToScreen({static_cast<float>(r.x), static_cast<float>(r.y)});
            const Vec2 p1 = vp.canvasToScreen({static_cast<float>(r.right()), static_cast<float>(r.bottom())});
            const D2D1_RECT_F sr = D2D1::RectF(p0.x, p0.y, p1.x, p1.y);
            rt->FillRectangle(sr, hasPartial ? amberSoft.Get() : accentSoft.Get());
            rt->DrawRectangle(sr, hasPartial ? amber.Get() : accent.Get(), 1.8f);

            const float pillY = (sr.top - 32.0f >= vp.viewportRect.top + 8.0f) ? (sr.top - 32.0f) : (sr.bottom + 8.0f);
            if (hasPartial) {
                std::wstring warn = L"⚠ Partial overlap: " + std::to_wstring(partialCount) +
                                    (partialCount == 1 ? L" annotation kept untouched on top" : L" annotations kept untouched on top");
                if (includedCount > 0) {
                    warn += L"  •  +" + std::to_wstring(includedCount) + L" included";
                }
                drawWarningPill(warn, (sr.left + sr.right) * 0.5f, pillY, true);
            } else if (includedCount > 0) {
                const std::wstring info = L"+" + std::to_wstring(includedCount) +
                                          (includedCount == 1 ? L" annotation included in transform" : L" annotations included in transform");
                drawWarningPill(info, (sr.left + sr.right) * 0.5f, pillY, false);
            }
        }
        return;
    }

    if (!ctrl.isActive()) return;

    // While Free Transform is active with partial overlaps, show subtle amber outline on untouched layers + top pill
    if (doc && ctrl.partialOverlapCount() > 0) {
        for (uint64_t id : ctrl.partialOverlapIds()) {
            if (const Annotation* a = doc->findAnnotation(id)) {
                const RectF bb = a->boundingBox().expanded(3.0f);
                const Vec2 a0 = vp.canvasToScreen({bb.left, bb.top});
                const Vec2 a1 = vp.canvasToScreen({bb.right, bb.bottom});
                const D2D1_RECT_F ar = D2D1::RectF(a0.x, a0.y, a1.x, a1.y);
                rt->DrawRectangle(ar, darkStroke.Get(), 2.6f, dashedStyle.Get());
                rt->DrawRectangle(ar, amber.Get(), 1.5f, dashedStyle.Get());
            }
        }
        const size_t pc = ctrl.partialOverlapCount();
        const std::wstring warn = L"⚠ " + std::to_wstring(pc) +
                                  (pc == 1 ? L" partially overlapped annotation kept untouched on top"
                                           : L" partially overlapped annotations kept untouched on top");
        drawWarningPill(warn, (vp.viewportRect.left + vp.viewportRect.right) * 0.5f, vp.viewportRect.top + 8.0f, true);
    }

    const TransformHandle activeH = ctrl.activeHandle();
    const TransformHandle hoverH = ctrl.hoveredHandle();
    const bool isScalingCorner =
        (activeH == TransformHandle::ScaleTL || activeH == TransformHandle::ScaleTR ||
         activeH == TransformHandle::ScaleBR || activeH == TransformHandle::ScaleBL);
    const bool isRotating = (activeH == TransformHandle::Rotate || hoverH == TransformHandle::Rotate);
    const bool isMoving = (activeH == TransformHandle::Move);
    const bool aspectLinkedByShift = shiftHeld && !isRotating && !isMoving;
    const bool aspectLinked = ctrl.isLockAspect() || aspectLinkedByShift;

    // 2. Oriented bounding wireframe (double-stroked for crisp visibility on any light/dark screenshot)
    const auto corners = ctrl.cornersCanvas();
    std::array<D2D1_POINT_2F, 4> scrCorners{};
    for (size_t i = 0; i < 4; ++i) {
        const Vec2 sc = vp.canvasToScreen(corners[i]);
        scrCorners[i] = D2D1::Point2F(sc.x, sc.y);
    }
    ID2D1SolidColorBrush* frameBrush = aspectLinkedByShift ? amber.Get() : accent.Get();
    for (size_t i = 0; i < 4; ++i) {
        const auto& a = scrCorners[i];
        const auto& b = scrCorners[(i + 1) % 4];
        rt->DrawLine(a, b, darkStroke.Get(), 3.2f);
        rt->DrawLine(a, b, frameBrush, 1.6f);
    }

    // Subtle diagonal proportion lock guide across the box while corner-scaling with aspect lock
    if (isScalingCorner && aspectLinked) {
        const size_t c0 = (activeH == TransformHandle::ScaleTL || activeH == TransformHandle::ScaleBR) ? 0u : 1u;
        const size_t c1 = (c0 + 2u) % 4u;
        rt->DrawLine(scrCorners[c0], scrCorners[c1], aspectLinkedByShift ? amber.Get() : accent.Get(), 1.3f, dashedStyle.Get());
    }

    // 3. Center pivot crosshair (+ axis-lock guide when moving with Shift, or 15° radial ticks when rotating with Shift)
    const Vec2 ctrScr = vp.canvasToScreen(ctrl.center());
    if (isMoving && shiftHeld) {
        rt->DrawLine(D2D1::Point2F(ctrScr.x - 42.0f, ctrScr.y), D2D1::Point2F(ctrScr.x + 42.0f, ctrScr.y), amber.Get(), 1.3f, dashedStyle.Get());
        rt->DrawLine(D2D1::Point2F(ctrScr.x, ctrScr.y - 42.0f), D2D1::Point2F(ctrScr.x, ctrScr.y + 42.0f), amber.Get(), 1.3f, dashedStyle.Get());
    }
    if (activeH == TransformHandle::Rotate && shiftHeld) {
        const float ringR = 26.0f;
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(ctrScr.x, ctrScr.y), ringR, ringR), amber.Get(), 1.0f, dashedStyle.Get());
        for (int deg = 0; deg < 360; deg += 15) {
            const float rad = static_cast<float>(deg) * 3.14159265358979323846f / 180.0f;
            const float r0 = (deg % 45 == 0) ? (ringR - 6.0f) : (ringR - 3.5f);
            rt->DrawLine(
                D2D1::Point2F(ctrScr.x + std::cos(rad) * r0, ctrScr.y + std::sin(rad) * r0),
                D2D1::Point2F(ctrScr.x + std::cos(rad) * (ringR + 2.0f), ctrScr.y + std::sin(rad) * (ringR + 2.0f)),
                amber.Get(),
                (deg % 45 == 0) ? 1.6f : 1.0f);
        }
    }
    rt->DrawLine(D2D1::Point2F(ctrScr.x - 6.0f, ctrScr.y), D2D1::Point2F(ctrScr.x + 6.0f, ctrScr.y), darkStroke.Get(), 2.4f);
    rt->DrawLine(D2D1::Point2F(ctrScr.x, ctrScr.y - 6.0f), D2D1::Point2F(ctrScr.x, ctrScr.y + 6.0f), darkStroke.Get(), 2.4f);
    rt->DrawLine(D2D1::Point2F(ctrScr.x - 5.5f, ctrScr.y), D2D1::Point2F(ctrScr.x + 5.5f, ctrScr.y), accent.Get(), 1.3f);
    rt->DrawLine(D2D1::Point2F(ctrScr.x, ctrScr.y - 5.5f), D2D1::Point2F(ctrScr.x, ctrScr.y + 5.5f), accent.Get(), 1.3f);

    // 4. Top Rotation Stem + Circular Knob (Amber 15° Snap cue with Shift; Emerald dashed Free-Angle halo with Alt)
    const Vec2 topMidScr = vp.canvasToScreen(ctrl.topCenterCanvas());
    const Vec2 rotScr = vp.canvasToScreen(ctrl.rotateKnobCanvas(vp.zoom));
    ID2D1SolidColorBrush* rotAccent = (isRotating && shiftHeld)
        ? amber.Get()
        : ((isRotating && altHeld) ? emerald.Get() : accent.Get());
    rt->DrawLine(D2D1::Point2F(topMidScr.x, topMidScr.y), D2D1::Point2F(rotScr.x, rotScr.y), darkStroke.Get(), 3.0f);
    rt->DrawLine(D2D1::Point2F(topMidScr.x, topMidScr.y), D2D1::Point2F(rotScr.x, rotScr.y), rotAccent, 1.6f);

    const float rotR = isRotating ? 9.5f : 8.0f;
    const D2D1_ELLIPSE rotEl = D2D1::Ellipse(D2D1::Point2F(rotScr.x, rotScr.y), rotR, rotR);
    if (isRotating && altHeld) {
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(rotScr.x, rotScr.y), rotR + 3.5f, rotR + 3.5f), emerald.Get(), 1.4f, dashedStyle.Get());
    } else if (isRotating && shiftHeld) {
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(rotScr.x, rotScr.y), rotR + 3.5f, rotR + 3.5f), amber.Get(), 1.5f);
    }
    rt->FillEllipse(rotEl, isRotating ? rotAccent : white.Get());
    rt->DrawEllipse(rotEl, isRotating ? white.Get() : rotAccent, 2.0f);
    if (d2d_.d2dFactory()) {
        const float ir = rotR * 0.55f;
        ID2D1SolidColorBrush* glyphBr = isRotating
            ? ((rotAccent == amber.Get()) ? onAmber.Get() : white.Get())
            : rotAccent;
        drawVectorIcon(
            rt,
            d2d_.d2dFactory(),
            IconId::RotateCW,
            D2D1::RectF(rotScr.x - ir, rotScr.y - ir, rotScr.x + ir, rotScr.y + ir),
            glyphBr);
    }

    // 5. 8 Scale Handles — corners morph into locked diamonds when Aspect-Linked (Lock Aspect or Shift)!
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
        const bool isHot = (activeH == kHandleOrder[i] || hoverH == kHandleOrder[i]);
        const float half = isCorner ? (isHot ? 5.8f : 4.8f) : (isHot ? 4.8f : 3.8f);
        ID2D1SolidColorBrush* handleTone = (isCorner && aspectLinkedByShift) ? amber.Get() : accent.Get();

        if (isCorner && aspectLinked) {
            // Distinct locked-aspect diamond handle style (rotated 45° square with crisp inner dot)
            D2D1_MATRIX_3X2_F prev{};
            rt->GetTransform(&prev);
            rt->SetTransform(D2D1::Matrix3x2F::Rotation(45.0f, D2D1::Point2F(hs.x, hs.y)) * prev);
            const D2D1_ROUNDED_RECT dr = D2D1::RoundedRect(
                D2D1::RectF(hs.x - half, hs.y - half, hs.x + half, hs.y + half), 1.5f, 1.5f);
            rt->FillRoundedRectangle(dr, isHot ? handleTone : white.Get());
            rt->DrawRoundedRectangle(dr, isHot ? white.Get() : handleTone, 2.0f);
            rt->SetTransform(prev);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(hs.x, hs.y), 1.6f, 1.6f), isHot ? white.Get() : handleTone);
        } else {
            const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(
                D2D1::RectF(hs.x - half, hs.y - half, hs.x + half, hs.y + half),
                isCorner ? 2.0f : 3.5f,
                isCorner ? 2.0f : 3.5f);
            rt->FillRoundedRectangle(rr, isHot ? handleTone : white.Get());
            rt->DrawRoundedRectangle(rr, isHot ? white.Get() : handleTone, 1.8f);
        }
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
        const bool isDimBoxLinked = aspectLinked && (box.field == TransformField::Width || box.field == TransformField::Height);
        ID2D1SolidColorBrush* borderBr = (isEditing || isHover)
            ? accent.Get()
            : (isDimBoxLinked ? (aspectLinkedByShift ? amber.Get() : accent.Get()) : boxBorder.Get());
        rt->DrawRoundedRectangle(pill, borderBr, (isEditing || isDimBoxLinked) ? 1.6f : 1.1f);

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

    // 7. Interactive W↔H Aspect Chain-Link Icon directly between W and H boxes!
    // Lights up live in Amber when holding Shift, or Accent Blue when Lock Aspect is toggled ON.
    const D2D1_RECT_F linkRect = ctrl.computeAspectLinkRect(vp);
    const float lmidY = (linkRect.top + linkRect.bottom) * 0.5f;
    const float lmidX = (linkRect.left + linkRect.right) * 0.5f;
    ID2D1SolidColorBrush* linkTone = aspectLinkedByShift ? amber.Get() : accent.Get();

    if (aspectLinked) {
        // Short connecting bars linking W box <-> chain icon <-> H box
        rt->DrawLine(D2D1::Point2F(linkRect.left - 3.0f, lmidY), D2D1::Point2F(linkRect.left, lmidY), linkTone, 1.8f);
        rt->DrawLine(D2D1::Point2F(linkRect.right, lmidY), D2D1::Point2F(linkRect.right + 3.0f, lmidY), linkTone, 1.8f);
    }

    const D2D1_ROUNDED_RECT linkPill = D2D1::RoundedRect(linkRect, 5.0f, 5.0f);
    rt->FillRoundedRectangle(linkPill, aspectLinked ? linkTone : boxBg.Get());
    rt->DrawRoundedRectangle(
        linkPill,
        (aspectLinked || ctrl.hoveredAspectLink()) ? linkTone : boxBorder.Get(),
        (aspectLinked || ctrl.hoveredAspectLink()) ? 1.5f : 1.0f);

    // Crisp geometric two-link chain icon (connected when linked, open/gapped when unlinked)
    ID2D1SolidColorBrush* chainInk = aspectLinked
        ? (aspectLinkedByShift ? onAmber.Get() : white.Get())
        : (ctrl.hoveredAspectLink() ? boxText.Get() : boxMuted.Get());
    const float linkH = 3.2f;
    const float leftX0 = lmidX - 7.5f;
    const float leftX1 = aspectLinked ? (lmidX + 1.0f) : (lmidX - 1.5f);
    const float rightX0 = aspectLinked ? (lmidX - 1.0f) : (lmidX + 1.5f);
    const float rightX1 = lmidX + 7.5f;
    rt->DrawRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(leftX0, lmidY - linkH, leftX1, lmidY + linkH), linkH, linkH),
        chainInk,
        1.5f);
    rt->DrawRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(rightX0, lmidY - linkH, rightX1, lmidY + linkH), linkH, linkH),
        chainInk,
        1.5f);
    if (aspectLinked) {
        rt->DrawLine(D2D1::Point2F(lmidX - 2.2f, lmidY), D2D1::Point2F(lmidX + 2.2f, lmidY), chainInk, 1.5f);
    }
}

} // namespace fastsnip
