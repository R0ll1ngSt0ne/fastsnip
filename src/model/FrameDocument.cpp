#include "model/FrameDocument.h"

#include <algorithm>
#include <cmath>
#include <cstring>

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
    bool removedStepBadge = false;
    const auto it = std::remove_if(
        state_.annotations.begin(),
        state_.annotations.end(),
        [id, &removedStepBadge](const Annotation& a) {
            if (a.id == id) {
                if (a.kind == AnnotationKind::StepBadge) removedStepBadge = true;
                return true;
            }
            return false;
        });
    if (it == state_.annotations.end()) return false;
    state_.annotations.erase(it, state_.annotations.end());
    if (removedStepBadge) {
        renumberStepBadges();
    }
    ++revision_;
    return true;
}

void FrameDocument::renumberStepBadges() noexcept {
    std::vector<size_t> badgeIndices;
    for (size_t i = 0; i < state_.annotations.size(); ++i) {
        if (state_.annotations[i].kind == AnnotationKind::StepBadge) {
            badgeIndices.push_back(i);
        }
    }
    std::stable_sort(badgeIndices.begin(), badgeIndices.end(), [&](size_t a, size_t b) {
        return state_.annotations[a].stepNumber < state_.annotations[b].stepNumber;
    });
    int nextNum = 1;
    for (size_t idx : badgeIndices) {
        state_.annotations[idx].stepNumber = nextNum++;
    }
    state_.nextStepNumber = nextNum;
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
    bool removedStepBadge = false;
    state_.annotations.erase(
        std::remove_if(
            state_.annotations.begin(),
            state_.annotations.end(),
            [&](const Annotation& a) {
                if (a.kind != AnnotationKind::PixelErase && a.hitTest(pt, radius)) {
                    if (a.kind == AnnotationKind::StepBadge) removedStepBadge = true;
                    return true;
                }
                return false;
            }),
        state_.annotations.end());
    if (state_.annotations.size() != before) {
        if (removedStepBadge) {
            renumberStepBadges();
        }
        ++revision_;
        return true;
    }
    return false;
}

bool FrameDocument::eraseDrawingPortionsAt(Vec2 center, float radius) {
    return eraseDrawingSegment(center, center, radius, false);
}

bool FrameDocument::eraseDrawingSegment(Vec2 prevPt, Vec2 currPt, float radius, bool continueActiveStroke) {
    const float r = std::max(2.0f, radius);
    const RectF sweepBox = RectF{prevPt.x, prevPt.y, currPt.x, currPt.y}.normalized().expanded(r + 2.0f);
    const float sweepLen = (currPt - prevPt).length();
    const int sweepSteps = std::max(1, static_cast<int>(std::ceil(sweepLen / std::max(2.0f, r * 0.45f))));

    auto hitsSweptSegment = [&](const Annotation& a) -> bool {
        for (int s = 0; s <= sweepSteps; ++s) {
            const float t = (sweepSteps == 0) ? 1.0f : static_cast<float>(s) / static_cast<float>(sweepSteps);
            const Vec2 c{prevPt.x + (currPt.x - prevPt.x) * t, prevPt.y + (currPt.y - prevPt.y) * t};
            if (a.hitTest(c, r)) return true;
        }
        return false;
    };

    bool modified = false;
    for (auto& ann : state_.annotations) {
        if (ann.kind == AnnotationKind::PixelErase) {
            continue;
        }

        const RectF bb = ann.boundingBox();
        if (bb.right < sweepBox.left || bb.left > sweepBox.right || bb.bottom < sweepBox.top || bb.top > sweepBox.bottom) {
            continue;
        }

        // Attach a non-destructive dynamic circular mask stroke directly onto ANY touched layer
        // (including Pen, Highlighter, Line, Shapes, Arrow, Text, StepBadge, and Pixelate)
        // so freehand Bezier splines and vector shapes keep 100% of their original geometry.
        if (hitsSweptSegment(ann)) {
            modified = true;
            const bool canContinue =
                continueActiveStroke &&
                !ann.maskStrokes.empty() &&
                std::abs(ann.maskStrokes.back().radius - r) < 0.5f &&
                !ann.maskStrokes.back().points.empty() &&
                (prevPt - ann.maskStrokes.back().points.back()).length() <= 2.5f;
            if (canContinue) {
                auto& pts = ann.maskStrokes.back().points;
                if ((currPt - pts.back()).length() >= 0.5f) {
                    pts.push_back(currPt);
                }
            } else {
                MaskStroke ms;
                ms.radius = r;
                ms.points.push_back(prevPt);
                if ((currPt - prevPt).length() >= 0.5f) ms.points.push_back(currPt);
                ann.maskStrokes.push_back(std::move(ms));
            }
        }
    }

    if (modified) {
        ++revision_;
    }
    return modified;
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
        for (auto& ms : ann.maskStrokes) {
            for (auto& p : ms.points) {
                adjustCoord(p);
            }
        }
    }

    state_.image = std::move(next);
    ++revision_;
    return true;
}

