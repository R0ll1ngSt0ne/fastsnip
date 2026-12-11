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

    const float iw = static_cast<float>(fd.image().width);
    const float ih = static_cast<float>(fd.image().height);

    if (tools.activeTool() == ToolKind::Crop && tools.hasCropBox() && !tools.pendingCrop().isEmpty()) {
        const auto& c = tools.pendingCrop();
        ComPtr<ID2D1SolidColorBrush> dim, accent;
        rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.56f), &dim);
        rt->CreateSolidColorBrush(EditorPalette::kAccent, &accent);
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
    } else if (tools.activeTool() == ToolKind::EraseAnnotation ||
               tools.activeTool() == ToolKind::ErasePixel ||
               tools.activeTool() == ToolKind::EraseWholeObject) {
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.35f, 0.35f, 0.14f), &tintBrush);
        rt->FillEllipse(el, tintBrush.Get());
    }

    rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius + 1.0f, radius + 1.0f), darkRing.Get(), 1.25f);
    rt->DrawEllipse(el, lightRing.Get(), 1.25f);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.5f, 1.5f), lightRing.Get());

    if (s.isBrushSizingDrag || s.showBrushBadge) {
        const std::wstring lbl = std::to_wstring(static_cast<int>(std::round(imgDiam))) + L" px";
        const float bx = cx + radius + 10.0f;
        const float by = cy - 11.0f;
        const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + 54.0f, by + 22.0f), 5.0f, 5.0f);
        ComPtr<ID2D1SolidColorBrush> bg, border;
        rt->CreateSolidColorBrush(D2D1::ColorF(0.06f, 0.08f, 0.12f, 0.92f), &bg);
        rt->CreateSolidColorBrush(EditorPalette::kAccent, &border);
        rt->FillRoundedRectangle(pill, bg.Get());
        rt->DrawRoundedRectangle(pill, border.Get(), 1.0f);
        if (auto fmt = d2d_.createTextFormat(11.0f, true, L"Consolas")) {
            fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rt->DrawTextW(lbl.c_str(), static_cast<UINT32>(lbl.size()), fmt.Get(), pill.rect, lightRing.Get());
        }
    }
}

void EditorChromeRenderer::renderStatusBar(
    ID2D1RenderTarget* rt,
    const CaptureDocument& doc,
    const CanvasToolController& tools,
    const EditorChromeState& s) const {
    if (!rt) return;
    const float y0 = static_cast<float>(s.clientH) - s.statusBarH;
    ComPtr<ID2D1SolidColorBrush> bg, border, text;
    rt->CreateSolidColorBrush(EditorPalette::kSubBarBg, &bg);
    rt->CreateSolidColorBrush(EditorPalette::kBorder, &border);
    rt->CreateSolidColorBrush(EditorPalette::kMutedText, &text);
    rt->FillRectangle(D2D1::RectF(0.0f, y0, static_cast<float>(s.clientW), static_cast<float>(s.clientH)), bg.Get());
    rt->DrawLine(D2D1::Point2F(0.0f, y0), D2D1::Point2F(static_cast<float>(s.clientW), y0), border.Get(), 1.0f);

    std::wostringstream oss;
    if (!doc.empty()) {
        const auto& img = doc.activeFrame().image();
        oss << img.width << L" × " << img.height << L" px   |   Zoom " << static_cast<int>(std::round(s.zoom * 100.0f)) << L"%";
        if (s.cursorInCanvas && s.cursorImgX >= 0 && s.cursorImgY >= 0 && s.cursorImgX < img.width && s.cursorImgY < img.height) {
            const uint32_t argb = img.sampleArgb(s.cursorImgX, s.cursorImgY);
            oss << L"   |   (" << s.cursorImgX << L", " << s.cursorImgY << L")  #"
                << std::uppercase << std::hex << std::setfill(L'0')
                << std::setw(2) << ((argb >> 16) & 0xFF) << std::setw(2) << ((argb >> 8) & 0xFF)
                << std::setw(2) << (argb & 0xFF) << std::dec;
        }
        if (doc.frameCount() > 1) oss << L"   |   Frame " << (doc.activeIndex() + 1) << L" / " << doc.frameCount();
        if (tools.usesCircularCursor()) {
            oss << L"   |   Alt+Wheel / Alt+Right-Drag: Resize (" << static_cast<int>(std::round(tools.effectiveBrushDiameter())) << L"px)";
        } else if (tools.activeTool() == ToolKind::Select && tools.selectedAnnotationId().has_value()) {
            oss << L"   |   Drag to move • Drag handles to resize/reshape • Width/Color live-updates • Del: remove";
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
    ComPtr<ID2D1SolidColorBrush> lightGrip, darkGrip;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.62f, 0.68f, 0.78f, 0.85f), &lightGrip);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.06f, 0.09f, 0.85f), &darkGrip);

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

    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.06f, 0.14f, 0.10f, 0.94f), &bg);
    rt->CreateSolidColorBrush(EditorPalette::kSuccess, &border);
    rt->CreateSolidColorBrush(EditorPalette::kText, &fg);
    rt->FillRoundedRectangle(pill, bg.Get());
    rt->DrawRoundedRectangle(pill, border.Get(), 1.5f);
    rt->DrawTextLayout(D2D1::Point2F(x + 14.0f, y + 7.0f), layout.Get(), fg.Get());
}

} // namespace fastsnip
