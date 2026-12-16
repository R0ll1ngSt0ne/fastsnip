#pragma once

#include "model/FrameDocument.h"
#include "render/AnnotationPainter.h"
#include "render/D2DContext.h"

#include <d2d1.h>
#include <wrl/client.h>

#include <cstdint>
#include <optional>

namespace fastsnip {

struct RenderOptions {
    bool drawCheckerboard = true;
    bool drawPixelGrid = false;
    float zoom = 1.0f;
    std::optional<uint64_t> selectedAnnotationId;
    std::optional<uint64_t> hiddenAnnotationId;
    const Annotation* activeDraftAnnotation = nullptr;
    bool draftAtBottomOfStack = false;
    const std::vector<Annotation>* overrideAnnotations = nullptr;
    bool showTextCaret = false;
    std::optional<uint64_t> editingTextId;
    const FrameBuffer* onionSkinPrev = nullptr;
    const FrameBuffer* cachedEffectiveImage = nullptr;
    float onionSkinOpacity = 0.35f;
    D2D1_COLOR_F checkerLight = {0.22f, 0.24f, 0.28f, 1.0f};
    D2D1_COLOR_F checkerDark = {0.16f, 0.18f, 0.22f, 1.0f};
};

// High-level document compositor coordinating checkerboard, torn-edge clipping,
// base bitmap caching, pixel grid, and AnnotationPainter delegation.
class CanvasRenderer {
public:
    explicit CanvasRenderer(D2DContext& ctx);

    static FrameBuffer buildEffectiveImage(
        const FrameDocument& doc,
        const Annotation* draftAnn = nullptr,
        std::optional<uint64_t> hiddenAnnotationId = std::nullopt);

    static Microsoft::WRL::ComPtr<ID2D1Bitmap> createBitmapFromBuffer(
        ID2D1RenderTarget* rt,
        const FrameBuffer& premulBgra);

    void renderDocument(
        ID2D1RenderTarget* rt,
        const FrameDocument& doc,
        ID2D1Bitmap* cachedImageBitmap,
        ID2D1Bitmap* cachedOnionBitmap,
        const RenderOptions& opts) const;

private:
    void drawCheckerboard(
        ID2D1RenderTarget* rt,
        float w,
        float h,
        float cellSize,
        D2D1_COLOR_F lightCol,
        D2D1_COLOR_F darkCol) const;
    void drawPixelGrid(ID2D1RenderTarget* rt, float w, float h, float zoom) const;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> buildTearGeometry(float w, float h, const TearBorderConfig& cfg) const;

    D2DContext& ctx_;
    AnnotationPainter painter_;
};

} // namespace fastsnip
