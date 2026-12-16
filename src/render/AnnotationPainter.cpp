#include "render/AnnotationPainter.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
D2D1_COLOR_F toD2DColor(const ColorRGBA& c, float alphaOverride = -1.0f) noexcept {
    return D2D1::ColorF(c.rf(), c.gf(), c.bf(), alphaOverride >= 0.0f ? alphaOverride : c.af());
}
} // namespace

AnnotationPainter::AnnotationPainter(D2DContext& ctx) : ctx_(ctx) {}

ComPtr<ID2D1Geometry> AnnotationPainter::buildMaskKeepGeometry(
    const Annotation& ann,
    const RectF& clipBox) const {
    if (ann.maskStrokes.empty() || !ctx_.d2dFactory()) return nullptr;

    ComPtr<ID2D1RectangleGeometry> fullBoxGeo;
    if (FAILED(ctx_.d2dFactory()->CreateRectangleGeometry(
            D2D1::RectF(clipBox.left, clipBox.top, clipBox.right, clipBox.bottom), &fullBoxGeo))) {
        return nullptr;
    }

    ComPtr<ID2D1StrokeStyle> roundStyle;
    ctx_.d2dFactory()->CreateStrokeStyle(
        D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
        nullptr, 0, &roundStyle);

    ComPtr<ID2D1Geometry> keepGeo = fullBoxGeo;
    auto excludeGeometry = [&](ID2D1Geometry* holeGeo) {
        if (!holeGeo || !keepGeo) return;
        ComPtr<ID2D1PathGeometry> nextKeep;
        if (SUCCEEDED(ctx_.d2dFactory()->CreatePathGeometry(&nextKeep))) {
            ComPtr<ID2D1GeometrySink> keepSink;
            if (SUCCEEDED(nextKeep->Open(&keepSink))) {
                const HRESULT hr = keepGeo->CombineWithGeometry(
                    holeGeo, D2D1_COMBINE_MODE_EXCLUDE, nullptr, keepSink.Get());
                if (SUCCEEDED(hr) && SUCCEEDED(keepSink->Close())) {
                    keepGeo = nextKeep;
                }
            }
        }
    };

    for (const auto& ms : ann.maskStrokes) {
        if (ms.points.empty()) continue;
        const float rad = std::max(1.0f, ms.radius);

        std::vector<Vec2> cleanPts;
        cleanPts.reserve(ms.points.size());
        cleanPts.push_back(ms.points[0]);
        for (size_t k = 1; k < ms.points.size(); ++k) {
            if ((ms.points[k] - cleanPts.back()).length() >= 0.25f) {
                cleanPts.push_back(ms.points[k]);
            }
        }

        if (cleanPts.size() == 1) {
            ComPtr<ID2D1EllipseGeometry> dot;
            if (SUCCEEDED(ctx_.d2dFactory()->CreateEllipseGeometry(
                    D2D1::Ellipse(D2D1::Point2F(cleanPts[0].x, cleanPts[0].y), rad, rad), &dot))) {
                excludeGeometry(dot.Get());
            }
            continue;
        }

        // Split 180-degree hairpin scrubs into monotone widened runs so Widen never self-cancels
        size_t runStart = 0;
        while (runStart + 1 < cleanPts.size()) {
            size_t runEnd = runStart + 1;
            while (runEnd + 1 < cleanPts.size()) {
                const Vec2 prevDir = cleanPts[runEnd] - cleanPts[runEnd - 1];
                const Vec2 nextDir = cleanPts[runEnd + 1] - cleanPts[runEnd];
                if (prevDir.x * nextDir.x + prevDir.y * nextDir.y < 0.0f) break;
                ++runEnd;
            }

            ComPtr<ID2D1PathGeometry> rawStroke;
            if (SUCCEEDED(ctx_.d2dFactory()->CreatePathGeometry(&rawStroke))) {
                ComPtr<ID2D1GeometrySink> s;
                if (SUCCEEDED(rawStroke->Open(&s))) {
                    s->BeginFigure(D2D1::Point2F(cleanPts[runStart].x, cleanPts[runStart].y), D2D1_FIGURE_BEGIN_HOLLOW);
                    for (size_t k = runStart + 1; k <= runEnd; ++k) {
                        s->AddLine(D2D1::Point2F(cleanPts[k].x, cleanPts[k].y));
                    }
                    s->EndFigure(D2D1_FIGURE_END_OPEN);
                    if (SUCCEEDED(s->Close())) {
                        ComPtr<ID2D1PathGeometry> widened;
                        if (SUCCEEDED(ctx_.d2dFactory()->CreatePathGeometry(&widened))) {
                            ComPtr<ID2D1GeometrySink> ws;
                            if (SUCCEEDED(widened->Open(&ws))) {
                                ws->SetFillMode(D2D1_FILL_MODE_WINDING);
                                if (SUCCEEDED(rawStroke->Widen(rad * 2.0f, roundStyle.Get(), nullptr, ws.Get())) &&
                                    SUCCEEDED(ws->Close())) {
                                    excludeGeometry(widened.Get());
                                }
                            }
                        }
                    }
                }
            }
            runStart = runEnd;
        }
    }

    return keepGeo;
}

