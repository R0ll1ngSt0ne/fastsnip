#pragma once

#include <string>
#include <windows.h>

namespace fastsnip {

enum class ToolbarSlot {
    None = 0,
    Recents,
    Select,
    Arrow,
    Pen,
    Highlighter,
    Line,
    Rect,
    Ellipse,
    Text,
    StepBadge,
    Pixelate,
    CloneStamp,
    Eraser,
    FreeTransform,
    Crop,
    Tear,
    ResizeBtn,
    RotateButtons,
    FlipButtons,
    ResetTransformBtn,
    UndoRedo,
    LayersBtn,
    PasteBtn,
    PrintBtn,
    ImageInfoBtn,
    FullscreenBtn,
};

// User-configurable visibility of Row 1 Editor toolbar icons, persisted under [Toolbar] in config.ini.
struct ToolbarConfig {
    // Annotation tools (all enabled by default)
    bool showSelect = true;
    bool showArrow = true;
    bool showPen = true;
    bool showHighlighter = true;
    bool showLine = true;
    bool showRect = true;
    bool showEllipse = true;
    bool showText = true;
    bool showStepBadge = true;
    bool showPixelate = true;
    bool showCloneStamp = true;
    bool showEraser = true;

    // Transforms & Canvas tools
    bool showFreeTransform = true;
    bool showCrop = true;
    bool showTear = true;
    bool showResizeBtn = false;
    bool showRotateButtons = false;
    bool showFlipButtons = false;
    bool showResetTransformBtn = false;

    // Quick actions & viewer controls
    bool showRecentsBtn = true;
    bool showLayersBtn = true;
    bool showUndoRedo = true;
    bool showPasteBtn = false;
    bool showPrintBtn = false;
    bool showImageInfoBtn = false;
    bool showFullscreenBtn = false;

    bool operator==(const ToolbarConfig&) const noexcept = default;

    bool isSlotVisible(ToolbarSlot slot) const noexcept {
        switch (slot) {
            case ToolbarSlot::Recents: return showRecentsBtn;
            case ToolbarSlot::Select: return showSelect;
            case ToolbarSlot::Arrow: return showArrow;
            case ToolbarSlot::Pen: return showPen;
            case ToolbarSlot::Highlighter: return showHighlighter;
            case ToolbarSlot::Line: return showLine;
            case ToolbarSlot::Rect: return showRect;
            case ToolbarSlot::Ellipse: return showEllipse;
            case ToolbarSlot::Text: return showText;
            case ToolbarSlot::StepBadge: return showStepBadge;
            case ToolbarSlot::Pixelate: return showPixelate;
            case ToolbarSlot::CloneStamp: return showCloneStamp;
            case ToolbarSlot::Eraser: return showEraser;
            case ToolbarSlot::FreeTransform: return showFreeTransform;
            case ToolbarSlot::Crop: return showCrop;
            case ToolbarSlot::Tear: return showTear;
            case ToolbarSlot::ResizeBtn: return showResizeBtn;
            case ToolbarSlot::RotateButtons: return showRotateButtons;
            case ToolbarSlot::FlipButtons: return showFlipButtons;
            case ToolbarSlot::ResetTransformBtn: return showResetTransformBtn;
            case ToolbarSlot::UndoRedo: return showUndoRedo;
            case ToolbarSlot::LayersBtn: return showLayersBtn;
            case ToolbarSlot::PasteBtn: return showPasteBtn;
            case ToolbarSlot::PrintBtn: return showPrintBtn;
            case ToolbarSlot::ImageInfoBtn: return showImageInfoBtn;
            case ToolbarSlot::FullscreenBtn: return showFullscreenBtn;
            default: return true;
        }
    }

