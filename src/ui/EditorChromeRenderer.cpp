#include "ui/EditorChromeRenderer.h"

#include "ui/EditorTheme.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

EditorChromeRenderer::EditorChromeRenderer(D2DContext& d2d) : d2d_(d2d) {}

void EditorChromeRenderer::renderCanvasToolOverlays(
    ID2D1RenderTarget* rt,
    const FrameDocument& fd,
    const CanvasToolController& tools,
    float zoom) const {
    if (!rt) return;

    const float iw = static_cast<float>(fd.displayWidth());
    const float ih = static_cast<float>(fd.displayHeight());

    if (tools.activeTool() == ToolKind::Select && tools.hasRegionSelection()) {
        const PixelRect& r = tools.regionSelection();
        const float l = static_cast<float>(r.x);
        const float t = static_cast<float>(r.y);
        const float rr = static_cast<float>(r.right());
        const float b = static_cast<float>(r.bottom());
        const float invZ = 1.0f / std::max(0.25f, zoom);

        ComPtr<ID2D1SolidColorBrush> dim, shadow, accent, white;
        rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.24f), &dim);
        rt->CreateSolidColorBrush(D2D1::ColorF(0.02f, 0.04f, 0.08f, 0.85f), &shadow);
        rt->CreateSolidColorBrush(EditorPalette::current().accent, &accent);
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.96f), &white);

        // Gently dim outside the selected portion so the selection stands out clearly
        rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, iw, t), dim.Get());
        rt->FillRectangle(D2D1::RectF(0.0f, b, iw, ih), dim.Get());
        rt->FillRectangle(D2D1::RectF(0.0f, t, l, b), dim.Get());
        rt->FillRectangle(D2D1::RectF(rr, t, iw, b), dim.Get());

        // 2-tone crisp dashed marquee border
        const D2D1_RECT_F selRect = D2D1::RectF(l, t, rr, b);
        rt->DrawRectangle(selRect, shadow.Get(), 2.0f * invZ);

        ComPtr<ID2D1StrokeStyle> dashStyle;
        if (d2d_.d2dFactory()) {
            const float dashes[] = {5.0f, 3.0f};
            D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(
                D2D1_CAP_STYLE_FLAT,
                D2D1_CAP_STYLE_FLAT,
                D2D1_CAP_STYLE_FLAT,
                D2D1_LINE_JOIN_MITER,
                10.0f,
                D2D1_DASH_STYLE_CUSTOM,
                0.0f);
            d2d_.d2dFactory()->CreateStrokeStyle(&sp, dashes, 2, &dashStyle);
        }
        rt->DrawRectangle(selRect, white.Get(), 1.5f * invZ, dashStyle.Get());
        rt->DrawRectangle(
            D2D1::RectF(l - 0.5f * invZ, t - 0.5f * invZ, rr + 0.5f * invZ, b + 0.5f * invZ),
            accent.Get(),
            1.0f * invZ,
            dashStyle.Get());

        if (!tools.isDraggingRegionSelection()) {
            const float hs = 4.0f * invZ;
            const D2D1_POINT_2F handles[] = {
                {l, t}, {(l + rr) * 0.5f, t}, {rr, t},
                {rr, (t + b) * 0.5f}, {rr, b}, {(l + rr) * 0.5f, b},
                {l, b}, {l, (t + b) * 0.5f},
            };
            for (const auto& hp : handles) {
                const D2D1_RECT_F hr = D2D1::RectF(hp.x - hs, hp.y - hs, hp.x + hs, hp.y + hs);
                rt->FillRectangle(hr, white.Get());
                rt->DrawRectangle(hr, accent.Get(), 1.5f * invZ);
            }
        }
    }

    if (tools.activeTool() == ToolKind::Crop && tools.hasCropBox() && !tools.pendingCrop().isEmpty()) {
        const auto& c = tools.pendingCrop();
        ComPtr<ID2D1SolidColorBrush> dim, accent;
        rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.56f), &dim);
        rt->CreateSolidColorBrush(EditorPalette::current().accent, &accent);
        rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, iw, static_cast<float>(c.y)), dim.Get());
        rt->FillRectangle(D2D1::RectF(0.0f, static_cast<float>(c.bottom()), iw, ih), dim.Get());
        rt->FillRectangle(D2D1::RectF(0.0f, static_cast<float>(c.y), static_cast<float>(c.x), static_cast<float>(c.bottom())), dim.Get());
        rt->FillRectangle(D2D1::RectF(static_cast<float>(c.right()), static_cast<float>(c.y), iw, static_cast<float>(c.bottom())), dim.Get());
        rt->DrawRectangle(
            D2D1::RectF(static_cast<float>(c.x), static_cast<float>(c.y), static_cast<float>(c.right()), static_cast<float>(c.bottom())),
            accent.Get(),
            2.0f / std::max(0.25f, zoom));
    }

    if (tools.activeTool() == ToolKind::Tear && tools.draggingSplitTear()) {
        const Vec2 a = tools.tearDragStart();
        const Vec2 b = tools.tearDragCurr();
        ComPtr<ID2D1SolidColorBrush> cutFill, cutBorder;
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.32f, 0.24f, 0.32f), &cutFill);
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.45f, 0.30f, 0.95f), &cutBorder);
        const float lw = 2.0f / std::max(0.25f, zoom);
        if (std::abs(b.y - a.y) >= std::abs(b.x - a.x)) {
            const float y0 = std::clamp(std::min(a.y, b.y), 0.0f, ih);
            const float y1 = std::clamp(std::max(a.y, b.y), 0.0f, ih);
            rt->FillRectangle(D2D1::RectF(0.0f, y0, iw, y1), cutFill.Get());
            rt->DrawLine(D2D1::Point2F(0.0f, y0), D2D1::Point2F(iw, y0), cutBorder.Get(), lw);
            rt->DrawLine(D2D1::Point2F(0.0f, y1), D2D1::Point2F(iw, y1), cutBorder.Get(), lw);
        } else {
            const float x0 = std::clamp(std::min(a.x, b.x), 0.0f, iw);
            const float x1 = std::clamp(std::max(a.x, b.x), 0.0f, iw);
            rt->FillRectangle(D2D1::RectF(x0, 0.0f, x1, ih), cutFill.Get());
            rt->DrawLine(D2D1::Point2F(x0, 0.0f), D2D1::Point2F(x0, ih), cutBorder.Get(), lw);
            rt->DrawLine(D2D1::Point2F(x1, 0.0f), D2D1::Point2F(x1, ih), cutBorder.Get(), lw);
        }
    }
}

