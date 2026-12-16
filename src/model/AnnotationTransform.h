#pragma once

#include "model/Annotation.h"
#include "model/FrameDocument.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace fastsnip {

// 2D affine mapping from a source rectangle (origCenter, origWidth, origHeight, angle=0)
// to a destination oriented box (dstCenter, dstWidth, dstHeight, deltaAngleDeg).
struct FreeTransformMapping {
    Vec2 origCenter{};
    float origWidth = 1.0f;
    float origHeight = 1.0f;
    Vec2 dstCenter{};
    float dstWidth = 1.0f;
    float dstHeight = 1.0f;
    float deltaAngleDeg = 0.0f;

    Vec2 mapPoint(Vec2 p) const noexcept;
    float uniformScale() const noexcept;
    bool isIdentity() const noexcept;
};

enum class RegionOverlapKind {
    Outside,
    FullyContained,
    PartialOverlap,
};

struct RegionOverlapReport {
    std::vector<uint64_t> fullyContainedIds;
    std::vector<uint64_t> partialOverlapIds;

    bool hasFullyContained() const noexcept { return !fullyContainedIds.empty(); }
    bool hasPartialOverlap() const noexcept { return !partialOverlapIds.empty(); }
};

// Classifies how a visible annotation relates to a Free Transform selection rectangle.
// When wholeImageMode is true, every eligible annotation is classified as FullyContained.
RegionOverlapKind classifyAnnotationRegionOverlap(
    const Annotation& ann,
    const PixelRect& region,
    bool wholeImageMode = false) noexcept;

// Analyzes all visible annotations in a FrameDocument against a Free Transform region.
RegionOverlapReport analyzeRegionOverlap(
    const FrameDocument& doc,
    const PixelRect& region,
    bool wholeImageMode = false,
    std::optional<uint64_t> ignoreAnnId = std::nullopt);

// Produces a live transformed copy of an annotation under an arbitrary 2D FreeTransformMapping,
// preserving 100% vector editability and dynamic circular eraser masks.
Annotation applyFreeTransformToAnnotation(
    const Annotation& orig,
    const FreeTransformMapping& map);

} // namespace fastsnip
