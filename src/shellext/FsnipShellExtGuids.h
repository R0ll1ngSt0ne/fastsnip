#pragma once

#include <guiddef.h>

namespace fastsnip::shellext {

// Dedicated COM CLSID for FastSnip's Windows Explorer .fsnip IThumbnailProvider:
// {7A4E9C21-3B8D-4F62-9E15-2C8A6D4F1B30}
inline constexpr wchar_t kThumbnailProviderClsidStr[] = L"{7A4E9C21-3B8D-4F62-9E15-2C8A6D4F1B30}";
inline constexpr wchar_t kThumbnailShellExGuidStr[] = L"{e357fccd-a995-4576-b01f-234630154e96}";
inline constexpr wchar_t kShellExtDllName[] = L"FastSnipShellExt.dll";

inline constexpr GUID kThumbnailProviderClsid = {
    0x7a4e9c21,
    0x3b8d,
    0x4f62,
    {0x9e, 0x15, 0x2c, 0x8a, 0x6d, 0x4f, 0x1b, 0x30},
};

} // namespace fastsnip::shellext
