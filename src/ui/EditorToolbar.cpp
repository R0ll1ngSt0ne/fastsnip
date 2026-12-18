#include "ui/EditorToolbar.h"

#include <algorithm>
#include <cmath>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

EditorToolbar::EditorToolbar(D2DContext& d2d) : d2d_(d2d) {}

float EditorToolbar::strokeWidthFromSliderX(float x) const noexcept {
    const float trackL = sliderRect_.left + 8.0f;
    const float trackR = sliderRect_.right - 44.0f;
    const float t = std::clamp((x - trackL) / std::max(1.0f, trackR - trackL), 0.0f, 1.0f);
    // Slightly non-linear curve gives finer control in 1..16 px range and fast reach to 64 px
    const float val = 1.0f + std::pow(t, 1.55f) * 63.0f;
    return std::round(val);
}

int EditorToolbar::pixelateBlockFromSliderX(float x) const noexcept {
    const float trackL = sliderRect_.left + 8.0f;
    const float trackR = sliderRect_.right - 44.0f;
    const float t = std::clamp((x - trackL) / std::max(1.0f, trackR - trackL), 0.0f, 1.0f);
    return std::clamp(static_cast<int>(std::round(4.0f + t * 44.0f)), 4, 48);
}

ToolbarAction EditorToolbar::makeSliderAction(float x) const noexcept {
    if (sliderMode_ == SliderMode::PixelateBlock) {
        ToolbarAction act{ToolbarActionKind::SelectPixelateBlockSize};
        act.pixelateBlockSize = pixelateBlockFromSliderX(x);
        return act;
    }
    ToolbarAction act{ToolbarActionKind::SelectStrokeWidth};
    act.strokeWidth = strokeWidthFromSliderX(x);
    return act;
}

bool EditorToolbar::hasColorSwatches() const noexcept {
    for (const auto& item : items_) {
        if (item.isSwatch || item.action.kind == ToolbarActionKind::PickCustomColor) return true;
    }
    return false;
}

bool EditorToolbar::hasButtonAction(ToolbarActionKind kind) const noexcept {
    for (const auto& item : items_) {
        if (item.action.kind == kind) return true;
    }
    return false;
}

D2D1_RECT_F EditorToolbar::rectForAction(ToolbarActionKind kind) const noexcept {
    for (const auto& item : items_) {
        if (item.action.kind == kind) return item.rect;
    }
    return D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
}

bool EditorToolbar::isButtonEnabled(ToolbarActionKind kind) const noexcept {
    for (const auto& item : items_) {
        if (item.action.kind == kind) return item.enabled;
    }
    return false;
}

bool EditorToolbar::hasToolButton(ToolKind tool) const noexcept {
    for (const auto& item : items_) {
        if (item.action.kind == ToolbarActionKind::SelectTool && item.action.tool == tool) return true;
    }
    return false;
}

bool EditorToolbar::isToolButtonEnabled(ToolKind tool) const noexcept {
    for (const auto& item : items_) {
        if (item.action.kind == ToolbarActionKind::SelectTool && item.action.tool == tool) return item.enabled;
    }
    return false;
}

std::optional<ToolbarSlot> EditorToolbar::hitTestPrimarySlot(float x, float y) const noexcept {
    if (y < topOffset_ || y > topOffset_ + kPrimaryH || x < 0.0f || x > width_) {
        return std::nullopt;
    }
    for (const auto& item : items_) {
        if (x >= item.rect.left && x <= item.rect.right && y >= item.rect.top && y <= item.rect.bottom) {
            return item.slot;
        }
    }
    return ToolbarSlot::None;
}

std::wstring EditorToolbar::tooltipForSwatchIndex(size_t idx) const {
    size_t seen = 0;
    for (const auto& item : items_) {
        if (item.isSwatch) {
            if (seen == idx) return item.tooltip;
            ++seen;
        }
    }
    return {};
}

bool EditorToolbar::customColorButtonHasIcon() const noexcept {
    for (const auto& item : items_) {
        if (item.action.kind == ToolbarActionKind::PickCustomColor) {
            return item.icon == IconId::ColorPicker && item.label.empty();
        }
    }
    return false;
}

