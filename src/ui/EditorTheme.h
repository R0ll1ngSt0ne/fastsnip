#pragma once

#include "model/Geometry.h"

#include <array>
#include <d2d1.h>

namespace fastsnip {

enum class IconId {
    Select,
    Pen,
    Highlighter,
    Arrow,
    Line,
    Rect,
    Ellipse,
    Text,
    StepBadge,
    Pixelate,
    Eraser,
    Crop,
    Tear,
    Undo,
    Redo,
    Copy,
    Save,
    ContactSheet,
    SaveAll,
    Gif,
    Play,
    Pause,
    Trash,
    Grid,
    Settings,
    Recents,
    Folder,
    ColorPicker,
};

struct EditorPalette {
    static constexpr D2D1_COLOR_F kWindowBg = {0.09f, 0.10f, 0.13f, 1.0f};
    static constexpr D2D1_COLOR_F kBarBg = {0.12f, 0.14f, 0.18f, 1.0f};
    static constexpr D2D1_COLOR_F kSubBarBg = {0.10f, 0.12f, 0.16f, 1.0f};
    static constexpr D2D1_COLOR_F kBorder = {0.22f, 0.25f, 0.32f, 1.0f};
    static constexpr D2D1_COLOR_F kBtnHover = {0.20f, 0.24f, 0.31f, 1.0f};
    static constexpr D2D1_COLOR_F kBtnActive = {0.14f, 0.45f, 0.78f, 1.0f};
    static constexpr D2D1_COLOR_F kAccent = {0.20f, 0.72f, 1.0f, 1.0f};
    static constexpr D2D1_COLOR_F kPrimaryBtn = {0.14f, 0.52f, 0.90f, 1.0f};
    static constexpr D2D1_COLOR_F kPrimaryBtnHover = {0.20f, 0.60f, 0.98f, 1.0f};
    static constexpr D2D1_COLOR_F kText = {0.93f, 0.95f, 0.98f, 1.0f};
    static constexpr D2D1_COLOR_F kMutedText = {0.62f, 0.68f, 0.78f, 1.0f};
    static constexpr D2D1_COLOR_F kSuccess = {0.18f, 0.78f, 0.45f, 1.0f};

    static constexpr std::array<ColorRGBA, 8> kSwatches = {{
        {255, 59, 48, 255},   // Red
        {255, 214, 10, 255},  // Yellow
        {48, 209, 88, 255},   // Green
        {50, 173, 230, 255},  // Cyan
        {255, 159, 10, 255},  // Orange
        {255, 55, 95, 255},   // Magenta
        {255, 255, 255, 255}, // White
        {20, 22, 28, 255},    // Black
    }};

    static constexpr std::array<const wchar_t*, 8> kSwatchNames = {{
        L"Red",
        L"Yellow",
        L"Green",
        L"Cyan",
        L"Orange",
        L"Magenta",
        L"White",
        L"Black",
    }};

    static constexpr std::array<float, 5> kStrokeWidths = {{2.0f, 4.0f, 7.0f, 12.0f, 20.0f}};
};

// Draws a crisp Direct2D geometric vector icon centered in `box` (zero bitmap/emoji dependency).
void drawVectorIcon(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    IconId icon,
    D2D1_RECT_F box,
    ID2D1Brush* brush);

} // namespace fastsnip
