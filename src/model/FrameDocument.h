#pragma once

#include "capture/CapturedFrame.h"
#include "model/Annotation.h"
#include "model/TearEffect.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace fastsnip {

struct FrameState {
    FrameBuffer image;
    std::vector<Annotation> annotations;
    TearBorderConfig tearBorder;
    int nextStepNumber = 1;
};

class FrameDocument {
public:
    FrameDocument() = default;
    explicit FrameDocument(FrameBuffer image);

    const FrameBuffer& image() const noexcept { return state_.image; }
    const std::vector<Annotation>& annotations() const noexcept { return state_.annotations; }
    std::vector<Annotation>& mutableAnnotations() noexcept { return state_.annotations; }
    const TearBorderConfig& tearBorder() const noexcept { return state_.tearBorder; }
    int nextStepNumber() const noexcept { return state_.nextStepNumber; }
    uint64_t revision() const noexcept { return revision_; }

    FrameState captureState() const { return state_; }
    void restoreState(const FrameState& s);

    uint64_t addAnnotation(Annotation ann);
    bool removeAnnotation(uint64_t id);
    Annotation* findAnnotation(uint64_t id) noexcept;
    const Annotation* findAnnotation(uint64_t id) const noexcept;
    std::optional<uint64_t> hitTestTopAnnotation(Vec2 pt, float tolerance = 6.0f) const noexcept;
    bool eraseAnnotationsAt(Vec2 pt, float radius);

    void setTearBorder(const TearBorderConfig& cfg);
    bool crop(const PixelRect& rect);
    bool applySplitTear(const SplitTearCut& cut);
    void bumpRevision() noexcept { ++revision_; }

private:
    FrameState state_;
    uint64_t nextAnnotationId_ = 1;
    uint64_t revision_ = 1;
};

} // namespace fastsnip
