#include "model/ImageTransform.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>
#include <vector>

namespace fastsnip {

namespace {

constexpr int kMaxTransformDim = 16384;

int normalizeQuarterTurns(int q) noexcept {
    int r = q % 4;
    if (r < 0) r += 4;
    return r;
}

// Mitchell-Netravali (B=1/3, C=1/3) cubic kernel: crisp without excessive ringing,
// ideal for both screenshots/UI text and photography.
float mitchellWeight(float x) noexcept {
    const float ax = std::abs(x);
    if (ax >= 2.0f) return 0.0f;
    constexpr float B = 1.0f / 3.0f;
    constexpr float C = 1.0f / 3.0f;
    if (ax < 1.0f) {
        return ((12.0f - 9.0f * B - 6.0f * C) * ax * ax * ax +
                (-18.0f + 12.0f * B + 6.0f * C) * ax * ax +
                (6.0f - 2.0f * B)) /
               6.0f;
    }
    return ((-B - 6.0f * C) * ax * ax * ax +
            (6.0f * B + 30.0f * C) * ax * ax +
            (-12.0f * B - 48.0f * C) * ax +
            (8.0f * B + 24.0f * C)) /
           6.0f;
}

struct Tap {
    int index = 0;
    float weight = 0.0f;
};

std::vector<std::vector<Tap>> buildResampleTable(int srcLen, int dstLen) {
    std::vector<std::vector<Tap>> table(static_cast<size_t>(dstLen));
    const float scale = static_cast<float>(dstLen) / static_cast<float>(srcLen);
    const float filterScale = (scale < 1.0f) ? scale : 1.0f;
    const float support = 2.0f / filterScale;

    for (int dst = 0; dst < dstLen; ++dst) {
        const float center = (static_cast<float>(dst) + 0.5f) / scale - 0.5f;
        const int left = std::max(0, static_cast<int>(std::floor(center - support)));
        const int right = std::min(srcLen - 1, static_cast<int>(std::ceil(center + support)));

        auto& taps = table[static_cast<size_t>(dst)];
        taps.reserve(static_cast<size_t>(std::max(1, right - left + 1)));
        float sum = 0.0f;
        for (int s = left; s <= right; ++s) {
            const float w = mitchellWeight((static_cast<float>(s) - center) * filterScale);
            if (std::abs(w) > 1e-6f) {
                taps.push_back({s, w});
                sum += w;
            }
        }
        if (taps.empty() || std::abs(sum) < 1e-6f) {
            taps.clear();
            taps.push_back({std::clamp(static_cast<int>(std::round(center)), 0, srcLen - 1), 1.0f});
        } else {
            const float inv = 1.0f / sum;
            for (auto& t : taps) t.weight *= inv;
        }
    }
    return table;
}

FrameBuffer resampleStraightBgra(const FrameBuffer& src, int dstW, int dstH) {
    FrameBuffer out;
    if (!src.isValid() || dstW <= 0 || dstH <= 0) return out;
    if (src.width == dstW && src.height == dstH) return src;

    const auto xTable = buildResampleTable(src.width, dstW);
    const auto yTable = buildResampleTable(src.height, dstH);

    // Pass 1: Horizontal filter in floating-point premultiplied space (prevents dark halos around alpha edges)
    std::vector<float> tmp(static_cast<size_t>(src.height) * static_cast<size_t>(dstW) * 4u, 0.0f);
    for (int y = 0; y < src.height; ++y) {
        const uint8_t* sRow = src.pixels.data() + static_cast<size_t>(y) * src.stride;
        float* tRow = tmp.data() + static_cast<size_t>(y) * static_cast<size_t>(dstW) * 4u;
        for (int dx = 0; dx < dstW; ++dx) {
            float b = 0.0f, g = 0.0f, r = 0.0f, a = 0.0f;
            for (const auto& tap : xTable[static_cast<size_t>(dx)]) {
                const uint8_t* p = sRow + static_cast<size_t>(tap.index) * 4u;
                const float af = static_cast<float>(p[3]) * (1.0f / 255.0f);
                const float wa = tap.weight * af;
                b += static_cast<float>(p[0]) * wa;
                g += static_cast<float>(p[1]) * wa;
                r += static_cast<float>(p[2]) * wa;
                a += static_cast<float>(p[3]) * tap.weight;
            }
            float* dp = tRow + static_cast<size_t>(dx) * 4u;
            dp[0] = b;
            dp[1] = g;
            dp[2] = r;
            dp[3] = a;
        }
    }

    // Pass 2: Vertical filter + unpremultiply back to straight BGRA8
    out.allocate(dstW, dstH);
    out.timestampUs = src.timestampUs;
    out.virtualOrigin = {src.virtualOrigin.x, src.virtualOrigin.y, dstW, dstH};

    for (int dy = 0; dy < dstH; ++dy) {
        uint8_t* dRow = out.pixels.data() + static_cast<size_t>(dy) * out.stride;
        const auto& yTaps = yTable[static_cast<size_t>(dy)];
        for (int dx = 0; dx < dstW; ++dx) {
            float b = 0.0f, g = 0.0f, r = 0.0f, a = 0.0f;
            for (const auto& tap : yTaps) {
                const float* tp = tmp.data() + (static_cast<size_t>(tap.index) * static_cast<size_t>(dstW) + static_cast<size_t>(dx)) * 4u;
                b += tp[0] * tap.weight;
                g += tp[1] * tap.weight;
                r += tp[2] * tap.weight;
                a += tp[3] * tap.weight;
            }
            uint8_t* dp = dRow + static_cast<size_t>(dx) * 4u;
            const float ca = std::clamp(a, 0.0f, 255.0f);
            const uint8_t aByte = static_cast<uint8_t>(std::round(ca));
            if (aByte == 0) {
                dp[0] = dp[1] = dp[2] = dp[3] = 0;
            } else {
                const float invAlpha = 255.0f / std::max(1.0f, ca);
                dp[0] = static_cast<uint8_t>(std::clamp(std::round(b * invAlpha), 0.0f, 255.0f));
                dp[1] = static_cast<uint8_t>(std::clamp(std::round(g * invAlpha), 0.0f, 255.0f));
                dp[2] = static_cast<uint8_t>(std::clamp(std::round(r * invAlpha), 0.0f, 255.0f));
                dp[3] = aByte;
            }
        }
    }
    return out;
}

} // namespace

bool ImageTransform::isIdentity() const noexcept {
    const int r = normalizeQuarterTurns(rotationQuarterTurns);
    if (r == 0 && !flipH && !flipV && targetWidth <= 0 && targetHeight <= 0) return true;
    if (r == 2 && flipH && flipV && targetWidth <= 0 && targetHeight <= 0) return true;
    return false;
}

bool ImageTransform::hasResize(int rawW, int rawH) const noexcept {
    if (targetWidth <= 0 || targetHeight <= 0) return false;
    const auto [rw, rh] = rotatedSize(rawW, rawH);
    return targetWidth != rw || targetHeight != rh;
}

void ImageTransform::canonicalize(int rawW, int rawH) noexcept {
    rotationQuarterTurns = normalizeQuarterTurns(rotationQuarterTurns);
    // Flip H + Flip V equals a 180-degree rotation
    if (flipH && flipV) {
        rotationQuarterTurns = (rotationQuarterTurns + 2) % 4;
        flipH = false;
        flipV = false;
    }
    if (targetWidth > 0 && targetHeight > 0) {
        targetWidth = std::clamp(targetWidth, 1, kMaxTransformDim);
        targetHeight = std::clamp(targetHeight, 1, kMaxTransformDim);
        if (rawW > 0 && rawH > 0) {
            const auto [rw, rh] = rotatedSize(rawW, rawH);
            if (targetWidth == rw && targetHeight == rh) {
                targetWidth = 0;
                targetHeight = 0;
            }
        }
    } else {
        targetWidth = 0;
        targetHeight = 0;
    }
}

std::pair<int, int> ImageTransform::rotatedSize(int rawW, int rawH) const noexcept {
    const int w = std::max(1, rawW);
    const int h = std::max(1, rawH);
    const int r = normalizeQuarterTurns(rotationQuarterTurns);
    return (r == 1 || r == 3) ? std::make_pair(h, w) : std::make_pair(w, h);
}

std::pair<int, int> ImageTransform::effectiveSize(int rawW, int rawH) const noexcept {
    if (targetWidth > 0 && targetHeight > 0) {
        return {std::clamp(targetWidth, 1, kMaxTransformDim), std::clamp(targetHeight, 1, kMaxTransformDim)};
    }
    return rotatedSize(rawW, rawH);
}

void ImageTransform::composeRotateCW(int rawW, int rawH) noexcept {
    // R90 * Fh = Fv * R90 and R90 * Fv = Fh * R90
    rotationQuarterTurns = (normalizeQuarterTurns(rotationQuarterTurns) + 1) % 4;
    std::swap(flipH, flipV);
    if (targetWidth > 0 && targetHeight > 0) {
        std::swap(targetWidth, targetHeight);
    }
    canonicalize(rawW, rawH);
}

void ImageTransform::composeRotateCCW(int rawW, int rawH) noexcept {
    // R270 * Fh = Fv * R270 and R270 * Fv = Fh * R270
    rotationQuarterTurns = (normalizeQuarterTurns(rotationQuarterTurns) + 3) % 4;
    std::swap(flipH, flipV);
    if (targetWidth > 0 && targetHeight > 0) {
        std::swap(targetWidth, targetHeight);
    }
    canonicalize(rawW, rawH);
}

void ImageTransform::composeRotate180(int rawW, int rawH) noexcept {
    rotationQuarterTurns = (normalizeQuarterTurns(rotationQuarterTurns) + 2) % 4;
    canonicalize(rawW, rawH);
}

void ImageTransform::composeFlipH(int rawW, int rawH) noexcept {
    flipH = !flipH;
    canonicalize(rawW, rawH);
}

void ImageTransform::composeFlipV(int rawW, int rawH) noexcept {
    flipV = !flipV;
    canonicalize(rawW, rawH);
}

void ImageTransform::setResize(int newW, int newH, bool keepAspect, int rawW, int rawH) noexcept {
    targetWidth = std::clamp(newW, 1, kMaxTransformDim);
    targetHeight = std::clamp(newH, 1, kMaxTransformDim);
    lockAspect = keepAspect;
    canonicalize(rawW, rawH);
}

void ImageTransform::reset() noexcept {
    rotationQuarterTurns = 0;
    flipH = false;
    flipV = false;
    targetWidth = 0;
    targetHeight = 0;
    lockAspect = true;
}

Vec2 ImageTransform::rawToDisplay(Vec2 rawPt, int rawW, int rawH) const noexcept {
    const float fw = static_cast<float>(std::max(1, rawW));
    const float fh = static_cast<float>(std::max(1, rawH));
    const int r = normalizeQuarterTurns(rotationQuarterTurns);

    float x = rawPt.x;
    float y = rawPt.y;
    float rotW = fw;
    float rotH = fh;
    switch (r) {
        case 1: // 90 deg CW
            x = fh - rawPt.y;
            y = rawPt.x;
            rotW = fh;
            rotH = fw;
            break;
        case 2: // 180 deg
            x = fw - rawPt.x;
            y = fh - rawPt.y;
            break;
        case 3: // 270 deg CW (90 CCW)
            x = rawPt.y;
            y = fw - rawPt.x;
            rotW = fh;
            rotH = fw;
            break;
        default:
            break;
    }

    if (flipH) x = rotW - x;
    if (flipV) y = rotH - y;

    const auto [ew, eh] = effectiveSize(rawW, rawH);
    const float sx = static_cast<float>(ew) / rotW;
    const float sy = static_cast<float>(eh) / rotH;
    return {x * sx, y * sy};
}

Vec2 ImageTransform::displayToRaw(Vec2 displayPt, int rawW, int rawH) const noexcept {
    const float fw = static_cast<float>(std::max(1, rawW));
    const float fh = static_cast<float>(std::max(1, rawH));
    const int r = normalizeQuarterTurns(rotationQuarterTurns);
    const auto [rwInt, rhInt] = rotatedSize(rawW, rawH);
    const auto [ewInt, ehInt] = effectiveSize(rawW, rawH);
    const float rotW = static_cast<float>(rwInt);
    const float rotH = static_cast<float>(rhInt);

    float x = displayPt.x * (rotW / static_cast<float>(std::max(1, ewInt)));
    float y = displayPt.y * (rotH / static_cast<float>(std::max(1, ehInt)));

    if (flipH) x = rotW - x;
    if (flipV) y = rotH - y;

    switch (r) {
        case 1: return {y, fh - x};
        case 2: return {fw - x, fh - y};
        case 3: return {fw - y, x};
        default: return {x, y};
    }
}

Vec2 ImageTransform::mapDisplayPoint(
    Vec2 pt,
    const ImageTransform& from,
    const ImageTransform& to,
    int rawW,
    int rawH) noexcept {
    return to.rawToDisplay(from.displayToRaw(pt, rawW, rawH), rawW, rawH);
}

float ImageTransform::scalarScaleBetween(
    const ImageTransform& from,
    const ImageTransform& to,
    int rawW,
    int rawH) noexcept {
    const auto [fw, fh] = from.effectiveSize(rawW, rawH);
    const auto [tw, th] = to.effectiveSize(rawW, rawH);
    const float areaRatio =
        (static_cast<float>(std::max(1, tw)) * static_cast<float>(std::max(1, th))) /
        (static_cast<float>(std::max(1, fw)) * static_cast<float>(std::max(1, fh)));
    return std::sqrt(std::max(1e-4f, areaRatio));
}

std::wstring ImageTransform::describe(int rawW, int rawH) const {
    if (isIdentity()) return L"None (Original)";
    std::wostringstream oss;
    bool first = true;
    auto sep = [&]() {
        if (!first) oss << L", ";
        first = false;
    };
    const int r = normalizeQuarterTurns(rotationQuarterTurns);
    if (r == 1) { sep(); oss << L"Rotated 90° CW"; }
    else if (r == 2) { sep(); oss << L"Rotated 180°"; }
    else if (r == 3) { sep(); oss << L"Rotated 90° CCW"; }
    if (flipH) { sep(); oss << L"Flipped Horizontal"; }
    if (flipV) { sep(); oss << L"Flipped Vertical"; }
    if (hasResize(rawW, rawH)) {
        const auto [ew, eh] = effectiveSize(rawW, rawH);
        sep();
        oss << L"Resized " << ew << L"×" << eh << L" px";
    }
    return oss.str();
}

FrameBuffer applyTransformToBuffer(const FrameBuffer& raw, const ImageTransform& xform) {
    if (!raw.isValid()) return {};
    if (xform.isIdentity()) return raw;

    ImageTransform norm = xform;
    norm.canonicalize(raw.width, raw.height);
    if (norm.isIdentity()) return raw;

    const int rawW = raw.width;
    const int rawH = raw.height;
    const int r = norm.rotationQuarterTurns;
    const auto [rotW, rotH] = norm.rotatedSize(rawW, rawH);

    // Step 1 & 2: Exact lossless pixel permutation (Rotate + Flip)
    FrameBuffer oriented;
    if (r == 0 && !norm.flipH && !norm.flipV) {
        oriented = raw;
    } else {
        oriented.allocate(rotW, rotH);
        oriented.timestampUs = raw.timestampUs;
        oriented.virtualOrigin = {raw.virtualOrigin.x, raw.virtualOrigin.y, rotW, rotH};

        for (int sy = 0; sy < rawH; ++sy) {
            const uint8_t* srcRow = raw.pixels.data() + static_cast<size_t>(sy) * raw.stride;
            for (int sx = 0; sx < rawW; ++sx) {
                int dx = sx;
                int dy = sy;
                switch (r) {
                    case 1:
                        dx = rawH - 1 - sy;
                        dy = sx;
                        break;
                    case 2:
                        dx = rawW - 1 - sx;
                        dy = rawH - 1 - sy;
                        break;
                    case 3:
                        dx = sy;
                        dy = rawW - 1 - sx;
                        break;
                    default:
                        break;
                }
                if (norm.flipH) dx = rotW - 1 - dx;
                if (norm.flipV) dy = rotH - 1 - dy;

                uint8_t* dstPx = oriented.pixels.data() + static_cast<size_t>(dy) * oriented.stride + static_cast<size_t>(dx) * 4u;
                std::memcpy(dstPx, srcRow + static_cast<size_t>(sx) * 4u, 4u);
            }
        }
    }

    // Step 3: High-quality resampling only when targetWidth/targetHeight differs from oriented size
    const auto [effW, effH] = norm.effectiveSize(rawW, rawH);
    if (effW == oriented.width && effH == oriented.height) {
        return oriented;
    }
    return resampleStraightBgra(oriented, effW, effH);
}

} // namespace fastsnip
