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
}

} // namespace fastsnip
