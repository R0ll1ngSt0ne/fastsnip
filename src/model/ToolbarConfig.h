#pragma once

#include <string>
#include <windows.h>

namespace fastsnip {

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
    bool showUndoRedo = true;
    bool showPasteBtn = false;
    bool showPrintBtn = false;
    bool showImageInfoBtn = false;
    bool showFullscreenBtn = false;

    bool operator==(const ToolbarConfig&) const noexcept = default;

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
        wr(L"ShowUndoRedo", showUndoRedo);
        wr(L"ShowPasteBtn", showPasteBtn);
        wr(L"ShowPrintBtn", showPrintBtn);
        wr(L"ShowImageInfoBtn", showImageInfoBtn);
        wr(L"ShowFullscreenBtn", showFullscreenBtn);
    }
};

} // namespace fastsnip
