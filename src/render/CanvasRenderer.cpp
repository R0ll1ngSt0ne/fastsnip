#include "render/CanvasRenderer.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {

D2D1_COLOR_F toD2DColor(const ColorRGBA& c, float alphaOverride = -1.0f) noexcept {
    return D2D1::ColorF(c.rf(), c.gf(), c.bf(), alphaOverride >= 0.0f ? alphaOverride : c.af());
}

void carveEraseStroke(FrameBuffer& buf, const Annotation& stroke) {
    if (!buf.isValid() || stroke.points.empty()) return;
    const float radius = std::max(2.0f, stroke.strokeWidth * 0.5f);
    const float feather = 1.5f;

    auto carveSegment = [&](Vec2 a, Vec2 b) {
        const int minX = std::max(0, static_cast<int>(std::floor(std::min(a.x, b.x) - radius - feather)));
        const int maxX = std::min(buf.width - 1, static_cast<int>(std::ceil(std::max(a.x, b.x) + radius + feather)));
        const int minY = std::max(0, static_cast<int>(std::floor(std::min(a.y, b.y) - radius - feather)));
        const int maxY = std::min(buf.height - 1, static_cast<int>(std::ceil(std::max(a.y, b.y) + radius + feather)));

        for (int y = minY; y <= maxY; ++y) {
            uint8_t* row = buf.pixels.data() + static_cast<size_t>(y) * buf.stride;
            for (int x = minX; x <= maxX; ++x) {
                const float d = distancePointToSegment(
                    {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f}, a, b);
                if (d >= radius + feather) continue;
                float keepFactor = 0.0f;
                if (d > radius - feather) {
                    keepFactor = std::clamp((d - (radius - feather)) / (2.0f * feather), 0.0f, 1.0f);
                }
                uint8_t* px = row + static_cast<size_t>(x) * 4;
                px[0] = static_cast<uint8_t>(std::round(static_cast<float>(px[0]) * keepFactor));
                px[1] = static_cast<uint8_t>(std::round(static_cast<float>(px[1]) * keepFactor));
                px[2] = static_cast<uint8_t>(std::round(static_cast<float>(px[2]) * keepFactor));
                px[3] = static_cast<uint8_t>(std::round(static_cast<float>(px[3]) * keepFactor));
            }
        }
    };

    if (stroke.points.size() == 1) {
        carveSegment(stroke.points[0], stroke.points[0]);
    } else {
        for (size_t i = 1; i < stroke.points.size(); ++i) {
            carveSegment(stroke.points[i - 1], stroke.points[i]);
        }
    }
}

void premultiplyAlphaInPlace(FrameBuffer& buf) noexcept {
    if (!buf.isValid()) return;
    const size_t total = static_cast<size_t>(buf.width) * static_cast<size_t>(buf.height);
    uint8_t* p = buf.pixels.data();
    for (size_t i = 0; i < total; ++i) {
        const uint8_t a = p[3];
        if (a == 255) {
            p += 4;
            continue;
        }
        if (a == 0) {
            p[0] = p[1] = p[2] = 0;
        } else {
            p[0] = static_cast<uint8_t>((static_cast<uint32_t>(p[0]) * a + 127u) / 255u);
            p[1] = static_cast<uint8_t>((static_cast<uint32_t>(p[1]) * a + 127u) / 255u);
            p[2] = static_cast<uint8_t>((static_cast<uint32_t>(p[2]) * a + 127u) / 255u);
        }
        p += 4;
    }
}

} // namespace

CanvasRenderer::CanvasRenderer(D2DContext& ctx) : ctx_(ctx) {}

FrameBuffer CanvasRenderer::buildEffectiveImage(const FrameDocument& doc, const Annotation* draftAnn) {
    FrameBuffer copy = doc.image();
    if (!copy.isValid()) return copy;

    premultiplyAlphaInPlace(copy);

    for (const auto& ann : doc.annotations()) {
        if (ann.kind == AnnotationKind::PixelErase) {
            carveEraseStroke(copy, ann);
        }
    }
    if (draftAnn && draftAnn->kind == AnnotationKind::PixelErase) {
        carveEraseStroke(copy, *draftAnn);
    }
    return copy;
}

