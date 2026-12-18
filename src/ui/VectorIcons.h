#pragma once

#include <d2d1.h>

namespace fastsnip {

// Semantic vector icon identifiers rendered on a unified 24x24 optical viewBox.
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

// Standardized semantic icon dimensions (in DIPs) so icon scale is uniform across
// toolbars, pill buttons, menus, panel headers, and inline controls.
namespace IconSize {
inline constexpr float kToolbar = 20.0f; // Primary icon-only toolbar & floating bar buttons
inline constexpr float kButton = 18.0f;  // Icon + label pills (Copy, Save, Markup, Edit) & compact bars
inline constexpr float kMenu = 16.0f;    // Dropdown menus, panel headers, panel action buttons, Close (X)
inline constexpr float kSmall = 14.0f;   // Inline row utilities (layer eye/delete, card trash, lock)
} // namespace IconSize

inline D2D1_RECT_F centeredIconBox(float cx, float cy, float sizeDip) noexcept {
    const float half = sizeDip * 0.5f;
    return D2D1::RectF(cx - half, cy - half, cx + half, cy + half);
}

inline D2D1_RECT_F centeredIconBox(D2D1_RECT_F container, float sizeDip) noexcept {
    return centeredIconBox(
        (container.left + container.right) * 0.5f,
        (container.top + container.bottom) * 0.5f,
        sizeDip);
}

// Draws a crisp DPI-independent Direct2D vector icon centered inside the largest square
// fitting `box`, authored on a normalized 24x24 optical grid with round caps/joins and
// true geometric arcs & cubic Bezier curves.
void drawVectorIcon(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    IconId icon,
    D2D1_RECT_F box,
    ID2D1Brush* brush);

} // namespace fastsnip