void EditorChromeRenderer::renderBrushCursorOverlay(
    ID2D1RenderTarget* rt,
    const CanvasToolController& tools,
    const EditorChromeState& s) const {
    if (!rt || s.isPanning || s.spaceDown) return;
    const bool showLiveCircle = s.isBrushSizingDrag || (s.cursorInCanvas && tools.usesCircularCursor());
    if (!showLiveCircle) return;

    const float cx = s.isBrushSizingDrag ? s.brushDragAnchorX : s.cursorScreenX;
    const float cy = s.isBrushSizingDrag ? s.brushDragAnchorY : s.cursorScreenY;
    const float imgDiam = tools.effectiveBrushDiameter();
    const float radius = std::max(2.0f, imgDiam * s.zoom * 0.5f);

    ComPtr<ID2D1SolidColorBrush> darkRing, lightRing, tintBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.78f), &darkRing);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.94f), &lightRing);

    const D2D1_ELLIPSE el = D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius);
    if (tools.activeTool() == ToolKind::Pen || tools.activeTool() == ToolKind::Highlighter) {
        const auto c = tools.activeColor();
        rt->CreateSolidColorBrush(D2D1::ColorF(c.rf(), c.gf(), c.bf(), tools.activeTool() == ToolKind::Highlighter ? 0.24f : 0.14f), &tintBrush);
        rt->FillEllipse(el, tintBrush.Get());
    } else if (tools.activeTool() == ToolKind::CloneStamp) {
        rt->CreateSolidColorBrush(D2D1::ColorF(0.20f, 0.82f, 1.0f, 0.14f), &tintBrush);
        rt->FillEllipse(el, tintBrush.Get());
    } else if (tools.activeTool() == ToolKind::EraseAnnotation ||
               tools.activeTool() == ToolKind::ErasePixel ||
               tools.activeTool() == ToolKind::EraseWholeObject) {
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.35f, 0.35f, 0.14f), &tintBrush);
        rt->FillEllipse(el, tintBrush.Get());
    }

    rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius + 1.0f, radius + 1.0f), darkRing.Get(), 1.25f);
    rt->DrawEllipse(el, lightRing.Get(), 1.25f);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.5f, 1.5f), lightRing.Get());

    // Live tracking source crosshair for Clone Stamp tool
    if (tools.activeTool() == ToolKind::CloneStamp && s.hasCloneSourceScreen) {
        const float sx = s.cloneSourceScreenX;
        const float sy = s.cloneSourceScreenY;
        ComPtr<ID2D1SolidColorBrush> srcAccent;
        rt->CreateSolidColorBrush(D2D1::ColorF(0.22f, 0.85f, 1.0f, 0.96f), &srcAccent);
        const float arm = 9.0f;
        const float ringR = std::clamp(radius, 6.0f, 48.0f);
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(sx, sy), ringR + 1.0f, ringR + 1.0f), darkRing.Get(), 1.1f);
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(sx, sy), ringR, ringR), srcAccent.Get(), 1.1f);
        rt->DrawLine(D2D1::Point2F(sx - arm, sy), D2D1::Point2F(sx + arm, sy), darkRing.Get(), 2.8f);
        rt->DrawLine(D2D1::Point2F(sx, sy - arm), D2D1::Point2F(sx, sy + arm), darkRing.Get(), 2.8f);
        rt->DrawLine(D2D1::Point2F(sx - arm, sy), D2D1::Point2F(sx + arm, sy), srcAccent.Get(), 1.4f);
        rt->DrawLine(D2D1::Point2F(sx, sy - arm), D2D1::Point2F(sx, sy + arm), srcAccent.Get(), 1.4f);
    }

    if (s.isBrushSizingDrag || s.showBrushBadge) {
        const std::wstring lbl = std::to_wstring(static_cast<int>(std::round(imgDiam))) + L" px";
        const float bx = cx + radius + 10.0f;
        const float by = cy - 11.0f;
        const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + 54.0f, by + 22.0f), 5.0f, 5.0f);
        const auto& pal = EditorPalette::current();
        ComPtr<ID2D1SolidColorBrush> bg, border, fg;
        rt->CreateSolidColorBrush(pal.tooltipBg, &bg);
        rt->CreateSolidColorBrush(pal.accent, &border);
        rt->CreateSolidColorBrush(pal.tooltipText, &fg);
        rt->FillRoundedRectangle(pill, bg.Get());
        rt->DrawRoundedRectangle(pill, border.Get(), 1.0f);
        if (auto fmt = d2d_.createTextFormat(11.0f, true, L"Consolas")) {
            fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rt->DrawTextW(lbl.c_str(), static_cast<UINT32>(lbl.size()), fmt.Get(), pill.rect, fg.Get());
        }
    }
}