ComPtr<ID2D1Bitmap> CanvasRenderer::createBitmapFromBuffer(ID2D1RenderTarget* rt, const FrameBuffer& premulBgra) {
    ComPtr<ID2D1Bitmap> bmp;
    if (!rt || !premulBgra.isValid()) return bmp;

    const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    rt->CreateBitmap(
        D2D1::SizeU(static_cast<UINT32>(premulBgra.width), static_cast<UINT32>(premulBgra.height)),
        premulBgra.pixels.data(),
        static_cast<UINT32>(premulBgra.stride),
        props,
        &bmp);
    return bmp;
}

ComPtr<ID2D1PathGeometry> CanvasRenderer::buildTearGeometry(
    float w,
    float h,
    const TearBorderConfig& cfg) const {
    ComPtr<ID2D1PathGeometry> geo;
    if (!ctx_.d2dFactory() || !cfg.anyEnabled()) return geo;

    const auto pts = buildTornBorderPolygon(w, h, cfg);
    if (pts.size() < 3) return geo;

    if (FAILED(ctx_.d2dFactory()->CreatePathGeometry(&geo))) return nullptr;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geo->Open(&sink))) return nullptr;

    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    sink->BeginFigure(D2D1::Point2F(pts[0].x, pts[0].y), D2D1_FIGURE_BEGIN_FILLED);
    for (size_t i = 1; i < pts.size(); ++i) {
        sink->AddLine(D2D1::Point2F(pts[i].x, pts[i].y));
    }
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    return geo;
}

void CanvasRenderer::drawCheckerboard(ID2D1RenderTarget* rt, float w, float h, float cellSize) const {
    ComPtr<ID2D1SolidColorBrush> lightBrush;
    ComPtr<ID2D1SolidColorBrush> darkBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.22f, 0.24f, 0.28f, 1.0f), &lightBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.16f, 0.18f, 0.22f, 1.0f), &darkBrush);

    rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, w, h), darkBrush.Get());
    const float step = std::max(6.0f, cellSize);
    for (float y = 0.0f; y < h; y += step) {
        const int rowIdx = static_cast<int>(y / step);
        for (float x = (rowIdx % 2) * step; x < w; x += step * 2.0f) {
            rt->FillRectangle(
                D2D1::RectF(x, y, std::min(x + step, w), std::min(y + step, h)),
                lightBrush.Get());
        }
    }
}