void AnnotationPainter::drawWithMask(
    ID2D1RenderTarget* rt,
    const FrameBuffer& baseImage,
    const Annotation& ann,
    bool isEditingText,
    bool showCaret) const {
    if (!rt) return;

    ComPtr<ID2D1Layer> maskLayer;
    if (!ann.maskStrokes.empty()) {
        const float effW = (ann.kind == AnnotationKind::Highlighter)
            ? std::max(16.0f, ann.strokeWidth * 3.5f)
            : ann.strokeWidth;
        const RectF clipBox = ann.boundingBox().expanded(std::max(64.0f, effW * 4.0f));
        if (auto keepGeo = buildMaskKeepGeometry(ann, clipBox)) {
            if (SUCCEEDED(rt->CreateLayer(nullptr, &maskLayer)) && maskLayer) {
                D2D1_LAYER_PARAMETERS lp = D2D1::LayerParameters(
                    D2D1::RectF(clipBox.left, clipBox.top, clipBox.right, clipBox.bottom),
                    keepGeo.Get(),
                    D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                rt->PushLayer(&lp, maskLayer.Get());
            }
        }
    }

    draw(rt, baseImage, ann, isEditingText, showCaret);
    if (maskLayer) {
        rt->PopLayer();
    }
}

void AnnotationPainter::drawSelectionOverlay(ID2D1RenderTarget* rt, const Annotation& sel, float zoom) const {
    if (!rt || !ctx_.d2dFactory()) return;
    const RectF box = sel.boundingBox().expanded(4.0f);
    ComPtr<ID2D1SolidColorBrush> selBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.22f, 0.78f, 1.0f, 0.95f), &selBrush);
    ComPtr<ID2D1StrokeStyle> dashed;
    const float dashes[] = {4.0f, 3.0f};
    D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties();
    sp.dashStyle = D2D1_DASH_STYLE_CUSTOM;
    ctx_.d2dFactory()->CreateStrokeStyle(sp, dashes, 2, &dashed);
    const float invZ = 1.5f / std::max(0.25f, zoom);
    rt->DrawRectangle(D2D1::RectF(box.left, box.top, box.right, box.bottom), selBrush.Get(), invZ, dashed.Get());

    const auto handles = sel.controlHandles();
    if (!handles.empty()) {
        ComPtr<ID2D1SolidColorBrush> fillBrush;
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.98f), &fillBrush);
        const float hr = 5.5f / std::max(0.25f, zoom);
        for (const auto& ctrl : handles) {
            const D2D1_ELLIPSE el = D2D1::Ellipse(D2D1::Point2F(ctrl.pos.x, ctrl.pos.y), hr, hr);
            rt->FillEllipse(el, fillBrush.Get());
            rt->DrawEllipse(el, selBrush.Get(), invZ * 1.25f);
        }
    }
}

