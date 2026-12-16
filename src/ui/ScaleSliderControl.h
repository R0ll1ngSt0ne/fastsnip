#pragma once

#include <array>
#include <windows.h>

namespace fastsnip {

// Custom-themed Win32 horizontal drag bar for scaling percentages (10%..400%)
// with clickable & magnetic preset snap ticks (25, 50, 75, 100, 150, 200, 300, 400%).
// Sends WM_COMMAND with MAKEWPARAM(controlId, kNotifyChanged) to parent on drag/click/key.
class ScaleSliderControl {
public:
    static constexpr int kMinPercent = 10;
    static constexpr int kMaxPercent = 400;
    static constexpr WORD kNotifyChanged = 1;
    static constexpr std::array<int, 8> kPresetPercents = {25, 50, 75, 100, 150, 200, 300, 400};

    // Pure piecewise-linear mapping & magnetic snapping (unit-tested).
    static double percentToNorm(double percent) noexcept;
    static double normToPercent(double norm) noexcept;
    static int snapPercentFromNorm(double norm, float trackWidthPx, bool disableSnap) noexcept;

    // Creates a themed child slider HWND. Ownership is tied to the HWND lifetime.
    static HWND create(
        HWND parent,
        int controlId,
        int x,
        int y,
        int w,
        int h,
        int initialPercent,
        bool darkMode);

    static void setPercent(HWND sliderHwnd, int percent) noexcept;
    static int getPercent(HWND sliderHwnd) noexcept;
};

} // namespace fastsnip