void EditorChromeRenderer::renderStatusBar(
    ID2D1RenderTarget* rt,
    const CaptureDocument& doc,
    const CanvasToolController& tools,
    const EditorChromeState& s) const {
    if (!rt) return;
    const auto& pal = EditorPalette::current();
    const float y0 = static_cast<float>(s.clientH) - s.statusBarH;
    ComPtr<ID2D1SolidColorBrush> bg, border, text;
    rt->CreateSolidColorBrush(pal.subBarBg, &bg);
    rt->CreateSolidColorBrush(pal.border, &border);
    rt->CreateSolidColorBrush(pal.mutedText, &text);
    rt->FillRectangle(D2D1::RectF(0.0f, y0, static_cast<float>(s.clientW), static_cast<float>(s.clientH)), bg.Get());
    rt->DrawLine(D2D1::Point2F(0.0f, y0), D2D1::Point2F(static_cast<float>(s.clientW), y0), border.Get(), 1.0f);

    std::wostringstream oss;
    if (!doc.empty()) {
        const auto& fd = doc.activeFrame();
        const int dw = fd.displayWidth();
        const int dh = fd.displayHeight();
        oss << dw << L" × " << dh << L" px";
        if (!fd.transform().isIdentity()) {
            oss << L" (Orig " << fd.image().width << L"×" << fd.image().height << L")";
        }
        oss << L"   |   Zoom " << static_cast<int>(std::round(s.zoom * 100.0f)) << L"%";
        const FrameBuffer& sampleBuf = (s.effectiveSampleImage && s.effectiveSampleImage->isValid())
            ? *s.effectiveSampleImage
            : fd.image();
        if (s.cursorInCanvas && s.cursorImgX >= 0 && s.cursorImgY >= 0 &&
            s.cursorImgX < sampleBuf.width && s.cursorImgY < sampleBuf.height) {
            const uint32_t argb = sampleBuf.sampleArgb(s.cursorImgX, s.cursorImgY);
            oss << L"   |   (" << s.cursorImgX << L", " << s.cursorImgY << L")  #"
                << std::uppercase << std::hex << std::setfill(L'0')
                << std::setw(2) << ((argb >> 16) & 0xFF) << std::setw(2) << ((argb >> 8) & 0xFF)
                << std::setw(2) << (argb & 0xFF) << std::dec;
        }
        if (doc.frameCount() > 1) oss << L"   |   Frame " << (doc.activeIndex() + 1) << L" / " << doc.frameCount();
        else if (!s.galleryPosition.empty()) oss << L"   |   Image " << s.galleryPosition;

        if (tools.activeTool() == ToolKind::CloneStamp) {
            oss << L"   |   Alt+Click: Set source • Drag: Clone • Ctrl+Wheel: Resize ("
                << static_cast<int>(std::round(tools.effectiveBrushDiameter())) << L"px)";
        } else if (tools.usesCircularCursor()) {
            oss << L"   |   Wheel: Zoom • Ctrl+Wheel / Ctrl+Right-Drag: Resize (" << static_cast<int>(std::round(tools.effectiveBrushDiameter())) << L"px)";
        } else if (tools.activeTool() == ToolKind::Select && tools.hasRegionSelection()) {
            const auto& r = tools.regionSelection();
            oss << L"   |   Selection: " << r.width << L" × " << r.height
                << L" px   |   Ctrl+C: Copy selection • Drag handles to resize • Esc: Clear";
        } else if (tools.activeTool() == ToolKind::Select && tools.selectedAnnotationId().has_value()) {
            oss << L"   |   Drag to move • Drag handles to resize/reshape • Width/Color live-updates • Del: remove";
        } else if (tools.activeTool() == ToolKind::Select) {
            oss << L"   |   Drag to select image portion (Ctrl+C copies it) • Shift+Drag: select over annotations • Click annotation to edit";
        } else if (tools.activeTool() == ToolKind::Tear) {
            oss << L"   |   Toggle borders above, or drag vertically/horizontally to Split-Tear!";
        } else if (tools.activeTool() == ToolKind::Crop) {
            oss << L"   |   Drag crop box then press Enter";
        } else if (tools.activeTool() == ToolKind::Text) {
            oss << L"   |   Click to type • Enter: newline • Ctrl+Enter: commit";
        }
    } else {
        oss << L"FastSnip Ready   |   Ctrl+O: Open .fsnip/Image   |   Ctrl+,: Settings   |   Ctrl+R: Toggle Recents";
    }

    if (auto fmt = d2d_.createTextFormat(11.5f, false, L"Consolas")) {
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const std::wstring str = oss.str();
        rt->DrawTextW(str.c_str(), static_cast<UINT32>(str.size()), fmt.Get(),
                      D2D1::RectF(12.0f, y0, static_cast<float>(s.clientW) - 26.0f, static_cast<float>(s.clientH)), text.Get());
    }
}

