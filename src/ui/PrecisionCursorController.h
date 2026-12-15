#pragma once

#include <algorithm>
#include <cmath>

namespace fastsnip {

struct PrecisionMoveResult {
    int cursorX = 0;
    int cursorY = 0;
    bool moved = false;
    bool shouldWarpOsCursor = false;
};

// Pure sub-pixel slow-motion cursor controller for pixel-accurate region selection.
// Scales Windows pointer deltas by a configurable factor (default 0.20x = 5:1 slowdown)
// with symmetric fractional accumulation so single-pixel physical nudges advance smoothly
// without mutating global Windows mouse speed settings.
class PrecisionCursorController {
public:
    static constexpr float kDefaultScale = 0.20f;
    static constexpr float kMinScale = 0.05f;
    static constexpr float kMaxScale = 1.0f;

    explicit PrecisionCursorController(float scale = kDefaultScale) noexcept
        : scale_(std::clamp(scale, kMinScale, kMaxScale)) {}

    bool isActive() const noexcept { return active_; }
    float scale() const noexcept { return scale_; }
    int cursorX() const noexcept { return cursorX_; }
    int cursorY() const noexcept { return cursorY_; }

    void setScale(float scale) noexcept {
        scale_ = std::clamp(scale, kMinScale, kMaxScale);
    }

    void reset(int x = 0, int y = 0) noexcept {
        active_ = false;
        cursorX_ = x;
        cursorY_ = y;
        subX_ = static_cast<double>(x);
        subY_ = static_cast<double>(y);
        expectedOsX_ = x;
        expectedOsY_ = y;
    }

    // Engages or disengages slow-motion mode anchored seamlessly at the current pixel.
    // Returns true if the active state changed.
    bool setActive(bool active, int curX, int curY) noexcept {
        if (active == active_) return false;
        active_ = active;
        if (active_) {
            cursorX_ = curX;
            cursorY_ = curY;
            subX_ = static_cast<double>(curX);
            subY_ = static_cast<double>(curY);
            expectedOsX_ = curX;
            expectedOsY_ = curY;
        } else {
            subX_ = static_cast<double>(cursorX_);
            subY_ = static_cast<double>(cursorY_);
            expectedOsX_ = cursorX_;
            expectedOsY_ = cursorY_;
        }
        return true;
    }

    // Processes an incoming client-local OS pointer coordinate (osX, osY) clamped to [0..maxW-1] x [0..maxH-1].
    PrecisionMoveResult onOsMouseMove(int osX, int osY, int maxW, int maxH) noexcept {
        const int limitX = std::max(0, maxW - 1);
        const int limitY = std::max(0, maxH - 1);
        osX = std::clamp(osX, 0, limitX);
        osY = std::clamp(osY, 0, limitY);

        if (!active_) {
            const bool changed = (osX != cursorX_ || osY != cursorY_);
            cursorX_ = osX;
            cursorY_ = osY;
            subX_ = static_cast<double>(osX);
            subY_ = static_cast<double>(osY);
            expectedOsX_ = osX;
            expectedOsY_ = osY;
            return {cursorX_, cursorY_, changed, false};
        }

        const int dx = osX - expectedOsX_;
        const int dy = osY - expectedOsY_;
        if (dx == 0 && dy == 0) {
            // Self-generated WM_MOUSEMOVE echo from our own SetCursorPos sync — ignore cleanly.
            return {cursorX_, cursorY_, false, false};
        }

        subX_ = std::clamp(subX_ + static_cast<double>(dx) * static_cast<double>(scale_), 0.0, static_cast<double>(limitX));
        subY_ = std::clamp(subY_ + static_cast<double>(dy) * static_cast<double>(scale_), 0.0, static_cast<double>(limitY));

        const int nextX = std::clamp(static_cast<int>(std::llround(subX_)), 0, limitX);
        const int nextY = std::clamp(static_cast<int>(std::llround(subY_)), 0, limitY);
        const bool moved = (nextX != cursorX_ || nextY != cursorY_);
        cursorX_ = nextX;
        cursorY_ = nextY;

        // Keep OS cursor synced to (cursorX_, cursorY_) so clicks and Alt-release have 0 px jump.
        const bool shouldWarp = (osX != cursorX_ || osY != cursorY_);
        expectedOsX_ = cursorX_;
        expectedOsY_ = cursorY_;
        return {cursorX_, cursorY_, moved, shouldWarp};
    }

private:
    float scale_ = kDefaultScale;
    bool active_ = false;
    int cursorX_ = 0;
    int cursorY_ = 0;
    double subX_ = 0.0;
    double subY_ = 0.0;
    int expectedOsX_ = 0;
    int expectedOsY_ = 0;
};

} // namespace fastsnip
