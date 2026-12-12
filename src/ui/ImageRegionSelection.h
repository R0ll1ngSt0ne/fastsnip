#pragma once

#include "capture/CapturedFrame.h"
#include "model/Geometry.h"

namespace fastsnip {

enum class RegionDragMode {
    None = 0,
    Creating,
    Moving,
    ResizeTL,
    ResizeT,
    ResizeTR,
    ResizeR,
    ResizeBR,
    ResizeB,
    ResizeBL,
    ResizeL,
};

// Manages an interactive rectangular image region selection (marquee) in image-pixel coordinates:
// creation drag, interior move, 8-handle corner/edge resizing, Shift square-constrain, and clamping.
class ImageRegionSelection {
public:
    bool hasSelection() const noexcept { return hasSelection_ && !rect_.isEmpty(); }
    bool isDragging() const noexcept { return dragMode_ != RegionDragMode::None; }
    RegionDragMode activeDragMode() const noexcept { return dragMode_; }
    const PixelRect& rect() const noexcept { return rect_; }

    void clear() noexcept;
    void selectAll(int imgW, int imgH) noexcept;
    void setRect(PixelRect r, int imgW, int imgH) noexcept;
    void clampToBounds(int imgW, int imgH) noexcept;

    RegionDragMode hitTest(Vec2 imgPt, float zoom) const noexcept;

    // Begins resizing/moving if imgPt hits an existing selection handle/interior. Returns false if outside.
    bool beginEditExisting(Vec2 imgPt, float zoom) noexcept;

    // Begins dragging a brand-new marquee starting at imgPt.
    void beginCreate(Vec2 imgPt, int imgW, int imgH) noexcept;

    // Updates active drag (create, move, or resize). Returns true if selection changed.
    bool updateDrag(Vec2 imgPt, int imgW, int imgH, bool shiftSquare) noexcept;

    // Finishes active drag; clears tiny (< 3px) accidental clicks.
    void endDrag() noexcept;

private:
    bool hasSelection_ = false;
    PixelRect rect_{};
    RegionDragMode dragMode_ = RegionDragMode::None;
    Vec2 dragStartImg_{};
    PixelRect dragOrigRect_{};
};

} // namespace fastsnip