void CanvasRenderer::renderDocument(
    ID2D1RenderTarget* rt,
    const FrameDocument& doc,
    ID2D1Bitmap* cachedImageBitmap,
    ID2D1Bitmap* cachedOnionBitmap,
    const RenderOptions& opts) const {
    if (!rt || !doc.image().isValid()) return;

    const float w = static_cast<float>(doc.image().width);
    const float h = static_cast<float>(doc.image().height);

    if (opts.drawCheckerboard) {
        drawCheckerboard(rt, w, h, 12.0f / std::max(0.25f, std::min(opts.zoom, 2.0f)));
    }

    ComPtr<ID2D1Bitmap> localBmp;
    ID2D1Bitmap* imgBmp = cachedImageBitmap;
    if (!imgBmp) {
        FrameBuffer eff = buildEffectiveImage(doc, opts.activeDraftAnnotation);
        localBmp = createBitmapFromBuffer(rt, eff);
        imgBmp = localBmp.Get();
    }

    ComPtr<ID2D1PathGeometry> tearGeo;
    const bool hasTear = doc.tearBorder().anyEnabled();
    if (hasTear) {
        tearGeo = buildTearGeometry(w, h, doc.tearBorder());
        if (tearGeo && doc.tearBorder().dropShadow) {
            // Soft layered drop shadow underneath torn paper polygon
            D2D1_MATRIX_3X2_F prevXform{};
            rt->GetTransform(&prevXform);

            const struct {
                float dx, dy, alpha;
            } passes[] = {
                {0.0f, 5.0f, 0.14f},
                {2.0f, 3.0f, 0.22f},
                {1.0f, 1.5f, 0.28f},
            };
            for (const auto& p : passes) {
                ComPtr<ID2D1SolidColorBrush> shadowBrush;
                rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, p.alpha), &shadowBrush);
                rt->SetTransform(D2D1::Matrix3x2F::Translation(p.dx, p.dy) * prevXform);
                rt->FillGeometry(tearGeo.Get(), shadowBrush.Get());
            }
            rt->SetTransform(prevXform);
        }
    }

    ComPtr<ID2D1Layer> clipLayer;
    if (tearGeo) {
        rt->CreateLayer(nullptr, &clipLayer);
        if (clipLayer) {
            D2D1_LAYER_PARAMETERS params = D2D1::LayerParameters(
                D2D1::RectF(0.0f, 0.0f, w, h),
                tearGeo.Get(),
                D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            rt->PushLayer(&params, clipLayer.Get());
        }
    }

    const D2D1_BITMAP_INTERPOLATION_MODE interp =
        (opts.zoom >= 3.0f) ? D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR
                            : D2D1_BITMAP_INTERPOLATION_MODE_LINEAR;

    if (imgBmp) {
        rt->DrawBitmap(imgBmp, D2D1::RectF(0.0f, 0.0f, w, h), 1.0f, interp);
    }

    if (cachedOnionBitmap && opts.onionSkinOpacity > 0.01f) {
        rt->DrawBitmap(cachedOnionBitmap, D2D1::RectF(0.0f, 0.0f, w, h), opts.onionSkinOpacity, interp);
    }

    for (const auto& ann : doc.annotations()) {
        if (ann.kind == AnnotationKind::PixelErase) continue;
        const bool isEditing = opts.editingTextId.has_value() && *opts.editingTextId == ann.id;

        // If this structured vector (e.g. Arrow, Text, Shape) has non-destructive circular eraser masks,
        // dynamically exclude ALL mask strokes cleanly via per-stroke geometries + iterative Direct2D EXCLUDE.
        // Using a dedicated geometry per stroke (never mixing multiple Widen/Simplify calls into one sink)
        // guarantees arbitrary multi-stroke accumulation, self-overlapping scrubs, and click-dots work cleanly,
        // and future moves/resizes/rotations/width edits adapt automatically at render time.
        ComPtr<ID2D1Layer> maskLayer;
        if (!ann.maskStrokes.empty() && ctx_.d2dFactory()) {
            const RectF clipBox = ann.boundingBox().expanded(std::max(64.0f, ann.strokeWidth * 4.0f));
            ComPtr<ID2D1RectangleGeometry> fullBoxGeo;
            if (SUCCEEDED(ctx_.d2dFactory()->CreateRectangleGeometry(
                    D2D1::RectF(clipBox.left, clipBox.top, clipBox.right, clipBox.bottom), &fullBoxGeo))) {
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

                    // Collect deduplicated points so zero-length strokes fall back cleanly to an ellipse dot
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
                    } else {
                        // Exclude each stroke via a fresh widened PathGeometry; if a user scrubs directly back
                        // and forth in a sharp hairpin, split into monotone runs so Widen never self-cancels.
                        size_t runStart = 0;
                        while (runStart + 1 < cleanPts.size()) {
                            size_t runEnd = runStart + 1;
                            while (runEnd + 1 < cleanPts.size()) {
                                const Vec2 prevDir = cleanPts[runEnd] - cleanPts[runEnd - 1];
                                const Vec2 nextDir = cleanPts[runEnd + 1] - cleanPts[runEnd];
                                const float dotProd = prevDir.x * nextDir.x + prevDir.y * nextDir.y;
                                // Break run on acute/hairpin reversal so widened polygon stays cleanly simple
                                if (dotProd < 0.0f) break;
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
                }

                if (keepGeo && SUCCEEDED(rt->CreateLayer(nullptr, &maskLayer)) && maskLayer) {
                    D2D1_LAYER_PARAMETERS lp = D2D1::LayerParameters(
                        D2D1::RectF(clipBox.left, clipBox.top, clipBox.right, clipBox.bottom),
                        keepGeo.Get(),
                        D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    rt->PushLayer(&lp, maskLayer.Get());
                }
            }
        }

        drawAnnotation(rt, doc.image(), ann, isEditing, opts.showTextCaret);
        if (maskLayer) {
            rt->PopLayer();
        }
    }

    if (opts.activeDraftAnnotation && opts.activeDraftAnnotation->kind != AnnotationKind::PixelErase) {
        drawAnnotation(rt, doc.image(), *opts.activeDraftAnnotation, false, false);
    }

    if (clipLayer) {
        rt->PopLayer();
        // Crisp subtle torn-paper edge outline
        ComPtr<ID2D1SolidColorBrush> edgeBrush;
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.35f), &edgeBrush);
        rt->DrawGeometry(tearGeo.Get(), edgeBrush.Get(), 1.0f);
    }

    // Selection bounding box (editor only, never exported)
    if (opts.selectedAnnotationId.has_value()) {
        if (const Annotation* sel = doc.findAnnotation(*opts.selectedAnnotationId)) {
            const RectF box = sel->boundingBox().expanded(4.0f);
            ComPtr<ID2D1SolidColorBrush> selBrush;
            rt->CreateSolidColorBrush(D2D1::ColorF(0.22f, 0.78f, 1.0f, 0.95f), &selBrush);
            ComPtr<ID2D1StrokeStyle> dashed;
            const float dashes[] = {4.0f, 3.0f};
            D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties();
            sp.dashStyle = D2D1_DASH_STYLE_CUSTOM;
            ctx_.d2dFactory()->CreateStrokeStyle(sp, dashes, 2, &dashed);
            const float invZ = 1.5f / std::max(0.25f, opts.zoom);
            rt->DrawRectangle(
                D2D1::RectF(box.left, box.top, box.right, box.bottom),
                selBrush.Get(),
                invZ,
                dashed.Get());

            // Draw draggable endpoint / corner reshape handles (Arrow/Line tail & tip, Rect/Ellipse corners)
            const auto handles = sel->controlHandles();
            if (!handles.empty()) {
                ComPtr<ID2D1SolidColorBrush> fillBrush;
                rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.98f), &fillBrush);
                const float hr = 5.5f / std::max(0.25f, opts.zoom);
                for (const auto& ctrl : handles) {
                    const D2D1_ELLIPSE el = D2D1::Ellipse(D2D1::Point2F(ctrl.pos.x, ctrl.pos.y), hr, hr);
                    rt->FillEllipse(el, fillBrush.Get());
                    rt->DrawEllipse(el, selBrush.Get(), invZ * 1.25f);
                }
            }
        }
    }

    if (opts.drawPixelGrid && opts.zoom >= 4.0f) {
        drawPixelGrid(rt, w, h, opts.zoom);
    }
}

