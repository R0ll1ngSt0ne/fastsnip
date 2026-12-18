#include "render/CanvasRenderer.h"

#include <algorithm>
#include <cmath>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {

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

void carveCutoutRect(FrameBuffer& buf, const PixelRect& rect) noexcept {
    if (!buf.isValid() || rect.isEmpty()) return;
    const PixelRect c = rect.clampedTo(buf.width, buf.height);
    if (c.isEmpty()) return;
    const size_t rowBytes = static_cast<size_t>(c.width) * 4u;
    for (int y = c.y; y < c.bottom(); ++y) {
        uint8_t* dst = buf.pixels.data() + static_cast<size_t>(y) * buf.stride + static_cast<size_t>(c.x) * 4u;
        std::memset(dst, 0, rowBytes);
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

void compositeTransformedRegionIntoPremul(FrameBuffer& dst, const Annotation& tr) noexcept {
    if (!dst.isValid() || !tr.visible || tr.kind != AnnotationKind::TransformedRegion || !tr.sourcePatch.isValid()) return;
    if (tr.transformWidth < 1.0f || tr.transformHeight < 1.0f) return;

    const RectF bb = tr.boundingBox();
    const int minX = std::clamp(static_cast<int>(std::floor(bb.left)), 0, dst.width);
    const int minY = std::clamp(static_cast<int>(std::floor(bb.top)), 0, dst.height);
    const int maxX = std::clamp(static_cast<int>(std::ceil(bb.right)), 0, dst.width);
    const int maxY = std::clamp(static_cast<int>(std::ceil(bb.bottom)), 0, dst.height);
    if (maxX <= minX || maxY <= minY) return;

    const float rad = -tr.transformAngleDeg * 3.14159265358979323846f / 180.0f;
    const float cosA = std::cos(rad);
    const float sinA = std::sin(rad);
    const float hw = tr.transformWidth * 0.5f;
    const float hh = tr.transformHeight * 0.5f;
    const float invW = static_cast<float>(tr.sourcePatch.width) / tr.transformWidth;
    const float invH = static_cast<float>(tr.sourcePatch.height) / tr.transformHeight;

    for (int y = minY; y < maxY; ++y) {
        uint8_t* dstRow = dst.pixels.data() + static_cast<size_t>(y) * dst.stride;
        const float dy = static_cast<float>(y) + 0.5f - tr.transformCenter.y;
        for (int x = minX; x < maxX; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - tr.transformCenter.x;
            const float lx = dx * cosA - dy * sinA + hw;
            const float ly = dx * sinA + dy * cosA + hh;
            const int sx = static_cast<int>(std::floor(lx * invW));
            const int sy = static_cast<int>(std::floor(ly * invH));
            if (sx < 0 || sx >= tr.sourcePatch.width || sy < 0 || sy >= tr.sourcePatch.height) continue;

            const uint8_t* sp = tr.sourcePatch.pixels.data() + static_cast<size_t>(sy) * tr.sourcePatch.stride + static_cast<size_t>(sx) * 4u;
            const uint32_t sa = sp[3];
            if (sa == 0) continue;
            uint8_t* dp = dstRow + static_cast<size_t>(x) * 4u;
            const uint32_t sb = (static_cast<uint32_t>(sp[0]) * sa + 127u) / 255u;
            const uint32_t sg = (static_cast<uint32_t>(sp[1]) * sa + 127u) / 255u;
            const uint32_t sr = (static_cast<uint32_t>(sp[2]) * sa + 127u) / 255u;
            const uint32_t invA = 255u - sa;
            dp[0] = static_cast<uint8_t>(std::min<uint32_t>(255u, sb + (dp[0] * invA + 127u) / 255u));
            dp[1] = static_cast<uint8_t>(std::min<uint32_t>(255u, sg + (dp[1] * invA + 127u) / 255u));
            dp[2] = static_cast<uint8_t>(std::min<uint32_t>(255u, sr + (dp[2] * invA + 127u) / 255u));
            dp[3] = static_cast<uint8_t>(std::min<uint32_t>(255u, sa + (dp[3] * invA + 127u) / 255u));
        }
    }
}

const Annotation* findOverride(const std::vector<Annotation>* overrides, uint64_t id) noexcept {
    if (!overrides) return nullptr;
    for (const auto& ov : *overrides) {
        if (ov.id == id) return &ov;
    }
    return nullptr;
}

} // namespace

CanvasRenderer::CanvasRenderer(D2DContext& ctx) : ctx_(ctx), painter_(ctx) {}

FrameBuffer CanvasRenderer::buildEffectiveImage(
    const FrameDocument& doc,
    const Annotation* draftAnn,
    std::optional<uint64_t> hiddenAnnotationId) {
    FrameBuffer copy = doc.transform().isIdentity()
        ? doc.image()
        : applyTransformToBuffer(doc.image(), doc.transform());
    if (!copy.isValid()) return copy;

    premultiplyAlphaInPlace(copy);

    for (const auto& ann : doc.annotations()) {
        if (!ann.visible) continue;
        if (hiddenAnnotationId.has_value() && ann.id == *hiddenAnnotationId) continue;
        if (ann.kind == AnnotationKind::PixelErase) {
            carveEraseStroke(copy, ann);
        } else if (ann.kind == AnnotationKind::TransformedRegion && ann.eraseSourceCutout) {
            carveCutoutRect(copy, ann.sourceCutoutRect);
        }
    }
    if (draftAnn && draftAnn->visible) {
        if (draftAnn->kind == AnnotationKind::PixelErase) {
            carveEraseStroke(copy, *draftAnn);
        } else if (draftAnn->kind == AnnotationKind::TransformedRegion && draftAnn->eraseSourceCutout) {
            carveCutoutRect(copy, draftAnn->sourceCutoutRect);
        }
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

void CanvasRenderer::drawCheckerboard(
    ID2D1RenderTarget* rt,
    float w,
    float h,
    float cellSize,
    D2D1_COLOR_F lightCol,
    D2D1_COLOR_F darkCol) const {
    const float step = std::max(6.0f, cellSize);
    auto toByte = [](float c) noexcept -> uint8_t {
        return static_cast<uint8_t>(std::clamp(std::round(c * 255.0f), 0.0f, 255.0f));
    };
    const uint8_t lB = toByte(lightCol.b), lG = toByte(lightCol.g), lR = toByte(lightCol.r);
    const uint8_t dB = toByte(darkCol.b), dG = toByte(darkCol.g), dR = toByte(darkCol.r);
    const uint8_t tilePixels[16] = {
        lB, lG, lR, 255,   dB, dG, dR, 255,
        dB, dG, dR, 255,   lB, lG, lR, 255,
    };

    ComPtr<ID2D1Bitmap> tileBmp;
    const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (SUCCEEDED(rt->CreateBitmap(D2D1::SizeU(2, 2), tilePixels, 8, bmpProps, &tileBmp)) && tileBmp) {
        ComPtr<ID2D1BitmapBrush> brush;
        const D2D1_BITMAP_BRUSH_PROPERTIES brushProps = D2D1::BitmapBrushProperties(
            D2D1_EXTEND_MODE_WRAP,
            D2D1_EXTEND_MODE_WRAP,
            D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        if (SUCCEEDED(rt->CreateBitmapBrush(tileBmp.Get(), brushProps, &brush)) && brush) {
            brush->SetTransform(D2D1::Matrix3x2F::Scale(step, step));
            rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, w, h), brush.Get());
            return;
        }
    }

    ComPtr<ID2D1SolidColorBrush> darkBrush;
    rt->CreateSolidColorBrush(darkCol, &darkBrush);
    rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, w, h), darkBrush.Get());
}

