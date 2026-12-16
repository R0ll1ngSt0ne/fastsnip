#include "model/AnnotationTransform.h"

#include <algorithm>
#include <cmath>

namespace fastsnip {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

float normalizeAngleDeg(float deg) noexcept {
    float a = std::fmod(deg, 360.0f);
    if (a > 180.0f) a -= 360.0f;
    if (a <= -180.0f) a += 360.0f;
    if (std::abs(a) < 0.005f) a = 0.0f;
    return a;
}

} // namespace

Vec2 FreeTransformMapping::mapPoint(Vec2 p) const noexcept {
    const float sx = dstWidth / std::max(1.0f, origWidth);
    const float sy = dstHeight / std::max(1.0f, origHeight);
    const float lx = (p.x - origCenter.x) * sx;
    const float ly = (p.y - origCenter.y) * sy;
    const float rad = deltaAngleDeg * kDegToRad;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    return {
        dstCenter.x + lx * c - ly * s,
        dstCenter.y + lx * s + ly * c,
    };
}

float FreeTransformMapping::uniformScale() const noexcept {
    const float sx = dstWidth / std::max(1.0f, origWidth);
    const float sy = dstHeight / std::max(1.0f, origHeight);
    return std::sqrt(std::max(1e-4f, sx * sy));
}

bool FreeTransformMapping::isIdentity() const noexcept {
    return std::abs(dstCenter.x - origCenter.x) < 1e-3f &&
           std::abs(dstCenter.y - origCenter.y) < 1e-3f &&
           std::abs(dstWidth - origWidth) < 1e-3f &&
           std::abs(dstHeight - origHeight) < 1e-3f &&
           std::abs(deltaAngleDeg) < 1e-3f;
}

RegionOverlapKind classifyAnnotationRegionOverlap(
    const Annotation& ann,
    const PixelRect& region,
    bool wholeImageMode) noexcept {
    if (!ann.visible || ann.kind == AnnotationKind::PixelErase) {
        return RegionOverlapKind::Outside;
    }
    if (wholeImageMode) {
        return RegionOverlapKind::FullyContained;
    }
    if (region.isEmpty()) {
        return RegionOverlapKind::Outside;
    }

    const RectF bb = ann.boundingBox();
    if (bb.isEmpty() && ann.kind != AnnotationKind::Text) {
        return RegionOverlapKind::Outside;
    }

    const RectF reg{
        static_cast<float>(region.x),
        static_cast<float>(region.y),
        static_cast<float>(region.right()),
        static_cast<float>(region.bottom()),
    };
    if (bb.right < reg.left || bb.left > reg.right || bb.bottom < reg.top || bb.top > reg.bottom) {
        return RegionOverlapKind::Outside;
    }

    // Small 2px containment slack so annotations drawn flush against the selection edge count cleanly as inside.
    const RectF contain = reg.expanded(2.0f);
    if (bb.left >= contain.left && bb.right <= contain.right &&
        bb.top >= contain.top && bb.bottom <= contain.bottom) {
        return RegionOverlapKind::FullyContained;
    }
    return RegionOverlapKind::PartialOverlap;
}

RegionOverlapReport analyzeRegionOverlap(
    const FrameDocument& doc,
    const PixelRect& region,
    bool wholeImageMode,
    std::optional<uint64_t> ignoreAnnId) {
    RegionOverlapReport report;
    for (const auto& ann : doc.annotations()) {
        if (ignoreAnnId.has_value() && ann.id == *ignoreAnnId) continue;
        const RegionOverlapKind kind = classifyAnnotationRegionOverlap(ann, region, wholeImageMode);
        if (kind == RegionOverlapKind::FullyContained) {
            report.fullyContainedIds.push_back(ann.id);
        } else if (kind == RegionOverlapKind::PartialOverlap) {
            report.partialOverlapIds.push_back(ann.id);
        }
    }
    return report;
}