void CanvasRenderer::drawAnnotation(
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
            ComPtr<ID2D1SolidColorBrush> brush;
            rt->CreateSolidColorBrush(toD2DColor(ann.color), &brush);
            if (ann.filled) {
                ComPtr<ID2D1SolidColorBrush> fillBrush;
                rt->CreateSolidColorBrush(toD2DColor(ann.color, 0.25f), &fillBrush);
                rt->FillRectangle(D2D1::RectF(r.left, r.top, r.right, r.bottom), fillBrush.Get());
            }
            rt->DrawRectangle(D2D1::RectF(r.left, r.top, r.right, r.bottom), brush.Get(), ann.strokeWidth);
            break;
        }
        case AnnotationKind::Ellipse: {
            const RectF r = RectF{ann.start.x, ann.start.y, ann.end.x, ann.end.y}.normalized();
            const D2D1_ELLIPSE el = D2D1::Ellipse(
                D2D1::Point2F((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f),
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
            break;
        }
        case AnnotationKind::Pixelate: {
            drawPixelate(rt, baseImage, ann);
            break;
        }
        case AnnotationKind::Text: {
            drawTextAnnotation(rt, ann, isEditingText, showCaret);
            break;
        }
        case AnnotationKind::StepBadge: {
            drawStepBadge(rt, ann);
            break;
        }
        case AnnotationKind::PixelErase:
            break;
    }
}