void CanvasRenderer::renderDocument(
    ID2D1RenderTarget* rt,
    const FrameDocument& doc,
    ID2D1Bitmap* cachedImageBitmap,
    ID2D1Bitmap* cachedOnionBitmap,
    const RenderOptions& opts) const {
    if (!rt || !doc.image().isValid()) return;

    const float w = static_cast<float>(doc.displayWidth());
    const float h = static_cast<float>(doc.displayHeight());

    if (opts.drawCheckerboard) {
        drawCheckerboard(rt, w, h, 12.0f / std::max(0.25f, std::min(opts.zoom, 2.0f)), opts.checkerLight, opts.checkerDark);
    }

    ComPtr<ID2D1Bitmap> localBmp;
    FrameBuffer localEffective;
    const FrameBuffer* effectivePtr = opts.cachedEffectiveImage;
    ID2D1Bitmap* imgBmp = cachedImageBitmap;
    bool needsSampleBuf = (opts.activeDraftAnnotation &&
                           (opts.activeDraftAnnotation->kind == AnnotationKind::Pixelate ||
                            opts.activeDraftAnnotation->kind == AnnotationKind::CloneStamp));
    bool hasAnyTransformed = (opts.activeDraftAnnotation &&
                              opts.activeDraftAnnotation->kind == AnnotationKind::TransformedRegion);
    for (const auto& ann : doc.annotations()) {
        const Annotation* ov = findOverride(opts.overrideAnnotations, ann.id);
        const Annotation& eff = ov ? *ov : ann;
        if (!eff.visible) continue;
        if (eff.kind == AnnotationKind::Pixelate || eff.kind == AnnotationKind::CloneStamp) {
            needsSampleBuf = true;
        }
        if (eff.kind == AnnotationKind::TransformedRegion) {
            hasAnyTransformed = true;
        }
    }

    if (!imgBmp) {
        localEffective = buildEffectiveImage(doc, opts.activeDraftAnnotation, opts.hiddenAnnotationId);
        effectivePtr = &localEffective;
        localBmp = createBitmapFromBuffer(rt, localEffective);
        imgBmp = localBmp.Get();
    } else if (!effectivePtr && needsSampleBuf) {
        localEffective = buildEffectiveImage(doc, opts.activeDraftAnnotation, opts.hiddenAnnotationId);
        effectivePtr = &localEffective;
    }

    FrameBuffer compositeSample;
    if (needsSampleBuf && hasAnyTransformed && effectivePtr && effectivePtr->isValid()) {
        compositeSample = *effectivePtr;
        if (opts.activeDraftAnnotation && opts.draftAtBottomOfStack &&
            opts.activeDraftAnnotation->kind == AnnotationKind::TransformedRegion) {
            compositeTransformedRegionIntoPremul(compositeSample, *opts.activeDraftAnnotation);
        }
        for (const auto& ann : doc.annotations()) {
            if (opts.hiddenAnnotationId.has_value() && ann.id == *opts.hiddenAnnotationId) {
                if (opts.activeDraftAnnotation && !opts.draftAtBottomOfStack &&
                    opts.activeDraftAnnotation->kind == AnnotationKind::TransformedRegion) {
                    compositeTransformedRegionIntoPremul(compositeSample, *opts.activeDraftAnnotation);
                }
                continue;
            }
            const Annotation* ov = findOverride(opts.overrideAnnotations, ann.id);
            const Annotation& eff = ov ? *ov : ann;
            if (eff.visible && eff.kind == AnnotationKind::TransformedRegion) {
                compositeTransformedRegionIntoPremul(compositeSample, eff);
            }
        }
        if (opts.activeDraftAnnotation && !opts.draftAtBottomOfStack && !opts.hiddenAnnotationId.has_value() &&
            opts.activeDraftAnnotation->kind == AnnotationKind::TransformedRegion) {
            compositeTransformedRegionIntoPremul(compositeSample, *opts.activeDraftAnnotation);
        }
        effectivePtr = &compositeSample;
    }
    const FrameBuffer& sampleBase = effectivePtr ? *effectivePtr : doc.image();

    ComPtr<ID2D1PathGeometry> tearGeo;
    if (doc.tearBorder().anyEnabled()) {
        tearGeo = buildTearGeometry(w, h, doc.tearBorder());
        if (tearGeo && doc.tearBorder().dropShadow) {
            D2D1_MATRIX_3X2_F prevXform{};
            rt->GetTransform(&prevXform);
            const struct { float dx, dy, alpha; } passes[] = {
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
    if (tearGeo && SUCCEEDED(rt->CreateLayer(nullptr, &clipLayer)) && clipLayer) {
        D2D1_LAYER_PARAMETERS params = D2D1::LayerParameters(
            D2D1::RectF(0.0f, 0.0f, w, h), tearGeo.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt->PushLayer(&params, clipLayer.Get());
    }

    const D2D1_BITMAP_INTERPOLATION_MODE interp =
        (opts.zoom >= 3.0f) ? D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR : D2D1_BITMAP_INTERPOLATION_MODE_LINEAR;
    if (imgBmp) rt->DrawBitmap(imgBmp, D2D1::RectF(0.0f, 0.0f, w, h), 1.0f, interp);
    if (cachedOnionBitmap && opts.onionSkinOpacity > 0.01f) {
        rt->DrawBitmap(cachedOnionBitmap, D2D1::RectF(0.0f, 0.0f, w, h), opts.onionSkinOpacity, interp);
    }

    bool draftDrawn = false;
    if (opts.activeDraftAnnotation && opts.draftAtBottomOfStack &&
        opts.activeDraftAnnotation->visible &&
        opts.activeDraftAnnotation->kind != AnnotationKind::PixelErase) {
        painter_.drawWithMask(rt, sampleBase, *opts.activeDraftAnnotation, false, false);
        draftDrawn = true;
    }

    for (const auto& ann : doc.annotations()) {
        if (opts.hiddenAnnotationId.has_value() && ann.id == *opts.hiddenAnnotationId) {
            if (!draftDrawn && opts.activeDraftAnnotation && opts.activeDraftAnnotation->visible &&
                opts.activeDraftAnnotation->kind != AnnotationKind::PixelErase) {
                painter_.drawWithMask(rt, sampleBase, *opts.activeDraftAnnotation, false, false);
                draftDrawn = true;
            }
            continue;
        }
        const Annotation* ov = findOverride(opts.overrideAnnotations, ann.id);
        const Annotation& eff = ov ? *ov : ann;
        if (!eff.visible || eff.kind == AnnotationKind::PixelErase) continue;
        const bool isEditing = opts.editingTextId.has_value() && *opts.editingTextId == eff.id;
        painter_.drawWithMask(rt, sampleBase, eff, isEditing, opts.showTextCaret);
    }

    if (!draftDrawn && opts.activeDraftAnnotation && opts.activeDraftAnnotation->visible &&
        opts.activeDraftAnnotation->kind != AnnotationKind::PixelErase) {
        painter_.drawWithMask(rt, sampleBase, *opts.activeDraftAnnotation, false, false);
    }

    if (clipLayer) {
        rt->PopLayer();
        ComPtr<ID2D1SolidColorBrush> edgeBrush;
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.35f), &edgeBrush);
        rt->DrawGeometry(tearGeo.Get(), edgeBrush.Get(), 1.0f);
    }

    if (opts.selectedAnnotationId.has_value()) {
        if (const Annotation* sel = doc.findAnnotation(*opts.selectedAnnotationId)) {
            painter_.drawSelectionOverlay(rt, *sel, opts.zoom);
        }
    }

    if (opts.drawPixelGrid && opts.zoom >= 4.0f) {
        drawPixelGrid(rt, w, h, opts.zoom);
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