    void setSlotVisible(ToolbarSlot slot, bool visible) noexcept {
        switch (slot) {
            case ToolbarSlot::Recents: showRecentsBtn = visible; break;
            case ToolbarSlot::Select: showSelect = visible; break;
            case ToolbarSlot::Arrow: showArrow = visible; break;
            case ToolbarSlot::Pen: showPen = visible; break;
            case ToolbarSlot::Highlighter: showHighlighter = visible; break;
            case ToolbarSlot::Line: showLine = visible; break;
            case ToolbarSlot::Rect: showRect = visible; break;
            case ToolbarSlot::Ellipse: showEllipse = visible; break;
            case ToolbarSlot::Text: showText = visible; break;
            case ToolbarSlot::StepBadge: showStepBadge = visible; break;
            case ToolbarSlot::Pixelate: showPixelate = visible; break;
            case ToolbarSlot::CloneStamp: showCloneStamp = visible; break;
            case ToolbarSlot::Eraser: showEraser = visible; break;
            case ToolbarSlot::FreeTransform: showFreeTransform = visible; break;
            case ToolbarSlot::Crop: showCrop = visible; break;
            case ToolbarSlot::Tear: showTear = visible; break;
            case ToolbarSlot::ResizeBtn: showResizeBtn = visible; break;
            case ToolbarSlot::RotateButtons: showRotateButtons = visible; break;
            case ToolbarSlot::FlipButtons: showFlipButtons = visible; break;
            case ToolbarSlot::ResetTransformBtn: showResetTransformBtn = visible; break;
            case ToolbarSlot::UndoRedo: showUndoRedo = visible; break;
            case ToolbarSlot::LayersBtn: showLayersBtn = visible; break;
            case ToolbarSlot::PasteBtn: showPasteBtn = visible; break;
            case ToolbarSlot::PrintBtn: showPrintBtn = visible; break;
            case ToolbarSlot::ImageInfoBtn: showImageInfoBtn = visible; break;
            case ToolbarSlot::FullscreenBtn: showFullscreenBtn = visible; break;
            default: break;
        }
    }

    static const wchar_t* slotDisplayName(ToolbarSlot slot) noexcept {
        switch (slot) {
            case ToolbarSlot::Recents: return L"Recent Captures";
            case ToolbarSlot::Select: return L"Select / Move";
            case ToolbarSlot::Arrow: return L"Arrow";
            case ToolbarSlot::Pen: return L"Freehand Pen";
            case ToolbarSlot::Highlighter: return L"Highlighter";
            case ToolbarSlot::Line: return L"Line";
            case ToolbarSlot::Rect: return L"Rectangle";
            case ToolbarSlot::Ellipse: return L"Ellipse";
            case ToolbarSlot::Text: return L"Text";
            case ToolbarSlot::StepBadge: return L"Step Badge";
            case ToolbarSlot::Pixelate: return L"Pixelate / Redact";
            case ToolbarSlot::CloneStamp: return L"Clone Stamp";
            case ToolbarSlot::Eraser: return L"Circular Eraser";
            case ToolbarSlot::FreeTransform: return L"Free Transform";
            case ToolbarSlot::Crop: return L"Crop Canvas";
            case ToolbarSlot::Tear: return L"Jagged Edge Tear";
            case ToolbarSlot::ResizeBtn: return L"Resize Image";
            case ToolbarSlot::RotateButtons: return L"Rotate 90° ↻ / ↺";
            case ToolbarSlot::FlipButtons: return L"Flip H / V";
            case ToolbarSlot::ResetTransformBtn: return L"Reset Transforms";
            case ToolbarSlot::UndoRedo: return L"Undo / Redo";
            case ToolbarSlot::LayersBtn: return L"Layers Panel";
            case ToolbarSlot::PasteBtn: return L"Paste Image";
            case ToolbarSlot::PrintBtn: return L"Print";
            case ToolbarSlot::ImageInfoBtn: return L"Image Info";
            case ToolbarSlot::FullscreenBtn: return L"Fullscreen";
            default: return L"";
        }
    }

    static ToolbarConfig defaults() noexcept { return ToolbarConfig{}; }

    static ToolbarConfig allEditingVisible() noexcept {
        ToolbarConfig c{};
        c.showResizeBtn = true;
        c.showRotateButtons = true;
        c.showFlipButtons = true;
        c.showResetTransformBtn = true;
        c.showPasteBtn = true;
        c.showPrintBtn = true;
        c.showImageInfoBtn = true;
        c.showFullscreenBtn = true;
        return c;
    }

