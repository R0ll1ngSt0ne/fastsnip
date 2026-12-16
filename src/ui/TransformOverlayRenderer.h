#pragma once

#include "render/D2DContext.h"
#include "ui/FreeTransformController.h"

#include <d2d1.h>

namespace fastsnip {

// Dedicated Direct2D screen-space overlay renderer for Visual Free Transform:
// draws the oriented wireframe, 8 scale handles, top rotation stem + circular knob,
// center pivot crosshair, live angle guide, and Light/Dark-themed editable numeric boxes.
class TransformOverlayRenderer {
public:
    explicit TransformOverlayRenderer(D2DContext& d2d);

    void render(
        ID2D1RenderTarget* rt,
        const FreeTransformController& ctrl,
        const TransformViewport& vp,
        bool showCaret,
        bool shiftHeld = false,
        bool altHeld = false,
        const FrameDocument* doc = nullptr) const;

private:
    D2DContext& d2d_;
};

} // namespace fastsnip
