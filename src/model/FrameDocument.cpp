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
    return insertAnnotationAt(state_.annotations.size(), std::move(ann));
}

uint64_t FrameDocument::insertAnnotationAt(size_t index, Annotation ann) {
    ann.id = nextAnnotationId_++;
    if (ann.kind == AnnotationKind::StepBadge) {
        ann.stepNumber = state_.nextStepNumber++;
    }
    const uint64_t id = ann.id;
    const size_t pos = std::min(index, state_.annotations.size());
    state_.annotations.insert(state_.annotations.begin() + static_cast<ptrdiff_t>(pos), std::move(ann));
    ++revision_;
    return id;
}

bool FrameDocument::setAnnotationVisible(uint64_t id, bool visible) {
    Annotation* ann = findAnnotation(id);
    if (!ann || ann->visible == visible) return false;
    ann->visible = visible;
    ++revision_;
    return true;
}

bool FrameDocument::moveAnnotationLayer(uint64_t id, int delta) {
    if (delta == 0 || state_.annotations.size() < 2) return false;
    for (size_t i = 0; i < state_.annotations.size(); ++i) {
        if (state_.annotations[i].id == id) {
            const int target = std::clamp(
                static_cast<int>(i) + delta,
                0,
                static_cast<int>(state_.annotations.size()) - 1);
            return moveAnnotationToIndex(id, static_cast<size_t>(target));
        }
    }
    return false;
}

bool FrameDocument::moveAnnotationToIndex(uint64_t id, size_t newIndex) {
    if (state_.annotations.size() < 2) return false;
    size_t curIdx = state_.annotations.size();
    for (size_t i = 0; i < state_.annotations.size(); ++i) {
        if (state_.annotations[i].id == id) {
            curIdx = i;
            break;
        }
    }
    if (curIdx >= state_.annotations.size()) return false;
    const size_t clamped = std::min(newIndex, state_.annotations.size() - 1);
    if (clamped == curIdx) return false;

    Annotation moved = std::move(state_.annotations[curIdx]);
    state_.annotations.erase(state_.annotations.begin() + static_cast<ptrdiff_t>(curIdx));
    state_.annotations.insert(state_.annotations.begin() + static_cast<ptrdiff_t>(clamped), std::move(moved));
    ++revision_;
    return true;
}

