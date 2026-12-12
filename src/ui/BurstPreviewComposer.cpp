#include "ui/BurstPreviewComposer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fastsnip {

namespace {

inline int rgbManhattan(const uint8_t* a, const uint8_t* b) noexcept {
    return std::abs(static_cast<int>(a[0]) - static_cast<int>(b[0])) +
           std::abs(static_cast<int>(a[1]) - static_cast<int>(b[1])) +
           std::abs(static_cast<int>(a[2]) - static_cast<int>(b[2]));
}

inline const uint8_t* samplePixel(const FrameBuffer& fb, int sx, int sy) noexcept {
    return fb.pixels.data() + static_cast<size_t>(sy) * fb.stride + static_cast<size_t>(sx) * 4;
}

inline void writePremulBgra(uint8_t* dst, uint8_t r, uint8_t g, uint8_t b, uint8_t a) noexcept {
    dst[0] = static_cast<uint8_t>((static_cast<uint32_t>(b) * a + 127u) / 255u);
    dst[1] = static_cast<uint8_t>((static_cast<uint32_t>(g) * a + 127u) / 255u);
    dst[2] = static_cast<uint8_t>((static_cast<uint32_t>(r) * a + 127u) / 255u);
    dst[3] = a;
}

enum EdgeTag : uint8_t {
    kTagNone = 0,
    kTagStart = 1,
    kTagEnd = 2,
    kTagShared = 3,
};

} // namespace