void EditorToolbar::layout(float windowWidth, const ToolbarState& state) {
    width_ = windowWidth;
    items_.clear();
    dividerXs_.clear();
    sliderMode_ = SliderMode::None;
    sliderTooltip_.clear();
    inlineReadoutText_.clear();
    inlineReadoutMuted_ = false;

    // --- Row 1: Left Pane Toggle | Tools & History | Export | Right Pane Toggle & Settings ---
    float x = 10.0f;
    const float btnW = 32.0f;
    const float btnH = 32.0f;
    const float btnY = topOffset_ + (kPrimaryH - btnH) * 0.5f;

    const ToolbarConfig& cfg = state.config;
    const bool hasDoc = state.hasDocument;

    auto addLeftDiv = [&]() {
        x += 3.0f;
        dividerXs_.push_back(x);
        x += 7.0f;
    };

    if (cfg.showRecentsBtn) {
        ButtonItem rec;
        rec.rect = D2D1::RectF(x, btnY, x + btnW, btnY + btnH);
        rec.action = {ToolbarActionKind::ToggleRecents};
        rec.slot = ToolbarSlot::Recents;
        rec.icon = IconId::Recents;
        rec.iconSize = IconSize::kToolbar;
        rec.tooltip = L"Toggle Recent Captures Sidebar (Ctrl+R)";
        rec.active = state.recentsOpen;
        rec.enabled = true;
        items_.push_back(std::move(rec));
        x += btnW + 2.0f;
        addLeftDiv();
    }

    auto addTool = [&](bool visible, ToolbarSlot slot, ToolKind t, IconId icon, const wchar_t* tip) {
        if (!visible) return;
        ButtonItem b;
        b.rect = D2D1::RectF(x, btnY, x + btnW, btnY + btnH);
        b.action = {ToolbarActionKind::SelectTool, t};
        b.slot = slot;
        b.icon = icon;
        b.iconSize = IconSize::kToolbar;
        b.tooltip = tip;
        b.enabled = hasDoc;
        b.active = hasDoc &&
                   ((state.activeTool == t) ||
                    ((t == ToolKind::EraseAnnotation || t == ToolKind::ErasePixel || t == ToolKind::EraseWholeObject) &&
                     (state.activeTool == ToolKind::EraseAnnotation || state.activeTool == ToolKind::ErasePixel ||
                      state.activeTool == ToolKind::EraseWholeObject)));
        items_.push_back(std::move(b));
        x += btnW + 2.0f;
    };

    auto addQuickBtn = [&](bool visible, ToolbarSlot slot, ToolbarActionKind kind, IconId icon, const wchar_t* tip, bool enabled = true, bool active = false) {
        if (!visible) return;
        ButtonItem b;
        b.rect = D2D1::RectF(x, btnY, x + btnW, btnY + btnH);
        b.action = {kind};
        b.slot = slot;
        b.icon = icon;
        b.iconSize = IconSize::kToolbar;
        b.tooltip = tip;
        b.enabled = enabled;
        b.active = enabled && active;
        items_.push_back(std::move(b));
        x += btnW + 2.0f;
    };

    const float annStartX = x;
    addTool(cfg.showSelect, ToolbarSlot::Select, ToolKind::Select, IconId::Select, L"Select / Move (V)");
    addTool(cfg.showArrow, ToolbarSlot::Arrow, ToolKind::Arrow, IconId::Arrow, L"Arrow (A)");
    addTool(cfg.showPen, ToolbarSlot::Pen, ToolKind::Pen, IconId::Pen, L"Freehand Pen — Ctrl+Wheel / Ctrl+Right-Drag resizes (P)");
    addTool(cfg.showHighlighter, ToolbarSlot::Highlighter, ToolKind::Highlighter, IconId::Highlighter, L"Highlighter — Ctrl+Wheel resizes (H)");
    addTool(cfg.showLine, ToolbarSlot::Line, ToolKind::Line, IconId::Line, L"Line (L)");
    addTool(cfg.showRect, ToolbarSlot::Rect, ToolKind::Rect, IconId::Rect, L"Rectangle (R)");
    addTool(cfg.showEllipse, ToolbarSlot::Ellipse, ToolKind::Ellipse, IconId::Ellipse, L"Ellipse (E)");
    addTool(cfg.showText, ToolbarSlot::Text, ToolKind::Text, IconId::Text, L"Text (T)");
    addTool(cfg.showStepBadge, ToolbarSlot::StepBadge, ToolKind::StepBadge, IconId::StepBadge, L"Step Number Badge (N)");
    addTool(cfg.showPixelate, ToolbarSlot::Pixelate, ToolKind::Pixelate, IconId::Pixelate, L"Pixelate / Redact (B)");
    addTool(cfg.showCloneStamp, ToolbarSlot::CloneStamp, ToolKind::CloneStamp, IconId::CloneStamp, L"Clone Stamp — Alt+Click source, drag to paint (S)");

    ToolKind activeEraserTool = ToolKind::EraseAnnotation;
    if (state.eraserMode == EraserMode::ImagePixels) activeEraserTool = ToolKind::ErasePixel;
    else if (state.eraserMode == EraserMode::WholeObject) activeEraserTool = ToolKind::EraseWholeObject;
    addTool(cfg.showEraser, ToolbarSlot::Eraser, activeEraserTool, IconId::Eraser, L"Circular Eraser — Selective Drawing / Image / Whole Object (X)");

    const bool hasAnyTransformGroup = cfg.showFreeTransform || cfg.showCrop || cfg.showTear ||
                                      cfg.showResizeBtn || cfg.showRotateButtons || cfg.showFlipButtons ||
                                      cfg.showResetTransformBtn;
    if (hasAnyTransformGroup && x > annStartX) addLeftDiv();

    const float txStartX = x;
    addTool(cfg.showFreeTransform, ToolbarSlot::FreeTransform, ToolKind::Transform, IconId::TransformRegion, L"Visual Free Transform — Rotate / Translate / Scale (Q / Ctrl+T)");
    addTool(cfg.showCrop, ToolbarSlot::Crop, ToolKind::Crop, IconId::Crop, L"Crop Canvas (C)");
    addTool(cfg.showTear, ToolbarSlot::Tear, ToolKind::Tear, IconId::Tear, L"Jagged Edge Tear & Split Cut (J)");
    addQuickBtn(cfg.showResizeBtn, ToolbarSlot::ResizeBtn, ToolbarActionKind::ResizeImage, IconId::Resize, L"Resize Image — Non-Destructive (Ctrl+Alt+I)", hasDoc);
    addQuickBtn(cfg.showRotateButtons, ToolbarSlot::RotateButtons, ToolbarActionKind::RotateCCW, IconId::RotateCCW, L"Rotate 90° ↺ (Ctrl+Left)", hasDoc);
    addQuickBtn(cfg.showRotateButtons, ToolbarSlot::RotateButtons, ToolbarActionKind::RotateCW, IconId::RotateCW, L"Rotate 90° ↻ (Ctrl+Right)", hasDoc);
    addQuickBtn(cfg.showFlipButtons, ToolbarSlot::FlipButtons, ToolbarActionKind::FlipHorizontal, IconId::FlipH, L"Flip Horizontal (Shift+H)", hasDoc);
    addQuickBtn(cfg.showFlipButtons, ToolbarSlot::FlipButtons, ToolbarActionKind::FlipVertical, IconId::FlipV, L"Flip Vertical (Shift+V)", hasDoc);
    addQuickBtn(cfg.showResetTransformBtn, ToolbarSlot::ResetTransformBtn, ToolbarActionKind::ResetTransforms, IconId::ResetTransform, L"Reset Image Transforms", hasDoc && state.hasImageTransform);

    const bool hasAnyQuickGroup = cfg.showUndoRedo || cfg.showPasteBtn || cfg.showPrintBtn ||
                                  cfg.showImageInfoBtn || cfg.showFullscreenBtn;
    if (hasAnyQuickGroup && (x > txStartX || x > annStartX)) addLeftDiv();

    addQuickBtn(cfg.showUndoRedo, ToolbarSlot::UndoRedo, ToolbarActionKind::Undo, IconId::Undo, L"Undo (Ctrl+Z)", state.canUndo);
    addQuickBtn(cfg.showUndoRedo, ToolbarSlot::UndoRedo, ToolbarActionKind::Redo, IconId::Redo, L"Redo (Ctrl+Y)", state.canRedo);
    addQuickBtn(cfg.showPasteBtn, ToolbarSlot::PasteBtn, ToolbarActionKind::PasteImage, IconId::Paste, L"Paste Image from Clipboard (Ctrl+V)", state.canPasteImage);
    addQuickBtn(cfg.showPrintBtn, ToolbarSlot::PrintBtn, ToolbarActionKind::Print, IconId::Print, L"Print Image (Ctrl+P)", hasDoc);
    addQuickBtn(cfg.showImageInfoBtn, ToolbarSlot::ImageInfoBtn, ToolbarActionKind::ImageInfo, IconId::Info, L"Image Info & EXIF (Alt+Enter)", hasDoc);
    addQuickBtn(cfg.showFullscreenBtn, ToolbarSlot::FullscreenBtn, ToolbarActionKind::ToggleFullscreen, IconId::Fullscreen, L"Fullscreen Viewer (F11)", true, state.isFullscreen);

    // Right-aligned cluster: [Export actions] | [Layers (right pane)] [Settings]
    const bool compact = state.isMultiFrame && (windowWidth < 1100.0f);
    const float gifW = compact ? 54.0f : 62.0f;
    const float allPngW = compact ? 72.0f : 80.0f;
    const float stripW = compact ? 60.0f : 70.0f;
    const float saveW = compact ? 64.0f : 72.0f;
    const float copyW = compact ? 70.0f : 78.0f;
    float rightNeededW = btnW + 6.0f + (cfg.showLayersBtn ? (btnW + 4.0f) : 0.0f) + 10.0f + saveW + 6.0f + copyW;
    if (hasDoc && state.isMultiFrame) {
        rightNeededW += gifW + 6.0f + allPngW + 6.0f + stripW + 6.0f;
    }

    float rx = std::max(x + rightNeededW + 10.0f, windowWidth - 10.0f);
    {
        rx -= btnW;
        ButtonItem gear;
        gear.rect = D2D1::RectF(rx, btnY, rx + btnW, btnY + btnH);
        gear.action = {ToolbarActionKind::OpenSettings};
        gear.icon = IconId::Settings;
        gear.iconSize = IconSize::kToolbar;
        gear.tooltip = L"FastSnip Settings (Ctrl+,)";
        items_.push_back(std::move(gear));
        rx -= 4.0f;
    }
    if (cfg.showLayersBtn) {
        rx -= btnW;
        ButtonItem lay;
        lay.rect = D2D1::RectF(rx, btnY, rx + btnW, btnY + btnH);
        lay.action = {ToolbarActionKind::ToggleLayers};
        lay.slot = ToolbarSlot::LayersBtn;
        lay.icon = IconId::Layers;
        lay.iconSize = IconSize::kToolbar;
        lay.tooltip = L"Toggle Layers Panel (Ctrl+L)";
        lay.active = state.layersOpen;
        lay.enabled = true;
        items_.push_back(std::move(lay));
        rx -= 4.0f;
    }
    // Crisp divider separating Export actions from right-edge Pane & Settings controls
    rx -= 3.0f;
    dividerXs_.push_back(rx);
    rx -= 7.0f;

    auto addRightPill = [&](ToolbarActionKind kind, IconId icon, const wchar_t* label, const wchar_t* tip, float w, bool primary, bool enabled = true) {
        rx -= w;
        ButtonItem b;
        b.rect = D2D1::RectF(rx, btnY, rx + w, btnY + btnH);
        b.action = {kind};
        b.icon = icon;
        b.iconSize = IconSize::kButton;
        b.label = label;
        b.tooltip = tip;
        b.enabled = enabled;
        b.primary = enabled && primary;
        items_.push_back(std::move(b));
        rx -= 6.0f;
    };

    if (hasDoc && state.isMultiFrame) {
        addRightPill(ToolbarActionKind::SaveGif, IconId::Gif, L"GIF", L"Export Looping Animated GIF", gifW, false, true);
        addRightPill(ToolbarActionKind::SaveAllPng, IconId::SaveAll, L"All PNG", L"Save All Frames as PNG Sequence (Ctrl+Shift+S)", allPngW, false, true);
        addRightPill(ToolbarActionKind::CopyContactSheet, IconId::ContactSheet, L"Strip", L"Copy Multi-Frame Contact Sheet to Clipboard (Ctrl+Shift+C)", stripW, false, true);
    }
    addRightPill(ToolbarActionKind::Save, IconId::Save, L"Save", L"Save PNG / Layered .fsnip / JPG (Ctrl+S)", saveW, false, hasDoc);
    addRightPill(
        ToolbarActionKind::Copy,
        IconId::Copy,
        L"Copy",
        state.hasRegionSelection ? L"Copy Selected Region (Ctrl+C)" : L"Copy to Clipboard (Ctrl+C)",
        copyW,
        true,
        hasDoc);

    // --- Row 2: Contextual Options + Swatches + Interactive Brush Slider + Zoom ---
    const float subTop = topOffset_ + kPrimaryH + 5.0f;
    const float subH = kSubH - 10.0f;
    float sx = 10.0f;

    auto addSubPill = [&](ToolbarActionKind kind, const wchar_t* lbl, const wchar_t* tip, float w, bool active = false, bool primary = false) {
        ButtonItem b;
        b.rect = D2D1::RectF(sx, subTop, sx + w, subTop + subH);
        b.action = {kind};
        b.label = lbl;
        b.tooltip = tip;
        b.active = active;
        b.primary = primary;
        items_.push_back(std::move(b));
        sx += w + 4.0f;
    };

    auto addColorSwatches = [&]() {
        bool matchesPreset = false;
        for (size_t i = 0; i < EditorPalette::kSwatches.size(); ++i) {
            const auto& col = EditorPalette::kSwatches[i];
            ButtonItem b;
            b.rect = D2D1::RectF(sx, subTop + 2.0f, sx + 22.0f, subTop + subH - 2.0f);
            b.action = {ToolbarActionKind::SelectColor, ToolKind::Select, col};
            b.isSwatch = true;
            b.swatchColor = col;
            b.active = (state.activeColor == col);
            if (b.active) matchesPreset = true;
            b.tooltip = EditorPalette::kSwatchNames[i];
            items_.push_back(std::move(b));
            sx += 25.0f;
        }
        {
            ButtonItem picker;
            picker.rect = D2D1::RectF(sx, subTop, sx + 28.0f, subTop + subH);
            picker.action = {ToolbarActionKind::PickCustomColor};
            picker.icon = IconId::ColorPicker;
            picker.iconSize = IconSize::kButton;
            picker.tooltip = L"Custom Color Picker";
            picker.active = !matchesPreset;
            items_.push_back(std::move(picker));
            sx += 32.0f;
        }
        sx += 8.0f;
    };

    auto addStrokeSlider = [&](const wchar_t* tip) {
        sliderMode_ = SliderMode::StrokeWidth;
        sliderRect_ = D2D1::RectF(sx, subTop, sx + 158.0f, subTop + subH);
        sliderTooltip_ = tip;
        sx += 166.0f;
    };

    auto addPixelateSlider = [&]() {
        sliderMode_ = SliderMode::PixelateBlock;
        sliderRect_ = D2D1::RectF(sx, subTop, sx + 168.0f, subTop + subH);
        sliderTooltip_ = L"Pixelate Block Size (4-48 px) — Drag slider, [ / ], or Ctrl+Wheel";
        sx += 176.0f;
    };

    auto addTextControls = [&]() {
        addSubPill(ToolbarActionKind::TextSizeDown, L"A-", L"Decrease Font Size ([)", 32.0f);
        inlineReadoutText_ = std::to_wstring(static_cast<int>(std::round(state.textFontSize))) + L"pt";
        inlineReadoutRect_ = D2D1::RectF(sx, subTop, sx + 38.0f, subTop + subH);
        inlineReadoutMuted_ = false;
        sx += 42.0f;
        addSubPill(ToolbarActionKind::TextSizeUp, L"A+", L"Increase Font Size (])", 32.0f);
        addSubPill(ToolbarActionKind::ToggleTextBold, L"Bold", L"Toggle Bold Text", 44.0f, state.textBold);
        addSubPill(ToolbarActionKind::ToggleTextBackdrop, L"Pill BG", L"Toggle Dark Text Backdrop Pill", 54.0f, state.textBackdrop);
    };

    if (!hasDoc) {
        inlineReadoutText_ = L"No image open — PrintScreen to snip  •  Ctrl+O to open  •  Ctrl+V to paste  •  Right-click toolbar to customize";
        inlineReadoutRect_ = D2D1::RectF(sx + 2.0f, subTop, std::max(sx + 220.0f, windowWidth - 196.0f), subTop + subH);
        inlineReadoutMuted_ = true;
        sx = inlineReadoutRect_.right;
    } else if (state.activeTool == ToolKind::Tear) {
        addSubPill(ToolbarActionKind::TearToggleTop, L"Top", L"Toggle Jagged Top Edge", 40.0f, state.tearBorder.top);
        addSubPill(ToolbarActionKind::TearToggleBottom, L"Bot", L"Toggle Jagged Bottom Edge", 40.0f, state.tearBorder.bottom);
        addSubPill(ToolbarActionKind::TearToggleLeft, L"Left", L"Toggle Jagged Left Edge", 42.0f, state.tearBorder.left);
        addSubPill(ToolbarActionKind::TearToggleRight, L"Right", L"Toggle Jagged Right Edge", 46.0f, state.tearBorder.right);
        addSubPill(ToolbarActionKind::TearToggleAll, L"All 4", L"Tear All 4 Edges", 44.0f,
                   state.tearBorder.top && state.tearBorder.bottom && state.tearBorder.left && state.tearBorder.right);
        addSubPill(ToolbarActionKind::TearClear, L"None", L"Clear Torn Borders", 46.0f, false);
        sx += 6.0f;
        addSubPill(ToolbarActionKind::TearToggleShadow, L"Shadow", L"Toggle Torn Paper Drop Shadow", 58.0f, state.tearBorder.dropShadow);
        addSubPill(ToolbarActionKind::TearRandomizeSeed, L"Re-Tear", L"Randomize Jagged Tear Pattern", 60.0f, false);
        addSubPill(ToolbarActionKind::TearDepthDown, L"Depth-", L"Shallower Tear Teeth", 54.0f, false);
        addSubPill(ToolbarActionKind::TearDepthUp, L"Depth+", L"Deeper Tear Teeth", 56.0f, false);
        if (state.isMultiFrame) {
            sx += 6.0f;
            addSubPill(ToolbarActionKind::ToggleApplyAllFrames,
                       state.applyAllFrames ? L"All Frames: ON" : L"All Frames: OFF",
                       L"Apply tear borders & split-tear cuts across every frame",
                       104.0f,
                       state.applyAllFrames);
        }
    } else if (state.activeTool == ToolKind::Transform) {
        if (state.freeTransformActive) {
            addSubPill(ToolbarActionKind::TransformApply, L"Apply (Enter)", L"Commit transformed region as non-destructive layer", 96.0f, false, true);
            addSubPill(ToolbarActionKind::TransformCancel, L"Cancel", L"Cancel transform and restore original (Esc)", 56.0f, false);
            sx += 4.0f;
            addSubPill(
                ToolbarActionKind::TransformToggleCutMode,
                state.freeTransformCutMode ? L"Cut & Move" : L"Duplicate",
                L"Switch between cutting out original pixels vs duplicating region",
                84.0f,
                state.freeTransformCutMode);
            addSubPill(
                ToolbarActionKind::TransformToggleLockAspect,
                state.freeTransformLockAspect ? L"Aspect: Lock" : L"Aspect: Free",
                L"Lock aspect ratio while scaling handles or editing W/H (Shift also locks)",
                90.0f,
                state.freeTransformLockAspect);
            sx += 4.0f;
            addSubPill(ToolbarActionKind::TransformRotateMinus90, L"-90°", L"Rotate -90° counter-clockwise", 40.0f, false);
            addSubPill(ToolbarActionKind::TransformRotateZero, L"0°", L"Reset angle to 0°", 32.0f, std::abs(state.freeTransformAngleDeg) < 0.05f);
            addSubPill(ToolbarActionKind::TransformRotatePlus90, L"+90°", L"Rotate +90° clockwise", 42.0f, false);
            addSubPill(ToolbarActionKind::TransformReset, L"Reset", L"Reset position, size (100%), and angle (0°)", 50.0f, false);
            inlineReadoutText_ = L"Drag handles or click ∠/X/Y/W/H boxes (Shift: 15° snap)";
            inlineReadoutRect_ = D2D1::RectF(sx + 4.0f, subTop, sx + 340.0f, subTop + subH);
            inlineReadoutMuted_ = true;
            sx += 344.0f;
        } else {
            addSubPill(ToolbarActionKind::TransformWholeImage, L"Transform Whole Image", L"Open visual rotate/scale/move handles for the entire canvas", 154.0f, false, true);
            inlineReadoutText_ = L"Drag any region on canvas to rotate, scale & translate — or click Whole Image";
            inlineReadoutRect_ = D2D1::RectF(sx + 6.0f, subTop, sx + 470.0f, subTop + subH);
            inlineReadoutMuted_ = true;
            sx += 476.0f;
        }
    } else if (state.activeTool == ToolKind::Crop) {
        addSubPill(ToolbarActionKind::CropApply, L"Apply Crop (Enter)", L"Crop canvas to selection", 124.0f, false, state.hasPendingCrop);
        addSubPill(ToolbarActionKind::CropCancel, L"Cancel", L"Cancel crop selection", 58.0f, false);
        if (state.isMultiFrame) {
            sx += 6.0f;
            addSubPill(ToolbarActionKind::ToggleApplyAllFrames,
                       state.applyAllFrames ? L"Crop All Frames: ON" : L"Crop All Frames: OFF",
                       L"Keep all captured frames identically cropped",
                       136.0f,
                       state.applyAllFrames);
        }
    } else if (state.activeTool == ToolKind::EraseAnnotation ||
               state.activeTool == ToolKind::ErasePixel ||
               state.activeTool == ToolKind::EraseWholeObject) {
        // Eraser modes: ONLY Eraser Mode selector + Eraser Size slider (zero irrelevant color swatches!)
        const wchar_t* modeLbl = L"Mode: Selective Mask";
        const wchar_t* modeTip = L"Non-destructively masks touched circular regions on any annotation layer — click to switch";
        if (state.eraserMode == EraserMode::ImagePixels) {
            modeLbl = L"Mode: Erase Image Pixels";
            modeTip = L"Paints circular transparent holes into the base screenshot — click to switch";
        } else if (state.eraserMode == EraserMode::WholeObject) {
            modeLbl = L"Mode: Whole Object";
            modeTip = L"Deletes entire annotation object on touch — click to switch";
        }
        addSubPill(ToolbarActionKind::CycleEraseMode, modeLbl, modeTip, 166.0f, true);
        sx += 8.0f;
        addStrokeSlider(L"Eraser Diameter — Drag slider, [ / ], Ctrl+Wheel, or Ctrl+Right-Drag on canvas");
    } else if (state.activeTool == ToolKind::Pixelate) {
        // Pixelate tool: ONLY Block Size slider (zero irrelevant color swatches!)
        addPixelateSlider();
    } else if (state.activeTool == ToolKind::CloneStamp) {
        // Clone Stamp tool: Edge Softness cycle pill + Brush Size slider + Alt+Click status hint (zero color swatches!)
        const wchar_t* softLbl = (state.cloneSoftness <= 0.12f)
            ? L"Edge: Hard"
            : ((state.cloneSoftness >= 0.60f) ? L"Edge: Airbrush" : L"Edge: Soft");
        addSubPill(
            ToolbarActionKind::CycleCloneSoftness,
            softLbl,
            L"Cycle Clone Stamp edge feathering (Hard / Soft / Airbrush)",
            106.0f,
            true);
        sx += 6.0f;
        addStrokeSlider(L"Clone Stamp Diameter — Drag slider, [ / ], Ctrl+Wheel, or Ctrl+Right-Drag on canvas");
        inlineReadoutText_ = state.hasCloneSource
            ? L"Source locked • Drag to clone • Alt+Click to re-pick"
            : L"Alt+Click image to set clone source point";
        inlineReadoutRect_ = D2D1::RectF(sx + 4.0f, subTop, sx + 320.0f, subTop + subH);
        inlineReadoutMuted_ = !state.hasCloneSource;
        sx += 324.0f;
    } else if (state.activeTool == ToolKind::Text) {
        // Text tool: Color swatches + font size / Bold / Pill BG (NO irrelevant stroke width slider!)
        addColorSwatches();
        addTextControls();
    } else if (state.activeTool == ToolKind::Select) {
        // Select mode: dynamically reveal ONLY controls relevant to the selected region or annotation!
        if (!state.selectedAnnotationKind.has_value() && state.hasRegionSelection && !state.regionSelection.isEmpty()) {
            inlineReadoutText_ = L"Selection: " + std::to_wstring(state.regionSelection.width) + L"×" +
                                 std::to_wstring(state.regionSelection.height) + L" px";
            inlineReadoutRect_ = D2D1::RectF(sx + 2.0f, subTop, sx + 140.0f, subTop + subH);
            inlineReadoutMuted_ = false;
            sx += 144.0f;
            addSubPill(ToolbarActionKind::Copy, L"Copy (Ctrl+C)", L"Copy only the selected image portion", 96.0f, false, true);
            addSubPill(ToolbarActionKind::StartFreeTransform, L"Transform (Ctrl+T)", L"Rotate, scale & move selected region visually with numeric boxes", 128.0f, false);
            addSubPill(ToolbarActionKind::CropToSelection, L"Crop", L"Crop image to this selected region", 48.0f, false);
            addSubPill(ToolbarActionKind::ClearSelection, L"Clear", L"Clear image selection (Esc / Ctrl+D)", 48.0f, false);
        } else if (!state.selectedAnnotationKind.has_value()) {
            inlineReadoutText_ = L"Drag to select an image region (Ctrl+C copies it)  •  Click an annotation to edit";
            inlineReadoutRect_ = D2D1::RectF(sx + 2.0f, subTop, sx + 490.0f, subTop + subH);
            inlineReadoutMuted_ = true;
            sx += 494.0f;
        } else {
            switch (*state.selectedAnnotationKind) {
                case AnnotationKind::Pixelate:
                    addPixelateSlider();
                    break;
                case AnnotationKind::Text:
                    addColorSwatches();
                    addTextControls();
                    break;
                case AnnotationKind::Rect:
                case AnnotationKind::Ellipse:
                    addColorSwatches();
                    addStrokeSlider(L"Shape Stroke Width — Drag slider, [ / ], or Ctrl+Wheel");
                    addSubPill(ToolbarActionKind::ToggleFilled, state.shapeFilled ? L"Filled: ON" : L"Filled: OFF", L"Toggle Translucent Fill", 76.0f, state.shapeFilled);
                    break;
                case AnnotationKind::StepBadge:
                    addColorSwatches();
                    addStrokeSlider(L"Step Badge Size — Drag slider, [ / ], or Ctrl+Wheel");
                    break;
                case AnnotationKind::Pen:
                case AnnotationKind::Highlighter:
                case AnnotationKind::Arrow:
                case AnnotationKind::Line:
                    addColorSwatches();
                    addStrokeSlider(L"Stroke Width — Drag slider, [ / ], or Ctrl+Wheel");
                    break;
                case AnnotationKind::CloneStamp:
                    addStrokeSlider(L"Clone Stamp Diameter — Drag slider, [ / ], or Ctrl+Wheel");
                    break;
                case AnnotationKind::TransformedRegion:
                    addSubPill(ToolbarActionKind::StartFreeTransform, L"Edit Transform (Ctrl+T)", L"Re-open rotate, scale & translate handles on lossless original patch", 156.0f, false, true);
                    break;
                case AnnotationKind::PixelErase:
                    break;
            }
        }
    } else {
        // Drawing tools: Pen, Highlighter, Arrow, Line, Rect, Ellipse, StepBadge
        addColorSwatches();
        const wchar_t* tip = L"Brush / Stroke Size — Drag slider, [ / ], Ctrl+Wheel, or Ctrl+Right-Drag on canvas";
        if (state.activeTool == ToolKind::StepBadge) {
            tip = L"Step Badge Size — Drag slider, [ / ], or Ctrl+Wheel";
        }
        addStrokeSlider(tip);
        if (state.activeTool == ToolKind::Rect || state.activeTool == ToolKind::Ellipse) {
            addSubPill(ToolbarActionKind::ToggleFilled, state.shapeFilled ? L"Filled: ON" : L"Filled: OFF", L"Toggle Translucent Fill", 76.0f, state.shapeFilled);
        }
    }

    // Right-aligned Zoom + Pixel Grid controls on Row 2
    float zrx = std::max(sx + 12.0f, windowWidth - 10.0f);
    auto addZoomBtn = [&](ToolbarActionKind kind, const wchar_t* lbl, const wchar_t* tip, float w, bool active = false, std::optional<IconId> icon = std::nullopt) {
        zrx -= w;
        ButtonItem b;
        b.rect = D2D1::RectF(zrx, subTop, zrx + w, subTop + subH);
        b.action = {kind};
        b.icon = icon;
        b.iconSize = IconSize::kButton;
        b.label = lbl;
        b.tooltip = tip;
        b.enabled = hasDoc;
        b.active = hasDoc && active;
        items_.push_back(std::move(b));
        zrx -= 4.0f;
    };

    addZoomBtn(ToolbarActionKind::TogglePixelGrid, L"", L"Toggle Pixel Grid at >=400% Zoom (G)", 28.0f, state.showPixelGrid, IconId::Grid);
    addZoomBtn(ToolbarActionKind::ZoomFit, L"Fit", L"Zoom to Fit Window (0)", 34.0f);
    addZoomBtn(ToolbarActionKind::ZoomIn, L"+", L"Zoom In (+)", 26.0f);
    const std::wstring pct = hasDoc ? (std::to_wstring(static_cast<int>(std::round(state.zoom * 100.0f))) + L"%") : L"--";
    addZoomBtn(ToolbarActionKind::Zoom100, pct.c_str(), L"Reset Zoom to 100% (1)", 48.0f);
    addZoomBtn(ToolbarActionKind::ZoomOut, L"-", L"Zoom Out (-)", 26.0f);
}

