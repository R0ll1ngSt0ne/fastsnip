#pragma once

#include "capture/CapturedFrame.h"
#include "model/Geometry.h"

#include <cstdint>
#include <string>
#include <utility>

namespace fastsnip {

// Non-destructive display transform applied on top of a frame's untouched original lossless FrameBuffer.
// Canonical evaluation order from raw image space to display space:
//   1. Rotate clockwise by rotationQuarterTurns * 90 deg  -> (rotW, rotH)
//   2. Flip horizontally (flipH) and/or vertically (flipV) in (rotW, rotH)
//   3. Scale to (targetWidth, targetHeight) when both > 0, else keep (rotW, rotH)
struct ImageTransform {
    int rotationQuarterTurns = 0; // Normalized to [0..3] (0, 90, 180, 270 deg CW)
    bool flipH = false;
    bool flipV = false;
    int targetWidth = 0;  // 0 = natural post-rotation width
    int targetHeight = 0; // 0 = natural post-rotation height
    bool lockAspect = true;

    bool isIdentity() const noexcept;
    bool hasResize(int rawW, int rawH) const noexcept;
    void canonicalize(int rawW = 0, int rawH = 0) noexcept;

    // Post-rotation (pre-resize) dimensions
    std::pair<int, int> rotatedSize(int rawW, int rawH) const noexcept;
    // Final display dimensions after rotation + optional resize
    std::pair<int, int> effectiveSize(int rawW, int rawH) const noexcept;
    int effectiveWidth(int rawW, int rawH) const noexcept { return effectiveSize(rawW, rawH).first; }
    int effectiveHeight(int rawW, int rawH) const noexcept { return effectiveSize(rawW, rawH).second; }

    // Composable user operations (act in the current display frame!)
    void composeRotateCW(int rawW = 0, int rawH = 0) noexcept;
    void composeRotateCCW(int rawW = 0, int rawH = 0) noexcept;
    void composeRotate180(int rawW = 0, int rawH = 0) noexcept;
    void composeFlipH(int rawW = 0, int rawH = 0) noexcept;
    void composeFlipV(int rawW = 0, int rawH = 0) noexcept;
    void setResize(int newW, int newH, bool keepAspect, int rawW = 0, int rawH = 0) noexcept;
    void reset() noexcept;

    // Exact invertible point mapping between raw buffer space and display space
    Vec2 rawToDisplay(Vec2 rawPt, int rawW, int rawH) const noexcept;
    Vec2 displayToRaw(Vec2 displayPt, int rawW, int rawH) const noexcept;

    // Maps a display-space point from `from` transform space directly into `to` transform space.
    static Vec2 mapDisplayPoint(
        Vec2 pt,
        const ImageTransform& from,
        const ImageTransform& to,
        int rawW,
        int rawH) noexcept;

    // Area-preserving scalar scale factor between two transforms (1.0f for pure flip/rotate).
    static float scalarScaleBetween(
        const ImageTransform& from,
        const ImageTransform& to,
        int rawW,
        int rawH) noexcept;

    // Human-readable summary (e.g. "90° CW, Flip H, Resized 800×600") for Image Info & toasts.
    std::wstring describe(int rawW, int rawH) const;

    bool operator==(const ImageTransform& o) const noexcept {
        return rotationQuarterTurns == o.rotationQuarterTurns &&
               flipH == o.flipH &&
               flipV == o.flipV &&
               targetWidth == o.targetWidth &&
               targetHeight == o.targetHeight &&
               lockAspect == o.lockAspect;
    }
    bool operator!=(const ImageTransform& o) const noexcept { return !(*this == o); }
};

// Materializes a straight-alpha BGRA FrameBuffer by applying `xform` to untouched `raw` pixels.
// Pure 90/180/270 rotations & flips are exact lossless pixel permutations; resizing uses
// separable Catmull-Rom / area-weighted resampling with alpha-aware filtering (zero dark halos).
FrameBuffer applyTransformToBuffer(const FrameBuffer& raw, const ImageTransform& xform);

} // namespace fastsnip
