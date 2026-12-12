#pragma once

#include "capture/CapturedFrame.h"
#include "render/D2DContext.h"
#include "ui/BurstPreviewComposer.h"

#include <d2d1.h>

namespace fastsnip {

enum class OverlayHudAction {
    None = 0,
    ModeStartEnd,
    ModeAlternate,
    ModeSingle,
    TogglePlay,
    PrevFrame,
    NextFrame,
};

struct OverlayHudLayout {
    D2D1_RECT_F barRect{};
    D2D1_RECT_F statusRect{};
    D2D1_RECT_F startEndBtn{};
    D2D1_RECT_F alternateBtn{};
    D2D1_RECT_F singleBtn{};
    D2D1_RECT_F prevBtn{};
    D2D1_RECT_F playBtn{};
    D2D1_RECT_F nextBtn{};
    D2D1_RECT_F hintRect{};
    bool showHint = false;
};

class OverlayHudRenderer {
public:
    explicit OverlayHudRenderer(D2DContext& d2d);

    static OverlayHudLayout computeMultiFrameBarLayout(const CaptureSession& session, int rtW);
    static OverlayHudAction hitTestMultiFrameBar(const OverlayHudLayout& layout, float x, float y) noexcept;
    static bool pointInRect(D2D1_RECT_F r, float x, float y) noexcept;

    void drawMagnifier(
        ID2D1RenderTarget* rt,
        ID2D1Bitmap* primaryBitmap,
        const FrameBuffer& fb,
        int rtW,
        int rtH,
        float cx,
        float cy,
        ID2D1Bitmap* secondaryBitmap = nullptr,
        float secondaryOpacity = 0.0f,
        ID2D1Bitmap* outlineBitmap = nullptr,
        int outlineScale = 1) const;

    void drawMultiFrameBar(
        ID2D1RenderTarget* rt,
        const CaptureSession& session,
        int rtW,
        size_t currentFrameIdx,
        BurstPreviewMode previewMode,
        bool playing,
        bool alternateShowEnd,
        OverlayHudAction hoverAction) const;

    void drawHelpPill(ID2D1RenderTarget* rt, const CaptureSession& session, int rtW) const;

private:
    static void primaryMonitorAnchor(const CaptureSession& session, int rtW, float& anchorX, float& anchorW);
    D2DContext& d2d_;
};

} // namespace fastsnip