void EditorChromeRenderer::renderResizeGrip(ID2D1RenderTarget* rt, const EditorChromeState& s) const {
    if (!rt || s.isZoomedWindow) return;
    const auto& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> lightGrip, darkGrip;
    rt->CreateSolidColorBrush(pal.gripLight, &lightGrip);
    rt->CreateSolidColorBrush(pal.gripDark, &darkGrip);

    const float rx = static_cast<float>(s.clientW) - 4.0f;
    const float by = static_cast<float>(s.clientH) - 4.0f;
    const float offsets[] = {4.0f, 8.0f, 12.0f};
    for (float off : offsets) {
        rt->DrawLine(D2D1::Point2F(rx - off + 1.0f, by + 1.0f), D2D1::Point2F(rx + 1.0f, by - off + 1.0f), darkGrip.Get(), 1.4f);
        rt->DrawLine(D2D1::Point2F(rx - off, by), D2D1::Point2F(rx, by - off), lightGrip.Get(), 1.4f);
    }
}

void EditorChromeRenderer::renderToast(ID2D1RenderTarget* rt, const EditorChromeState& s) const {
    if (!rt || s.toastText.empty()) return;
    auto fmt = d2d_.createTextFormat(12.5f, true);
    if (!fmt) return;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(d2d_.dwriteFactory()->CreateTextLayout(s.toastText.c_str(), static_cast<UINT32>(s.toastText.size()), fmt.Get(), 600.0f, 32.0f, &layout))) {
        return;
    }
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);

    const float w = m.width + 28.0f;
    const float h = 32.0f;
    const float x = (s.canvasViewport.left + s.canvasViewport.right - w) * 0.5f;
    const float y = s.toolbarTotalH + 14.0f;
    const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), 8.0f, 8.0f);

    const auto& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(pal.toastBg, &bg);
    rt->CreateSolidColorBrush(pal.success, &border);
    rt->CreateSolidColorBrush(pal.toastText, &fg);
    rt->FillRoundedRectangle(pill, bg.Get());
    rt->DrawRoundedRectangle(pill, border.Get(), 1.5f);
    rt->DrawTextLayout(D2D1::Point2F(x + 14.0f, y + 7.0f), layout.Get(), fg.Get());
}

} // namespace fastsnip
