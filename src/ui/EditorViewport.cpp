#include "ui/EditorViewport.h"

#include <algorithm>

namespace fastsnip {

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
    const float availW = std::max(64.0f, (viewport.right - viewport.left) - 48.0f);
    const float availH = std::max(64.0f, (viewport.bottom - viewport.top) - 48.0f);
    const float w = static_cast<float>(std::max(1, imgW));
    const float h = static_cast<float>(std::max(1, imgH));
    zoom_ = std::clamp(std::min(1.0f, std::min(availW / w, availH / h)), 0.1f, 32.0f);
    panX_ = 0.0f;
    panY_ = 0.0f;
}

void EditorViewport::reset100() noexcept {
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
