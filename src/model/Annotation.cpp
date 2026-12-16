#include "model/Annotation.h"
#include "model/ImageTransform.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fastsnip {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

Vec2 rotatePointAround(Vec2 pt, Vec2 pivot, float angleDeg) noexcept {
    if (std::abs(angleDeg) < 0.005f) return pt;
    const float rad = angleDeg * kDegToRad;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    const Vec2 rel = pt - pivot;
    return {pivot.x + rel.x * c - rel.y * s, pivot.y + rel.x * s + rel.y * c};
}

RectF rotatedRectBounds(const RectF& r, Vec2 pivot, float angleDeg) noexcept {
    if (std::abs(angleDeg) < 0.005f) return r;
    const Vec2 pts[4] = {
        rotatePointAround({r.left, r.top}, pivot, angleDeg),
        rotatePointAround({r.right, r.top}, pivot, angleDeg),
        rotatePointAround({r.right, r.bottom}, pivot, angleDeg),
        rotatePointAround({r.left, r.bottom}, pivot, angleDeg),
    };
    float minX = pts[0].x, maxX = pts[0].x, minY = pts[0].y, maxY = pts[0].y;
    for (int i = 1; i < 4; ++i) {
        minX = std::min(minX, pts[i].x);
        maxX = std::max(maxX, pts[i].x);
        minY = std::min(minY, pts[i].y);
        maxY = std::max(maxY, pts[i].y);
    }
    return {minX, minY, maxX, maxY};
}

RectF unrotatedTextBox(const Annotation& ann) noexcept {
    size_t lines = 1;
    size_t maxCols = 0;
    size_t curCols = 0;
    for (wchar_t ch : ann.text) {
        if (ch == L'\n') {
            ++lines;
            maxCols = std::max(maxCols, curCols);
            curCols = 0;
        } else if (ch != L'\r') {
            ++curCols;
        }
    }
    maxCols = std::max(maxCols, curCols);
    const float estW = std::max(48.0f, static_cast<float>(maxCols) * ann.fontSize * 0.68f + 24.0f);
    const float estH = std::max(ann.fontSize * 1.45f, static_cast<float>(lines) * ann.fontSize * 1.38f + 14.0f);
    return {ann.start.x - 8.0f, ann.start.y - 4.0f, ann.start.x - 8.0f + estW, ann.start.y - 4.0f + estH};
}

float normalizeDeg(float deg) noexcept {
    float a = std::fmod(deg, 360.0f);
    if (a > 180.0f) a -= 360.0f;
    if (a <= -180.0f) a += 360.0f;
    if (std::abs(a) < 0.005f) a = 0.0f;
    return a;
}

} // namespace

