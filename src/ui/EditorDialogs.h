#pragma once

#include "model/Geometry.h"

#include <optional>
#include <string>
#include <vector>
#include <windows.h>

namespace fastsnip {

class EditorDialogs {
public:
    static std::optional<std::wstring> pickSaveImagePath(HWND owner, const wchar_t* defaultName = L"fastsnip_capture.png");
    static std::optional<std::wstring> pickOpenDocumentPath(HWND owner);
    static std::optional<std::wstring> pickSaveGifPath(HWND owner, const wchar_t* defaultName = L"fastsnip_burst.gif");
    static std::optional<std::wstring> pickOutputFolder(HWND owner, const wchar_t* title);
    static std::optional<ColorRGBA> pickCustomColor(HWND owner, ColorRGBA initial);

    // Lightweight native modal note prompt with optional clickable preset tag chips (zero external deps).
    static std::optional<std::wstring> promptReviewNote(
        HWND owner,
        const std::wstring& title,
        const std::wstring& prompt,
        const std::wstring& initialText,
        const std::vector<std::wstring>& presetTags = {});
};

} // namespace fastsnip