void AnnotationPainter::draw(
    ID2D1RenderTarget* rt,
    const FrameBuffer& baseImage,
    const Annotation& ann,
    bool isEditingText,
    bool showCaret) const {
    switch (ann.kind) {
        case AnnotationKind::Pen:
        case AnnotationKind::Highlighter: {
            if (ann.points.empty()) return;
            const bool isHi = (ann.kind == AnnotationKind::Highlighter);
            ComPtr<ID2D1SolidColorBrush> brush;
            rt->CreateSolidColorBrush(toD2DColor(ann.color, isHi ? 0.36f : ann.color.af()), &brush);

            ComPtr<ID2D1StrokeStyle> style;
            D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(
                isHi ? D2D1_CAP_STYLE_FLAT : D2D1_CAP_STYLE_ROUND,
                isHi ? D2D1_CAP_STYLE_FLAT : D2D1_CAP_STYLE_ROUND,
                D2D1_CAP_STYLE_ROUND,
                D2D1_LINE_JOIN_ROUND);
            ctx_.d2dFactory()->CreateStrokeStyle(sp, nullptr, 0, &style);

            const float width = isHi ? std::max(16.0f, ann.strokeWidth * 3.5f) : ann.strokeWidth;
            if (ann.points.size() == 1) {
                rt->FillEllipse(
                    D2D1::Ellipse(D2D1::Point2F(ann.points[0].x, ann.points[0].y), width * 0.5f, width * 0.5f),
                    brush.Get());
                return;
            }
            ComPtr<ID2D1PathGeometry> path;
            if (SUCCEEDED(ctx_.d2dFactory()->CreatePathGeometry(&path))) {
                ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(path->Open(&sink))) {
                    sink->BeginFigure(D2D1::Point2F(ann.points[0].x, ann.points[0].y), D2D1_FIGURE_BEGIN_HOLLOW);
                    for (size_t i = 1; i + 1 < ann.points.size(); ++i) {
                        const Vec2 mid{
                            (ann.points[i].x + ann.points[i + 1].x) * 0.5f,
                            (ann.points[i].y + ann.points[i + 1].y) * 0.5f,
                        };
                        sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(
                            D2D1::Point2F(ann.points[i].x, ann.points[i].y),
                            D2D1::Point2F(mid.x, mid.y)));
                    }
                    const auto& last = ann.points.back();
                    sink->AddLine(D2D1::Point2F(last.x, last.y));
                    sink->EndFigure(D2D1_FIGURE_END_OPEN);
                    sink->Close();
                    rt->DrawGeometry(path.Get(), brush.Get(), width, style.Get());
                }
            }
            break;
        }
        case AnnotationKind::Line: {
            ComPtr<ID2D1SolidColorBrush> brush;
            rt->CreateSolidColorBrush(toD2DColor(ann.color), &brush);
            ComPtr<ID2D1StrokeStyle> style;
            ctx_.d2dFactory()->CreateStrokeStyle(
                D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, &style);
            rt->DrawLine(
                D2D1::Point2F(ann.start.x, ann.start.y),
                D2D1::Point2F(ann.end.x, ann.end.y),
                brush.Get(),
                ann.strokeWidth,
                style.Get());
            break;
        }
        case AnnotationKind::Arrow: {
            ComPtr<ID2D1SolidColorBrush> brush;
            rt->CreateSolidColorBrush(toD2DColor(ann.color), &brush);
            drawArrow(rt, ann, brush.Get());
            break;
        }
        case AnnotationKind::Rect: {
            const RectF r = RectF{ann.start.x, ann.start.y, ann.end.x, ann.end.y}.normalized();
            D2D1_MATRIX_3X2_F prevXform{};
            const bool isRot = std::abs(ann.transformAngleDeg) > 0.005f;
            if (isRot) {
                rt->GetTransform(&prevXform);
                rt->SetTransform(
                    D2D1::Matrix3x2F::Rotation(
                        ann.transformAngleDeg,
                        D2D1::Point2F((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f)) *
                    prevXform);
            }
            ComPtr<ID2D1SolidColorBrush> brush;
            rt->CreateSolidColorBrush(toD2DColor(ann.color), &brush);
            if (ann.filled) {
                ComPtr<ID2D1SolidColorBrush> fillBrush;
                rt->CreateSolidColorBrush(toD2DColor(ann.color, 0.25f), &fillBrush);
                rt->FillRectangle(D2D1::RectF(r.left, r.top, r.right, r.bottom), fillBrush.Get());
            }
            rt->DrawRectangle(D2D1::RectF(r.left, r.top, r.right, r.bottom), brush.Get(), ann.strokeWidth);
            if (isRot) rt->SetTransform(prevXform);
            break;
        }
        case AnnotationKind::Ellipse: {
            const RectF r = RectF{ann.start.x, ann.start.y, ann.end.x, ann.end.y}.normalized();
            const float cx = (r.left + r.right) * 0.5f;
            const float cy = (r.top + r.bottom) * 0.5f;
            D2D1_MATRIX_3X2_F prevXform{};
            const bool isRot = std::abs(ann.transformAngleDeg) > 0.005f;
            if (isRot) {
                rt->GetTransform(&prevXform);
                rt->SetTransform(
                    D2D1::Matrix3x2F::Rotation(ann.transformAngleDeg, D2D1::Point2F(cx, cy)) * prevXform);
            }
            const D2D1_ELLIPSE el = D2D1::Ellipse(
                D2D1::Point2F(cx, cy),
                r.width() * 0.5f,
                r.height() * 0.5f);
            ComPtr<ID2D1SolidColorBrush> brush;
            rt->CreateSolidColorBrush(toD2DColor(ann.color), &brush);
            if (ann.filled) {
                ComPtr<ID2D1SolidColorBrush> fillBrush;
                rt->CreateSolidColorBrush(toD2DColor(ann.color, 0.25f), &fillBrush);
                rt->FillEllipse(el, fillBrush.Get());
            }
            rt->DrawEllipse(el, brush.Get(), ann.strokeWidth);
            if (isRot) rt->SetTransform(prevXform);
            break;
        }
        case AnnotationKind::Pixelate: drawPixelate(rt, baseImage, ann); break;
        case AnnotationKind::CloneStamp: drawCloneStamp(rt, baseImage, ann); break;
        case AnnotationKind::TransformedRegion: drawTransformedRegion(rt, ann); break;
        case AnnotationKind::Text: drawTextAnnotation(rt, ann, isEditingText, showCaret); break;
        case AnnotationKind::StepBadge: drawStepBadge(rt, ann); break;
        case AnnotationKind::PixelErase: break;
    }
}

