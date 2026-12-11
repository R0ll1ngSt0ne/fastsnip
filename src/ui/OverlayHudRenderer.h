#pragma once

#include "capture/CapturedFrame.h"
#include "render/D2DContext.h"

#include <d2d1.h>

namespace fastsnip {

class OverlayHudRenderer {
public:
    explicit OverlayHudRenderer(D2DContext& d2d);

    void drawMagnifier(
        ID2D1RenderTarget* rt,
        ID2D1Bitmap* frameBitmap,
        const FrameBuffer& fb,
        int rtW,
        int rtH,
        float cx,
        float cy) const;

    void drawMultiFrameBar(
        ID2D1RenderTarget* rt,
        const CaptureSession& session,
        int rtW,
        size_t currentFrameIdx,
        bool playing,
        bool onionSkin) const;

    void drawHelpPill(ID2D1RenderTarget* rt, const CaptureSession& session, int rtW) const;

private:
    static void primaryMonitorAnchor(const CaptureSession& session, int rtW, float& anchorX, float& anchorW);
    D2DContext& d2d_;
};

} // namespace fastsnip