void EditorToolbar::render(ID2D1RenderTarget* rt, const ToolbarState& state) const {
    if (!rt) return;
    const auto& pal = EditorPalette::current();

    ComPtr<ID2D1SolidColorBrush> barBg, subBg, border, subtleLine, hover, active, primary, primaryHover, text, muted, disabledBrush, onAccent, swatchRing, accent;
    rt->CreateSolidColorBrush(pal.barBg, &barBg);
    rt->CreateSolidColorBrush(pal.subBarBg, &subBg);
    rt->CreateSolidColorBrush(pal.border, &border);
    rt->CreateSolidColorBrush(pal.subtleLine, &subtleLine);
    rt->CreateSolidColorBrush(pal.btnHover, &hover);
    rt->CreateSolidColorBrush(pal.btnActive, &active);
    rt->CreateSolidColorBrush(pal.primaryBtn, &primary);
    rt->CreateSolidColorBrush(pal.primaryBtnHover, &primaryHover);
    rt->CreateSolidColorBrush(pal.text, &text);
    rt->CreateSolidColorBrush(pal.mutedText, &muted);
    rt->CreateSolidColorBrush(
        D2D1::ColorF(pal.mutedText.r, pal.mutedText.g, pal.mutedText.b, pal.isDark ? 0.38f : 0.42f),
        &disabledBrush);
    rt->CreateSolidColorBrush(pal.textOnAccent, &onAccent);
    rt->CreateSolidColorBrush(pal.swatchActiveRing, &swatchRing);
    rt->CreateSolidColorBrush(pal.accent, &accent);

    rt->FillRectangle(D2D1::RectF(0.0f, topOffset_, width_, topOffset_ + kPrimaryH), barBg.Get());
    rt->FillRectangle(D2D1::RectF(0.0f, topOffset_ + kPrimaryH, width_, topOffset_ + kTotalH), subBg.Get());
    rt->DrawLine(D2D1::Point2F(0.0f, topOffset_ + kPrimaryH), D2D1::Point2F(width_, topOffset_ + kPrimaryH), border.Get(), 1.0f);
    rt->DrawLine(D2D1::Point2F(0.0f, topOffset_ + kTotalH), D2D1::Point2F(width_, topOffset_ + kTotalH), border.Get(), 1.0f);
    for (float dx : dividerXs_) {
        rt->DrawLine(
            D2D1::Point2F(dx, topOffset_ + 10.0f),
            D2D1::Point2F(dx, topOffset_ + kPrimaryH - 10.0f),
            subtleLine.Get(), 1.0f);
    }

    auto lblFmt = d2d_.createTextFormat(12.0f, true);
    if (lblFmt) {
        lblFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        lblFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        const bool isHover = (static_cast<int>(i) == hoverIndex_) && item.enabled;

        if (item.isSwatch) {
            const float cx = (item.rect.left + item.rect.right) * 0.5f;
            const float cy = (item.rect.top + item.rect.bottom) * 0.5f;
            const float r = item.active ? 9.0f : 7.5f;
            ComPtr<ID2D1SolidColorBrush> swBrush;
            rt->CreateSolidColorBrush(D2D1::ColorF(item.swatchColor.rf(), item.swatchColor.gf(), item.swatchColor.bf(), 1.0f), &swBrush);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), swBrush.Get());
            rt->DrawEllipse(
                D2D1::Ellipse(D2D1::Point2F(cx, cy), r + (item.active ? 1.5f : 0.5f), r + (item.active ? 1.5f : 0.5f)),
                item.active ? swatchRing.Get() : border.Get(),
                item.active ? 2.0f : 1.0f);
            continue;
        }

        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(item.rect, 6.0f, 6.0f);
        if (item.primary) {
            rt->FillRoundedRectangle(rr, isHover ? primaryHover.Get() : primary.Get());
        } else if (item.active) {
            rt->FillRoundedRectangle(rr, active.Get());
        } else if (isHover) {
            rt->FillRoundedRectangle(rr, hover.Get());
        }

        const bool usesAccentFg = item.enabled && (item.primary || item.active);
        ID2D1SolidColorBrush* fg = usesAccentFg ? onAccent.Get() : (item.enabled ? text.Get() : disabledBrush.Get());
        if (item.icon.has_value() && item.label.empty()) {
            drawVectorIcon(rt, d2d_.d2dFactory(), *item.icon, centeredIconBox(item.rect, item.iconSize), fg);
        } else if (item.icon.has_value() && !item.label.empty()) {
            const float cy = (item.rect.top + item.rect.bottom) * 0.5f;
            const float iconCx = item.rect.left + 8.0f + item.iconSize * 0.5f;
            drawVectorIcon(rt, d2d_.d2dFactory(), *item.icon, centeredIconBox(iconCx, cy, item.iconSize), fg);
            if (lblFmt) {
                rt->DrawTextW(
                    item.label.c_str(),
                    static_cast<UINT32>(item.label.size()),
                    lblFmt.Get(),
                    D2D1::RectF(item.rect.left + 10.0f + item.iconSize, item.rect.top, item.rect.right - 6.0f, item.rect.bottom),
                    fg);
            }
        } else if (!item.label.empty() && lblFmt) {
            rt->DrawTextW(item.label.c_str(), static_cast<UINT32>(item.label.size()), lblFmt.Get(), item.rect, fg);
        }
    }

    // Render inline readout (Text font pt or Select-mode hint)
    if (!inlineReadoutText_.empty()) {
        auto rFmt = d2d_.createTextFormat(inlineReadoutMuted_ ? 11.5f : 11.0f, !inlineReadoutMuted_,
                                          inlineReadoutMuted_ ? L"Segoe UI" : L"Consolas");
        if (rFmt) {
            rFmt->SetTextAlignment(inlineReadoutMuted_ ? DWRITE_TEXT_ALIGNMENT_LEADING : DWRITE_TEXT_ALIGNMENT_CENTER);
            rFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rt->DrawTextW(inlineReadoutText_.c_str(), static_cast<UINT32>(inlineReadoutText_.size()),
                          rFmt.Get(), inlineReadoutRect_, inlineReadoutMuted_ ? muted.Get() : text.Get());
        }
    }

    // Render interactive contextual size slider (Stroke/Brush/Eraser OR Pixelate Block Size)
    if (sliderMode_ != SliderMode::None) {
        const float midY = (sliderRect_.top + sliderRect_.bottom) * 0.5f;
        const float trackL = sliderRect_.left + 8.0f;
        const float trackR = sliderRect_.right - 44.0f;
        const float norm = (sliderMode_ == SliderMode::PixelateBlock)
            ? std::clamp((static_cast<float>(state.pixelateBlockSize) - 4.0f) / 44.0f, 0.0f, 1.0f)
            : std::pow(std::clamp((state.strokeWidth - 1.0f) / 63.0f, 0.0f, 1.0f), 1.0f / 1.55f);
        const float knobX = trackL + norm * (trackR - trackL);

        // Track background + filled active segment
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trackL, midY - 2.5f, trackR, midY + 2.5f), 2.5f, 2.5f), border.Get());
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trackL, midY - 2.5f, knobX, midY + 2.5f), 2.5f, 2.5f), accent.Get());

        // Circular draggable thumb
        const float kr = (draggingSlider_ || sliderHovered_) ? 7.0f : 6.0f;
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, midY), kr, kr), onAccent.Get());
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, midY), kr, kr), active.Get(), 1.75f);

        // Live effective pixel readout
        const int readoutPx = (sliderMode_ == SliderMode::PixelateBlock)
            ? state.pixelateBlockSize
            : static_cast<int>(std::round(state.effectiveDiameter));
        const std::wstring pxLbl = std::to_wstring(readoutPx) + L"px";
        if (auto mono = d2d_.createTextFormat(11.0f, true, L"Consolas")) {
            mono->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            mono->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rt->DrawTextW(pxLbl.c_str(), static_cast<UINT32>(pxLbl.size()), mono.Get(),
                          D2D1::RectF(trackR + 4.0f, sliderRect_.top, sliderRect_.right, sliderRect_.bottom), text.Get());
        }
    }
}