std::optional<uint64_t> FrameDocument::duplicateAnnotation(uint64_t id) {
    for (size_t i = 0; i < state_.annotations.size(); ++i) {
        if (state_.annotations[i].id == id) {
            Annotation copy = state_.annotations[i];
            copy.visible = true;
            if (copy.kind == AnnotationKind::TransformedRegion) {
                copy.eraseSourceCutout = false;
                copy.sourceCutoutRect = {};
            }
            copy.translate({14.0f, 14.0f});
            return insertAnnotationAt(i + 1, std::move(copy));
        }
    }
    return std::nullopt;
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
        if (!it->visible) continue;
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
                if (a.visible && a.kind != AnnotationKind::PixelErase && a.hitTest(pt, radius)) {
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
        if (!ann.visible || ann.kind == AnnotationKind::PixelErase) {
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

bool FrameDocument::applyTransform(const ImageTransform& nextTransform) {
    if (!state_.image.isValid()) return false;
    ImageTransform normalized = nextTransform;
    normalized.canonicalize(state_.image.width, state_.image.height);
    if (normalized == state_.transform) return false;

    const ImageTransform prev = state_.transform;
    const int rawW = state_.image.width;
    const int rawH = state_.image.height;
    for (auto& ann : state_.annotations) {
        ann.remapByTransform(prev, normalized, rawW, rawH);
    }
    state_.transform = normalized;
    ++revision_;
    return true;
}

bool FrameDocument::resetTransform() {
    if (!state_.image.isValid() || state_.transform.isIdentity()) return false;
    ImageTransform id;
    return applyTransform(id);
}

bool FrameDocument::crop(const PixelRect& rect) {
    if (!state_.image.isValid()) return false;
    if (!state_.transform.isIdentity()) {
        state_.image = applyTransformToBuffer(state_.image, state_.transform);
        state_.transform.reset();
    }
    const PixelRect c = rect.clampedTo(state_.image.width, state_.image.height);
    if (c.width < 4 || c.height < 4) return false;

    state_.image = state_.image.crop(c);
    const Vec2 shift{-static_cast<float>(c.x), -static_cast<float>(c.y)};
    for (auto& ann : state_.annotations) {
        ann.shiftCanvasOrigin(shift);
    }
    ++revision_;
    return true;
}

bool FrameDocument::applySplitTear(const SplitTearCut& cut) {
    if (!state_.image.isValid()) return false;
    if (!state_.transform.isIdentity()) {
        state_.image = applyTransformToBuffer(state_.image, state_.transform);
        state_.transform.reset();
    }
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
        adjustCoord(ann.transformCenter);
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

    const float curW = static_cast<float>(displayWidth());
    const float curH = static_cast<float>(displayHeight());
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = curW;
    float maxY = curH;

    for (const auto& ann : state_.annotations) {
        if (!ann.visible || ann.kind == AnnotationKind::PixelErase || ann.kind == AnnotationKind::CloneStamp) continue;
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
    if (!state_.transform.isIdentity()) {
        // Expand raw buffer in raw space so the untouched lossless original layer & active transform stay preserved!
        const int oldRawW = state_.image.width;
        const int oldRawH = state_.image.height;
        const ImageTransform oldXform = state_.transform;
        const Vec2 c0 = oldXform.displayToRaw({-static_cast<float>(exp.padLeft), -static_cast<float>(exp.padTop)}, oldRawW, oldRawH);
        const Vec2 c1 = oldXform.displayToRaw({curW + static_cast<float>(exp.padRight), curH + static_cast<float>(exp.padBottom)}, oldRawW, oldRawH);
        const float minRx = std::min(c0.x, c1.x);
        const float maxRx = std::max(c0.x, c1.x);
        const float minRy = std::min(c0.y, c1.y);
        const float maxRy = std::max(c0.y, c1.y);

        int rawPadL = (minRx < 0.0f) ? static_cast<int>(std::ceil(-minRx)) : 0;
        int rawPadT = (minRy < 0.0f) ? static_cast<int>(std::ceil(-minRy)) : 0;
        int rawPadR = (maxRx > static_cast<float>(oldRawW)) ? static_cast<int>(std::ceil(maxRx - static_cast<float>(oldRawW))) : 0;
        int rawPadB = (maxRy > static_cast<float>(oldRawH)) ? static_cast<int>(std::ceil(maxRy - static_cast<float>(oldRawH))) : 0;

        if (oldRawW + rawPadL + rawPadR > kMaxDim) {
            const int avail = std::max(0, kMaxDim - oldRawW);
            rawPadL = std::min(rawPadL, avail);
            rawPadR = std::min(rawPadR, std::max(0, avail - rawPadL));
        }
        if (oldRawH + rawPadT + rawPadB > kMaxDim) {
            const int avail = std::max(0, kMaxDim - oldRawH);
            rawPadT = std::min(rawPadT, avail);
            rawPadB = std::min(rawPadB, std::max(0, avail - rawPadT));
        }
        if (rawPadL == 0 && rawPadT == 0 && rawPadR == 0 && rawPadB == 0) return {};

        const int newRawW = oldRawW + rawPadL + rawPadR;
        const int newRawH = oldRawH + rawPadT + rawPadB;
        FrameBuffer next;
        next.allocate(newRawW, newRawH);
        next.clear(0, 0, 0, 0);
        next.timestampUs = state_.image.timestampUs;
        next.virtualOrigin = {state_.image.virtualOrigin.x - rawPadL, state_.image.virtualOrigin.y - rawPadT, newRawW, newRawH};
        const size_t rowBytes = static_cast<size_t>(oldRawW) * 4u;
        for (int y = 0; y < oldRawH; ++y) {
            const uint8_t* srcRow = state_.image.pixels.data() + static_cast<size_t>(y) * state_.image.stride;
            uint8_t* dstRow = next.pixels.data() + static_cast<size_t>(y + rawPadT) * next.stride + static_cast<size_t>(rawPadL) * 4u;
            std::memcpy(dstRow, srcRow, rowBytes);
        }

        ImageTransform newXform = oldXform;
        if (oldXform.targetWidth > 0 && oldXform.targetHeight > 0) {
            const auto [oldRotW, oldRotH] = oldXform.rotatedSize(oldRawW, oldRawH);
            const auto [newRotW, newRotH] = newXform.rotatedSize(newRawW, newRawH);
            const float sx = static_cast<float>(oldXform.targetWidth) / static_cast<float>(std::max(1, oldRotW));
            const float sy = static_cast<float>(oldXform.targetHeight) / static_cast<float>(std::max(1, oldRotH));
            newXform.targetWidth = std::clamp(static_cast<int>(std::round(static_cast<float>(newRotW) * sx)), 1, kMaxDim);
            newXform.targetHeight = std::clamp(static_cast<int>(std::round(static_cast<float>(newRotH) * sy)), 1, kMaxDim);
            newXform.canonicalize(newRawW, newRawH);
        }

        const Vec2 oldOriginDisp = oldXform.rawToDisplay({0.0f, 0.0f}, oldRawW, oldRawH);
        const Vec2 newOriginDisp = newXform.rawToDisplay({static_cast<float>(rawPadL), static_cast<float>(rawPadT)}, newRawW, newRawH);
        const Vec2 shift = newOriginDisp - oldOriginDisp;

        const int newDispW = newXform.effectiveWidth(newRawW, newRawH);
        const int newDispH = newXform.effectiveHeight(newRawW, newRawH);
        CanvasExpansion actualExp;
        actualExp.padLeft = std::max(0, static_cast<int>(std::round(shift.x)));
        actualExp.padTop = std::max(0, static_cast<int>(std::round(shift.y)));
        actualExp.padRight = std::max(0, newDispW - static_cast<int>(curW) - actualExp.padLeft);
        actualExp.padBottom = std::max(0, newDispH - static_cast<int>(curH) - actualExp.padTop);

        state_.image = std::move(next);
        state_.transform = newXform;
        if (std::abs(shift.x) > 1e-3f || std::abs(shift.y) > 1e-3f) {
            for (auto& ann : state_.annotations) {
                ann.shiftCanvasOrigin(shift);
            }
        }
        ++revision_;
        return actualExp;
    }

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
            ann.shiftCanvasOrigin(shift);
        }
    }
    ++revision_;
    return exp;
}

} // namespace fastsnip