RectF Annotation::boundingBox() const noexcept {
    switch (kind) {
        case AnnotationKind::Pen:
        case AnnotationKind::Highlighter:
        case AnnotationKind::PixelErase:
        case AnnotationKind::CloneStamp: {
            if (points.empty()) return {};
            float minX = std::numeric_limits<float>::max();
            float minY = std::numeric_limits<float>::max();
            float maxX = std::numeric_limits<float>::lowest();
            float maxY = std::numeric_limits<float>::lowest();
            for (const auto& pt : points) {
                minX = std::min(minX, pt.x);
                minY = std::min(minY, pt.y);
                maxX = std::max(maxX, pt.x);
                maxY = std::max(maxY, pt.y);
            }
            const float effectiveW = (kind == AnnotationKind::Highlighter)
                ? std::max(16.0f, strokeWidth * 3.5f)
                : strokeWidth;
            const float pad = effectiveW * 0.5f;
            return {minX - pad, minY - pad, maxX + pad, maxY + pad};
        }
        case AnnotationKind::Arrow:
        case AnnotationKind::Line: {
            RectF r = RectF{start.x, start.y, end.x, end.y}.normalized();
            const float pad = (kind == AnnotationKind::Arrow)
                ? std::max({strokeWidth, 12.0f, strokeWidth * 2.5f})
                : std::max(strokeWidth * 0.5f + 2.0f, strokeWidth);
            return r.expanded(pad);
        }
        case AnnotationKind::Rect:
        case AnnotationKind::Ellipse:
        case AnnotationKind::Pixelate: {
            const RectF r = RectF{start.x, start.y, end.x, end.y}.normalized();
            const Vec2 ctr{(r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f};
            return rotatedRectBounds(r.expanded(strokeWidth * 0.5f), ctr, transformAngleDeg);
        }
        case AnnotationKind::Text: {
            return rotatedRectBounds(unrotatedTextBox(*this), start, transformAngleDeg);
        }
        case AnnotationKind::StepBadge: {
            const float r = std::max(14.0f, strokeWidth * 2.6f) + 4.0f;
            return {start.x - r, start.y - r, start.x + r, start.y + r};
        }
        case AnnotationKind::TransformedRegion: {
            const float hw = std::max(1.0f, transformWidth) * 0.5f;
            const float hh = std::max(1.0f, transformHeight) * 0.5f;
            const float rad = transformAngleDeg * 3.14159265358979323846f / 180.0f;
            const float c = std::abs(std::cos(rad));
            const float s = std::abs(std::sin(rad));
            const float extX = hw * c + hh * s;
            const float extY = hw * s + hh * c;
            return {transformCenter.x - extX, transformCenter.y - extY, transformCenter.x + extX, transformCenter.y + extY};
        }
    }
    return {};
}

bool Annotation::hitTest(Vec2 point, float tolerance) const noexcept {
    const float effectiveW = (kind == AnnotationKind::Highlighter)
        ? std::max(16.0f, strokeWidth * 3.5f)
        : strokeWidth;
    const float hitTol = effectiveW * 0.5f + std::max(2.0f, tolerance);
    switch (kind) {
        case AnnotationKind::Pen:
        case AnnotationKind::Highlighter:
        case AnnotationKind::PixelErase:
        case AnnotationKind::CloneStamp: {
            if (points.empty()) return false;
            if (points.size() == 1) {
                return (point - points[0]).length() <= hitTol;
            }
            if ((kind == AnnotationKind::Pen || kind == AnnotationKind::Highlighter) && points.size() >= 3) {
                // Test against the exact midpoint quadratic Bezier spline rendered by AnnotationPainter
                // so erasing or clicking anywhere along smooth curves always hits accurately.
                Vec2 cur = points[0];
                for (size_t i = 1; i + 1 < points.size(); ++i) {
                    const Vec2 ctrl = points[i];
                    const Vec2 next{(points[i].x + points[i + 1].x) * 0.5f, (points[i].y + points[i + 1].y) * 0.5f};
                    Vec2 prevSub = cur;
                    constexpr int kSubSteps = 4;
                    for (int s = 1; s <= kSubSteps; ++s) {
                        const float t = static_cast<float>(s) / static_cast<float>(kSubSteps);
                        const float u = 1.0f - t;
                        const Vec2 sub{
                            u * u * cur.x + 2.0f * u * t * ctrl.x + t * t * next.x,
                            u * u * cur.y + 2.0f * u * t * ctrl.y + t * t * next.y,
                        };
                        if (distancePointToSegment(point, prevSub, sub) <= hitTol) {
                            return true;
                        }
                        prevSub = sub;
                    }
                    cur = next;
                }
                return distancePointToSegment(point, cur, points.back()) <= hitTol;
            }
            for (size_t i = 1; i < points.size(); ++i) {
                if (distancePointToSegment(point, points[i - 1], points[i]) <= hitTol) {
                    return true;
                }
            }
            return false;
        }
        case AnnotationKind::Arrow:
        case AnnotationKind::Line: {
            return distancePointToSegment(point, start, end) <= hitTol;
        }
        case AnnotationKind::Rect: {
            const RectF r = RectF{start.x, start.y, end.x, end.y}.normalized();
            const Vec2 ctr{(r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f};
            const Vec2 lp = rotatePointAround(point, ctr, -transformAngleDeg);
            if (filled) {
                return r.expanded(tolerance).contains(lp);
            }
            const bool inOuter = r.expanded(hitTol).contains(lp);
            const RectF inner{r.left + hitTol, r.top + hitTol, r.right - hitTol, r.bottom - hitTol};
            const bool inInner = !inner.isEmpty() && inner.contains(lp);
            return inOuter && !inInner;
        }
        case AnnotationKind::Ellipse: {
            const RectF r = RectF{start.x, start.y, end.x, end.y}.normalized();
            const float rx = std::max(1.0f, r.width() * 0.5f);
            const float ry = std::max(1.0f, r.height() * 0.5f);
            const float cx = (r.left + r.right) * 0.5f;
            const float cy = (r.top + r.bottom) * 0.5f;
            const Vec2 lp = rotatePointAround(point, {cx, cy}, -transformAngleDeg);
            const float nx = (lp.x - cx) / rx;
            const float ny = (lp.y - cy) / ry;
            const float dist = std::sqrt(nx * nx + ny * ny);
            if (filled) return dist <= 1.05f;
            const float band = hitTol / std::max(8.0f, std::min(rx, ry));
            return std::abs(dist - 1.0f) <= band;
        }
        case AnnotationKind::Text: {
            const Vec2 lp = rotatePointAround(point, start, -transformAngleDeg);
            return unrotatedTextBox(*this).expanded(tolerance).contains(lp);
        }
        case AnnotationKind::Pixelate: {
            const RectF r = RectF{start.x, start.y, end.x, end.y}.normalized();
            const Vec2 ctr{(r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f};
            const Vec2 lp = rotatePointAround(point, ctr, -transformAngleDeg);
            return r.expanded(tolerance).contains(lp);
        }
        case AnnotationKind::StepBadge: {
            const float r = std::max(14.0f, strokeWidth * 2.6f) + tolerance;
            return (point - start).length() <= r;
        }
        case AnnotationKind::TransformedRegion: {
            const Vec2 rel = point - transformCenter;
            const float rad = -transformAngleDeg * 3.14159265358979323846f / 180.0f;
            const float c = std::cos(rad);
            const float s = std::sin(rad);
            const float lx = rel.x * c - rel.y * s;
            const float ly = rel.x * s + rel.y * c;
            const float hw = std::max(1.0f, transformWidth) * 0.5f + tolerance;
            const float hh = std::max(1.0f, transformHeight) * 0.5f + tolerance;
            return std::abs(lx) <= hw && std::abs(ly) <= hh;
        }
    }
    return false;
}

void Annotation::translate(Vec2 delta) noexcept {
    start = start + delta;
    end = end + delta;
    transformCenter = transformCenter + delta;
    for (auto& pt : points) {
        pt = pt + delta;
    }
    for (auto& ms : maskStrokes) {
        for (auto& pt : ms.points) {
            pt = pt + delta;
        }
    }
}

void Annotation::shiftCanvasOrigin(Vec2 delta) noexcept {
    translate(delta);
    if (!sourceCutoutRect.isEmpty()) {
        sourceCutoutRect.x += static_cast<int>(std::round(delta.x));
        sourceCutoutRect.y += static_cast<int>(std::round(delta.y));
    }
}

void Annotation::remapByTransform(
    const ImageTransform& from,
    const ImageTransform& to,
    int rawW,
    int rawH) noexcept {
    auto mapPt = [&](Vec2 p) noexcept {
        return ImageTransform::mapDisplayPoint(p, from, to, rawW, rawH);
    };

    if (kind == AnnotationKind::CloneStamp) {
        const Vec2 refDest = points.empty() ? start : points[0];
        const Vec2 refSrc = refDest + cloneSourceOffset;
        cloneSourceOffset = mapPt(refSrc) - mapPt(refDest);
    } else if (kind == AnnotationKind::TransformedRegion) {
        const float rad = transformAngleDeg * 3.14159265358979323846f / 180.0f;
        const Vec2 ux{std::cos(rad), std::sin(rad)};
        const Vec2 uy{-std::sin(rad), std::cos(rad)};
        const Vec2 oldCenter = transformCenter;
        const Vec2 newCenter = mapPt(oldCenter);
        const Vec2 newRight = mapPt(oldCenter + ux * (transformWidth * 0.5f)) - newCenter;
        const Vec2 newDown = mapPt(oldCenter + uy * (transformHeight * 0.5f)) - newCenter;

        transformCenter = newCenter;
        transformWidth = std::max(2.0f, newRight.length() * 2.0f);
        transformHeight = std::max(2.0f, newDown.length() * 2.0f);
        transformAngleDeg = std::atan2(newRight.y, newRight.x) * 180.0f / 3.14159265358979323846f;

        // If whole-image flip inverted handedness, mirror sourcePatch vertically so pixels stay true
        const float det = newRight.x * newDown.y - newRight.y * newDown.x;
        if (det < 0.0f && sourcePatch.isValid()) {
            ImageTransform flipPatch;
            flipPatch.flipV = true;
            sourcePatch = applyTransformToBuffer(sourcePatch, flipPatch);
        }

        if (!sourceCutoutRect.isEmpty()) {
            const Vec2 p0 = mapPt({static_cast<float>(sourceCutoutRect.x), static_cast<float>(sourceCutoutRect.y)});
            const Vec2 p1 = mapPt({static_cast<float>(sourceCutoutRect.right()), static_cast<float>(sourceCutoutRect.bottom())});
            const int nx0 = static_cast<int>(std::round(std::min(p0.x, p1.x)));
            const int ny0 = static_cast<int>(std::round(std::min(p0.y, p1.y)));
            const int nx1 = static_cast<int>(std::round(std::max(p0.x, p1.x)));
            const int ny1 = static_cast<int>(std::round(std::max(p0.y, p1.y)));
            sourceCutoutRect = {nx0, ny0, std::max(0, nx1 - nx0), std::max(0, ny1 - ny0)};
        }
    } else if ((kind == AnnotationKind::Rect || kind == AnnotationKind::Ellipse || kind == AnnotationKind::Pixelate) &&
               std::abs(transformAngleDeg) > 0.005f) {
        const RectF r = RectF{start.x, start.y, end.x, end.y}.normalized();
        const Vec2 oldC{(r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f};
        const float rad = transformAngleDeg * kDegToRad;
        const Vec2 ux{std::cos(rad), std::sin(rad)};
        const Vec2 uy{-std::sin(rad), std::cos(rad)};
        const Vec2 newC = mapPt(oldC);
        const Vec2 newR = mapPt(oldC + ux * (r.width() * 0.5f)) - newC;
        const Vec2 newD = mapPt(oldC + uy * (r.height() * 0.5f)) - newC;
        const float nhw = std::max(1.0f, newR.length());
        const float nhh = std::max(1.0f, newD.length());
        start = {newC.x - nhw, newC.y - nhh};
        end = {newC.x + nhw, newC.y + nhh};
        transformAngleDeg = normalizeDeg(std::atan2(newR.y, newR.x) * kRadToDeg);
    } else if (kind == AnnotationKind::Text && std::abs(transformAngleDeg) > 0.005f) {
        const float rad = transformAngleDeg * kDegToRad;
        const Vec2 ux{std::cos(rad), std::sin(rad)};
        const Vec2 newStart = mapPt(start);
        const Vec2 newDir = mapPt(start + ux * 10.0f) - newStart;
        start = newStart;
        end = mapPt(end);
        transformAngleDeg = normalizeDeg(std::atan2(newDir.y, newDir.x) * kRadToDeg);
    }

    if (!((kind == AnnotationKind::Rect || kind == AnnotationKind::Ellipse || kind == AnnotationKind::Pixelate ||
           kind == AnnotationKind::Text) && std::abs(transformAngleDeg) > 0.005f)) {
        start = mapPt(start);
        end = mapPt(end);
    }
    for (auto& pt : points) {
        pt = mapPt(pt);
    }

    const float scale = ImageTransform::scalarScaleBetween(from, to, rawW, rawH);
    if (std::abs(scale - 1.0f) > 1e-4f) {
        strokeWidth = std::clamp(strokeWidth * scale, 1.0f, 512.0f);
        fontSize = std::clamp(fontSize * scale, 8.0f, 256.0f);
        pixelateBlockSize = std::clamp(static_cast<int>(std::round(static_cast<float>(pixelateBlockSize) * scale)), 2, 128);
    }

    for (auto& ms : maskStrokes) {
        if (std::abs(scale - 1.0f) > 1e-4f) {
            ms.radius = std::clamp(ms.radius * scale, 1.5f, 512.0f);
        }
        for (auto& pt : ms.points) {
            pt = mapPt(pt);
        }
    }
}

std::vector<ControlHandle> Annotation::controlHandles() const {
    std::vector<ControlHandle> handles;
    if (kind == AnnotationKind::Arrow || kind == AnnotationKind::Line) {
        handles.push_back({HandleKind::Start, start});
        handles.push_back({HandleKind::End, end});
    } else if (kind == AnnotationKind::Rect ||
               kind == AnnotationKind::Ellipse ||
               kind == AnnotationKind::Pixelate) {
        const RectF r = RectF{start.x, start.y, end.x, end.y}.normalized();
        const Vec2 ctr{(r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f};
        handles.push_back({HandleKind::TopLeft, rotatePointAround({r.left, r.top}, ctr, transformAngleDeg)});
        handles.push_back({HandleKind::TopRight, rotatePointAround({r.right, r.top}, ctr, transformAngleDeg)});
        handles.push_back({HandleKind::BottomLeft, rotatePointAround({r.left, r.bottom}, ctr, transformAngleDeg)});
        handles.push_back({HandleKind::BottomRight, rotatePointAround({r.right, r.bottom}, ctr, transformAngleDeg)});
    }
    return handles;
}

HandleKind Annotation::hitTestHandle(Vec2 point, float handleRadius) const noexcept {
    const float r = std::max(4.0f, handleRadius);
    for (const auto& h : controlHandles()) {
        if ((point - h.pos).length() <= r) {
            return h.kind;
        }
    }
    return HandleKind::None;
}

void Annotation::reshapeFrom(const Annotation& orig, HandleKind handle, Vec2 newPos, bool constrainShift) noexcept {
    if (handle == HandleKind::None || handle == HandleKind::Move) return;

    if (orig.kind == AnnotationKind::Arrow || orig.kind == AnnotationKind::Line) {
        if (handle == HandleKind::Start) {
            end = orig.end;
            start = constrainShift ? snapAngle45(orig.end, newPos) : newPos;
        } else if (handle == HandleKind::End) {
            start = orig.start;
            end = constrainShift ? snapAngle45(orig.start, newPos) : newPos;
        } else {
            return;
        }

        // Dynamically remap attached eraser mask strokes via an exact drift-free 2D similarity transform
        // from orig's (start -> end) frame into the new (start -> end) frame!
        maskStrokes.clear();
        maskStrokes.reserve(orig.maskStrokes.size());
        const Vec2 d0 = orig.end - orig.start;
        const float l0 = d0.length();
        const Vec2 d1 = end - start;
        const float l1 = d1.length();
        if (l0 > 1e-3f && l1 > 1e-3f) {
            const Vec2 u0{d0.x / l0, d0.y / l0};
            const Vec2 v0{-u0.y, u0.x};
            const Vec2 u1{d1.x / l1, d1.y / l1};
            const Vec2 v1{-u1.y, u1.x};
            const float scale = l1 / l0;

            for (const auto& ms : orig.maskStrokes) {
                MaskStroke mapped;
                mapped.radius = std::clamp(ms.radius * scale, 1.5f, 512.0f);
                mapped.points.reserve(ms.points.size());
                for (const auto& p : ms.points) {
                    const Vec2 rel = p - orig.start;
                    const float along = (rel.x * u0.x + rel.y * u0.y) * scale;
                    const float across = (rel.x * v0.x + rel.y * v0.y) * scale;
                    mapped.points.push_back({
                        start.x + u1.x * along + v1.x * across,
                        start.y + u1.y * along + v1.y * across,
                    });
                }
                maskStrokes.push_back(std::move(mapped));
            }
        } else {
            maskStrokes = orig.maskStrokes;
        }
        return;
    }

    if (orig.kind == AnnotationKind::Rect ||
        orig.kind == AnnotationKind::Ellipse ||
        orig.kind == AnnotationKind::Pixelate) {
        const RectF origBox = RectF{orig.start.x, orig.start.y, orig.end.x, orig.end.y}.normalized();
        const Vec2 origCtr{(origBox.left + origBox.right) * 0.5f, (origBox.top + origBox.bottom) * 0.5f};
        const bool isRot = std::abs(orig.transformAngleDeg) > 0.005f;
        const Vec2 localNewPos = isRot ? rotatePointAround(newPos, origCtr, -orig.transformAngleDeg) : newPos;
        Vec2 anchor{};
        Vec2 origCorner{};
        switch (handle) {
            case HandleKind::TopLeft:
                anchor = {origBox.right, origBox.bottom};
                origCorner = {origBox.left, origBox.top};
                break;
            case HandleKind::TopRight:
                anchor = {origBox.left, origBox.bottom};
                origCorner = {origBox.right, origBox.top};
                break;
            case HandleKind::BottomLeft:
                anchor = {origBox.right, origBox.top};
                origCorner = {origBox.left, origBox.bottom};
                break;
            case HandleKind::BottomRight:
                anchor = {origBox.left, origBox.top};
                origCorner = {origBox.right, origBox.bottom};
                break;
            default:
                return;
        }

        const Vec2 moved = constrainShift ? constrainSquare(anchor, localNewPos) : localNewPos;
        const RectF newBox = RectF{anchor.x, anchor.y, moved.x, moved.y}.normalized();
        if (isRot) {
            const Vec2 localNewCtr{(newBox.left + newBox.right) * 0.5f, (newBox.top + newBox.bottom) * 0.5f};
            const Vec2 worldNewCtr = rotatePointAround(localNewCtr, origCtr, orig.transformAngleDeg);
            const float hw = newBox.width() * 0.5f;
            const float hh = newBox.height() * 0.5f;
            start = {worldNewCtr.x - hw, worldNewCtr.y - hh};
            end = {worldNewCtr.x + hw, worldNewCtr.y + hh};
        } else {
            start = {newBox.left, newBox.top};
            end = {newBox.right, newBox.bottom};
        }

        maskStrokes.clear();
        maskStrokes.reserve(orig.maskStrokes.size());
        const float origDx = origCorner.x - anchor.x;
        const float origDy = origCorner.y - anchor.y;
        const float newDx = moved.x - anchor.x;
        const float newDy = moved.y - anchor.y;
        if (std::abs(origDx) > 1e-3f && std::abs(origDy) > 1e-3f) {
            const float sx = std::abs(newDx / origDx);
            const float sy = std::abs(newDy / origDy);
            const float radScale = std::sqrt(std::max(0.01f, sx * sy));
            for (const auto& ms : orig.maskStrokes) {
                MaskStroke mapped;
                mapped.radius = std::clamp(ms.radius * radScale, 1.5f, 512.0f);
                mapped.points.reserve(ms.points.size());
                for (const auto& p : ms.points) {
                    const Vec2 lp = isRot ? rotatePointAround(p, origCtr, -orig.transformAngleDeg) : p;
                    const float fx = (lp.x - anchor.x) / origDx;
                    const float fy = (lp.y - anchor.y) / origDy;
                    const Vec2 localMapped{anchor.x + fx * newDx, anchor.y + fy * newDy};
                    mapped.points.push_back(isRot ? rotatePointAround(localMapped, origCtr, orig.transformAngleDeg) : localMapped);
                }
                maskStrokes.push_back(std::move(mapped));
            }
        } else {
            maskStrokes = orig.maskStrokes;
        }
    }
}

} // namespace fastsnip
