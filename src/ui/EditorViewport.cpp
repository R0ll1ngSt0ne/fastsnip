#include "ui/EditorViewport.h"

#include <algorithm>
#include <cmath>

namespace fastsnip {

bool EditorViewport::isViewportValid(D2D1_RECT_F viewport) noexcept {
    return (viewport.right - viewport.left) > kMinValidViewportExtent &&
           (viewport.bottom - viewport.top) > kMinValidViewportExtent;
}

EditorWindowSize EditorViewport::computeInitialWindowSize(const EditorWindowSizingInput& in) noexcept {
    const int workW = std::max(320, in.workW);
    const int workH = std::max(240, in.workH);
    const int ncW = std::max(0, in.nonClientW);
    const int ncH = std::max(0, in.nonClientH);
    const int extraW = ncW + static_cast<int>(std::ceil(std::max(0.0f, in.chromeW))) + 64;
    const int extraH = ncH + static_cast<int>(std::ceil(std::max(0.0f, in.chromeH))) + 64;
    const int maxW = std::max(320, workW - 44);
    const int maxH = std::max(240, workH - 44);
    const int minW = std::min(in.isReview ? 1120 : 1020, maxW);
    const int minH = std::min(in.isReview ? 680 : 620, maxH);
    return {
        std::clamp(std::max(1, in.imgW) + extraW, minW, maxW),
        std::clamp(std::max(1, in.imgH) + extraH, minH, maxH),
    };
}

Vec2 EditorViewport::screenToImage(float sx, float sy, D2D1_RECT_F viewport, int imgW, int imgH) const noexcept {
    const float cx = (viewport.left + viewport.right) * 0.5f + panX_;
    const float cy = (viewport.top + viewport.bottom) * 0.5f + panY_;
    const float w = static_cast<float>(std::max(1, imgW));
    const float h = static_cast<float>(std::max(1, imgH));
    return {
        (sx - (cx - w * zoom_ * 0.5f)) / zoom_,
        (sy - (cy - h * zoom_ * 0.5f)) / zoom_,
    };
}

Vec2 EditorViewport::imageToScreen(Vec2 img, D2D1_RECT_F viewport, int imgW, int imgH) const noexcept {
    const float cx = (viewport.left + viewport.right) * 0.5f + panX_;
    const float cy = (viewport.top + viewport.bottom) * 0.5f + panY_;
    const float w = static_cast<float>(std::max(1, imgW));
    const float h = static_cast<float>(std::max(1, imgH));
    return {
        (cx - w * zoom_ * 0.5f) + img.x * zoom_,
        (cy - h * zoom_ * 0.5f) + img.y * zoom_,
    };
}

void EditorViewport::zoomToFit(D2D1_RECT_F viewport, int imgW, int imgH) noexcept {
    autoFitOnResize_ = true;
    panX_ = 0.0f;
    panY_ = 0.0f;
    if (!isViewportValid(viewport) || imgW <= 0 || imgH <= 0) {
        // Guard against degenerate/minimized (0x0 / 20x20) viewports: default to 100% and keep
        // autoFitOnResize_ armed so the real restored WM_SIZE snaps cleanly to 100% or fit.
        zoom_ = 1.0f;
        return;
    }

    const float vpW = viewport.right - viewport.left;
    const float vpH = viewport.bottom - viewport.top;
    const float w = static_cast<float>(imgW);
    const float h = static_cast<float>(imgH);

    // If the screenshot fits comfortably inside the canvas (at least 8px breathing room per side),
    // always show crisp 1:1 100% pixels instead of slightly downscaling.
    constexpr float kFitAt100Pad = 16.0f;
    if (w <= vpW - kFitAt100Pad && h <= vpH - kFitAt100Pad) {
        zoom_ = 1.0f;
        return;
    }

    const float marginX = std::min(48.0f, vpW * 0.15f);
    const float marginY = std::min(48.0f, vpH * 0.15f);
    const float availW = std::max(1.0f, vpW - marginX);
    const float availH = std::max(1.0f, vpH - marginY);
    zoom_ = std::clamp(std::min(1.0f, std::min(availW / w, availH / h)), 0.1f, 1.0f);
}

void EditorViewport::onViewportResized(D2D1_RECT_F viewport, int imgW, int imgH) noexcept {
    if (!autoFitOnResize_ || !isViewportValid(viewport) || imgW <= 0 || imgH <= 0) return;
    zoomToFit(viewport, imgW, imgH);
}

void EditorViewport::reset100() noexcept {
    autoFitOnResize_ = false;
    zoom_ = 1.0f;
    panX_ = 0.0f;
    panY_ = 0.0f;
}

void EditorViewport::setZoomCentered(
    float newZoom,
    float anchorScreenX,
    float anchorScreenY,
    D2D1_RECT_F viewport,
    int imgW,
    int imgH) noexcept {
    autoFitOnResize_ = false;
    newZoom = std::clamp(newZoom, 0.1f, 32.0f);
    const Vec2 beforeImg = screenToImage(anchorScreenX, anchorScreenY, viewport, imgW, imgH);
    zoom_ = newZoom;
    const Vec2 afterScreen = imageToScreen(beforeImg, viewport, imgW, imgH);
    panX_ += (anchorScreenX - afterScreen.x);
    panY_ += (anchorScreenY - afterScreen.y);
}

void EditorViewport::compensateCanvasExpansion(int padLeft, int padTop, int padRight, int padBottom) noexcept {
    panX_ -= static_cast<float>(padLeft - padRight) * zoom_ * 0.5f;
    panY_ -= static_cast<float>(padTop - padBottom) * zoom_ * 0.5f;
}

void EditorViewport::beginPan(float mouseX, float mouseY, bool fromSpaceKey) noexcept {
    autoFitOnResize_ = false;
    isPanning_ = true;
    if (fromSpaceKey) pannedWhileSpaceDown_ = true;
    panStartMouseX_ = mouseX;
    panStartMouseY_ = mouseY;
    panStartX_ = panX_;
    panStartY_ = panY_;
}

void EditorViewport::updatePan(float mouseX, float mouseY) noexcept {
    if (!isPanning_) return;
    panX_ = panStartX_ + (mouseX - panStartMouseX_);
    panY_ = panStartY_ + (mouseY - panStartMouseY_);
}

bool EditorViewport::endPan() noexcept {
    if (!isPanning_) return false;
    isPanning_ = false;
    return true;
}

void EditorViewport::setSpaceDown() noexcept {
    if (!spaceDown_) {
        spaceDown_ = true;
        pannedWhileSpaceDown_ = false;
    }
}

bool EditorViewport::releaseSpace() noexcept {
    const bool tappedWithoutPan = spaceDown_ && !pannedWhileSpaceDown_;
    spaceDown_ = false;
    pannedWhileSpaceDown_ = false;
    return tappedWithoutPan;
}

void EditorViewport::resetTransient() noexcept {
    isPanning_ = false;
    spaceDown_ = false;
    pannedWhileSpaceDown_ = false;
}

} // namespace fastsnip
