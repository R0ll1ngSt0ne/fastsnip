#pragma once

#include "capture/CapturedFrame.h"
#include "model/Geometry.h"

#include <cstdint>
#include <vector>

namespace fastsnip {

struct TearBorderConfig {
    bool top = false;
    bool bottom = false;
    bool left = false;
    bool right = false;
    float toothSize = 14.0f;
    float toothDepth = 10.0f;
    uint32_t seed = 1337u;
    bool dropShadow = true;

    bool anyEnabled() const noexcept { return top || bottom || left || right; }

    bool operator==(const TearBorderConfig& o) const noexcept {
        return top == o.top && bottom == o.bottom && left == o.left && right == o.right &&
               toothSize == o.toothSize && toothDepth == o.toothDepth && seed == o.seed &&
               dropShadow == o.dropShadow;
    }
};

enum class TearAxis {
    Horizontal, // Removes a horizontal strip [startPos..endPos] and stitches top + bottom
    Vertical,   // Removes a vertical strip [startPos..endPos] and stitches left + right
};

struct SplitTearCut {
    TearAxis axis = TearAxis::Horizontal;
    float startPos = 0.0f;
    float endPos = 0.0f;
    float toothSize = 14.0f;
    float toothDepth = 8.0f;
    uint32_t seed = 4242u;
    float gapPx = 6.0f;
};

// Generates a closed clockwise polygon in image pixel coordinates [0..width] x [0..height]
// representing the visible region inside the torn-paper edges.
std::vector<Vec2> buildTornBorderPolygon(float width, float height, const TearBorderConfig& cfg);

// Computes a deterministic 1D jagged offset curve of length `spanPx` in [0, toothDepth].
std::vector<float> buildJaggedWave1D(int spanPx, float toothSize, float toothDepth, uint32_t seed);

// Cuts out the strip [cut.startPos, cut.endPos] along cut.axis and stitches the remaining
// two halves together with a jagged anti-aliased torn-paper seam and subtle seam shadow.
FrameBuffer applySplitTearToBuffer(const FrameBuffer& src, const SplitTearCut& cut);

} // namespace fastsnip
