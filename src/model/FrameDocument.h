#pragma once

#include "capture/CapturedFrame.h"
#include "model/Annotation.h"
#include "model/ImageTransform.h"
#include "model/TearEffect.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace fastsnip {

struct FrameState {
    FrameBuffer image;
    std::vector<Annotation> annotations;
    TearBorderConfig tearBorder;
    ImageTransform transform;
    int nextStepNumber = 1;
};

struct CanvasExpansion {
    int padLeft = 0;
    int padTop = 0;
    int padRight = 0;
    int padBottom = 0;

    bool expanded() const noexcept {
        return padLeft > 0 || padTop > 0 || padRight > 0 || padBottom > 0;
    }
};

class FrameDocument {
public:
    FrameDocument() = default;
    explicit FrameDocument(FrameBuffer image);

    const FrameBuffer& image() const noexcept { return state_.image; }
    const ImageTransform& transform() const noexcept { return state_.transform; }
    int displayWidth() const noexcept {
        return state_.image.isValid() ? state_.transform.effectiveWidth(state_.image.width, state_.image.height) : 0;
    }
    int displayHeight() const noexcept {
        return state_.image.isValid() ? state_.transform.effectiveHeight(state_.image.width, state_.image.height) : 0;
    }
    const std::vector<Annotation>& annotations() const noexcept { return state_.annotations; }
    std::vector<Annotation>& mutableAnnotations() noexcept { return state_.annotations; }
    const TearBorderConfig& tearBorder() const noexcept { return state_.tearBorder; }
    int nextStepNumber() const noexcept { return state_.nextStepNumber; }
    uint64_t revision() const noexcept { return revision_; }

    FrameState captureState() const { return state_; }
    void restoreState(const FrameState& s);

    uint64_t addAnnotation(Annotation ann);
    uint64_t insertAnnotationAt(size_t index, Annotation ann);
    bool removeAnnotation(uint64_t id);
    bool setAnnotationVisible(uint64_t id, bool visible);
    bool moveAnnotationLayer(uint64_t id, int delta);
    bool moveAnnotationToIndex(uint64_t id, size_t newIndex);
    std::optional<uint64_t> duplicateAnnotation(uint64_t id);
    void renumberStepBadges() noexcept;
    Annotation* findAnnotation(uint64_t id) noexcept;
    const Annotation* findAnnotation(uint64_t id) const noexcept;
    std::optional<uint64_t> hitTestTopAnnotation(Vec2 pt, float tolerance = 6.0f) const noexcept;
    bool eraseAnnotationsAt(Vec2 pt, float radius);
    // Selectively erases ONLY the circular region along [prevPt..currPt] (radius) by attaching
    // non-destructive dynamic circular mask strokes onto every touched annotation (Pen, Highlighter,
    // Arrow, Line, Shapes, Text, StepBadge, Pixelate) without ever mutating spline geometry.
    bool eraseDrawingPortionsAt(Vec2 center, float radius);
    bool eraseDrawingSegment(Vec2 prevPt, Vec2 currPt, float radius, bool continueActiveStroke);

    void setTearBorder(const TearBorderConfig& cfg);
    bool applyTransform(const ImageTransform& nextTransform);
    bool resetTransform();
    bool crop(const PixelRect& rect);
    bool applySplitTear(const SplitTearCut& cut);
    CanvasExpansion expandCanvasToFitAnnotations(int paddingPx = 8);
    void bumpRevision() noexcept { ++revision_; }

private:
    FrameState state_;
    uint64_t nextAnnotationId_ = 1;
    uint64_t revision_ = 1;
};

} // namespace fastsnip
