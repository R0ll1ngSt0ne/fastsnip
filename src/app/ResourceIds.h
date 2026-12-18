#pragma once

#include <string>

namespace fastsnip {

// Embedded RT_GROUP_ICON resource IDs compiled into FastSnip.exe via src/FastSnip.rc.in.
// Windows shell DefaultIcon keys reference these via negative IDs ("FastSnip.exe",-102)
// so icon resolution stays immune to ordinal shifts.
constexpr int kIconIdApp = 101;
constexpr int kIconIdImage = 102;
constexpr int kIconIdPdf = 103;
constexpr int kIconIdFsnip = 104;

inline std::wstring formatExeResourceIconValue(const std::wstring& exePath, int resourceId) {
    return L"\"" + exePath + L"\",-" + std::to_wstring(resourceId);
}

} // namespace fastsnip