    static ToolbarConfig loadFromIni(const std::wstring& iniPath) {
        ToolbarConfig c{};
        auto rd = [&](const wchar_t* key, bool defVal) -> bool {
            return GetPrivateProfileIntW(L"Toolbar", key, defVal ? 1 : 0, iniPath.c_str()) != 0;
        };
        c.showSelect = rd(L"ShowSelect", c.showSelect);
        c.showArrow = rd(L"ShowArrow", c.showArrow);
        c.showPen = rd(L"ShowPen", c.showPen);
        c.showHighlighter = rd(L"ShowHighlighter", c.showHighlighter);
        c.showLine = rd(L"ShowLine", c.showLine);
        c.showRect = rd(L"ShowRect", c.showRect);
        c.showEllipse = rd(L"ShowEllipse", c.showEllipse);
        c.showText = rd(L"ShowText", c.showText);
        c.showStepBadge = rd(L"ShowStepBadge", c.showStepBadge);
        c.showPixelate = rd(L"ShowPixelate", c.showPixelate);
        c.showCloneStamp = rd(L"ShowCloneStamp", c.showCloneStamp);
        c.showEraser = rd(L"ShowEraser", c.showEraser);

        c.showFreeTransform = rd(L"ShowFreeTransform", c.showFreeTransform);
        c.showCrop = rd(L"ShowCrop", c.showCrop);
        c.showTear = rd(L"ShowTear", c.showTear);
        c.showResizeBtn = rd(L"ShowResizeBtn", c.showResizeBtn);
        c.showRotateButtons = rd(L"ShowRotateButtons", c.showRotateButtons);
        c.showFlipButtons = rd(L"ShowFlipButtons", c.showFlipButtons);
        c.showResetTransformBtn = rd(L"ShowResetTransformBtn", c.showResetTransformBtn);

        c.showRecentsBtn = rd(L"ShowRecentsBtn", c.showRecentsBtn);
        c.showLayersBtn = rd(L"ShowLayersBtn", c.showLayersBtn);
        c.showUndoRedo = rd(L"ShowUndoRedo", c.showUndoRedo);
        c.showPasteBtn = rd(L"ShowPasteBtn", c.showPasteBtn);
        c.showPrintBtn = rd(L"ShowPrintBtn", c.showPrintBtn);
        c.showImageInfoBtn = rd(L"ShowImageInfoBtn", c.showImageInfoBtn);
        c.showFullscreenBtn = rd(L"ShowFullscreenBtn", c.showFullscreenBtn);
        return c;
    }

    void saveToIni(const std::wstring& iniPath) const {
        auto wr = [&](const wchar_t* key, bool val) {
            WritePrivateProfileStringW(L"Toolbar", key, val ? L"1" : L"0", iniPath.c_str());
        };
        wr(L"ShowSelect", showSelect);
        wr(L"ShowArrow", showArrow);
        wr(L"ShowPen", showPen);
        wr(L"ShowHighlighter", showHighlighter);
        wr(L"ShowLine", showLine);
        wr(L"ShowRect", showRect);
        wr(L"ShowEllipse", showEllipse);
        wr(L"ShowText", showText);
        wr(L"ShowStepBadge", showStepBadge);
        wr(L"ShowPixelate", showPixelate);
        wr(L"ShowCloneStamp", showCloneStamp);
        wr(L"ShowEraser", showEraser);

        wr(L"ShowFreeTransform", showFreeTransform);
        wr(L"ShowCrop", showCrop);
        wr(L"ShowTear", showTear);
        wr(L"ShowResizeBtn", showResizeBtn);
        wr(L"ShowRotateButtons", showRotateButtons);
        wr(L"ShowFlipButtons", showFlipButtons);
        wr(L"ShowResetTransformBtn", showResetTransformBtn);

        wr(L"ShowRecentsBtn", showRecentsBtn);
        wr(L"ShowLayersBtn", showLayersBtn);
        wr(L"ShowUndoRedo", showUndoRedo);
        wr(L"ShowPasteBtn", showPasteBtn);
        wr(L"ShowPrintBtn", showPrintBtn);
        wr(L"ShowImageInfoBtn", showImageInfoBtn);
        wr(L"ShowFullscreenBtn", showFullscreenBtn);
    }
};

} // namespace fastsnip