void AnnotationPainter::drawArrow(ID2D1RenderTarget* rt, const Annotation& ann, ID2D1SolidColorBrush* brush) const {
    const Vec2 d = ann.end - ann.start;
    const float len = d.length();
    if (len < 2.0f) return;

    const Vec2 u{d.x / len, d.y / len};
    const Vec2 perp{-u.y, u.x};

    const float headLen = std::clamp(ann.strokeWidth * 4.2f, 14.0f, std::min(44.0f, len * 0.65f));
    const float headHalfW = headLen * 0.48f;
    const Vec2 shaftEnd{ann.end.x - u.x * (headLen * 0.72f), ann.end.y - u.y * (headLen * 0.72f)};

    ComPtr<ID2D1StrokeStyle> style;
    ctx_.d2dFactory()->CreateStrokeStyle(
        D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_FLAT), nullptr, 0, &style);

    ComPtr<ID2D1SolidColorBrush> shadowBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.35f), &shadowBrush);
    rt->DrawLine(D2D1::Point2F(ann.start.x + 1.0f, ann.start.y + 2.0f),
                 D2D1::Point2F(shaftEnd.x + 1.0f, shaftEnd.y + 2.0f),
                 shadowBrush.Get(), ann.strokeWidth + 1.0f, style.Get());
    rt->DrawLine(D2D1::Point2F(ann.start.x, ann.start.y),
                 D2D1::Point2F(shaftEnd.x, shaftEnd.y),
                 brush, ann.strokeWidth, style.Get());

    const Vec2 wing1{ann.end.x - u.x * headLen + perp.x * headHalfW, ann.end.y - u.y * headLen + perp.y * headHalfW};
    const Vec2 wing2{ann.end.x - u.x * headLen - perp.x * headHalfW, ann.end.y - u.y * headLen - perp.y * headHalfW};
    const Vec2 notch{ann.end.x - u.x * (headLen * 0.78f), ann.end.y - u.y * (headLen * 0.78f)};

    ComPtr<ID2D1PathGeometry> head;
    if (SUCCEEDED(ctx_.d2dFactory()->CreatePathGeometry(&head))) {
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(head->Open(&sink))) {
            sink->BeginFigure(D2D1::Point2F(ann.end.x, ann.end.y), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(wing1.x, wing1.y));
            sink->AddLine(D2D1::Point2F(notch.x, notch.y));
            sink->AddLine(D2D1::Point2F(wing2.x, wing2.y));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            rt->FillGeometry(head.Get(), brush);
        }
    }
}