void EditorToolbar::renderTooltip(ID2D1RenderTarget* rt, float windowWidth) const {
    if (!rt) return;
    std::wstring tipText;
    D2D1_RECT_F anchorRect{};

    if (sliderHovered_ && sliderMode_ != SliderMode::None && !draggingSlider_) {
        tipText = sliderTooltip_.empty()
            ? L"Brush / Stroke Size — Drag slider, [ / ], Ctrl+Wheel, or Ctrl+Right-Drag on canvas"
            : sliderTooltip_;
        anchorRect = sliderRect_;
    } else if (hoverIndex_ >= 0 && static_cast<size_t>(hoverIndex_) < items_.size()) {
        const auto& hovItem = items_[static_cast<size_t>(hoverIndex_)];
        if (!hovItem.enabled) return;
        tipText = hovItem.tooltip;
        anchorRect = hovItem.rect;
    } else {
        return;
    }
    if (tipText.empty()) return;

    auto fmt = d2d_.createTextFormat(11.5f, false);
    if (!fmt) return;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(d2d_.dwriteFactory()->CreateTextLayout(
            tipText.c_str(), static_cast<UINT32>(tipText.size()), fmt.Get(), 560.0f, 30.0f, &layout))) {
        return;
    }
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);

    const float tipW = m.width + 18.0f;
    const float tipH = 24.0f;
    const float tx = std::clamp(anchorRect.left, 8.0f, std::max(8.0f, windowWidth - tipW - 8.0f));
    const float ty = anchorRect.bottom + 6.0f;
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(tx, ty, tx + tipW, ty + tipH), 5.0f, 5.0f);

    const auto& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(pal.tooltipBg, &bg);
    rt->CreateSolidColorBrush(pal.accent, &border);
    rt->CreateSolidColorBrush(pal.tooltipText, &fg);
    rt->FillRoundedRectangle(rr, bg.Get());
    rt->DrawRoundedRectangle(rr, border.Get(), 1.0f);
    rt->DrawTextLayout(D2D1::Point2F(tx + 9.0f, ty + 4.0f), layout.Get(), fg.Get());
}