void CanvasRenderer::drawArrow(ID2D1RenderTarget* rt, const Annotation& ann, ID2D1SolidColorBrush* brush) const {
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

    // Subtle dark halo behind arrow so it pops on bright backgrounds
    ComPtr<ID2D1SolidColorBrush> shadowBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.35f), &shadowBrush);
    rt->DrawLine(
        D2D1::Point2F(ann.start.x + 1.0f, ann.start.y + 2.0f),
        D2D1::Point2F(shaftEnd.x + 1.0f, shaftEnd.y + 2.0f),
        shadowBrush.Get(),
        ann.strokeWidth + 1.0f,
        style.Get());

    rt->DrawLine(
        D2D1::Point2F(ann.start.x, ann.start.y),
        D2D1::Point2F(shaftEnd.x, shaftEnd.y),
        brush,
        ann.strokeWidth,
        style.Get());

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

void CanvasRenderer::drawPixelate(ID2D1RenderTarget* rt, const FrameBuffer& baseImage, const Annotation& ann) const {
    if (!baseImage.isValid()) return;
    const RectF r = RectF{ann.start.x, ann.start.y, ann.end.x, ann.end.y}.normalized();
    const int x0 = std::clamp(static_cast<int>(std::floor(r.left)), 0, baseImage.width);
    const int y0 = std::clamp(static_cast<int>(std::floor(r.top)), 0, baseImage.height);
    const int x1 = std::clamp(static_cast<int>(std::ceil(r.right)), 0, baseImage.width);
    const int y1 = std::clamp(static_cast<int>(std::ceil(r.bottom)), 0, baseImage.height);
    if (x1 <= x0 || y1 <= y0) return;

    const int block = std::clamp(ann.pixelateBlockSize, 4, 48);
    ComPtr<ID2D1SolidColorBrush> brush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), &brush);

    for (int by = y0; by < y1; by += block) {
        const int byEnd = std::min(by + block, y1);
        for (int bx = x0; bx < x1; bx += block) {
            const int bxEnd = std::min(bx + block, x1);
            uint64_t sumR = 0, sumG = 0, sumB = 0, count = 0;
            for (int py = by; py < byEnd; ++py) {
                const uint8_t* row = baseImage.pixels.data() + static_cast<size_t>(py) * baseImage.stride;
                for (int px = bx; px < bxEnd; ++px) {
                    sumB += row[px * 4 + 0];
                    sumG += row[px * 4 + 1];
                    sumR += row[px * 4 + 2];
                    ++count;
                }
            }
            if (count == 0) continue;
            brush->SetColor(D2D1::ColorF(
                static_cast<float>(sumR) / (255.0f * static_cast<float>(count)),
                static_cast<float>(sumG) / (255.0f * static_cast<float>(count)),
                static_cast<float>(sumB) / (255.0f * static_cast<float>(count)),
                1.0f));
            rt->FillRectangle(
                D2D1::RectF(
                    static_cast<float>(bx),
                    static_cast<float>(by),
                    static_cast<float>(bxEnd),
                    static_cast<float>(byEnd)),
                brush.Get());
        }
    }
}

