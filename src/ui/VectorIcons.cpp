#include "ui/VectorIcons.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

// Normalized 24x24 optical drawing canvas mapped onto the centered square inside `box`.
class IconCanvas {
public:
    IconCanvas(ID2D1RenderTarget* rt, ID2D1Factory* factory, D2D1_RECT_F box, ID2D1Brush* brush)
        : rt_(rt), factory_(factory), brush_(brush) {
        const float bw = box.right - box.left;
        const float bh = box.bottom - box.top;
        side_ = std::min(bw, bh);
        if (side_ <= 0.5f) return;

        const float cx = (box.left + box.right) * 0.5f;
        const float cy = (box.top + box.bottom) * 0.5f;
        ox_ = cx - side_ * 0.5f;
        oy_ = cy - side_ * 0.5f;
        k_ = side_ / 24.0f;
        // Uniform Lucide/Fluent optical stroke weight scaled proportionally to icon size.
        sw_ = std::clamp(side_ * (2.05f / 24.0f), 1.32f, 2.25f);

        const D2D1_STROKE_STYLE_PROPERTIES props = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND,
            D2D1_CAP_STYLE_ROUND,
            D2D1_CAP_STYLE_ROUND,
            D2D1_LINE_JOIN_ROUND,
            2.0f);
        factory_->CreateStrokeStyle(&props, nullptr, 0, &roundStyle_);
    }

    bool valid() const noexcept { return side_ > 0.5f; }

    D2D1_POINT_2F pt(float x, float y) const noexcept {
        return D2D1::Point2F(ox_ + x * k_, oy_ + y * k_);
    }

    float sz(float v) const noexcept { return v * k_; }
    float stroke(float mul = 1.0f) const noexcept { return sw_ * mul; }
    ID2D1StrokeStyle* style() const noexcept { return roundStyle_.Get(); }

    void line(float x1, float y1, float x2, float y2, float wMul = 1.0f) const {
        rt_->DrawLine(pt(x1, y1), pt(x2, y2), brush_, stroke(wMul), style());
    }

    void rect(float x, float y, float w, float h, float rx = 0.0f, bool filled = false, float wMul = 1.0f) const {
        const D2D1_RECT_F r = D2D1::RectF(ox_ + x * k_, oy_ + y * k_, ox_ + (x + w) * k_, oy_ + (y + h) * k_);
        if (rx > 0.01f) {
            const float rr = sz(rx);
            const D2D1_ROUNDED_RECT roundR = D2D1::RoundedRect(r, rr, rr);
            if (filled) rt_->FillRoundedRectangle(roundR, brush_);
            else rt_->DrawRoundedRectangle(roundR, brush_, stroke(wMul), style());
        } else {
            if (filled) rt_->FillRectangle(r, brush_);
            else rt_->DrawRectangle(r, brush_, stroke(wMul), style());
        }
    }

    void circle(float cx, float cy, float r, bool filled = false, float wMul = 1.0f) const {
        ellipse(cx, cy, r, r, filled, wMul);
    }

    void ellipse(float cx, float cy, float rx, float ry, bool filled = false, float wMul = 1.0f) const {
        const D2D1_ELLIPSE el = D2D1::Ellipse(pt(cx, cy), sz(rx), sz(ry));
        if (filled) rt_->FillEllipse(el, brush_);
        else rt_->DrawEllipse(el, brush_, stroke(wMul), style());
    }

    void dot(float cx, float cy, float r = 1.15f) const {
        circle(cx, cy, r, true);
    }

    void polyline(
        std::initializer_list<std::pair<float, float>> pts,
        bool closed = false,
        bool filled = false,
        float wMul = 1.0f) const {
        if (pts.size() < 2) return;
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(factory_->CreatePathGeometry(&geo))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(&sink))) return;
        auto it = pts.begin();
        sink->BeginFigure(pt(it->first, it->second), filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        for (++it; it != pts.end(); ++it) {
            sink->AddLine(pt(it->first, it->second));
        }
        sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        if (FAILED(sink->Close())) return;
        if (filled) rt_->FillGeometry(geo.Get(), brush_);
        else rt_->DrawGeometry(geo.Get(), brush_, stroke(wMul), style());
    }

    // Draws a smooth elliptical arc. Angles in degrees: 0=right(+X), 90=down(+Y), positive sweep=clockwise.
    void arc(
        float cx,
        float cy,
        float rx,
        float ry,
        float startDeg,
        float sweepDeg,
        float wMul = 1.0f) const {
        const float sRad = startDeg * kDegToRad;
        const float eRad = (startDeg + sweepDeg) * kDegToRad;
        const D2D1_POINT_2F p0 = pt(cx + rx * std::cos(sRad), cy + ry * std::sin(sRad));
        const D2D1_POINT_2F p1 = pt(cx + rx * std::cos(eRad), cy + ry * std::sin(eRad));

        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(factory_->CreatePathGeometry(&geo))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(&sink))) return;
        sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc(D2D1::ArcSegment(
            p1,
            D2D1::SizeF(sz(rx), sz(ry)),
            0.0f,
            sweepDeg >= 0.0f ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
            std::abs(sweepDeg) > 180.0f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        if (FAILED(sink->Close())) return;
        rt_->DrawGeometry(geo.Get(), brush_, stroke(wMul), style());
    }

    template <typename BuildFn>
    void customPath(BuildFn&& build, bool filled = false, float wMul = 1.0f) const {
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(factory_->CreatePathGeometry(&geo))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(&sink))) return;
        build(sink.Get());
        if (FAILED(sink->Close())) return;
        if (filled) rt_->FillGeometry(geo.Get(), brush_);
        else rt_->DrawGeometry(geo.Get(), brush_, stroke(wMul), style());
    }