CanvasExpansion FrameDocument::expandCanvasToFitAnnotations(int paddingPx) {
    CanvasExpansion exp;
    if (!state_.image.isValid() || state_.annotations.empty()) return exp;

    const float curW = static_cast<float>(state_.image.width);
    const float curH = static_cast<float>(state_.image.height);
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = curW;
    float maxY = curH;

    for (const auto& ann : state_.annotations) {
        if (ann.kind == AnnotationKind::PixelErase) continue;
        const RectF bb = ann.boundingBox();
        if (bb.isEmpty() && ann.kind != AnnotationKind::Text) continue;
        minX = std::min(minX, bb.left);
        minY = std::min(minY, bb.top);
        maxX = std::max(maxX, bb.right);
        maxY = std::max(maxY, bb.bottom);
    }

    const int pad = std::max(0, paddingPx);
    if (minX < 0.0f) exp.padLeft = static_cast<int>(std::ceil(-minX)) + pad;
    if (minY < 0.0f) exp.padTop = static_cast<int>(std::ceil(-minY)) + pad;
    if (maxX > curW) exp.padRight = static_cast<int>(std::ceil(maxX - curW)) + pad;
    if (maxY > curH) exp.padBottom = static_cast<int>(std::ceil(maxY - curH)) + pad;

    if (!exp.expanded()) return exp;

    // Respect Direct2D maximum texture dimension (16384px) to protect against extreme drags
    constexpr int kMaxDim = 16384;
    if (state_.image.width + exp.padLeft + exp.padRight > kMaxDim) {
        const int avail = std::max(0, kMaxDim - state_.image.width);
        exp.padLeft = std::min(exp.padLeft, avail);
        exp.padRight = std::min(exp.padRight, std::max(0, avail - exp.padLeft));
    }
    if (state_.image.height + exp.padTop + exp.padBottom > kMaxDim) {
        const int avail = std::max(0, kMaxDim - state_.image.height);
        exp.padTop = std::min(exp.padTop, avail);
        exp.padBottom = std::min(exp.padBottom, std::max(0, avail - exp.padTop));
    }
    if (!exp.expanded()) return exp;

    const int newW = state_.image.width + exp.padLeft + exp.padRight;
    const int newH = state_.image.height + exp.padTop + exp.padBottom;

    FrameBuffer next;
    next.allocate(newW, newH);
    next.clear(0, 0, 0, 0);
    next.timestampUs = state_.image.timestampUs;
    next.virtualOrigin = {
        state_.image.virtualOrigin.x - exp.padLeft,
        state_.image.virtualOrigin.y - exp.padTop,
        newW,
        newH,
    };

    const size_t rowBytes = static_cast<size_t>(state_.image.width) * 4u;
    for (int y = 0; y < state_.image.height; ++y) {
        const uint8_t* srcRow = state_.image.pixels.data() + static_cast<size_t>(y) * state_.image.stride;
        uint8_t* dstRow = next.pixels.data() + static_cast<size_t>(y + exp.padTop) * next.stride + static_cast<size_t>(exp.padLeft) * 4u;
        std::memcpy(dstRow, srcRow, rowBytes);
    }

    state_.image = std::move(next);
    if (exp.padLeft > 0 || exp.padTop > 0) {
        const Vec2 shift{static_cast<float>(exp.padLeft), static_cast<float>(exp.padTop)};
        for (auto& ann : state_.annotations) {
            ann.translate(shift);
        }
    }
    ++revision_;
    return exp;
}

} // namespace fastsnip
