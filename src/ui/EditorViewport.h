#pragma once

#include "model/Geometry.h"

#include <d2d1.h>

namespace fastsnip {

// Encapsulates 2D editor camera state (zoom, pan, screen<->image transforms, and Space/Middle-mouse panning).
class EditorViewport {
public:
    float zoom() const noexcept { return zoom_; }
    bool isPanning() const noexcept { return isPanning_; }
    bool isSpaceDown() const noexcept { return spaceDown_; }

    Vec2 screenToImage(float sx, float sy, D2D1_RECT_F viewport, int imgW, int imgH) const noexcept;
    Vec2 imageToScreen(Vec2 img, D2D1_RECT_F viewport, int imgW, int imgH) const noexcept;

    void zoomToFit(D2D1_RECT_F viewport, int imgW, int imgH) noexcept;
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
    bool isPanning_ = false;
    bool spaceDown_ = false;
    bool pannedWhileSpaceDown_ = false;
    float panStartMouseX_ = 0.0f;
    float panStartMouseY_ = 0.0f;
    float panStartX_ = 0.0f;
    float panStartY_ = 0.0f;
};

} // namespace fastsnip
