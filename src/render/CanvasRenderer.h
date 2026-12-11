#pragma once

#include "model/FrameDocument.h"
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
    const Annotation* activeDraftAnnotation = nullptr;
    bool showTextCaret = false;
    std::optional<uint64_t> editingTextId;
    const FrameBuffer* onionSkinPrev = nullptr;
    float onionSkinOpacity = 0.35f;
};

class CanvasRenderer {
public:
    explicit CanvasRenderer(D2DContext& ctx);

    // Builds premultiplied BGRA pixels with any PixelErase strokes non-destructively carved out.
    static FrameBuffer buildEffectiveImage(const FrameDocument& doc, const Annotation* draftAnn = nullptr);

    // Uploads a premultiplied BGRA FrameBuffer into a Direct2D bitmap on `rt`.
    static Microsoft::WRL::ComPtr<ID2D1Bitmap> createBitmapFromBuffer(
        ID2D1RenderTarget* rt,
        const FrameBuffer& premulBgra);

    // Draws the complete document (checkerboard, optional onion skin, torn border + shadow,
    // image, all annotations, active draft, selection box, and optional pixel grid) in
    // document coordinate space [0..w] x [0..h].
    void renderDocument(
        ID2D1RenderTarget* rt,
        const FrameDocument& doc,
        ID2D1Bitmap* cachedImageBitmap,
        ID2D1Bitmap* cachedOnionBitmap,
        const RenderOptions& opts) const;

private:
    void drawCheckerboard(ID2D1RenderTarget* rt, float w, float h, float cellSize) const;
    void drawAnnotation(
        ID2D1RenderTarget* rt,
        const FrameBuffer& baseImage,
        const Annotation& ann,
        bool isEditingText,
        bool showCaret) const;
    void drawPixelate(ID2D1RenderTarget* rt, const FrameBuffer& baseImage, const Annotation& ann) const;
    void drawArrow(ID2D1RenderTarget* rt, const Annotation& ann, ID2D1SolidColorBrush* brush) const;
    void drawTextAnnotation(
        ID2D1RenderTarget* rt,
        const Annotation& ann,
        bool isEditing,
        bool showCaret) const;
    void drawStepBadge(ID2D1RenderTarget* rt, const Annotation& ann) const;
    void drawPixelGrid(ID2D1RenderTarget* rt, float w, float h, float zoom) const;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> buildTearGeometry(float w, float h, const TearBorderConfig& cfg) const;

    D2DContext& ctx_;
};

} // namespace fastsnip
