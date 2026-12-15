#pragma once

#include "model/Geometry.h"

#include <d2d1.h>

namespace fastsnip {

struct EditorWindowSizingInput {
    int imgW = 0;
    int imgH = 0;
    int workW = 1920;
    int workH = 1040;
    int nonClientW = 16;
    int nonClientH = 39;
    float chromeW = 0.0f;
    float chromeH = 0.0f;
    bool isReview = false;
};

struct EditorWindowSize {
    int width = 1020;
    int height = 620;
};

// Encapsulates 2D editor camera state (zoom, pan, screen<->image transforms, and Space/Middle-mouse panning).
class EditorViewport {
public:
    static constexpr float kMinValidViewportExtent = 64.0f;

    static bool isViewportValid(D2D1_RECT_F viewport) noexcept;
    static EditorWindowSize computeInitialWindowSize(const EditorWindowSizingInput& input) noexcept;

    float zoom() const noexcept { return zoom_; }
    bool isPanning() const noexcept { return isPanning_; }
    bool isSpaceDown() const noexcept { return spaceDown_; }
    bool isAutoFitActive() const noexcept { return autoFitOnResize_; }

    Vec2 screenToImage(float sx, float sy, D2D1_RECT_F viewport, int imgW, int imgH) const noexcept;
    Vec2 imageToScreen(Vec2 img, D2D1_RECT_F viewport, int imgW, int imgH) const noexcept;

    void zoomToFit(D2D1_RECT_F viewport, int imgW, int imgH) noexcept;
    void onViewportResized(D2D1_RECT_F viewport, int imgW, int imgH) noexcept;
    void setAutoFitActive(bool active) noexcept { autoFitOnResize_ = active; }
    void reset100() noexcept;
    void setZoomCentered(float newZoom, float anchorScreenX, float anchorScreenY, D2D1_RECT_F viewport, int imgW, int imgH) noexcept;
    void compensateCanvasExpansion(int padLeft, int padTop, int padRight, int padBottom) noexcept;

    void beginPan(float mouseX, float mouseY, bool fromSpaceKey) noexcept;
    void updatePan(float mouseX, float mouseY) noexcept;
    bool endPan() noexcept;

    void setSpaceDown() noexcept;
    // Returns true if Space was tapped without panning (used to toggle burst flipbook playback).
    bool releaseSpace() noexcept;
    void resetTransient() noexcept;

private:
    float zoom_ = 1.0f;
    float panX_ = 0.0f;
    float panY_ = 0.0f;
    bool autoFitOnResize_ = false;
    bool isPanning_ = false;
    bool spaceDown_ = false;
    bool pannedWhileSpaceDown_ = false;
    float panStartMouseX_ = 0.0f;
    float panStartMouseY_ = 0.0f;
    float panStartX_ = 0.0f;
    float panStartY_ = 0.0f;
};

} // namespace fastsnip