Annotation applyFreeTransformToAnnotation(const Annotation& orig, const FreeTransformMapping& map) {
    Annotation out = orig;
    const float scale = map.uniformScale();

    auto mapMasks = [&]() {
        for (auto& ms : out.maskStrokes) {
            if (std::abs(scale - 1.0f) > 1e-4f) {
                ms.radius = std::clamp(ms.radius * scale, 1.5f, 512.0f);
            }
            for (auto& pt : ms.points) {
                pt = map.mapPoint(pt);
            }
        }
    };

    switch (orig.kind) {
        case AnnotationKind::Pen:
        case AnnotationKind::Highlighter: {
            for (auto& pt : out.points) {
                pt = map.mapPoint(pt);
            }
            out.start = map.mapPoint(orig.start);
            out.end = map.mapPoint(orig.end);
            out.strokeWidth = std::clamp(orig.strokeWidth * scale, 1.0f, 512.0f);
            mapMasks();
            break;
        }
        case AnnotationKind::Arrow:
        case AnnotationKind::Line: {
            out.start = map.mapPoint(orig.start);
            out.end = map.mapPoint(orig.end);
            out.strokeWidth = std::clamp(orig.strokeWidth * scale, 1.0f, 512.0f);
            mapMasks();
            break;
        }
        case AnnotationKind::StepBadge: {
            out.start = map.mapPoint(orig.start);
            out.end = map.mapPoint(orig.end);
            out.strokeWidth = std::clamp(orig.strokeWidth * scale, 1.0f, 512.0f);
            mapMasks();
            break;
        }
        case AnnotationKind::CloneStamp: {
            const Vec2 refDest = orig.points.empty() ? orig.start : orig.points[0];
            const Vec2 refSrc = refDest + orig.cloneSourceOffset;
            out.cloneSourceOffset = map.mapPoint(refSrc) - map.mapPoint(refDest);
            out.start = map.mapPoint(orig.start);
            out.end = map.mapPoint(orig.end);
            for (auto& pt : out.points) {
                pt = map.mapPoint(pt);
            }
            out.strokeWidth = std::clamp(orig.strokeWidth * scale, 1.0f, 512.0f);
            mapMasks();
            break;
        }
        case AnnotationKind::Rect:
        case AnnotationKind::Ellipse:
        case AnnotationKind::Pixelate: {
            const RectF r = RectF{orig.start.x, orig.start.y, orig.end.x, orig.end.y}.normalized();
            const Vec2 oldCenter{(r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f};
            const float oldHalfW = std::max(1.0f, r.width() * 0.5f);
            const float oldHalfH = std::max(1.0f, r.height() * 0.5f);
            const float oldRad = orig.transformAngleDeg * kDegToRad;
            const Vec2 ux{std::cos(oldRad), std::sin(oldRad)};
            const Vec2 uy{-std::sin(oldRad), std::cos(oldRad)};

            const Vec2 newCenter = map.mapPoint(oldCenter);
            const Vec2 newRight = map.mapPoint(oldCenter + ux * oldHalfW) - newCenter;
            const Vec2 newDown = map.mapPoint(oldCenter + uy * oldHalfH) - newCenter;
            const float newHalfW = std::max(1.0f, newRight.length());
            const float newHalfH = std::max(1.0f, newDown.length());

            out.start = {newCenter.x - newHalfW, newCenter.y - newHalfH};
            out.end = {newCenter.x + newHalfW, newCenter.y + newHalfH};
            out.transformAngleDeg = normalizeAngleDeg(std::atan2(newRight.y, newRight.x) * kRadToDeg);
            out.strokeWidth = std::clamp(orig.strokeWidth * scale, 1.0f, 512.0f);
            out.pixelateBlockSize = std::clamp(static_cast<int>(std::round(static_cast<float>(orig.pixelateBlockSize) * scale)), 2, 128);
            mapMasks();
            break;
        }
        case AnnotationKind::Text: {
            out.start = map.mapPoint(orig.start);
            out.end = map.mapPoint(orig.end);
            out.fontSize = std::clamp(orig.fontSize * scale, 8.0f, 256.0f);
            out.transformAngleDeg = normalizeAngleDeg(orig.transformAngleDeg + map.deltaAngleDeg);
            mapMasks();
            break;
        }
        case AnnotationKind::TransformedRegion: {
            const float oldRad = orig.transformAngleDeg * kDegToRad;
            const Vec2 ux{std::cos(oldRad), std::sin(oldRad)};
            const Vec2 uy{-std::sin(oldRad), std::cos(oldRad)};
            const Vec2 newCenter = map.mapPoint(orig.transformCenter);
            const Vec2 newRight = map.mapPoint(orig.transformCenter + ux * (orig.transformWidth * 0.5f)) - newCenter;
            const Vec2 newDown = map.mapPoint(orig.transformCenter + uy * (orig.transformHeight * 0.5f)) - newCenter;

            out.transformCenter = newCenter;
            out.transformWidth = std::max(2.0f, newRight.length() * 2.0f);
            out.transformHeight = std::max(2.0f, newDown.length() * 2.0f);
            out.transformAngleDeg = normalizeAngleDeg(std::atan2(newRight.y, newRight.x) * kRadToDeg);
            mapMasks();
            break;
        }
        case AnnotationKind::PixelErase:
            break;
    }
    return out;
}

} // namespace fastsnip
