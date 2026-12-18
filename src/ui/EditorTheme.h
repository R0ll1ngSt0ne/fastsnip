#pragma once

#include "model/Geometry.h"

#include <array>
#include <d2d1.h>
#include <windows.h>

namespace fastsnip {

enum class ThemeMode : int {
    System = 0, // Tracks Windows AppsUseLightTheme live
    Light = 1,
    Dark = 2,
};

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
    CloneStamp,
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
    // Menu & configurable toolbar action icons
    TransformRegion,
    Resize,
    RotateCW,
    RotateCCW,
    Rotate180,
    FlipH,
    FlipV,
    ResetTransform,
    Print,
    Info,
    Paste,
    Fullscreen,
    NewSnip,
    ZoomIn,
    ZoomOut,
    Zoom100,
    ZoomFit,
    Keyboard,
    Update,
    CloseIcon,
    SelectAllIcon,
    ArrowLeft,
    ArrowRight,
    Layers,
    Eye,
    EyeOff,
    MoveUp,
    MoveDown,
    Lock,
    // PDF Reader vector icons
    Sidebar,
    Search,
    Bookmark,
    SinglePage,
    ContinuousScroll,
    TwoPageSpread,
    FitWidth,
    Moon,
    PdfDoc,
};

// Complete semantic UI palette for Light and Dark modes (WCAG AA contrast verified in both).
struct UiPalette {
    bool isDark = true;

    // Surfaces
    D2D1_COLOR_F windowBg{};
    D2D1_COLOR_F barBg{};
    D2D1_COLOR_F subBarBg{};
    D2D1_COLOR_F cardBg{};
    D2D1_COLOR_F inputBg{};
    D2D1_COLOR_F pillBg{};
    D2D1_COLOR_F rowHoverBg{};
    D2D1_COLOR_F btnBg{};
    D2D1_COLOR_F btnHover{};
    D2D1_COLOR_F btnActive{};
    D2D1_COLOR_F sidebarActiveBg{};

    // Borders & dividers
    D2D1_COLOR_F border{};
    D2D1_COLOR_F subtleLine{};

    // Accents & primary controls
    D2D1_COLOR_F accent{};
    D2D1_COLOR_F primaryBtn{};
    D2D1_COLOR_F primaryBtnHover{};
    D2D1_COLOR_F toggleTrackOff{};
    D2D1_COLOR_F toggleThumb{};
    D2D1_COLOR_F scrollbarThumb{};

    // Typography
    D2D1_COLOR_F text{};
    D2D1_COLOR_F mutedText{};
    D2D1_COLOR_F textOnAccent{};

    // Feedback, overlays & banners
    D2D1_COLOR_F success{};
    D2D1_COLOR_F toastBg{};
    D2D1_COLOR_F toastText{};
    D2D1_COLOR_F tooltipBg{};
    D2D1_COLOR_F tooltipText{};
    D2D1_COLOR_F badgeBg{};
    D2D1_COLOR_F badgeText{};
    D2D1_COLOR_F dangerBg{};
    D2D1_COLOR_F reviewBannerBg{};
    D2D1_COLOR_F pausedBannerBg{};
    D2D1_COLOR_F reviewNeutralBtn{};
    D2D1_COLOR_F reviewNeutralHover{};
    D2D1_COLOR_F reviewChipBg{};
    D2D1_COLOR_F reviewChipHover{};
    D2D1_COLOR_F reviewApproveBg{};
    D2D1_COLOR_F reviewApproveHover{};
    D2D1_COLOR_F reviewCancelHover{};

    // Canvas chrome
    D2D1_COLOR_F checkerLight{};
    D2D1_COLOR_F checkerDark{};
    D2D1_COLOR_F canvasShadow{};
    D2D1_COLOR_F gripLight{};
    D2D1_COLOR_F gripDark{};
    D2D1_COLOR_F swatchActiveRing{};
};

struct EditorPalette {
    static const UiPalette& darkPalette() noexcept;
    static const UiPalette& lightPalette() noexcept;
    static const UiPalette& paletteFor(bool isDark) noexcept;

    // Reads HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\AppsUseLightTheme.
    static bool querySystemPrefersLight() noexcept;
    static bool resolveIsDark(ThemeMode mode, bool systemPrefersLight) noexcept;

    static ThemeMode activeThemeMode() noexcept;
    static bool isDark() noexcept;
    static const UiPalette& current() noexcept;

    // Updates active theme mode & resolves palette immediately. Returns true if dark/light flipped.
    static bool setActiveThemeMode(ThemeMode mode) noexcept;
    // Re-queries Windows system preference (effective when mode == ThemeMode::System). Returns true if flipped.
    static bool refreshFromSystem() noexcept;

    // Applies DWMWA_USE_IMMERSIVE_DARK_MODE to any top-level Win32 window or modal dialog.
    static void applyWindowTitleBarTheme(HWND hwnd) noexcept;

    // WCAG 2.1 contrast ratio helper (used by automated Light/Dark accessibility unit tests).
    static float contrastRatio(D2D1_COLOR_F a, D2D1_COLOR_F b) noexcept;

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