void AnnotationPainter::drawPixelate(ID2D1RenderTarget* rt, const FrameBuffer& baseImage, const Annotation& ann) const {
    if (!baseImage.isValid()) return;
    const RectF r = RectF{ann.start.x, ann.start.y, ann.end.x, ann.end.y}.normalized();
    const bool isRot = std::abs(ann.transformAngleDeg) > 0.005f;
    const float cx = (r.left + r.right) * 0.5f;
    const float cy = (r.top + r.bottom) * 0.5f;
    const int x0 = isRot ? static_cast<int>(std::floor(r.left)) : std::clamp(static_cast<int>(std::floor(r.left)), 0, baseImage.width);
    const int y0 = isRot ? static_cast<int>(std::floor(r.top)) : std::clamp(static_cast<int>(std::floor(r.top)), 0, baseImage.height);
    const int x1 = isRot ? static_cast<int>(std::ceil(r.right)) : std::clamp(static_cast<int>(std::ceil(r.right)), 0, baseImage.width);
    const int y1 = isRot ? static_cast<int>(std::ceil(r.bottom)) : std::clamp(static_cast<int>(std::ceil(r.bottom)), 0, baseImage.height);
    if (x1 <= x0 || y1 <= y0) return;

    const int block = std::clamp(ann.pixelateBlockSize, 4, 48);
    ComPtr<ID2D1SolidColorBrush> brush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), &brush);

    D2D1_MATRIX_3X2_F prevXform{};
    float cosA = 1.0f, sinA = 0.0f;
    if (isRot) {
        const float rad = ann.transformAngleDeg * 3.14159265358979323846f / 180.0f;
        cosA = std::cos(rad);
        sinA = std::sin(rad);
        rt->GetTransform(&prevXform);
        rt->SetTransform(D2D1::Matrix3x2F::Rotation(ann.transformAngleDeg, D2D1::Point2F(cx, cy)) * prevXform);
    }

    for (int by = y0; by < y1; by += block) {
        const int byEnd = std::min(by + block, y1);
        for (int bx = x0; bx < x1; bx += block) {
            const int bxEnd = std::min(bx + block, x1);
            uint64_t sumR = 0, sumG = 0, sumB = 0, sumA = 0, count = 0;
            for (int py = by; py < byEnd; ++py) {
                for (int px = bx; px < bxEnd; ++px) {
                    int sx = px;
                    int sy = py;
                    if (isRot) {
                        const float dx = static_cast<float>(px) + 0.5f - cx;
                        const float dy = static_cast<float>(py) + 0.5f - cy;
                        sx = static_cast<int>(std::floor(cx + dx * cosA - dy * sinA));
                        sy = static_cast<int>(std::floor(cy + dx * sinA + dy * cosA));
                    }
                    if (sx < 0 || sx >= baseImage.width || sy < 0 || sy >= baseImage.height) continue;
                    const uint8_t* p = baseImage.pixels.data() + static_cast<size_t>(sy) * baseImage.stride + static_cast<size_t>(sx) * 4u;
                    const uint8_t a = p[3];
                    sumA += a;
                    if (a > 0) {
                        sumB += p[0];
                        sumG += p[1];
                        sumR += p[2];
                        ++count;
                    }
                }
            }
            if (count == 0 || sumA == 0) continue;
            const uint64_t totalPx = static_cast<uint64_t>(bxEnd - bx) * static_cast<uint64_t>(byEnd - by);
            // baseImage may be premultiplied BGRA (from CanvasRenderer effective buffer):
            // dividing sum(C_premul) by sum(A) recovers exact straight RGB for both opaque and semi-transparent pixels.
            brush->SetColor(D2D1::ColorF(
                std::clamp(static_cast<float>(sumR) / static_cast<float>(sumA), 0.0f, 1.0f),
                std::clamp(static_cast<float>(sumG) / static_cast<float>(sumA), 0.0f, 1.0f),
                std::clamp(static_cast<float>(sumB) / static_cast<float>(sumA), 0.0f, 1.0f),
                static_cast<float>(sumA) / (255.0f * static_cast<float>(totalPx))));
            rt->FillRectangle(D2D1::RectF(static_cast<float>(bx), static_cast<float>(by),
                                          static_cast<float>(bxEnd), static_cast<float>(byEnd)),
                              brush.Get());
        }
    }
    if (isRot) rt->SetTransform(prevXform);
}

