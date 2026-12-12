#include "ui/ImageRegionSelection.h"

#include <algorithm>
#include <cmath>

namespace fastsnip {

void ImageRegionSelection::clear() noexcept {
    hasSelection_ = false;
    rect_ = {};
    dragMode_ = RegionDragMode::None;
}

void ImageRegionSelection::selectAll(int imgW, int imgH) noexcept {
    dragMode_ = RegionDragMode::None;
    if (imgW <= 0 || imgH <= 0) {
        clear();
        return;
    }
    rect_ = {0, 0, imgW, imgH};
    hasSelection_ = true;
}

void ImageRegionSelection::setRect(PixelRect r, int imgW, int imgH) noexcept {
    dragMode_ = RegionDragMode::None;
    rect_ = r.clampedTo(imgW, imgH);
    hasSelection_ = (rect_.width >= 2 && rect_.height >= 2);
    if (!hasSelection_) rect_ = {};
}

void ImageRegionSelection::clampToBounds(int imgW, int imgH) noexcept {
    if (!hasSelection_) return;
    rect_ = rect_.clampedTo(imgW, imgH);
    if (rect_.width < 2 || rect_.height < 2) {
        clear();
    }
}

RegionDragMode ImageRegionSelection::hitTest(Vec2 imgPt, float zoom) const noexcept {
    if (!hasSelection()) return RegionDragMode::None;
    const float tol = 9.0f / std::max(0.25f, zoom);
    const float l = static_cast<float>(rect_.x);
    const float t = static_cast<float>(rect_.y);
    const float r = static_cast<float>(rect_.right());
    const float b = static_cast<float>(rect_.bottom());

    const bool nearL = std::abs(imgPt.x - l) <= tol;
    const bool nearR = std::abs(imgPt.x - r) <= tol;
    const bool nearT = std::abs(imgPt.y - t) <= tol;
    const bool nearB = std::abs(imgPt.y - b) <= tol;

    if (nearL && nearT) return RegionDragMode::ResizeTL;
    if (nearR && nearT) return RegionDragMode::ResizeTR;
    if (nearR && nearB) return RegionDragMode::ResizeBR;
    if (nearL && nearB) return RegionDragMode::ResizeBL;
    if (nearT && imgPt.x >= l - tol && imgPt.x <= r + tol) return RegionDragMode::ResizeT;
    if (nearB && imgPt.x >= l - tol && imgPt.x <= r + tol) return RegionDragMode::ResizeB;
    if (nearL && imgPt.y >= t - tol && imgPt.y <= b + tol) return RegionDragMode::ResizeL;
    if (nearR && imgPt.y >= t - tol && imgPt.y <= b + tol) return RegionDragMode::ResizeR;
    if (imgPt.x > l && imgPt.x < r && imgPt.y > t && imgPt.y < b) return RegionDragMode::Moving;
    return RegionDragMode::None;
}

bool ImageRegionSelection::beginEditExisting(Vec2 imgPt, float zoom) noexcept {
    const RegionDragMode hit = hitTest(imgPt, zoom);
    if (hit == RegionDragMode::None) return false;
    dragMode_ = hit;
    dragStartImg_ = imgPt;
    dragOrigRect_ = rect_;
    return true;
}

void ImageRegionSelection::beginCreate(Vec2 imgPt, int imgW, int imgH) noexcept {
    const int sx = std::clamp(static_cast<int>(std::round(imgPt.x)), 0, std::max(0, imgW));
    const int sy = std::clamp(static_cast<int>(std::round(imgPt.y)), 0, std::max(0, imgH));
    dragMode_ = RegionDragMode::Creating;
    dragStartImg_ = {static_cast<float>(sx), static_cast<float>(sy)};
    rect_ = {sx, sy, 0, 0};
    dragOrigRect_ = rect_;
    hasSelection_ = true;
}

bool ImageRegionSelection::updateDrag(Vec2 imgPt, int imgW, int imgH, bool shiftSquare) noexcept {
    if (dragMode_ == RegionDragMode::None || imgW <= 0 || imgH <= 0) return false;

    if (dragMode_ == RegionDragMode::Creating) {
        Vec2 endPt = shiftSquare ? constrainSquare(dragStartImg_, imgPt) : imgPt;
        rect_ = PixelRect::fromPoints(
                    static_cast<int>(std::round(dragStartImg_.x)),
                    static_cast<int>(std::round(dragStartImg_.y)),
                    static_cast<int>(std::round(endPt.x)),
                    static_cast<int>(std::round(endPt.y)))
                    .clampedTo(imgW, imgH);
        hasSelection_ = true;
        return true;
    }

    const int dx = static_cast<int>(std::round(imgPt.x - dragStartImg_.x));
    const int dy = static_cast<int>(std::round(imgPt.y - dragStartImg_.y));

    if (dragMode_ == RegionDragMode::Moving) {
        const int nx = std::clamp(dragOrigRect_.x + dx, 0, std::max(0, imgW - dragOrigRect_.width));
        const int ny = std::clamp(dragOrigRect_.y + dy, 0, std::max(0, imgH - dragOrigRect_.height));
        rect_ = {nx, ny, dragOrigRect_.width, dragOrigRect_.height};
        return true;
    }

    int l = dragOrigRect_.x;
    int t = dragOrigRect_.y;
    int r = dragOrigRect_.right();
    int b = dragOrigRect_.bottom();
    if (dragMode_ == RegionDragMode::ResizeL || dragMode_ == RegionDragMode::ResizeTL || dragMode_ == RegionDragMode::ResizeBL) l += dx;
    if (dragMode_ == RegionDragMode::ResizeR || dragMode_ == RegionDragMode::ResizeTR || dragMode_ == RegionDragMode::ResizeBR) r += dx;
    if (dragMode_ == RegionDragMode::ResizeT || dragMode_ == RegionDragMode::ResizeTL || dragMode_ == RegionDragMode::ResizeTR) t += dy;
    if (dragMode_ == RegionDragMode::ResizeB || dragMode_ == RegionDragMode::ResizeBL || dragMode_ == RegionDragMode::ResizeBR) b += dy;
    rect_ = PixelRect::fromPoints(l, t, r, b).clampedTo(imgW, imgH);
    return true;
}

void ImageRegionSelection::endDrag() noexcept {
    if (dragMode_ == RegionDragMode::None) return;
    dragMode_ = RegionDragMode::None;
    if (rect_.width < 3 || rect_.height < 3) {
        clear();
    }
}

} // namespace fastsnip