BurstOutlineOverlay BurstPreviewComposer::buildStartEndOutlineOverlay(
    const FrameBuffer& startFrame,
    const FrameBuffer& endFrame,
    int diffThreshold,
    int64_t maxFullResPixels) {
    BurstOutlineOverlay out;
    if (!startFrame.isValid() || !endFrame.isValid()) return out;
    if (startFrame.width != endFrame.width || startFrame.height != endFrame.height) return out;

    const int srcW = startFrame.width;
    const int srcH = startFrame.height;
    const int64_t totalSrcPixels = static_cast<int64_t>(srcW) * static_cast<int64_t>(srcH);
    const int scale = (totalSrcPixels > maxFullResPixels && srcW >= 4 && srcH >= 4) ? 2 : 1;
    const int gw = std::max(1, (srcW + scale - 1) / scale);
    const int gh = std::max(1, (srcH + scale - 1) / scale);
    out.scale = scale;

    std::vector<uint8_t> changed(static_cast<size_t>(gw) * static_cast<size_t>(gh), 0);
    size_t rawChanged = 0;

    for (int y = 0; y < gh; ++y) {
        const int sy = std::min(y * scale, srcH - 1);
        const uint8_t* rowA = startFrame.pixels.data() + static_cast<size_t>(sy) * startFrame.stride;
        const uint8_t* rowB = endFrame.pixels.data() + static_cast<size_t>(sy) * endFrame.stride;
        uint8_t* maskRow = changed.data() + static_cast<size_t>(y) * gw;

        for (int x = 0; x < gw; ++x) {
            const int sx = std::min(x * scale, srcW - 1);
            const size_t off = static_cast<size_t>(sx) * 4;
            if (rgbManhattan(rowA + off, rowB + off) >= diffThreshold) {
                maskRow[x] = 1;
                ++rawChanged;
            }
        }
    }

    if (rawChanged == 0) return out;

    std::vector<uint8_t> edgeTag(static_cast<size_t>(gw) * static_cast<size_t>(gh), kTagNone);
    int minX = gw;
    int minY = gh;
    int maxX = -1;
    int maxY = -1;
    size_t cleanedChanged = 0;

    for (int y = 0; y < gh; ++y) {
        const int sy = std::min(y * scale, srcH - 1);
        const size_t rowBase = static_cast<size_t>(y) * gw;

        for (int x = 0; x < gw; ++x) {
            if (!changed[rowBase + x]) continue;

            const int dx[4] = {-1, 1, 0, 0};
            const int dy[4] = {0, 0, -1, 1};
            int sameNeighbors = 0;
            bool touchesOutside = false;
            int jumpStart = 0;
            int jumpEnd = 0;

            const int sx = std::min(x * scale, srcW - 1);
            const uint8_t* pStart = samplePixel(startFrame, sx, sy);
            const uint8_t* pEnd = samplePixel(endFrame, sx, sy);

            for (int k = 0; k < 4; ++k) {
                const int nx = x + dx[k];
                const int ny = y + dy[k];
                if (nx < 0 || nx >= gw || ny < 0 || ny >= gh) continue;

                if (changed[static_cast<size_t>(ny) * gw + nx]) {
                    ++sameNeighbors;
                } else {
                    touchesOutside = true;
                    const int nsx = std::min(nx * scale, srcW - 1);
                    const int nsy = std::min(ny * scale, srcH - 1);
                    jumpStart += rgbManhattan(pStart, samplePixel(startFrame, nsx, nsy));
                    jumpEnd += rgbManhattan(pEnd, samplePixel(endFrame, nsx, nsy));
                }
            }

            // Drop isolated 1-pixel speckles (subpixel flicker / cursor dust)
            if (sameNeighbors == 0 && (gw > 1 || gh > 1)) {
                continue;
            }

            ++cleanedChanged;
            if (x < minX) minX = x;
            if (x > maxX) maxX = x;
            if (y < minY) minY = y;
            if (y > maxY) maxY = y;

            if (!touchesOutside) continue;

            constexpr int kTieMargin = 18;
            if (jumpStart > jumpEnd + kTieMargin) {
                edgeTag[rowBase + x] = kTagStart;
                ++out.startEdgePixels;
            } else if (jumpEnd > jumpStart + kTieMargin) {
                edgeTag[rowBase + x] = kTagEnd;
                ++out.endEdgePixels;
            } else {
                edgeTag[rowBase + x] = kTagShared;
            }
        }
    }

    if (cleanedChanged == 0) return out;

    out.changedPixels = cleanedChanged;
    const int bx = std::clamp(minX * scale, 0, srcW - 1);
    const int by = std::clamp(minY * scale, 0, srcH - 1);
    const int br = std::clamp((maxX + 1) * scale, bx + 1, srcW);
    const int bb = std::clamp((maxY + 1) * scale, by + 1, srcH);
    out.motionBounds = {bx, by, br - bx, bb - by};

    const double changedRatio =
        static_cast<double>(cleanedChanged) / static_cast<double>(static_cast<size_t>(gw) * static_cast<size_t>(gh));
    float alphaScale = 1.0f;
    if (changedRatio >= 0.85) {
        alphaScale = 0.35f;
    } else if (changedRatio > 0.55) {
        const float t = static_cast<float>((changedRatio - 0.55) / 0.30);
        alphaScale = 1.0f - t * 0.65f;
    }
    out.alphaScale = alphaScale;

    out.bitmap.allocate(gw, gh);
    std::fill(out.bitmap.pixels.begin(), out.bitmap.pixels.end(), static_cast<uint8_t>(0));

    const uint8_t edgeAlpha = static_cast<uint8_t>(std::clamp(std::lround(238.0f * alphaScale), 40L, 255L));
    const uint8_t innerAlpha = static_cast<uint8_t>(std::clamp(std::lround(118.0f * alphaScale), 20L, 255L));
    const uint8_t haloAlpha = static_cast<uint8_t>(std::clamp(std::lround(150.0f * alphaScale), 25L, 255L));

    // Render crisp 2-tone contours:
    //  - Exact boundary pixel: vivid Cyan (Start), Amber (End), or Ice White (Shared)
    //  - 1px inner neighbor (changed == 1): soft tinted inner accent so edges stay crisp at 1x scale
    //  - 1px outer neighbor (changed == 0): dark contrast halo so lines pop on bright OR dark scenes
    for (int y = 0; y < gh; ++y) {
        const size_t rowBase = static_cast<size_t>(y) * gw;
        uint8_t* dstRow = out.bitmap.pixels.data() + static_cast<size_t>(y) * out.bitmap.stride;

        for (int x = 0; x < gw; ++x) {
            const uint8_t tag = edgeTag[rowBase + x];
            uint8_t* px = dstRow + static_cast<size_t>(x) * 4;

            if (tag == kTagStart) {
                writePremulBgra(px, 34, 211, 238, edgeAlpha); // Cyan #22D3EE
                continue;
            }
            if (tag == kTagEnd) {
                writePremulBgra(px, 251, 146, 60, edgeAlpha); // Amber #FB923C
                continue;
            }
            if (tag == kTagShared) {
                writePremulBgra(px, 236, 248, 255, edgeAlpha); // Ice white #ECF8FF
                continue;
            }

            // Check 4-neighbors for adjacent contour pixel
            uint8_t adjTag = kTagNone;
            if (x > 0 && edgeTag[rowBase + x - 1] != kTagNone) adjTag = edgeTag[rowBase + x - 1];
            else if (x + 1 < gw && edgeTag[rowBase + x + 1] != kTagNone) adjTag = edgeTag[rowBase + x + 1];
            else if (y > 0 && edgeTag[rowBase - gw + x] != kTagNone) adjTag = edgeTag[rowBase - gw + x];
            else if (y + 1 < gh && edgeTag[rowBase + gw + x] != kTagNone) adjTag = edgeTag[rowBase + gw + x];

            if (adjTag == kTagNone) continue;

            if (changed[rowBase + x]) {
                // Soft inner reinforcement (for crisp ~2px readable line even at 1x scale)
                if (adjTag == kTagStart) {
                    writePremulBgra(px, 34, 211, 238, innerAlpha);
                } else if (adjTag == kTagEnd) {
                    writePremulBgra(px, 251, 146, 60, innerAlpha);
                } else {
                    writePremulBgra(px, 236, 248, 255, innerAlpha);
                }
            } else {
                // Crisp outer dark contrast halo
                writePremulBgra(px, 8, 12, 20, haloAlpha);
            }
        }
    }

    return out;
}

} // namespace fastsnip
