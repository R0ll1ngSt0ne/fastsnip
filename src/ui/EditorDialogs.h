#pragma once

#include "model/Geometry.h"

#include <optional>
#include <string>
#include <windows.h>

namespace fastsnip {

class EditorDialogs {
public:
    static std::optional<std::wstring> pickSaveImagePath(HWND owner, const wchar_t* defaultName = L"fastsnip_capture.png");
    static std::optional<std::wstring> pickOpenDocumentPath(HWND owner);
    static std::optional<std::wstring> pickSaveGifPath(HWND owner, const wchar_t* defaultName = L"fastsnip_burst.gif");
    static std::optional<std::wstring> pickOutputFolder(HWND owner, const wchar_t* title);
    static std::optional<ColorRGBA> pickCustomColor(HWND owner, ColorRGBA initial);
};

} // namespace fastsnip
