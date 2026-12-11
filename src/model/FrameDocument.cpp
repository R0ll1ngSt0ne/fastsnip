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

namespace {

std::vector<Vec2> densifyLinearPolyline(const std::vector<Vec2>& pts, float maxStep) {
    std::vector<Vec2> out;
    if (pts.empty()) return out;
    out.push_back(pts[0]);
    const float step = std::max(1.5f, maxStep);
    for (size_t i = 1; i < pts.size(); ++i) {
        const Vec2 a = pts[i - 1];
        const Vec2 b = pts[i];
        const float dist = (b - a).length();
        const int segs = std::max(1, static_cast<int>(std::ceil(dist / step)));
        for (int s = 1; s <= segs; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(segs);
            out.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
        }
    }
    return out;
}

// Samples the exact midpoint quadratic Bezier spline rendered by AnnotationPainter::draw
// for Pen and Highlighter strokes so erasing never flattens smooth curves into straight chords.
std::vector<Vec2> densifyQuadraticSpline(const std::vector<Vec2>& pts, float maxStep) {
    if (pts.size() <= 2) return densifyLinearPolyline(pts, maxStep);
    std::vector<Vec2> out;
    out.reserve(pts.size() * 4);
    const float step = std::max(1.5f, maxStep);

    Vec2 cur = pts[0];
    out.push_back(cur);

    for (size_t i = 1; i + 1 < pts.size(); ++i) {
        const Vec2 ctrl = pts[i];
        const Vec2 next{(pts[i].x + pts[i + 1].x) * 0.5f, (pts[i].y + pts[i + 1].y) * 0.5f};
        const float approxLen = (ctrl - cur).length() + (next - ctrl).length();
        const int segs = std::max(1, static_cast<int>(std::ceil(approxLen / step)));
        for (int s = 1; s <= segs; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(segs);
            const float u = 1.0f - t;
            out.push_back({
                u * u * cur.x + 2.0f * u * t * ctrl.x + t * t * next.x,
                u * u * cur.y + 2.0f * u * t * ctrl.y + t * t * next.y,
            });
        }
        cur = next;
    }

    const Vec2 last = pts.back();
    const float tailLen = (last - cur).length();
    const int tailSegs = std::max(1, static_cast<int>(std::ceil(tailLen / step)));
    for (int s = 1; s <= tailSegs; ++s) {
        const float t = static_cast<float>(s) / static_cast<float>(tailSegs);
        out.push_back({cur.x + (last.x - cur.x) * t, cur.y + (last.y - cur.y) * t});
    }
    return out;
}

Vec2 intersectSegmentCircle(Vec2 insidePt, Vec2 outsidePt, Vec2 center, float radius) noexcept {
    // Returns point on [insidePt..outsidePt] lying right on the circle boundary for crisp cut edges.
    const Vec2 d = outsidePt - insidePt;
    const Vec2 f = insidePt - center;
    const float a = d.lengthSq();
    if (a < 1e-6f) return outsidePt;
    const float b = 2.0f * (f.x * d.x + f.y * d.y);
    const float c = f.lengthSq() - radius * radius;
    const float disc = b * b - 4.0f * a * c;
    if (disc < 0.0f) return outsidePt;
    const float sqrtDisc = std::sqrt(disc);
    const float t1 = (-b + sqrtDisc) / (2.0f * a);
    const float t2 = (-b - sqrtDisc) / (2.0f * a);
    float t = -1.0f;
    if (t1 >= 0.0f && t1 <= 1.0f) t = t1;
    else if (t2 >= 0.0f && t2 <= 1.0f) t = t2;
    if (t < 0.0f) return outsidePt;
    return insidePt + d * t;
}

std::vector<Vec2> convertOutlineShapeToPolyline(const Annotation& ann) {
    std::vector<Vec2> pts;
    if (ann.kind == AnnotationKind::Line) {
        pts = {ann.start, ann.end};
    } else if (ann.kind == AnnotationKind::Rect && !ann.filled) {
        const RectF r = RectF{ann.start.x, ann.start.y, ann.end.x, ann.end.y}.normalized();
        pts = {{r.left, r.top}, {r.right, r.top}, {r.right, r.bottom}, {r.left, r.bottom}, {r.left, r.top}};
    } else if (ann.kind == AnnotationKind::Ellipse && !ann.filled) {
        const RectF r = RectF{ann.start.x, ann.start.y, ann.end.x, ann.end.y}.normalized();
        const float cx = (r.left + r.right) * 0.5f;
        const float cy = (r.top + r.bottom) * 0.5f;
        const float rx = std::max(1.0f, r.width() * 0.5f);
        const float ry = std::max(1.0f, r.height() * 0.5f);
        constexpr int kSteps = 64;
        constexpr float kTwoPi = 6.2831853071795864769f;
        pts.reserve(kSteps + 1);
        for (int i = 0; i <= kSteps; ++i) {
            const float a = kTwoPi * static_cast<float>(i) / static_cast<float>(kSteps);
            pts.push_back({cx + std::cos(a) * rx, cy + std::sin(a) * ry});
        }
    }
    return pts;
}

std::vector<std::vector<Vec2>> splitPolylineOutsideCircle(const std::vector<Vec2>& rawPts, Vec2 center, float radius, bool isQuadraticSpline) {
    const float maxStep = std::clamp(radius * 0.22f, 1.5f, 3.0f);
    const auto dense = isQuadraticSpline ? densifyQuadraticSpline(rawPts, maxStep) : densifyLinearPolyline(rawPts, maxStep);
    const float rSq = radius * radius;

    std::vector<std::vector<Vec2>> pieces;
    std::vector<Vec2> current;
    bool prevInside = false;
    for (size_t i = 0; i < dense.size(); ++i) {
        const Vec2& pt = dense[i];
        const bool inside = (pt - center).lengthSq() <= rSq;
        if (!inside) {
            if (i > 0 && prevInside && current.empty()) {
                current.push_back(intersectSegmentCircle(dense[i - 1], pt, center, radius));
            }
            current.push_back(pt);
        } else {
            if (i > 0 && !prevInside && !current.empty()) {
                current.push_back(intersectSegmentCircle(pt, dense[i - 1], center, radius));
            }
            if (current.size() >= 2) {
                pieces.push_back(std::move(current));
            }
            current.clear();
        }
        prevInside = inside;
    }
    if (current.size() >= 2) {
        pieces.push_back(std::move(current));
    }
    return pieces;
}

} // namespace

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
    // Move ownership of current annotations into `prev` and ALWAYS assign `nextList` back to
    // `state_.annotations` at the end so an unmodified pass can NEVER leave moved-from objects behind.
    std::vector<Annotation> prev = std::move(state_.annotations);
    std::vector<Annotation> nextList;
    nextList.reserve(prev.size() + 4);

    for (auto& ann : prev) {
        if (ann.kind == AnnotationKind::PixelErase) {
            nextList.push_back(std::move(ann));
            continue;
        }

        const RectF bb = ann.boundingBox();
        if (bb.right < sweepBox.left || bb.left > sweepBox.right || bb.bottom < sweepBox.top || bb.top > sweepBox.bottom) {
            nextList.push_back(std::move(ann));
            continue;
        }

        std::vector<Vec2> polyPts;
        bool splittable = false;
        bool useQuadraticSpline = false;
        AnnotationKind targetKind = ann.kind;

        if (ann.kind == AnnotationKind::Pen || ann.kind == AnnotationKind::Highlighter) {
            polyPts = ann.points;
            splittable = true;
            useQuadraticSpline = true;
        } else if (ann.kind == AnnotationKind::Line ||
                   ((ann.kind == AnnotationKind::Rect || ann.kind == AnnotationKind::Ellipse) && !ann.filled)) {
            if (hitsSweptSegment(ann)) {
                polyPts = convertOutlineShapeToPolyline(ann);
                targetKind = AnnotationKind::Pen;
                splittable = !polyPts.empty();
            }
        }

        if (splittable) {
            // For Pen/Highlighter splines, evaluate the actual rendered quadratic curve once before hit-test & split
            const std::vector<Vec2> curvePts = useQuadraticSpline ? densifyQuadraticSpline(polyPts, 2.0f) : polyPts;
            bool hitsCircle = false;
            if (curvePts.size() == 1) {
                hitsCircle = distancePointToSegment(curvePts[0], prevPt, currPt) <= r;
            } else {
                for (int s = 0; s <= sweepSteps && !hitsCircle; ++s) {
                    const float t = (sweepSteps == 0) ? 1.0f : static_cast<float>(s) / static_cast<float>(sweepSteps);
                    const Vec2 c{prevPt.x + (currPt.x - prevPt.x) * t, prevPt.y + (currPt.y - prevPt.y) * t};
                    for (size_t i = 1; i < curvePts.size(); ++i) {
                        if (distancePointToSegment(c, curvePts[i - 1], curvePts[i]) <= r) {
                            hitsCircle = true;
                            break;
                        }
                    }
                }
            }

            if (!hitsCircle) {
                nextList.push_back(std::move(ann));
                continue;
            }

            modified = true;
            // Carve smoothly along the swept segment using the already-sampled Bezier curve so smoothing is 100% preserved
            std::vector<std::vector<Vec2>> surviving = {std::move(curvePts)};
            for (int s = 0; s <= sweepSteps; ++s) {
                const float t = (sweepSteps == 0) ? 1.0f : static_cast<float>(s) / static_cast<float>(sweepSteps);
                const Vec2 c{prevPt.x + (currPt.x - prevPt.x) * t, prevPt.y + (currPt.y - prevPt.y) * t};
                std::vector<std::vector<Vec2>> nextSurviving;
                for (const auto& piece : surviving) {
                    auto split = splitPolylineOutsideCircle(piece, c, r, false);
                    for (auto& sp : split) nextSurviving.push_back(std::move(sp));
                }
                surviving = std::move(nextSurviving);
                if (surviving.empty()) break;
            }
            for (auto& piece : surviving) {
                Annotation sub = ann;
                sub.id = nextAnnotationId_++;
                sub.kind = targetKind;
                sub.points = std::move(piece);
                nextList.push_back(std::move(sub));
            }
        } else {
            // Structured vector object (Arrow, Text, StepBadge, filled Rect/Ellipse, Pixelate):
            // Attach a non-destructive dynamic circular mask stroke right onto this object!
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
                    if ((currPt - pts.back()).length() >= 1.0f) {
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
            nextList.push_back(std::move(ann));
        }
    }

    state_.annotations = std::move(nextList);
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

} // namespace fastsnip