private:
    ID2D1RenderTarget* rt_ = nullptr;
    ID2D1Factory* factory_ = nullptr;
    ID2D1Brush* brush_ = nullptr;
    ComPtr<ID2D1StrokeStyle> roundStyle_;
    float side_ = 0.0f;
    float ox_ = 0.0f;
    float oy_ = 0.0f;
    float k_ = 1.0f;
    float sw_ = 1.6f;
};

} // namespace

void drawVectorIcon(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    IconId icon,
    D2D1_RECT_F box,
    ID2D1Brush* brush) {
    if (!rt || !factory || !brush) return;

    const IconCanvas c(rt, factory, box, brush);
    if (!c.valid()) return;

    switch (icon) {
        case IconId::Select: {
            // Crisp modern pointer cursor
            c.polyline({
                {5.5f, 3.2f},
                {5.5f, 19.2f},
                {9.7f, 15.2f},
                {12.8f, 20.6f},
                {15.4f, 19.2f},
                {12.3f, 13.8f},
                {18.2f, 13.3f},
            }, true, false);
            break;
        }
        case IconId::Pen: {
            // Sleek diagonal pencil with collar line
            c.polyline({
                {3.5f, 20.5f},
                {5.0f, 14.8f},
                {16.2f, 3.6f},
                {20.4f, 7.8f},
                {9.2f, 19.0f},
            }, true, false);
            c.line(13.6f, 6.2f, 17.8f, 10.4f, 0.90f);
            break;
        }
        case IconId::Highlighter: {
            // Angled chisel marker + crisp highlight bar underneath with clean separation
            c.polyline({
                {6.0f, 13.0f},
                {15.2f, 3.8f},
                {19.8f, 8.4f},
                {10.6f, 17.6f},
            }, true, false);
            c.polyline({
                {6.0f, 13.0f},
                {4.2f, 17.6f},
                {10.6f, 17.6f},
            }, false, false);
            c.line(3.6f, 20.6f, 20.0f, 20.6f, 1.15f);
            break;
        }
        case IconId::Arrow: {
            c.line(4.5f, 19.5f, 19.2f, 4.8f);
            c.polyline({{10.5f, 4.5f}, {19.5f, 4.5f}, {19.5f, 13.5f}}, false, false);
            break;
        }
        case IconId::Line: {
            c.line(4.2f, 19.8f, 19.8f, 4.2f, 1.1f);
            c.dot(4.2f, 19.8f, 1.4f);
            c.dot(19.8f, 4.2f, 1.4f);
            break;
        }
        case IconId::Rect: {
            c.rect(3.2f, 5.0f, 17.6f, 14.0f, 2.2f);
            break;
        }
        case IconId::Ellipse: {
            c.ellipse(12.0f, 12.0f, 8.8f, 6.8f);
            break;
        }
        case IconId::Text: {
            // Clean serifless capital T with subtle feet
            c.polyline({{4.5f, 7.2f}, {4.5f, 4.5f}, {19.5f, 4.5f}, {19.5f, 7.2f}}, false, false);
            c.line(12.0f, 4.5f, 12.0f, 19.5f);
            c.line(8.5f, 19.5f, 15.5f, 19.5f);
            break;
        }
        case IconId::StepBadge: {
            // Circular step badge with clean "1"
            c.circle(12.0f, 12.0f, 8.8f);
            c.polyline({{10.0f, 9.6f}, {12.3f, 7.5f}, {12.3f, 16.5f}}, false, false);
            c.line(10.0f, 16.5f, 14.5f, 16.5f);
            break;
        }
        case IconId::Pixelate: {
            // Crisp 3x3 mosaic checker with rounded tiles
            constexpr float tile = 4.4f;
            constexpr float step = 6.2f;
            constexpr float start = 3.6f;
            for (int r = 0; r < 3; ++r) {
                for (int col = 0; col < 3; ++col) {
                    if (((r + col) & 1) == 0) {
                        c.rect(start + col * step, start + r * step, tile, tile, 0.9f, true);
                    }
                }
            }
            break;
        }
        case IconId::CloneStamp: {
            // Clean rubber stamp: smooth knob, flared neck, rounded base, ink line
            c.arc(12.0f, 6.6f, 3.0f, 3.0f, 145.0f, 250.0f);
            c.polyline({
                {9.6f, 8.4f},
                {8.8f, 12.4f},
                {4.2f, 12.4f},
                {3.5f, 13.2f},
                {3.5f, 16.5f},
                {20.5f, 16.5f},
                {20.5f, 13.2f},
                {19.8f, 12.4f},
                {15.2f, 12.4f},
                {14.4f, 8.4f},
            }, false, false);
            c.line(4.5f, 20.0f, 19.5f, 20.0f, 1.05f);
            break;
        }
        case IconId::Eraser: {
            // Exact 45-degree chamfered eraser block + clean parting line + baseline
            c.polyline({
                {7.0f, 19.5f},
                {3.5f, 16.0f},
                {13.5f, 5.5f},
                {20.0f, 12.0f},
                {12.8f, 19.5f},
            }, true, false);
            c.line(8.2f, 11.0f, 14.7f, 17.5f, 0.90f);
            c.line(5.2f, 19.5f, 20.4f, 19.5f);
            break;
        }
        case IconId::Crop: {
            c.polyline({{6.5f, 2.8f}, {6.5f, 17.5f}, {21.2f, 17.5f}}, false, false);
            c.polyline({{2.8f, 6.5f}, {17.5f, 6.5f}, {17.5f, 21.2f}}, false, false);
            break;
        }
        case IconId::Tear: {
            // Crisp torn sheet with clean 3-tooth jagged bottom edge
            c.polyline({
                {4.2f, 3.5f},
                {19.8f, 3.5f},
                {19.8f, 15.2f},
                {16.8f, 20.2f},
                {14.0f, 15.6f},
                {12.0f, 20.2f},
                {10.0f, 15.6f},
                {7.2f, 20.2f},
                {4.2f, 15.2f},
            }, true, false);
            break;
        }
        case IconId::Undo: {
            // Smooth circular U-turn arc + crisp chevron arrowhead
            c.polyline({{8.8f, 4.6f}, {4.2f, 9.0f}, {8.8f, 13.4f}}, false, false);
            c.customPath([&](ID2D1GeometrySink* sink) {
                sink->BeginFigure(c.pt(4.8f, 9.0f), D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddLine(c.pt(14.2f, 9.0f));
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(14.2f, 19.4f),
                    D2D1::SizeF(c.sz(5.2f), c.sz(5.2f)),
                    0.0f,
                    D2D1_SWEEP_DIRECTION_CLOCKWISE,
                    D2D1_ARC_SIZE_SMALL));
                sink->AddLine(c.pt(9.6f, 19.4f));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
            });
            break;
        }
        case IconId::Redo: {
            c.polyline({{15.2f, 4.6f}, {19.8f, 9.0f}, {15.2f, 13.4f}}, false, false);
            c.customPath([&](ID2D1GeometrySink* sink) {
                sink->BeginFigure(c.pt(19.2f, 9.0f), D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddLine(c.pt(9.8f, 9.0f));
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(9.8f, 19.4f),
                    D2D1::SizeF(c.sz(5.2f), c.sz(5.2f)),
                    0.0f,
                    D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                    D2D1_ARC_SIZE_SMALL));
                sink->AddLine(c.pt(14.4f, 19.4f));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
            });
            break;
        }
        case IconId::Copy: {
            // Lucide overlapping rounded cards with clean separation
            c.rect(8.6f, 8.6f, 11.8f, 11.8f, 2.2f);
            c.customPath([&](ID2D1GeometrySink* sink) {
                sink->BeginFigure(c.pt(5.8f, 15.4f), D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddLine(c.pt(5.4f, 15.4f));
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(3.6f, 13.6f),
                    D2D1::SizeF(c.sz(1.8f), c.sz(1.8f)),
                    0.0f,
                    D2D1_SWEEP_DIRECTION_CLOCKWISE,
                    D2D1_ARC_SIZE_SMALL));
                sink->AddLine(c.pt(3.6f, 5.4f));
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(5.4f, 3.6f),
                    D2D1::SizeF(c.sz(1.8f), c.sz(1.8f)),
                    0.0f,
                    D2D1_SWEEP_DIRECTION_CLOCKWISE,
                    D2D1_ARC_SIZE_SMALL));
                sink->AddLine(c.pt(13.6f, 3.6f));
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(15.4f, 5.4f),
                    D2D1::SizeF(c.sz(1.8f), c.sz(1.8f)),
                    0.0f,
                    D2D1_SWEEP_DIRECTION_CLOCKWISE,
                    D2D1_ARC_SIZE_SMALL));
                sink->AddLine(c.pt(15.4f, 5.8f));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
            });
            break;
        }
        case IconId::Save: {
            // Sleek modern floppy disk with balanced negative space
            c.polyline({
                {4.2f, 3.5f},
                {15.8f, 3.5f},
                {20.2f, 7.9f},
                {20.2f, 19.6f},
                {19.4f, 20.4f},
                {4.6f, 20.4f},
                {3.8f, 19.6f},
                {3.8f, 4.3f},
            }, true, false);
            c.polyline({{7.5f, 3.6f}, {7.5f, 8.6f}, {14.6f, 8.6f}, {14.6f, 3.6f}}, false, false, 0.90f);
            c.polyline({{7.0f, 20.3f}, {7.0f, 13.6f}, {17.0f, 13.6f}, {17.0f, 20.3f}}, false, false, 0.90f);
            break;
        }
        case IconId::ContactSheet: {
            c.rect(3.5f, 3.5f, 7.2f, 7.2f, 1.5f);
            c.rect(13.3f, 3.5f, 7.2f, 7.2f, 1.5f);
            c.rect(3.5f, 13.3f, 7.2f, 7.2f, 1.5f);
            c.rect(13.3f, 13.3f, 7.2f, 7.2f, 1.5f);
            break;
        }
        case IconId::SaveAll: {
            c.rect(3.6f, 7.4f, 13.0f, 13.0f, 2.0f);
            c.polyline({
                {7.6f, 4.0f},
                {18.6f, 4.0f},
                {20.2f, 5.6f},
                {20.2f, 16.4f},
            }, false, false);
            break;
        }
        case IconId::Gif: {
            c.rect(2.8f, 4.8f, 18.4f, 14.4f, 3.0f);
            c.polyline({{9.8f, 8.8f}, {16.0f, 12.0f}, {9.8f, 15.2f}}, true, true);
            break;
        }
        case IconId::Play: {
            c.polyline({{6.8f, 4.6f}, {19.2f, 12.0f}, {6.8f, 19.4f}}, true, true);
            break;
        }
        case IconId::Pause: {
            c.rect(5.8f, 4.6f, 4.4f, 14.8f, 1.3f, true);
            c.rect(13.8f, 4.6f, 4.4f, 14.8f, 1.3f, true);
            break;
        }
        case IconId::Trash: {
            c.line(3.8f, 6.4f, 20.2f, 6.4f);
            c.polyline({{8.8f, 6.4f}, {8.8f, 3.8f}, {15.2f, 3.8f}, {15.2f, 6.4f}}, false, false);
            c.polyline({
                {5.6f, 6.4f},
                {6.7f, 19.2f},
                {7.6f, 20.2f},
                {16.4f, 20.2f},
                {17.3f, 19.2f},
                {18.4f, 6.4f},
            }, false, false);
            c.line(10.0f, 10.2f, 10.0f, 16.4f, 0.88f);
            c.line(14.0f, 10.2f, 14.0f, 16.4f, 0.88f);
            break;
        }
        case IconId::Grid: {
            c.rect(3.6f, 3.6f, 16.8f, 16.8f, 2.0f);
            c.line(12.0f, 3.8f, 12.0f, 20.2f, 0.88f);
            c.line(3.8f, 12.0f, 20.2f, 12.0f, 0.88f);
            break;
        }
        case IconId::Settings: {
            // Smooth continuous 8-tooth geometric gear + crisp central ring (zero heavy radiating sticks)
            constexpr int kTeeth = 8;
            constexpr float rOut = 9.4f;
            constexpr float rIn = 7.1f;
            constexpr float step = 2.0f * kPi / static_cast<float>(kTeeth);
            c.customPath([&](ID2D1GeometrySink* sink) {
                for (int i = 0; i < kTeeth; ++i) {
                    const float base = static_cast<float>(i) * step;
                    const float a0 = base - step * 0.27f;
                    const float a1 = base - step * 0.14f;
                    const float a2 = base + step * 0.14f;
                    const float a3 = base + step * 0.27f;
                    const D2D1_POINT_2F p0 = c.pt(12.0f + rIn * std::cos(a0), 12.0f + rIn * std::sin(a0));
                    const D2D1_POINT_2F p1 = c.pt(12.0f + rOut * std::cos(a1), 12.0f + rOut * std::sin(a1));
                    const D2D1_POINT_2F p2 = c.pt(12.0f + rOut * std::cos(a2), 12.0f + rOut * std::sin(a2));
                    const D2D1_POINT_2F p3 = c.pt(12.0f + rIn * std::cos(a3), 12.0f + rIn * std::sin(a3));
                    if (i == 0) sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
                    else sink->AddLine(p0);
                    sink->AddLine(p1);
                    sink->AddLine(p2);
                    sink->AddLine(p3);
                }
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, false, 0.92f);
            c.circle(12.0f, 12.0f, 3.0f, false, 0.95f);
            break;
        }
        case IconId::Recents: {
            // Crisp history clock icon
            c.circle(12.0f, 12.0f, 8.6f);
            c.polyline({{12.0f, 7.0f}, {12.0f, 12.2f}, {15.6f, 14.4f}}, false, false);
            break;
        }
        case IconId::Folder: {
            c.polyline({
                {3.2f, 6.2f},
                {4.2f, 5.2f},
                {9.2f, 5.2f},
                {11.2f, 7.6f},
                {19.8f, 7.6f},
                {20.8f, 8.6f},
                {20.8f, 18.2f},
                {19.8f, 19.2f},
                {4.2f, 19.2f},
                {3.2f, 18.2f},
            }, true, false);
            break;
        }
        case IconId::ColorPicker: {
            // Sleek eyedropper / pipette
            c.polyline({
                {13.4f, 6.6f},
                {16.8f, 3.2f},
                {20.8f, 7.2f},
                {17.4f, 10.6f},
            }, true, true);
            c.line(11.4f, 5.4f, 18.6f, 12.6f, 1.15f);
            c.polyline({
                {12.8f, 8.2f},
                {5.8f, 15.2f},
                {3.6f, 20.4f},
                {8.8f, 18.2f},
                {15.8f, 11.2f},
            }, true, false);
            break;
        }
        case IconId::TransformRegion: {
            // Clean transform box with crisp corner handles + top rotation stem & circle
            c.rect(4.6f, 8.6f, 14.8f, 11.6f, 1.0f, false, 0.92f);
            c.line(12.0f, 8.6f, 12.0f, 4.6f, 0.92f);
            c.circle(12.0f, 3.8f, 1.5f, true);
            constexpr float h = 1.6f;
            c.rect(4.6f - h, 8.6f - h, h * 2.0f, h * 2.0f, 0.4f, true);
            c.rect(19.4f - h, 8.6f - h, h * 2.0f, h * 2.0f, 0.4f, true);
            c.rect(4.6f - h, 20.2f - h, h * 2.0f, h * 2.0f, 0.4f, true);
            c.rect(19.4f - h, 20.2f - h, h * 2.0f, h * 2.0f, 0.4f, true);
            break;
        }
        case IconId::Resize: {
            c.rect(3.4f, 3.4f, 17.2f, 17.2f, 2.2f, false, 0.92f);
            c.line(7.8f, 16.2f, 16.2f, 7.8f);
            c.polyline({{11.6f, 7.6f}, {16.4f, 7.6f}, {16.4f, 12.4f}}, false, false);
            c.polyline({{12.4f, 16.4f}, {7.6f, 16.4f}, {7.6f, 11.6f}}, false, false);
            break;
        }
        case IconId::RotateCW: {
            // Smooth 295-degree circular arc meeting the arrowhead vertex seamlessly
            const float cx = 12.0f, cy = 12.4f, r = 7.4f;
            const float endRad = -24.0f * kDegToRad;
            const float ex = cx + r * std::cos(endRad);
            const float ey = cy + r * std::sin(endRad);
            c.arc(cx, cy, r, r, 42.0f, 294.0f);
            c.polyline({{ex, ey - 4.6f}, {ex, ey}, {ex - 4.6f, ey}}, false, false);
            break;
        }
        case IconId::RotateCCW: {
            const float cx = 12.0f, cy = 12.4f, r = 7.4f;
            const float endRad = 204.0f * kDegToRad;
            const float ex = cx + r * std::cos(endRad);
            const float ey = cy + r * std::sin(endRad);
            c.arc(cx, cy, r, r, 138.0f, -294.0f);
            c.polyline({{ex, ey - 4.6f}, {ex, ey}, {ex + 4.6f, ey}}, false, false);
            break;
        }
        case IconId::Rotate180: {
            c.arc(12.0f, 12.0f, 7.6f, 7.6f, 205.0f, 130.0f);
            c.polyline({{15.4f, 8.2f}, {19.0f, 8.8f}, {18.6f, 5.2f}}, false, false);
            c.arc(12.0f, 12.0f, 7.6f, 7.6f, 25.0f, 130.0f);
            c.polyline({{8.6f, 15.8f}, {5.0f, 15.2f}, {5.4f, 18.8f}}, false, false);
            break;
        }
        case IconId::FlipH: {
            c.line(12.0f, 3.2f, 12.0f, 20.8f, 0.85f);
            c.polyline({{8.6f, 5.6f}, {3.2f, 17.8f}, {8.6f, 17.8f}}, true, true);
            c.polyline({{15.4f, 5.6f}, {20.8f, 17.8f}, {15.4f, 17.8f}}, true, false);
            break;
        }
        case IconId::FlipV: {
            c.line(3.2f, 12.0f, 20.8f, 12.0f, 0.85f);
            c.polyline({{6.2f, 8.6f}, {18.4f, 8.6f}, {6.2f, 3.2f}}, true, true);
            c.polyline({{6.2f, 15.4f}, {18.4f, 15.4f}, {6.2f, 20.8f}}, true, false);
            break;
        }
        case IconId::ResetTransform: {
            const float cx = 12.0f, cy = 12.2f, r = 7.6f;
            const float endRad = 206.0f * kDegToRad;
            const float ex = cx + r * std::cos(endRad);
            const float ey = cy + r * std::sin(endRad);
            c.arc(cx, cy, r, r, 140.0f, -294.0f);
            c.polyline({{ex, ey - 4.5f}, {ex, ey}, {ex + 4.5f, ey}}, false, false);
            c.dot(12.0f, 12.2f, 1.8f);
            break;
        }
        case IconId::Print: {
            // Crisp non-overlapping printer silhouette
            c.polyline({{6.8f, 8.5f}, {6.8f, 3.4f}, {17.2f, 3.4f}, {17.2f, 8.5f}}, false, false);
            c.customPath([&](ID2D1GeometrySink* sink) {
                sink->BeginFigure(c.pt(6.8f, 16.4f), D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddLine(c.pt(5.0f, 16.4f));
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(3.2f, 14.6f), D2D1::SizeF(c.sz(1.8f), c.sz(1.8f)),
                    0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                sink->AddLine(c.pt(3.2f, 10.3f));
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(5.0f, 8.5f), D2D1::SizeF(c.sz(1.8f), c.sz(1.8f)),
                    0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                sink->AddLine(c.pt(19.0f, 8.5f));
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(20.8f, 10.3f), D2D1::SizeF(c.sz(1.8f), c.sz(1.8f)),
                    0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                sink->AddLine(c.pt(20.8f, 14.6f));
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(19.0f, 16.4f), D2D1::SizeF(c.sz(1.8f), c.sz(1.8f)),
                    0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                sink->AddLine(c.pt(17.2f, 16.4f));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
            });
            c.rect(6.8f, 13.6f, 10.4f, 7.0f, 1.0f);
            c.dot(17.6f, 11.2f, 0.95f);
            break;
        }
        case IconId::Info: {
            c.circle(12.0f, 12.0f, 8.8f);
            c.dot(12.0f, 8.2f, 1.15f);
            c.line(12.0f, 11.4f, 12.0f, 16.6f, 1.05f);
            break;
        }
        case IconId::Paste: {
            c.rect(4.8f, 5.6f, 14.4f, 15.2f, 2.0f);
            c.rect(8.6f, 3.2f, 6.8f, 3.8f, 1.2f);
            c.line(8.4f, 12.2f, 15.6f, 12.2f, 0.90f);
            c.line(8.4f, 15.8f, 13.6f, 15.8f, 0.90f);
            break;
        }
        case IconId::Fullscreen: {
            c.polyline({{3.6f, 8.4f}, {3.6f, 3.6f}, {8.4f, 3.6f}}, false, false);
            c.polyline({{15.6f, 3.6f}, {20.4f, 3.6f}, {20.4f, 8.4f}}, false, false);
            c.polyline({{3.6f, 15.6f}, {3.6f, 20.4f}, {8.4f, 20.4f}}, false, false);
            c.polyline({{15.6f, 20.4f}, {20.4f, 20.4f}, {20.4f, 15.6f}}, false, false);
            break;
        }
        case IconId::NewSnip: {
            c.polyline({{3.6f, 8.2f}, {3.6f, 3.6f}, {8.2f, 3.6f}}, false, false);
            c.polyline({{15.8f, 3.6f}, {20.4f, 3.6f}, {20.4f, 8.2f}}, false, false);
            c.polyline({{3.6f, 15.8f}, {3.6f, 20.4f}, {8.2f, 20.4f}}, false, false);
            c.polyline({{15.8f, 20.4f}, {20.4f, 20.4f}, {20.4f, 15.8f}}, false, false);
            c.line(12.0f, 8.6f, 12.0f, 15.4f);
            c.line(8.6f, 12.0f, 15.4f, 12.0f);
            break;
        }
        case IconId::ZoomIn: {
            c.circle(10.6f, 10.6f, 6.8f);
            c.line(15.6f, 15.6f, 20.4f, 20.4f, 1.15f);
            c.line(7.8f, 10.6f, 13.4f, 10.6f, 0.92f);
            c.line(10.6f, 7.8f, 10.6f, 13.4f, 0.92f);
            break;
        }
        case IconId::ZoomOut: {
            c.circle(10.6f, 10.6f, 6.8f);
            c.line(15.6f, 15.6f, 20.4f, 20.4f, 1.15f);
            c.line(7.8f, 10.6f, 13.4f, 10.6f, 0.92f);
            break;
        }
        case IconId::Zoom100: {
            c.rect(2.8f, 5.2f, 18.4f, 13.6f, 2.5f);
            c.line(7.4f, 8.8f, 7.4f, 15.2f);
            c.line(16.6f, 8.8f, 16.6f, 15.2f);
            c.dot(12.0f, 10.4f, 1.05f);
            c.dot(12.0f, 13.6f, 1.05f);
            break;
        }
        case IconId::ZoomFit: {
            // Fit Whole Page / Fit to Window: crisp corner frame brackets around a centered page rect
            c.polyline({{3.2f, 7.4f}, {3.2f, 3.2f}, {7.4f, 3.2f}}, false, false);
            c.polyline({{16.6f, 3.2f}, {20.8f, 3.2f}, {20.8f, 7.4f}}, false, false);
            c.polyline({{3.2f, 16.6f}, {3.2f, 20.8f}, {7.4f, 20.8f}}, false, false);
            c.polyline({{16.6f, 20.8f}, {20.8f, 20.8f}, {20.8f, 16.6f}}, false, false);
            c.rect(7.6f, 6.8f, 8.8f, 10.4f, 1.5f);
            break;
        }
        case IconId::Keyboard: {
            c.rect(2.8f, 5.6f, 18.4f, 12.8f, 2.2f);
            c.line(7.4f, 15.0f, 16.6f, 15.0f);
            for (int k = 0; k < 5; ++k) {
                const float kx = 6.2f + static_cast<float>(k) * 2.9f;
                c.dot(kx, 10.2f, 0.95f);
            }
            break;
        }
        case IconId::Update: {
            c.arc(12.0f, 12.0f, 8.4f, 8.4f, -125.0f, 295.0f);
            c.line(12.0f, 16.2f, 12.0f, 8.2f);
            c.polyline({{8.8f, 11.4f}, {12.0f, 8.0f}, {15.2f, 11.4f}}, false, false);
            break;
        }
        case IconId::CloseIcon: {
            c.line(6.0f, 6.0f, 18.0f, 18.0f, 1.05f);
            c.line(18.0f, 6.0f, 6.0f, 18.0f, 1.05f);
            break;
        }
        case IconId::SelectAllIcon: {
            c.rect(3.6f, 3.6f, 16.8f, 16.8f, 2.2f);
            c.rect(7.6f, 7.6f, 8.8f, 8.8f, 1.2f, true);
            break;
        }
        case IconId::ArrowLeft: {
            c.polyline({{15.2f, 5.4f}, {8.6f, 12.0f}, {15.2f, 18.6f}}, false, false);
            break;
        }
        case IconId::ArrowRight: {
            c.polyline({{8.8f, 5.4f}, {15.4f, 12.0f}, {8.8f, 18.6f}}, false, false);
            break;
        }
        case IconId::Layers: {
            c.polyline({
                {12.0f, 3.2f},
                {20.8f, 7.8f},
                {12.0f, 12.4f},
                {3.2f, 7.8f},
            }, true, false);
            c.polyline({{3.2f, 12.2f}, {12.0f, 16.8f}, {20.8f, 12.2f}}, false, false);
            c.polyline({{3.2f, 16.4f}, {12.0f, 21.0f}, {20.8f, 16.4f}}, false, false);
            break;
        }
        case IconId::Eye:
        case IconId::EyeOff: {
            // Smooth cubic Bezier almond eye silhouette
            c.customPath([&](ID2D1GeometrySink* sink) {
                sink->BeginFigure(c.pt(2.4f, 12.0f), D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddBezier(D2D1::BezierSegment(c.pt(5.2f, 6.4f), c.pt(8.6f, 5.4f), c.pt(12.0f, 5.4f)));
                sink->AddBezier(D2D1::BezierSegment(c.pt(15.4f, 5.4f), c.pt(18.8f, 6.4f), c.pt(21.6f, 12.0f)));
                sink->AddBezier(D2D1::BezierSegment(c.pt(18.8f, 17.6f), c.pt(15.4f, 18.6f), c.pt(12.0f, 18.6f)));
                sink->AddBezier(D2D1::BezierSegment(c.pt(8.6f, 18.6f), c.pt(5.2f, 17.6f), c.pt(2.4f, 12.0f)));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            });
            c.circle(12.0f, 12.0f, 3.0f);
            if (icon == IconId::EyeOff) {
                c.line(3.4f, 3.4f, 20.6f, 20.6f, 1.05f);
            }
            break;
        }
        case IconId::MoveUp: {
            c.line(12.0f, 19.0f, 12.0f, 5.4f);
            c.polyline({{6.8f, 10.4f}, {12.0f, 5.0f}, {17.2f, 10.4f}}, false, false);
            break;
        }
        case IconId::MoveDown: {
            c.line(12.0f, 5.0f, 12.0f, 18.6f);
            c.polyline({{6.8f, 13.6f}, {12.0f, 19.0f}, {17.2f, 13.6f}}, false, false);
            break;
        }
        case IconId::Lock: {
            c.rect(4.8f, 10.8f, 14.4f, 9.8f, 2.2f);
            c.customPath([&](ID2D1GeometrySink* sink) {
                sink->BeginFigure(c.pt(7.6f, 10.8f), D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddLine(c.pt(7.6f, 7.6f));
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(16.4f, 7.6f),
                    D2D1::SizeF(c.sz(4.4f), c.sz(4.4f)),
                    0.0f,
                    D2D1_SWEEP_DIRECTION_CLOCKWISE,
                    D2D1_ARC_SIZE_SMALL));
                sink->AddLine(c.pt(16.4f, 10.8f));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
            });
            c.dot(12.0f, 15.6f, 1.25f);
            break;
        }
        case IconId::Sidebar: {
            c.rect(2.8f, 3.8f, 18.4f, 16.4f, 2.4f);
            c.line(9.2f, 4.0f, 9.2f, 20.0f);
            c.line(5.2f, 8.6f, 6.8f, 8.6f, 0.85f);
            c.line(5.2f, 12.0f, 6.8f, 12.0f, 0.85f);
            break;
        }
        case IconId::Search: {
            c.circle(10.6f, 10.6f, 6.8f);
            c.line(15.6f, 15.6f, 20.4f, 20.4f, 1.15f);
            break;
        }
        case IconId::Bookmark: {
            c.polyline({
                {6.0f, 4.6f},
                {7.0f, 3.6f},
                {17.0f, 3.6f},
                {18.0f, 4.6f},
                {18.0f, 20.4f},
                {12.0f, 16.0f},
                {6.0f, 20.4f},
            }, true, false);
            break;
        }
        case IconId::SinglePage: {
            c.rect(4.8f, 2.8f, 14.4f, 18.4f, 2.0f);
            c.line(8.2f, 8.2f, 15.8f, 8.2f, 0.85f);
            c.line(8.2f, 12.0f, 15.8f, 12.0f, 0.85f);
            c.line(8.2f, 15.8f, 13.0f, 15.8f, 0.85f);
            break;
        }
        case IconId::ContinuousScroll: {
            // Two cleanly spaced stacked rounded pages (generous 3-unit vertical gap)
            c.rect(5.4f, 2.6f, 13.2f, 8.0f, 1.8f);
            c.line(8.6f, 6.6f, 15.4f, 6.6f, 0.80f);
            c.rect(5.4f, 13.4f, 13.2f, 8.0f, 1.8f);
            c.line(8.6f, 17.4f, 15.4f, 17.4f, 0.80f);
            break;
        }
        case IconId::TwoPageSpread: {
            c.rect(2.6f, 4.2f, 8.2f, 15.6f, 1.6f);
            c.rect(13.2f, 4.2f, 8.2f, 15.6f, 1.6f);
            break;
        }
        case IconId::FitWidth: {
            // Generously spaced edge bars + centered horizontal double-headed arrow
            c.line(2.8f, 5.2f, 2.8f, 18.8f);
            c.line(21.2f, 5.2f, 21.2f, 18.8f);
            c.line(6.6f, 12.0f, 17.4f, 12.0f);
            c.polyline({{9.6f, 8.8f}, {6.4f, 12.0f}, {9.6f, 15.2f}}, false, false);
            c.polyline({{14.4f, 8.8f}, {17.6f, 12.0f}, {14.4f, 15.2f}}, false, false);
            break;
        }
        case IconId::Moon: {
            // Mathematically smooth crescent built from exact circle-circle intersection arcs
            const float c1x = 12.0f, c1y = 12.0f, r1 = 8.4f;
            const float c2x = 16.2f, c2y = 8.0f, r2 = 6.5f;
            const float dx = c2x - c1x;
            const float dy = c2y - c1y;
            const float d = std::hypot(dx, dy);
            const float a = (r1 * r1 - r2 * r2 + d * d) / (2.0f * d);
            const float h = std::sqrt(std::max(0.0f, r1 * r1 - a * a));
            const float mx = c1x + a * dx / d;
            const float my = c1y + a * dy / d;
            // Lower-right horn (p1) and upper horn (p2)
            const float p1x = mx - h * dy / d;
            const float p1y = my + h * dx / d;
            const float p2x = mx + h * dy / d;
            const float p2y = my - h * dx / d;

            c.customPath([&](ID2D1GeometrySink* sink) {
                sink->BeginFigure(c.pt(p1x, p1y), D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(p2x, p2y),
                    D2D1::SizeF(c.sz(r1), c.sz(r1)),
                    0.0f,
                    D2D1_SWEEP_DIRECTION_CLOCKWISE,
                    D2D1_ARC_SIZE_LARGE));
                sink->AddArc(D2D1::ArcSegment(
                    c.pt(p1x, p1y),
                    D2D1::SizeF(c.sz(r2), c.sz(r2)),
                    0.0f,
                    D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                    D2D1_ARC_SIZE_SMALL));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            });
            break;
        }
        case IconId::PdfDoc: {
            c.polyline({
                {5.0f, 3.2f},
                {14.2f, 3.2f},
                {19.0f, 8.0f},
                {19.0f, 20.8f},
                {5.0f, 20.8f},
            }, true, false);
            c.polyline({{14.2f, 3.2f}, {14.2f, 8.0f}, {19.0f, 8.0f}}, false, false);
            c.line(8.2f, 12.6f, 15.8f, 12.6f, 0.85f);
            c.line(8.2f, 16.2f, 13.6f, 16.2f, 0.85f);
            break;
        }
    }
}

} // namespace fastsnip
