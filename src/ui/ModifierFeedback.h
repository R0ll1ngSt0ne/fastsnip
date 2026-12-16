#pragma once

#include "model/Annotation.h"
#include "ui/FreeTransformController.h"

#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

enum class ModifierTone {
    Accent,  // Blue/cyan informational modifier (Ctrl, Space)
    Amber,   // Warm constraint/snap/pick modifier (Shift snap/lock, Alt pick/precision)
    Emerald, // Smooth bypass modifier (Alt snap-bypass)
};

struct ModifierBadge {
    std::wstring keyLabel;
    std::wstring effectText;
    ModifierTone tone = ModifierTone::Accent;
};

struct EditorModifierContext {
    bool hasDocument = false;
    ToolKind activeTool = ToolKind::Select;
    std::optional<AnnotationKind> selectedAnnotationKind;
    bool hasAdjustableControlSize = false;
    bool freeTransformActive = false;
    bool freeTransformEditingField = false;
    bool freeTransformLockAspect = false;
    TransformHandle freeTransformHandle = TransformHandle::None;
    bool isDrawingOrReshaping = false;

    bool shiftHeld = false;
    bool ctrlHeld = false;
    bool altHeld = false;
    bool spaceHeld = false;
};

// Pure single-source-of-truth resolver translating live modifier keys + active tool state
// into crisp on-screen status-bar badges (unit-tested).
inline std::vector<ModifierBadge> resolveEditorModifierBadges(const EditorModifierContext& ctx) {
    std::vector<ModifierBadge> badges;
    if (!ctx.hasDocument) return badges;

    if (ctx.spaceHeld) {
        badges.push_back({L"SPACE", L"PAN CANVAS", ModifierTone::Accent});
        return badges;
    }

    if (ctx.freeTransformActive) {
        if (ctx.freeTransformEditingField) {
            if (ctx.shiftHeld) badges.push_back({L"SHIFT", L"FINE STEP (0.1° / ±5)", ModifierTone::Amber});
            if (ctx.ctrlHeld) badges.push_back({L"CTRL", L"COARSE STEP (±10)", ModifierTone::Accent});
            return badges;
        }
        const TransformHandle h = ctx.freeTransformHandle;
        if (h == TransformHandle::Rotate) {
            if (ctx.shiftHeld) {
                badges.push_back({L"SHIFT", L"15° ANGLE SNAP", ModifierTone::Amber});
            } else if (ctx.altHeld) {
                badges.push_back({L"ALT", L"FREE ANGLE (NO SNAP)", ModifierTone::Emerald});
            }
        } else if (h == TransformHandle::Move) {
            if (ctx.shiftHeld) {
                badges.push_back({L"SHIFT", L"AXIS LOCK (H / V)", ModifierTone::Amber});
            }
        } else {
            // Corner/edge scaling or hovering handles
            if (ctx.shiftHeld) {
                badges.push_back({L"SHIFT", L"ASPECT LINKED (W ↔ H)", ModifierTone::Amber});
            }
            if (ctx.altHeld) {
                badges.push_back({L"ALT", L"FREE ANGLE (NO SNAP)", ModifierTone::Emerald});
            }
        }
        return badges;
    }

    if (ctx.activeTool == ToolKind::CloneStamp && ctx.altHeld) {
        badges.push_back({L"ALT", L"CLICK TO PICK SOURCE", ModifierTone::Amber});
    }

    if (ctx.shiftHeld) {
        const bool isLineOrArrow =
            ctx.activeTool == ToolKind::Arrow || ctx.activeTool == ToolKind::Line ||
            (ctx.activeTool == ToolKind::Select && ctx.selectedAnnotationKind.has_value() &&
             (*ctx.selectedAnnotationKind == AnnotationKind::Arrow ||
              *ctx.selectedAnnotationKind == AnnotationKind::Line));
        const bool isBoxShape =
            ctx.activeTool == ToolKind::Rect || ctx.activeTool == ToolKind::Ellipse ||
            ctx.activeTool == ToolKind::Pixelate ||
            (ctx.activeTool == ToolKind::Select && ctx.selectedAnnotationKind.has_value() &&
             (*ctx.selectedAnnotationKind == AnnotationKind::Rect ||
              *ctx.selectedAnnotationKind == AnnotationKind::Ellipse ||
              *ctx.selectedAnnotationKind == AnnotationKind::Pixelate));

        if (isLineOrArrow) {
            badges.push_back({L"SHIFT", L"45° ANGLE SNAP", ModifierTone::Amber});
        } else if (isBoxShape) {
            badges.push_back({L"SHIFT", L"1:1 SQUARE / CIRCLE", ModifierTone::Amber});
        } else if (ctx.activeTool == ToolKind::Select) {
            badges.push_back({L"SHIFT", L"MARQUEE OVER ANNOTATIONS", ModifierTone::Amber});
        }
    }

    if (ctx.ctrlHeld && ctx.hasAdjustableControlSize) {
        badges.push_back({L"CTRL", L"WHEEL / RIGHT-DRAG RESIZE", ModifierTone::Accent});
    }

    return badges;
}

} // namespace fastsnip
