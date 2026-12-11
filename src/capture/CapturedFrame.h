#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace fastsnip {

struct PixelRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool isEmpty() const noexcept { return width <= 0 || height <= 0; }
    int right() const noexcept { return x + width; }
    int bottom() const noexcept { return y + height; }

    static PixelRect fromPoints(int x1, int y1, int x2, int y2) noexcept {
        const int left = std::min(x1, x2);
        const int top = std::min(y1, y2);
        const int right = std::max(x1, x2);
        const int bottom = std::max(y1, y2);
        return {left, top, right - left, bottom - top};
    }

    PixelRect clampedTo(int maxW, int maxH) const noexcept {
        if (maxW <= 0 || maxH <= 0) return {};
        const int l = std::clamp(x, 0, maxW);
        const int t = std::clamp(y, 0, maxH);
        const int r = std::clamp(x + width, 0, maxW);
        const int b = std::clamp(y + height, 0, maxH);
        return {l, t, std::max(0, r - l), std::max(0, b - t)};
    }
};

struct FrameBuffer {
    int width = 0;
    int height = 0;
    int stride = 0; // bytes per row (width * 4), BGRA8 top-down
    std::vector<uint8_t> pixels;
    uint64_t timestampUs = 0;
    PixelRect virtualOrigin{}; // original virtual desktop bounds

    bool isValid() const noexcept {
        return width > 0 && height > 0 && stride >= width * 4 &&
               pixels.size() >= static_cast<size_t>(stride) * static_cast<size_t>(height);
    }

    void allocate(int w, int h) {
        width = std::max(0, w);
        height = std::max(0, h);
        stride = width * 4;
        pixels.resize(static_cast<size_t>(stride) * static_cast<size_t>(height));
    }

    void clear(uint8_t b, uint8_t g, uint8_t r, uint8_t a) {
        if (!isValid()) return;
        for (int y = 0; y < height; ++y) {
            uint8_t* row = pixels.data() + static_cast<size_t>(y) * stride;
            for (int x = 0; x < width; ++x) {
                row[x * 4 + 0] = b;
                row[x * 4 + 1] = g;
                row[x * 4 + 2] = r;
                row[x * 4 + 3] = a;
            }
        }
    }

    FrameBuffer crop(const PixelRect& rect) const {
        FrameBuffer out;
        if (!isValid()) return out;
        const PixelRect c = rect.clampedTo(width, height);
        if (c.isEmpty()) return out;

        out.allocate(c.width, c.height);
        out.timestampUs = timestampUs;
        out.virtualOrigin = {virtualOrigin.x + c.x, virtualOrigin.y + c.y, c.width, c.height};

        const size_t copyBytes = static_cast<size_t>(c.width) * 4;
        for (int row = 0; row < c.height; ++row) {
            const uint8_t* srcRow =
                pixels.data() + static_cast<size_t>(c.y + row) * stride + static_cast<size_t>(c.x) * 4;
            uint8_t* dstRow = out.pixels.data() + static_cast<size_t>(row) * out.stride;
            std::memcpy(dstRow, srcRow, copyBytes);
        }
        return out;
    }

    // Returns 0xAARRGGBB packed color for inspection
    uint32_t sampleArgb(int x, int y) const noexcept {
        if (!isValid() || x < 0 || y < 0 || x >= width || y >= height) return 0;
        const uint8_t* p = pixels.data() + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4;
        const uint32_t b = p[0];
        const uint32_t g = p[1];
        const uint32_t r = p[2];
        const uint32_t a = p[3];
        return (a << 24) | (r << 16) | (g << 8) | b;
    }
};

struct MonitorRect {
    PixelRect bounds;
    bool isPrimary = false;
};

struct CaptureSession {
    std::vector<FrameBuffer> frames;
    PixelRect virtualDesktop{};
    std::vector<MonitorRect> monitors;
    int targetFps = 30;
    double captureLatencyMs = 0.0;

    bool empty() const noexcept { return frames.empty(); }
};

} // namespace fastsnip
