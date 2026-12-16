#pragma once

#include "model/FrameDocument.h"
#include "render/D2DContext.h"

#include <string>
#include <windows.h>

namespace fastsnip {

struct PrintPlacement {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool isValid() const noexcept { return width > 0 && height > 0; }
};

enum class PrintOutcome {
    Printed,
    Cancelled,
    Failed,
};

// Native Win32 PrintDlgExW + GDI printing service for full composited FastSnip frames
// (non-destructive transforms + vector annotations + Clone Stamp + torn borders).
class PrintService {
public:
    // Pure layout helper: fits an image of (imgW x imgH) inside printable page (pageW x pageH)
    // preserving aspect ratio and centering within margins.
    static PrintPlacement computeFitPlacement(
        int imgW,
        int imgH,
        int pageW,
        int pageH,
        int marginX,
        int marginY) noexcept;

    // Shows the native Windows Print dialog and prints the composited frame.
    static PrintOutcome printFrame(
        HWND owner,
        D2DContext& d2d,
        const FrameDocument& doc,
        const std::wstring& jobName = L"FastSnip Image");
};

} // namespace fastsnip
