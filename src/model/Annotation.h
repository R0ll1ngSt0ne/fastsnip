#pragma once

#include "capture/CapturedFrame.h"
#include "model/Geometry.h"

#include <cstdint>
#include <string>
#include <vector>

namespace fastsnip {

enum class ToolKind {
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
    CloneStamp,       // Non-destructive feathered clone stamp (Alt+Click sets source, drag paints)
    Transform,        // Visual arbitrary Free Transform (rotate / translate / scale with editable boxes)
    EraseAnnotation, // Selective circular drawing eraser (non-destructive dynamic mask on any vector layer)
    EraseWholeObject, // Deletes entire touched annotation object
    ErasePixel,       // Carves transparent circular holes in base image pixels
    Crop,
    Tear,
};

struct MaskStroke {
    float radius = 10.0f;
    std::vector<Vec2> points;
};

enum class HandleKind {
    None = 0,
    Move,
    Start,
    End,
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
};

struct ControlHandle {
    HandleKind kind = HandleKind::None;
    Vec2 pos{};
};

enum class AnnotationKind {
    Pen,
    Highlighter,
    Arrow,
    Line,
    Rect,
    Ellipse,
    Text,
    StepBadge,
    Pixelate,
    PixelErase,
    CloneStamp,
    TransformedRegion,
};

struct Annotation {
    uint64_t id = 0;
    AnnotationKind kind = AnnotationKind::Pen;
    bool visible = true;
    ColorRGBA color{255, 69, 58, 255};
    float strokeWidth = 4.0f;
    bool filled = false;

    Vec2 start{};
    Vec2 end{};
    std::vector<Vec2> points;

    // Text properties
    std::wstring text;
    float fontSize = 22.0f;
    bool bold = true;
    bool textBackdrop = true;

    // Step badge properties
    int stepNumber = 1;

    // Pixelate properties
    int pixelateBlockSize = 12;

    // Clone Stamp properties (source sample point = destination point + cloneSourceOffset)
    Vec2 cloneSourceOffset{};
    float cloneSoftness = 0.35f; // [0.0..0.95] feathered edge ratio

    // Visual Free Transform properties (lossless original patch rendered with arbitrary angle/scale/translation)
    Vec2 transformCenter{};
    float transformWidth = 0.0f;
    float transformHeight = 0.0f;
    float transformAngleDeg = 0.0f;
    PixelRect sourceCutoutRect{};
    bool eraseSourceCutout = true;
    FrameBuffer sourcePatch{};

    // Non-destructive circular eraser mask strokes attached to this annotation
    // (dynamically clips the rendered vector even after future moves, resizes, or width changes).
    std::vector<MaskStroke> maskStrokes;

    RectF boundingBox() const noexcept;
    bool hitTest(Vec2 point, float tolerance = 6.0f) const noexcept;
    void translate(Vec2 delta) noexcept;
    void shiftCanvasOrigin(Vec2 delta) noexcept;
    void remapByTransform(
        const struct ImageTransform& from,
        const struct ImageTransform& to,
        int rawW,
        int rawH) noexcept;
    std::vector<ControlHandle> controlHandles() const;
    HandleKind hitTestHandle(Vec2 point, float handleRadius) const noexcept;
    void reshapeFrom(const Annotation& orig, HandleKind handle, Vec2 newPos, bool constrainShift) noexcept;
};

} // namespace fastsnip
