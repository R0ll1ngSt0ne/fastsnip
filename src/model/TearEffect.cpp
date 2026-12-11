#include "model/TearEffect.h"

#include <algorithm>
#include <cmath>

namespace fastsnip {

namespace {

struct XorShift32 {
    uint32_t state;
    explicit XorShift32(uint32_t seed) noexcept : state(seed == 0 ? 0x9E3779B9u : seed) {}

    uint32_t nextU32() noexcept {
        uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }

    // Returns float in [0.0f, 1.0f]
    float next01() noexcept {
        return static_cast<float>(nextU32() & 0x00FFFFFFu) / static_cast<float>(0x00FFFFFFu);
    }
};

void appendJaggedEdge(
    std::vector<Vec2>& out,
    Vec2 a,
    Vec2 b,
    Vec2 inwardNormal,
    float toothSize,
    float toothDepth,
    uint32_t edgeSeed) {
    const Vec2 dir = b - a;
    const float len = dir.length();
    if (len < 4.0f) return;

    const float clampedStep = std::clamp(toothSize, 5.0f, 48.0f);
    const float clampedDepth = std::clamp(toothDepth, 2.0f, std::min(36.0f, len * 0.25f));
    const int segments = std::max(3, static_cast<int>(std::round(len / (clampedStep * 0.5f))));

    XorShift32 rng(edgeSeed);
    const Vec2 unitDir{dir.x / len, dir.y / len};

    for (int i = 1; i < segments; ++i) {
        const float baseT = static_cast<float>(i) / static_cast<float>(segments);
        const float jitterT = (rng.next01() - 0.5f) * (0.42f / static_cast<float>(segments));
        const float t = std::clamp(baseT + jitterT, 0.01f, 0.99f);

        // Alternate outer peaks and inner valleys with organic depth randomness
        const bool isValley = (i % 2) == 1;
        const float depthFactor = isValley
                                      ? (0.55f + 0.45f * rng.next01())
                                      : (0.04f + 0.28f * rng.next01());
        const float inset = clampedDepth * depthFactor;

        Vec2 pt{
            a.x + unitDir.x * (t * len) + inwardNormal.x * inset,
            a.y + unitDir.y * (t * len) + inwardNormal.y * inset,
        };
        out.push_back(pt);
    }
}

void blendDarkShadowPixel(uint8_t* bgra, float alpha) noexcept {
    const float inv = 1.0f - alpha;
    bgra[0] = static_cast<uint8_t>(std::clamp(bgra[0] * inv, 0.0f, 255.0f));
    bgra[1] = static_cast<uint8_t>(std::clamp(bgra[1] * inv, 0.0f, 255.0f));
    bgra[2] = static_cast<uint8_t>(std::clamp(bgra[2] * inv, 0.0f, 255.0f));
}

} // namespace

std::vector<Vec2> buildTornBorderPolygon(float width, float height, const TearBorderConfig& cfg) {
    std::vector<Vec2> pts;
    if (width <= 1.0f || height <= 1.0f) return pts;

    const float padT = cfg.top ? std::min(cfg.toothDepth * 0.2f, height * 0.1f) : 0.0f;
    const float padB = cfg.bottom ? std::min(cfg.toothDepth * 0.2f, height * 0.1f) : 0.0f;
    const float padL = cfg.left ? std::min(cfg.toothDepth * 0.2f, width * 0.1f) : 0.0f;
    const float padR = cfg.right ? std::min(cfg.toothDepth * 0.2f, width * 0.1f) : 0.0f;

    const Vec2 tl{padL, padT};
    const Vec2 tr{width - padR, padT};
    const Vec2 br{width - padR, height - padB};
    const Vec2 bl{padL, height - padB};

    pts.reserve(128);
    pts.push_back(tl);
    if (cfg.top) {
        appendJaggedEdge(pts, tl, tr, {0.0f, 1.0f}, cfg.toothSize, cfg.toothDepth, cfg.seed ^ 0x1111u);
    }
    pts.push_back(tr);
    if (cfg.right) {
        appendJaggedEdge(pts, tr, br, {-1.0f, 0.0f}, cfg.toothSize, cfg.toothDepth, cfg.seed ^ 0x2222u);
    }
    pts.push_back(br);
    if (cfg.bottom) {
        appendJaggedEdge(pts, br, bl, {0.0f, -1.0f}, cfg.toothSize, cfg.toothDepth, cfg.seed ^ 0x3333u);
    }
    pts.push_back(bl);
    if (cfg.left) {
        appendJaggedEdge(pts, bl, tl, {1.0f, 0.0f}, cfg.toothSize, cfg.toothDepth, cfg.seed ^ 0x4444u);
    }
    return pts;
}

std::vector<float> buildJaggedWave1D(int spanPx, float toothSize, float toothDepth, uint32_t seed) {
    std::vector<float> curve(static_cast<size_t>(std::max(0, spanPx)), 0.0f);
    if (spanPx <= 0) return curve;

    const float step = std::clamp(toothSize, 5.0f, 48.0f);
    const float depth = std::clamp(toothDepth, 2.0f, 36.0f);
    const int knots = std::max(3, static_cast<int>(std::round(static_cast<float>(spanPx) / (step * 0.5f))) + 1);

    XorShift32 rng(seed);
    std::vector<float> knotX(static_cast<size_t>(knots));
    std::vector<float> knotY(static_cast<size_t>(knots));
    for (int i = 0; i < knots; ++i) {
        const float baseX = static_cast<float>(i) * static_cast<float>(spanPx - 1) / static_cast<float>(knots - 1);
        const float jitter = (i == 0 || i == knots - 1)
                                 ? 0.0f
                                 : (rng.next01() - 0.5f) * step * 0.25f;
        knotX[static_cast<size_t>(i)] = std::clamp(baseX + jitter, 0.0f, static_cast<float>(spanPx - 1));
        const bool isPeak = (i % 2) == 1;
        knotY[static_cast<size_t>(i)] = isPeak
                                            ? depth * (0.58f + 0.42f * rng.next01())
                                            : depth * (0.04f + 0.28f * rng.next01());
    }
    // Enforce monotonic knotX
    for (int i = 1; i < knots; ++i) {
        if (knotX[static_cast<size_t>(i)] <= knotX[static_cast<size_t>(i - 1)]) {
            knotX[static_cast<size_t>(i)] = knotX[static_cast<size_t>(i - 1)] + 0.5f;
        }
    }

    int seg = 0;
    for (int p = 0; p < spanPx; ++p) {
        const float fp = static_cast<float>(p);
        while (seg + 1 < knots - 1 && knotX[static_cast<size_t>(seg + 1)] < fp) {
            ++seg;
        }
        const float x0 = knotX[static_cast<size_t>(seg)];
        const float x1 = knotX[static_cast<size_t>(seg + 1)];
        const float t = (x1 > x0) ? std::clamp((fp - x0) / (x1 - x0), 0.0f, 1.0f) : 0.0f;
        curve[static_cast<size_t>(p)] = knotY[static_cast<size_t>(seg)] * (1.0f - t) +
                                        knotY[static_cast<size_t>(seg + 1)] * t;
    }
    return curve;
}

FrameBuffer applySplitTearToBuffer(const FrameBuffer& src, const SplitTearCut& cut) {
    if (!src.isValid()) return src;

    const float lo = std::min(cut.startPos, cut.endPos);
    const float hi = std::max(cut.startPos, cut.endPos);
    const int gap = std::clamp(static_cast<int>(std::round(cut.gapPx)), 0, 24);
    const float depth = std::clamp(cut.toothDepth, 2.0f, 28.0f);

    if (cut.axis == TearAxis::Horizontal) {
        const int y0 = std::clamp(static_cast<int>(std::round(lo)), 8, src.height - 16);
        const int y1 = std::clamp(static_cast<int>(std::round(hi)), y0 + 4, src.height - 8);
        const int removed = y1 - y0;
        const int newH = src.height - removed + gap;
        if (newH < 16) return src;

        FrameBuffer dst;
        dst.allocate(src.width, newH);
        dst.clear(0, 0, 0, 0);
        dst.timestampUs = src.timestampUs;
        dst.virtualOrigin = {src.virtualOrigin.x, src.virtualOrigin.y, src.width, newH};

        const auto waveTop = buildJaggedWave1D(src.width, cut.toothSize, depth, cut.seed ^ 0xA1A1u);
        const auto waveBot = buildJaggedWave1D(src.width, cut.toothSize, depth, cut.seed ^ 0xB2B2u);

        for (int x = 0; x < src.width; ++x) {
            const float topEdge = static_cast<float>(y0) - waveTop[static_cast<size_t>(x)];
            const float botEdge = static_cast<float>(y0 + gap) + waveBot[static_cast<size_t>(x)];

            for (int y = 0; y < newH; ++y) {
                uint8_t* outPx = dst.pixels.data() + static_cast<size_t>(y) * dst.stride + static_cast<size_t>(x) * 4;
                const float fy = static_cast<float>(y);

                if (fy <= topEdge + 0.5f) {
                    const float cov = std::clamp(topEdge + 0.5f - fy, 0.0f, 1.0f);
                    const int srcY = std::clamp(y, 0, src.height - 1);
                    const uint8_t* inPx = src.pixels.data() + static_cast<size_t>(srcY) * src.stride + static_cast<size_t>(x) * 4;
                    outPx[0] = inPx[0];
                    outPx[1] = inPx[1];
                    outPx[2] = inPx[2];
                    outPx[3] = static_cast<uint8_t>(std::round(static_cast<float>(inPx[3]) * cov));
                    // Subtle crisp white-paper torn highlight along last 1.5px
                    if (topEdge - fy < 1.5f && topEdge - fy >= 0.0f) {
                        outPx[0] = static_cast<uint8_t>(std::min(255, outPx[0] + 24));
                        outPx[1] = static_cast<uint8_t>(std::min(255, outPx[1] + 24));
                        outPx[2] = static_cast<uint8_t>(std::min(255, outPx[2] + 24));
                    }
                } else if (fy >= botEdge - 0.5f) {
                    const float cov = std::clamp(fy - (botEdge - 0.5f), 0.0f, 1.0f);
                    const int srcY = std::clamp(y + removed - gap, 0, src.height - 1);
                    const uint8_t* inPx = src.pixels.data() + static_cast<size_t>(srcY) * src.stride + static_cast<size_t>(x) * 4;
                    outPx[0] = inPx[0];
                    outPx[1] = inPx[1];
                    outPx[2] = inPx[2];
                    outPx[3] = static_cast<uint8_t>(std::round(static_cast<float>(inPx[3]) * cov));
                    // Subtle depth shadow just below the torn edge
                    const float belowDist = fy - botEdge;
                    if (belowDist >= 0.0f && belowDist < 4.0f) {
                        blendDarkShadowPixel(outPx, 0.28f * (1.0f - belowDist / 4.0f));
                    }
                }
            }
        }
        return dst;
    }

    // Vertical split tear
    const int x0 = std::clamp(static_cast<int>(std::round(lo)), 8, src.width - 16);
    const int x1 = std::clamp(static_cast<int>(std::round(hi)), x0 + 4, src.width - 8);
    const int removed = x1 - x0;
    const int newW = src.width - removed + gap;
    if (newW < 16) return src;

    FrameBuffer dst;
    dst.allocate(newW, src.height);
    dst.clear(0, 0, 0, 0);
    dst.timestampUs = src.timestampUs;
    dst.virtualOrigin = {src.virtualOrigin.x, src.virtualOrigin.y, newW, src.height};

    const auto waveLeft = buildJaggedWave1D(src.height, cut.toothSize, depth, cut.seed ^ 0xC3C3u);
    const auto waveRight = buildJaggedWave1D(src.height, cut.toothSize, depth, cut.seed ^ 0xD4D4u);

    for (int y = 0; y < src.height; ++y) {
        const float leftEdge = static_cast<float>(x0) - waveLeft[static_cast<size_t>(y)];
        const float rightEdge = static_cast<float>(x0 + gap) + waveRight[static_cast<size_t>(y)];

        for (int x = 0; x < newW; ++x) {
            uint8_t* outPx = dst.pixels.data() + static_cast<size_t>(y) * dst.stride + static_cast<size_t>(x) * 4;
            const float fx = static_cast<float>(x);

            if (fx <= leftEdge + 0.5f) {
                const float cov = std::clamp(leftEdge + 0.5f - fx, 0.0f, 1.0f);
                const int srcX = std::clamp(x, 0, src.width - 1);
                const uint8_t* inPx = src.pixels.data() + static_cast<size_t>(y) * src.stride + static_cast<size_t>(srcX) * 4;
                outPx[0] = inPx[0];
                outPx[1] = inPx[1];
                outPx[2] = inPx[2];
                outPx[3] = static_cast<uint8_t>(std::round(static_cast<float>(inPx[3]) * cov));
                if (leftEdge - fx < 1.5f && leftEdge - fx >= 0.0f) {
                    outPx[0] = static_cast<uint8_t>(std::min(255, outPx[0] + 24));
                    outPx[1] = static_cast<uint8_t>(std::min(255, outPx[1] + 24));
                    outPx[2] = static_cast<uint8_t>(std::min(255, outPx[2] + 24));
                }
            } else if (fx >= rightEdge - 0.5f) {
                const float cov = std::clamp(fx - (rightEdge - 0.5f), 0.0f, 1.0f);
                const int srcX = std::clamp(x + removed - gap, 0, src.width - 1);
                const uint8_t* inPx = src.pixels.data() + static_cast<size_t>(y) * src.stride + static_cast<size_t>(srcX) * 4;
                outPx[0] = inPx[0];
                outPx[1] = inPx[1];
                outPx[2] = inPx[2];
                outPx[3] = static_cast<uint8_t>(std::round(static_cast<float>(inPx[3]) * cov));
                const float rightDist = fx - rightEdge;
                if (rightDist >= 0.0f && rightDist < 4.0f) {
                    blendDarkShadowPixel(outPx, 0.28f * (1.0f - rightDist / 4.0f));
                }
            }
        }
    }
    return dst;
}

} // namespace fastsnip
