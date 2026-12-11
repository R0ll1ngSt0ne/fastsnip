#include "model/FrameDocument.h"

#include <algorithm>
#include <cmath>

namespace fastsnip {

FrameDocument::FrameDocument(FrameBuffer image) {
    state_.image = std::move(image);
}

void FrameDocument::restoreState(const FrameState& s) {
    state_ = s;
    for (const auto& ann : state_.annotations) {
        if (ann.id >= nextAnnotationId_) {
            nextAnnotationId_ = ann.id + 1;
        }
    }
    ++revision_;
}

uint64_t FrameDocument::addAnnotation(Annotation ann) {
    ann.id = nextAnnotationId_++;
    if (ann.kind == AnnotationKind::StepBadge) {
        ann.stepNumber = state_.nextStepNumber++;
    }
    const uint64_t id = ann.id;
    state_.annotations.push_back(std::move(ann));
    ++revision_;
    return id;
}

bool FrameDocument::removeAnnotation(uint64_t id) {
    const auto it = std::remove_if(
        state_.annotations.begin(),
        state_.annotations.end(),
        [id](const Annotation& a) { return a.id == id; });
    if (it == state_.annotations.end()) return false;
    state_.annotations.erase(it, state_.annotations.end());
    ++revision_;
    return true;
}

Annotation* FrameDocument::findAnnotation(uint64_t id) noexcept {
    for (auto& a : state_.annotations) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

const Annotation* FrameDocument::findAnnotation(uint64_t id) const noexcept {
    for (const auto& a : state_.annotations) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

std::optional<uint64_t> FrameDocument::hitTestTopAnnotation(Vec2 pt, float tolerance) const noexcept {
    for (auto it = state_.annotations.rbegin(); it != state_.annotations.rend(); ++it) {
        if (it->hitTest(pt, tolerance)) {
            return it->id;
        }
    }
    return std::nullopt;
}

bool FrameDocument::eraseAnnotationsAt(Vec2 pt, float radius) {
    const size_t before = state_.annotations.size();
    state_.annotations.erase(
        std::remove_if(
            state_.annotations.begin(),
            state_.annotations.end(),
            [&](const Annotation& a) {
                return a.kind != AnnotationKind::PixelErase && a.hitTest(pt, radius);
            }),
        state_.annotations.end());
    if (state_.annotations.size() != before) {
        ++revision_;
        return true;
    }
    return false;
}

void FrameDocument::setTearBorder(const TearBorderConfig& cfg) {
    state_.tearBorder = cfg;
    ++revision_;
}

bool FrameDocument::crop(const PixelRect& rect) {
    if (!state_.image.isValid()) return false;
    const PixelRect c = rect.clampedTo(state_.image.width, state_.image.height);
    if (c.width < 4 || c.height < 4) return false;

    state_.image = state_.image.crop(c);
    const Vec2 shift{-static_cast<float>(c.x), -static_cast<float>(c.y)};
    for (auto& ann : state_.annotations) {
        ann.translate(shift);
    }
    ++revision_;
    return true;
}

bool FrameDocument::applySplitTear(const SplitTearCut& cut) {
    if (!state_.image.isValid()) return false;
    const float lo = std::min(cut.startPos, cut.endPos);
    const float hi = std::max(cut.startPos, cut.endPos);
    if (hi - lo < 6.0f) return false;

    const int oldW = state_.image.width;
    const int oldH = state_.image.height;
    FrameBuffer next = applySplitTearToBuffer(state_.image, cut);
    if (!next.isValid() || (next.width == oldW && next.height == oldH)) {
        return false;
    }

    const float shiftDelta = (cut.axis == TearAxis::Horizontal)
                                 ? static_cast<float>(next.height - oldH)
                                 : static_cast<float>(next.width - oldW);
    auto adjustCoord = [&](Vec2& pt) {
        if (cut.axis == TearAxis::Horizontal) {
            if (pt.y > hi) pt.y += shiftDelta;
            else if (pt.y > lo) pt.y = lo;
        } else {
            if (pt.x > hi) pt.x += shiftDelta;
            else if (pt.x > lo) pt.x = lo;
        }
    };

    for (auto& ann : state_.annotations) {
        adjustCoord(ann.start);
        adjustCoord(ann.end);
        for (auto& p : ann.points) {
            adjustCoord(p);
        }
    }

    state_.image = std::move(next);
    ++revision_;
    return true;
}

} // namespace fastsnip
