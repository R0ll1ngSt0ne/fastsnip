#pragma once

#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "ui/CanvasToolController.h"
#include "ui/ModifierFeedback.h"

#include <d2d1.h>
#include <string>
#include <vector>

namespace fastsnip {

struct EditorChromeState {
    int clientW = 0;
    int clientH = 0;
    float statusBarH = 26.0f;
    float toolbarTotalH = 80.0f;
    D2D1_RECT_F canvasViewport{};
    float zoom = 1.0f;
    bool isZoomedWindow = false;
    bool isPanning = false;
    bool spaceDown = false;
    bool isBrushSizingDrag = false;
    float brushDragAnchorX = 0.0f;
    float brushDragAnchorY = 0.0f;
    bool showBrushBadge = false;
    bool cursorInCanvas = false;
    float cursorScreenX = 0.0f;
    float cursorScreenY = 0.0f;
    int cursorImgX = 0;
    int cursorImgY = 0;
    const FrameBuffer* effectiveSampleImage = nullptr;
    bool hasCloneSourceScreen = false;
    float cloneSourceScreenX = 0.0f;
    float cloneSourceScreenY = 0.0f;
    std::wstring galleryPosition;
    std::wstring toastText;
    bool shiftHeld = false;
    bool ctrlHeld = false;
    bool altHeld = false;
    std::vector<ModifierBadge> activeModifiers;
};

// Stateless Direct2D renderer for EditorWindow overlays and chrome:
// crop/split-tear canvas previews, Adobe circular brush cursor, status bar, resize grip, and toasts.
class EditorChromeRenderer {
public:
    explicit EditorChromeRenderer(D2DContext& d2d);

    void renderCanvasToolOverlays(
        ID2D1RenderTarget* rt,
        const FrameDocument& fd,
        const CanvasToolController& tools,
        float zoom) const;

    void renderBrushCursorOverlay(
        ID2D1RenderTarget* rt,
        const CanvasToolController& tools,
        const EditorChromeState& s) const;

    void renderStatusBar(
        ID2D1RenderTarget* rt,
        const CaptureDocument& doc,
        const CanvasToolController& tools,
        const EditorChromeState& s) const;

    void renderResizeGrip(ID2D1RenderTarget* rt, const EditorChromeState& s) const;
    void renderToast(ID2D1RenderTarget* rt, const EditorChromeState& s) const;

private:
    D2DContext& d2d_;
};

} // namespace fastsnip