bool EditorToolbar::onMouseMove(float x, float y, std::optional<ToolbarAction>& outDraggedAction) {
    outDraggedAction.reset();
    if (draggingSlider_ && sliderMode_ != SliderMode::None) {
        outDraggedAction = makeSliderAction(x);
        return true;
    }

    const bool overSlider = (sliderMode_ != SliderMode::None) && x >= sliderRect_.left && x <= sliderRect_.right &&
                            y >= sliderRect_.top && y <= sliderRect_.bottom;
    int hit = -1;
    if (!overSlider) {
        for (size_t i = 0; i < items_.size(); ++i) {
            const auto& r = items_[i].rect;
            if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom) {
                hit = static_cast<int>(i);
                break;
            }
        }
    }
    const bool changed = (hit != hoverIndex_) || (overSlider != sliderHovered_);
    hoverIndex_ = hit;
    sliderHovered_ = overSlider;
    return changed;
}

void EditorToolbar::onMouseLeave() {
    hoverIndex_ = -1;
    sliderHovered_ = false;
}

std::optional<ToolbarAction> EditorToolbar::onMouseDown(float x, float y) {
    if (sliderMode_ != SliderMode::None && x >= sliderRect_.left && x <= sliderRect_.right &&
        y >= sliderRect_.top && y <= sliderRect_.bottom) {
        draggingSlider_ = true;
        return makeSliderAction(x);
    }
    for (const auto& item : items_) {
        const auto& r = item.rect;
        if (item.enabled && x >= r.left && x <= r.right && y >= r.top && y <= r.bottom) {
            return item.action;
        }
    }
    return std::nullopt;
}

void EditorToolbar::onMouseUp() {
    draggingSlider_ = false;
}

} // namespace fastsnip
