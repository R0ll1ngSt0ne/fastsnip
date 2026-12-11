#include "model/Annotation.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fastsnip {

RectF Annotation::boundingBox() const noexcept {
    switch (kind) {
        case AnnotationKind::Pen:
        case AnnotationKind::Highlighter:
        case AnnotationKind::PixelErase: {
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
            const float pad = strokeWidth * 0.5f;
            return {minX - pad, minY - pad, maxX + pad, maxY + pad};
        }
        case AnnotationKind::Arrow:
        case AnnotationKind::Line: {
            RectF r = RectF{start.x, start.y, end.x, end.y}.normalized();
            const float pad = std::max(strokeWidth, kind == AnnotationKind::Arrow ? strokeWidth * 2.5f : strokeWidth);
            return r.expanded(pad);
        }
        case AnnotationKind::Rect:
        case AnnotationKind::Ellipse:
        case AnnotationKind::Pixelate: {
            return RectF{start.x, start.y, end.x, end.y}.normalized().expanded(strokeWidth * 0.5f);
        }
        case AnnotationKind::Text: {
            // Estimate bounding box from line count and longest line; renderer computes exact layout
            size_t lines = 1;
            size_t maxCols = 0;
            size_t curCols = 0;
            for (wchar_t ch : text) {
                if (ch == L'\n') {
                    ++lines;
                    maxCols = std::max(maxCols, curCols);
                    curCols = 0;
                } else if (ch != L'\r') {
                    ++curCols;
                }
            }
            maxCols = std::max(maxCols, curCols);
            const float estW = std::max(48.0f, static_cast<float>(maxCols) * fontSize * 0.62f + 16.0f);
            const float estH = std::max(fontSize * 1.4f, static_cast<float>(lines) * fontSize * 1.32f + 12.0f);
            return {start.x - 6.0f, start.y - 4.0f, start.x + estW, start.y + estH};
        }
        case AnnotationKind::StepBadge: {
            const float r = std::max(14.0f, strokeWidth * 2.6f);
            return {start.x - r, start.y - r, start.x + r, start.y + r};
        }
    }
    return {};
}

bool Annotation::hitTest(Vec2 point, float tolerance) const noexcept {
    const float hitTol = std::max(tolerance, strokeWidth * 0.6f + 4.0f);
    switch (kind) {
        case AnnotationKind::Pen:
        case AnnotationKind::Highlighter:
        case AnnotationKind::PixelErase: {
            if (points.empty()) return false;
            if (points.size() == 1) {
                return (point - points[0]).length() <= hitTol;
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
            if (filled) {
                return r.expanded(tolerance).contains(point);
            }
            const bool inOuter = r.expanded(hitTol).contains(point);
            const RectF inner{r.left + hitTol, r.top + hitTol, r.right - hitTol, r.bottom - hitTol};
            const bool inInner = !inner.isEmpty() && inner.contains(point);
            return inOuter && !inInner;
        }
        case AnnotationKind::Ellipse: {
            const RectF r = RectF{start.x, start.y, end.x, end.y}.normalized();
            const float rx = std::max(1.0f, r.width() * 0.5f);
            const float ry = std::max(1.0f, r.height() * 0.5f);
            const float cx = (r.left + r.right) * 0.5f;
            const float cy = (r.top + r.bottom) * 0.5f;
            const float nx = (point.x - cx) / rx;
            const float ny = (point.y - cy) / ry;
            const float dist = std::sqrt(nx * nx + ny * ny);
            if (filled) return dist <= 1.05f;
            const float band = hitTol / std::max(8.0f, std::min(rx, ry));
            return std::abs(dist - 1.0f) <= band;
        }
        case AnnotationKind::Text:
        case AnnotationKind::Pixelate: {
            return boundingBox().expanded(tolerance).contains(point);
        }
        case AnnotationKind::StepBadge: {
            const float r = std::max(14.0f, strokeWidth * 2.6f) + tolerance;
            return (point - start).length() <= r;
        }
    }
    return false;
}

void Annotation::translate(Vec2 delta) noexcept {
    start = start + delta;
    end = end + delta;
    for (auto& pt : points) {
        pt = pt + delta;
    }
    for (auto& ms : maskStrokes) {
        for (auto& pt : ms.points) {
            pt = pt + delta;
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
        handles.push_back({HandleKind::TopLeft, {r.left, r.top}});
        handles.push_back({HandleKind::TopRight, {r.right, r.top}});
        handles.push_back({HandleKind::BottomLeft, {r.left, r.bottom}});
        handles.push_back({HandleKind::BottomRight, {r.right, r.bottom}});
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

        const Vec2 moved = constrainShift ? constrainSquare(anchor, newPos) : newPos;
        const RectF newBox = RectF{anchor.x, anchor.y, moved.x, moved.y}.normalized();
        start = {newBox.left, newBox.top};
        end = {newBox.right, newBox.bottom};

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
                    const float fx = (p.x - anchor.x) / origDx;
                    const float fy = (p.y - anchor.y) / origDy;
                    mapped.points.push_back({
                        anchor.x + fx * newDx,
                        anchor.y + fy * newDy,
                    });
                }
                maskStrokes.push_back(std::move(mapped));
            }
        } else {
            maskStrokes = orig.maskStrokes;
        }
    }
}

} // namespace fastsnip