void AnnotationPainter::drawCloneStamp(ID2D1RenderTarget* rt, const FrameBuffer& baseImage, const Annotation& ann) const {
    if (!rt || !baseImage.isValid() || ann.points.empty()) return;

    const float radius = std::max(2.0f, ann.strokeWidth * 0.5f);
    const RectF bb = ann.boundingBox().expanded(2.0f);
    const int x0 = std::clamp(static_cast<int>(std::floor(bb.left)), 0, baseImage.width);
    const int y0 = std::clamp(static_cast<int>(std::floor(bb.top)), 0, baseImage.height);
    const int x1 = std::clamp(static_cast<int>(std::ceil(bb.right)), 0, baseImage.width);
    const int y1 = std::clamp(static_cast<int>(std::ceil(bb.bottom)), 0, baseImage.height);
    const int bw = x1 - x0;
    const int bh = y1 - y0;
    if (bw <= 0 || bh <= 0) return;

    struct SegInfo {
        Vec2 a;
        Vec2 b;
        float minX, maxX, minY, maxY;
    };
    std::vector<SegInfo> segs;
    if (ann.points.size() == 1) {
        const Vec2 p = ann.points[0];
        segs.push_back({p, p, p.x - radius, p.x + radius, p.y - radius, p.y + radius});
    } else {
        segs.reserve(ann.points.size() - 1);
        for (size_t i = 1; i < ann.points.size(); ++i) {
            const Vec2 a = ann.points[i - 1];
            const Vec2 b = ann.points[i];
            segs.push_back({
                a, b,
                std::min(a.x, b.x) - radius,
                std::max(a.x, b.x) + radius,
                std::min(a.y, b.y) - radius,
                std::max(a.y, b.y) + radius,
            });
        }
    }

    const float feather = std::max(1.0f, radius * std::clamp(ann.cloneSoftness, 0.0f, 0.95f));
    const float rIn = std::max(0.0f, radius - feather);
    const float invFeather = 1.0f / std::max(1e-4f, radius - rIn);
    const float maxSrcX = static_cast<float>(baseImage.width - 1);
    const float maxSrcY = static_cast<float>(baseImage.height - 1);

    FrameBuffer stampBuf;
    stampBuf.allocate(bw, bh);
    stampBuf.clear(0, 0, 0, 0);

    for (int py = y0; py < y1; ++py) {
        const float cy = static_cast<float>(py) + 0.5f;
        uint8_t* dstRow = stampBuf.pixels.data() + static_cast<size_t>(py - y0) * stampBuf.stride;

        for (int px = x0; px < x1; ++px) {
            const float cx = static_cast<float>(px) + 0.5f;
            float minDist = radius + 1.0f;
            for (const auto& s : segs) {
                if (cx < s.minX || cx > s.maxX || cy < s.minY || cy > s.maxY) continue;
                const float d = distancePointToSegment({cx, cy}, s.a, s.b);
                if (d < minDist) {
                    minDist = d;
                    if (minDist <= rIn) break;
                }
            }
            if (minDist >= radius) continue;

            float w = 1.0f;
            if (minDist > rIn) {
                const float t = std::clamp((radius - minDist) * invFeather, 0.0f, 1.0f);
                w = t * t * (3.0f - 2.0f * t); // smoothstep feather
            }

            // Bilinear sample from premultiplied baseImage at (dest + cloneSourceOffset)
            const float sx = std::clamp(cx + ann.cloneSourceOffset.x - 0.5f, 0.0f, maxSrcX);
            const float sy = std::clamp(cy + ann.cloneSourceOffset.y - 0.5f, 0.0f, maxSrcY);
            const int ix0 = static_cast<int>(std::floor(sx));
            const int iy0 = static_cast<int>(std::floor(sy));
            const int ix1 = std::min(baseImage.width - 1, ix0 + 1);
            const int iy1 = std::min(baseImage.height - 1, iy0 + 1);
            const float fx = sx - static_cast<float>(ix0);
            const float fy = sy - static_cast<float>(iy0);

            const uint8_t* p00 = baseImage.pixels.data() + static_cast<size_t>(iy0) * baseImage.stride + static_cast<size_t>(ix0) * 4u;
            const uint8_t* p10 = baseImage.pixels.data() + static_cast<size_t>(iy0) * baseImage.stride + static_cast<size_t>(ix1) * 4u;
            const uint8_t* p01 = baseImage.pixels.data() + static_cast<size_t>(iy1) * baseImage.stride + static_cast<size_t>(ix0) * 4u;
            const uint8_t* p11 = baseImage.pixels.data() + static_cast<size_t>(iy1) * baseImage.stride + static_cast<size_t>(ix1) * 4u;

            const float w00 = (1.0f - fx) * (1.0f - fy) * w;
            const float w10 = fx * (1.0f - fy) * w;
            const float w01 = (1.0f - fx) * fy * w;
            const float w11 = fx * fy * w;

            uint8_t* dst = dstRow + static_cast<size_t>(px - x0) * 4u;
            dst[0] = static_cast<uint8_t>(std::clamp(std::round(p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11), 0.0f, 255.0f));
            dst[1] = static_cast<uint8_t>(std::clamp(std::round(p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11), 0.0f, 255.0f));
            dst[2] = static_cast<uint8_t>(std::clamp(std::round(p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11), 0.0f, 255.0f));
            dst[3] = static_cast<uint8_t>(std::clamp(std::round(p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11), 0.0f, 255.0f));
        }
    }

    ComPtr<ID2D1Bitmap> stampBmp;
    const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (SUCCEEDED(rt->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(bw), static_cast<UINT32>(bh)),
            stampBuf.pixels.data(),
            static_cast<UINT32>(stampBuf.stride),
            props,
            &stampBmp)) && stampBmp) {
        rt->DrawBitmap(
            stampBmp.Get(),
            D2D1::RectF(static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1), static_cast<float>(y1)));
    }
}

