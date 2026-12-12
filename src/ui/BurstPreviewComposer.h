#pragma once

#include "capture/CapturedFrame.h"

#include <cstddef>

namespace fastsnip {

enum class BurstPreviewMode {
    StartEndMerge = 0, // 50/50 Start+End blend + Cyan (Start) & Amber (End) motion outlines
    Alternate,         // Alternates full-opacity Start <-> End frames on a timer
    Single,            // Single frame view with manual scrubbing or full-burst playback
};

inline BurstPreviewMode nextBurstPreviewMode(BurstPreviewMode mode) noexcept {
    switch (mode) {
        case BurstPreviewMode::StartEndMerge: return BurstPreviewMode::Alternate;
        case BurstPreviewMode::Alternate: return BurstPreviewMode::Single;
        case BurstPreviewMode::Single: return BurstPreviewMode::StartEndMerge;
    }
    return BurstPreviewMode::StartEndMerge;
}

inline const wchar_t* burstPreviewModeLabel(BurstPreviewMode mode) noexcept {
    switch (mode) {
        case BurstPreviewMode::StartEndMerge: return L"Start+End";
        case BurstPreviewMode::Alternate: return L"Alternate";
        case BurstPreviewMode::Single: return L"Single";
    }
    return L"Start+End";
}

struct BurstOutlineOverlay {
    FrameBuffer bitmap; // Premultiplied BGRA8 transparent overlay (may be 1x or 1/2x scaled)
    int scale = 1;
    size_t changedPixels = 0;
    size_t startEdgePixels = 0;
    size_t endEdgePixels = 0;
    float alphaScale = 1.0f;
    PixelRect motionBounds{}; // Bounding box of changed pixels in full-frame coordinates

    bool hasMotion() const noexcept { return changedPixels > 0 && bitmap.isValid(); }
};

class BurstPreviewComposer {
public:
    static constexpr int kDefaultDiffThreshold = 48; // Manhattan RGB sum [0..765] (~16 per channel)
    static constexpr int64_t kDefaultMaxFullResPixels = 2100000;

    // Builds a fast transparent premultiplied-BGRA8 contour overlay highlighting where content moved
    // between startFrame (Cyan #22D3EE) and endFrame (Amber #FB923C), with a 1px dark contrast halo.
    static BurstOutlineOverlay buildStartEndOutlineOverlay(
        const FrameBuffer& startFrame,
        const FrameBuffer& endFrame,
        int diffThreshold = kDefaultDiffThreshold,
        int64_t maxFullResPixels = kDefaultMaxFullResPixels);
};

} // namespace fastsnip
