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
    ToggleDockEdge,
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
    D2D1_RECT_F dockBtn{};
    D2D1_RECT_F hintRect{};
    bool showHint = false;
    bool dockedAtBottom = false;
};

struct HelpPillPlacement {
    bool visible = false;
    bool atBottom = false;
    D2D1_RECT_F rect{};
};

struct LoupeGeometry {
    D2D1_RECT_F loupeRect{};
    D2D1_RECT_F infoRect{};
    D2D1_RECT_F srcRect{};
    float scaleX = 8.0f;
    float scaleY = 8.0f;
    float cornerScreenX = 0.0f;
    float cornerScreenY = 0.0f;
    float totalH = 166.0f;
};

class OverlayHudRenderer {
public:
    explicit OverlayHudRenderer(D2DContext& d2d);

    static OverlayHudLayout computeMultiFrameBarLayout(
        const CaptureSession& session,
        int rtW,
        int rtH = 0,
        bool dockBottom = false);
    static OverlayHudAction hitTestMultiFrameBar(const OverlayHudLayout& layout, float x, float y) noexcept;
    static bool pointInRect(D2D1_RECT_F r, float x, float y) noexcept;
    static bool rectsIntersect(D2D1_RECT_F a, D2D1_RECT_F b) noexcept;

    // Computes a non-obstructing top/bottom placement for the single-frame help pill with hysteresis.
    // Moves smoothly to the opposite edge whenever cursor or selection approaches it, or hides if both are covered.
    static HelpPillPlacement computeHelpPillPlacement(
        const CaptureSession& session,
        int rtW,
        int rtH,
        float cursorX,
        float cursorY,
        bool hasSelection,
        const PixelRect& selection,
        bool currentlyAtBottom) noexcept;

    // Computes exact pixel-corner-aligned 8x magnifier geometry (zero +0.5px pixel-center shift).
    static LoupeGeometry computeLoupeGeometry(
        int fbW,
        int fbH,
        int rtW,
        int rtH,
        float cx,
        float cy,
        bool precisionActive = false) noexcept;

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
        int outlineScale = 1,
        bool precisionActive = false,
        const PixelRect* activeSelection = nullptr) const;

    void drawPrecisionCrosshair(ID2D1RenderTarget* rt, float cx, float cy) const;

    void drawMultiFrameBar(
        ID2D1RenderTarget* rt,
        const CaptureSession& session,
        int rtW,
        int rtH,
        size_t currentFrameIdx,
        BurstPreviewMode previewMode,
        bool playing,
        bool alternateShowEnd,
        OverlayHudAction hoverAction,
        bool dockBottom = false) const;

    void drawHelpPill(
        ID2D1RenderTarget* rt,
        const HelpPillPlacement& placement,
        bool shiftHeld = false,
        bool ctrlHeld = false,
        bool altHeld = false) const;

private:
    static void primaryMonitorAnchor(
        const CaptureSession& session,
        int rtW,
        int rtH,
        float& anchorX,
        float& anchorY,
        float& anchorW,
        float& anchorH) noexcept;
    D2DContext& d2d_;
};

} // namespace fastsnip