void AnnotationPainter::drawTransformedRegion(ID2D1RenderTarget* rt, const Annotation& ann) const {
    if (!rt || !ann.sourcePatch.isValid()) return;
    if (ann.transformWidth < 1.0f || ann.transformHeight < 1.0f) return;

    FrameBuffer premul = ann.sourcePatch;
    const size_t totalPx = static_cast<size_t>(premul.width) * static_cast<size_t>(premul.height);
    uint8_t* p = premul.pixels.data();
    for (size_t i = 0; i < totalPx; ++i) {
        const uint8_t a = p[3];
        if (a == 0) {
            p[0] = p[1] = p[2] = 0;
        } else if (a < 255) {
            p[0] = static_cast<uint8_t>((static_cast<uint32_t>(p[0]) * a + 127u) / 255u);
            p[1] = static_cast<uint8_t>((static_cast<uint32_t>(p[1]) * a + 127u) / 255u);
            p[2] = static_cast<uint8_t>((static_cast<uint32_t>(p[2]) * a + 127u) / 255u);
        }
        p += 4;
    }

    ComPtr<ID2D1Bitmap> bmp;
    const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(rt->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(premul.width), static_cast<UINT32>(premul.height)),
            premul.pixels.data(),
            static_cast<UINT32>(premul.stride),
            props,
            &bmp)) ||
        !bmp) {
        return;
    }

    D2D1_MATRIX_3X2_F prevXform{};
    rt->GetTransform(&prevXform);
    const D2D1::Matrix3x2F local =
        D2D1::Matrix3x2F::Translation(-ann.transformWidth * 0.5f, -ann.transformHeight * 0.5f) *
        D2D1::Matrix3x2F::Rotation(ann.transformAngleDeg) *
        D2D1::Matrix3x2F::Translation(ann.transformCenter.x, ann.transformCenter.y);
    rt->SetTransform(local * prevXform);
    rt->DrawBitmap(
        bmp.Get(),
        D2D1::RectF(0.0f, 0.0f, ann.transformWidth, ann.transformHeight),
        1.0f,
        D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    rt->SetTransform(prevXform);
}