void CanvasRenderer::drawTextAnnotation(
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
            displayText.c_str(),
            static_cast<UINT32>(displayText.size()),
            fmt.Get(),
            2000.0f,
            2000.0f,
            &layout))) {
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
        6.0f,
        6.0f);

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
        float caretX = 0.0f;
        float caretY = 0.0f;
        DWRITE_HIT_TEST_METRICS htm{};
        if (!ann.text.empty()) {
            layout->HitTestTextPosition(static_cast<UINT32>(ann.text.size()), TRUE, &caretX, &caretY, &htm);
        } else {
            htm.height = ann.fontSize * 1.2f;
        }
        ComPtr<ID2D1SolidColorBrush> caretBrush;
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.95f), &caretBrush);
        rt->DrawLine(
            D2D1::Point2F(ann.start.x + caretX + 1.0f, ann.start.y + caretY),
            D2D1::Point2F(ann.start.x + caretX + 1.0f, ann.start.y + caretY + std::max(ann.fontSize, htm.height)),
            caretBrush.Get(),
            2.0f);
    }
}

void CanvasRenderer::drawStepBadge(ID2D1RenderTarget* rt, const Annotation& ann) const {
    const float r = std::max(14.0f, ann.strokeWidth * 2.6f);
    const D2D1_POINT_2F center = D2D1::Point2F(ann.start.x, ann.start.y);

    ComPtr<ID2D1SolidColorBrush> shadowBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.40f), &shadowBrush);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(center.x + 1.0f, center.y + 2.5f), r + 1.0f, r + 1.0f), shadowBrush.Get());

    ComPtr<ID2D1SolidColorBrush> fillBrush;
    rt->CreateSolidColorBrush(toD2DColor(ann.color), &fillBrush);
    rt->FillEllipse(D2D1::Ellipse(center, r, r), fillBrush.Get());

    ComPtr<ID2D1SolidColorBrush> ringBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.96f), &ringBrush);
    rt->DrawEllipse(D2D1::Ellipse(center, r, r), ringBrush.Get(), 2.2f);

    const std::wstring label = std::to_wstring(ann.stepNumber);
    auto fmt = ctx_.createTextFormat(r * 1.15f, true);
    if (fmt) {
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        // Choose crisp white or black numeral based on swatch luminance
        const float lum = 0.299f * ann.color.rf() + 0.587f * ann.color.gf() + 0.114f * ann.color.bf();
        ComPtr<ID2D1SolidColorBrush> numBrush;
        rt->CreateSolidColorBrush(
            lum > 0.68f ? D2D1::ColorF(0.08f, 0.08f, 0.10f, 1.0f) : D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f),
            &numBrush);
        rt->DrawTextW(
            label.c_str(),
            static_cast<UINT32>(label.size()),
            fmt.Get(),
            D2D1::RectF(center.x - r, center.y - r, center.x + r, center.y + r),
            numBrush.Get());
    }
}

void CanvasRenderer::drawPixelGrid(ID2D1RenderTarget* rt, float w, float h, float zoom) const {
    ComPtr<ID2D1SolidColorBrush> gridBrush;
    const float alpha = std::clamp((zoom - 3.5f) * 0.08f, 0.08f, 0.28f);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, alpha), &gridBrush);
    const float lineW = 1.0f / std::max(1.0f, zoom);

    const int iw = static_cast<int>(w);
    const int ih = static_cast<int>(h);
    for (int x = 1; x < iw; ++x) {
        const float fx = static_cast<float>(x);
        rt->DrawLine(D2D1::Point2F(fx, 0.0f), D2D1::Point2F(fx, h), gridBrush.Get(), lineW);
    }
    for (int y = 1; y < ih; ++y) {
        const float fy = static_cast<float>(y);
        rt->DrawLine(D2D1::Point2F(0.0f, fy), D2D1::Point2F(w, fy), gridBrush.Get(), lineW);
    }
}

} // namespace fastsnip
