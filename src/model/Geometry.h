#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fastsnip {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    Vec2 operator+(const Vec2& o) const noexcept { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const noexcept { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const noexcept { return {x * s, y * s}; }

    float length() const noexcept { return std::sqrt(x * x + y * y); }
    float lengthSq() const noexcept { return x * x + y * y; }
};

struct RectF {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;

    float width() const noexcept { return right - left; }
    float height() const noexcept { return bottom - top; }
    bool isEmpty() const noexcept { return width() <= 0.0f || height() <= 0.0f; }

    RectF normalized() const noexcept {
        return {
            std::min(left, right),
            std::min(top, bottom),
            std::max(left, right),
            std::max(top, bottom),
        };
    }

    RectF expanded(float pad) const noexcept {
        return {left - pad, top - pad, right + pad, bottom + pad};
    }

    bool contains(Vec2 p) const noexcept {
        return p.x >= left && p.x <= right && p.y >= top && p.y <= bottom;
    }
};

struct ColorRGBA {
    uint8_t r = 255;
    uint8_t g = 59;
    uint8_t b = 48;
    uint8_t a = 255;

    float rf() const noexcept { return static_cast<float>(r) / 255.0f; }
    float gf() const noexcept { return static_cast<float>(g) / 255.0f; }
    float bf() const noexcept { return static_cast<float>(b) / 255.0f; }
    float af() const noexcept { return static_cast<float>(a) / 255.0f; }

    bool operator==(const ColorRGBA& o) const noexcept {
        return r == o.r && g == o.g && b == o.b && a == o.a;
    }
};

inline float distancePointToSegment(Vec2 p, Vec2 a, Vec2 b) noexcept {
    const Vec2 ab = b - a;
    const float lenSq = ab.lengthSq();
    if (lenSq < 1e-6f) {
        return (p - a).length();
    }
    const float t = std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / lenSq, 0.0f, 1.0f);
    const Vec2 proj{a.x + ab.x * t, a.y + ab.y * t};
    return (p - proj).length();
}

inline Vec2 snapAngle45(Vec2 start, Vec2 end) noexcept {
    const Vec2 d = end - start;
    const float len = d.length();
    if (len < 1e-4f) return end;
    constexpr float kPi = 3.14159265358979323846f;
    const float angle = std::atan2(d.y, d.x);
    const float step = kPi / 4.0f;
    const float snapped = std::round(angle / step) * step;
    return {start.x + std::cos(snapped) * len, start.y + std::sin(snapped) * len};
}

inline Vec2 constrainSquare(Vec2 start, Vec2 end) noexcept {
    const float dx = end.x - start.x;
    const float dy = end.y - start.y;
    const float side = std::max(std::abs(dx), std::abs(dy));
    return {
        start.x + (dx >= 0.0f ? side : -side),
        start.y + (dy >= 0.0f ? side : -side),
    };
}

} // namespace fastsnip