void AnnotationPainter::drawTextAnnotation(
    ID2D1RenderTarget* rt,
    const Annotation& ann,
    bool isEditing,
    bool showCaret) const {
    auto fmt = ctx_.createTextFormat(ann.fontSize, ann.bold);
    if (!fmt) return;

    const std::wstring displayText = ann.text.empty() && isEditing ? L" " : ann.text;
    if (displayText.empty()) return;

    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(ctx_.dwriteFactory()->CreateTextLayout(
            displayText.c_str(), static_cast<UINT32>(displayText.size()), fmt.Get(), 2000.0f, 2000.0f, &layout))) {
        return;
    }

    DWRITE_TEXT_METRICS metrics{};
    layout->GetMetrics(&metrics);

    const float padX = 8.0f;
    const float padY = 4.0f;
    const float boxW = std::max(28.0f, metrics.widthIncludingTrailingWhitespace) + padX * 2.0f;
    const float boxH = std::max(ann.fontSize * 1.25f, metrics.height) + padY * 2.0f;
    const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(
        D2D1::RectF(ann.start.x - padX, ann.start.y - padY, ann.start.x - padX + boxW, ann.start.y - padY + boxH),
        6.0f, 6.0f);

    D2D1_MATRIX_3X2_F prevXform{};
    const bool isRot = std::abs(ann.transformAngleDeg) > 0.005f;
    if (isRot) {
        rt->GetTransform(&prevXform);
        rt->SetTransform(
            D2D1::Matrix3x2F::Rotation(ann.transformAngleDeg, D2D1::Point2F(ann.start.x, ann.start.y)) * prevXform);
    }

    if (ann.textBackdrop || isEditing) {
        ComPtr<ID2D1SolidColorBrush> bgBrush;
        rt->CreateSolidColorBrush(D2D1::ColorF(0.06f, 0.08f, 0.12f, ann.textBackdrop ? 0.80f : 0.45f), &bgBrush);
        rt->FillRoundedRectangle(pill, bgBrush.Get());
        if (isEditing) {
            ComPtr<ID2D1SolidColorBrush> borderBrush;
            rt->CreateSolidColorBrush(D2D1::ColorF(0.25f, 0.78f, 1.0f, 0.95f), &borderBrush);
            rt->DrawRoundedRectangle(pill, borderBrush.Get(), 1.5f);
        }
    }

    ComPtr<ID2D1SolidColorBrush> shadowBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.65f), &shadowBrush);
    if (!ann.text.empty()) {
        rt->DrawTextLayout(D2D1::Point2F(ann.start.x + 1.0f, ann.start.y + 1.5f), layout.Get(), shadowBrush.Get());
        ComPtr<ID2D1SolidColorBrush> fgBrush;
        rt->CreateSolidColorBrush(toD2DColor(ann.color), &fgBrush);
        rt->DrawTextLayout(D2D1::Point2F(ann.start.x, ann.start.y), layout.Get(), fgBrush.Get());
    }

    if (isEditing && showCaret) {
        float caretX = 0.0f, caretY = 0.0f;
        DWRITE_HIT_TEST_METRICS htm{};
        if (!ann.text.empty()) {
            layout->HitTestTextPosition(static_cast<UINT32>(ann.text.size()), TRUE, &caretX, &caretY, &htm);
        } else {
            htm.height = ann.fontSize * 1.2f;
        }
        ComPtr<ID2D1SolidColorBrush> caretBrush;
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.95f), &caretBrush);
        rt->DrawLine(D2D1::Point2F(ann.start.x + caretX + 1.0f, ann.start.y + caretY),
                     D2D1::Point2F(ann.start.x + caretX + 1.0f, ann.start.y + caretY + std::max(ann.fontSize, htm.height)),
                     caretBrush.Get(), 2.0f);
    }
    if (isRot) rt->SetTransform(prevXform);
}

void AnnotationPainter::drawStepBadge(ID2D1RenderTarget* rt, const Annotation& ann) const {
    const float r = std::max(14.0f, ann.strokeWidth * 2.6f);
    const D2D1_POINT_2F center = D2D1::Point2F(ann.start.x, ann.start.y);

    ComPtr<ID2D1SolidColorBrush> shadowBrush, fillBrush, ringBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.40f), &shadowBrush);
    rt->CreateSolidColorBrush(toD2DColor(ann.color), &fillBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.96f), &ringBrush);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(center.x + 1.0f, center.y + 2.5f), r + 1.0f, r + 1.0f), shadowBrush.Get());
    rt->FillEllipse(D2D1::Ellipse(center, r, r), fillBrush.Get());
    rt->DrawEllipse(D2D1::Ellipse(center, r, r), ringBrush.Get(), 2.2f);

    const std::wstring label = std::to_wstring(ann.stepNumber);
    if (auto fmt = ctx_.createTextFormat(r * 1.15f, true)) {
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const float lum = 0.299f * ann.color.rf() + 0.587f * ann.color.gf() + 0.114f * ann.color.bf();
        ComPtr<ID2D1SolidColorBrush> numBrush;
        rt->CreateSolidColorBrush(
            lum > 0.68f ? D2D1::ColorF(0.08f, 0.08f, 0.10f, 1.0f) : D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f),
            &numBrush);
        rt->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()), fmt.Get(),
                      D2D1::RectF(center.x - r, center.y - r, center.x + r, center.y + r), numBrush.Get());
    }
}

} // namespace fastsnip
