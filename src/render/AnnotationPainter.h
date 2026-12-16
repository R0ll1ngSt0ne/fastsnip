#pragma once

#include "model/FrameDocument.h"
#include "render/D2DContext.h"

#include <d2d1.h>
#include <wrl/client.h>

namespace fastsnip {

// Dedicated Direct2D vector painter for individual Annotation primitives,
// dynamic per-object circular eraser masks, and interactive selection/reshape handles.
class AnnotationPainter {
public:
    explicit AnnotationPainter(D2DContext& ctx);

    // Draws an annotation wrapped in its dynamic Direct2D geometric exclude mask (if any).
    void drawWithMask(
        ID2D1RenderTarget* rt,
        const FrameBuffer& baseImage,
        const Annotation& ann,
        bool isEditingText,
        bool showCaret) const;

    // Draws an annotation directly without mask wrapping (e.g. active draft).
    void draw(
        ID2D1RenderTarget* rt,
        const FrameBuffer& baseImage,
        const Annotation& ann,
        bool isEditingText,
        bool showCaret) const;

    // Draws dashed selection bounds and draggable endpoint/corner reshape handles.
    void drawSelectionOverlay(ID2D1RenderTarget* rt, const Annotation& sel, float zoom) const;

private:
    Microsoft::WRL::ComPtr<ID2D1Geometry> buildMaskKeepGeometry(
        const Annotation& ann,
        const RectF& clipBox) const;
    void drawArrow(ID2D1RenderTarget* rt, const Annotation& ann, ID2D1SolidColorBrush* brush) const;
    void drawPixelate(ID2D1RenderTarget* rt, const FrameBuffer& baseImage, const Annotation& ann) const;
    void drawCloneStamp(ID2D1RenderTarget* rt, const FrameBuffer& baseImage, const Annotation& ann) const;
    void drawTransformedRegion(ID2D1RenderTarget* rt, const Annotation& ann) const;
    void drawTextAnnotation(ID2D1RenderTarget* rt, const Annotation& ann, bool isEditing, bool showCaret) const;
    void drawStepBadge(ID2D1RenderTarget* rt, const Annotation& ann) const;

    D2DContext& ctx_;
};

} // namespace fastsnip
