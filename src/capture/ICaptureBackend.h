#pragma once

#include "capture/CapturedFrame.h"

#include <vector>

namespace fastsnip {

class ICaptureBackend {
public:
    virtual ~ICaptureBackend() = default;

    virtual bool initialize() = 0;
    virtual void shutdown() = 0;
    virtual bool captureVirtualDesktop(FrameBuffer& outFrame, std::vector<MonitorRect>* outMonitors = nullptr) = 0;
    virtual const char* name() const noexcept = 0;
};

// Shared utility: queries current virtual desktop bounds and monitor list.
PixelRect queryVirtualDesktopBounds();
std::vector<MonitorRect> queryMonitors();

// Fast 64-bit alpha channel fill (sets every pixel's alpha byte to 0xFF).
void forceOpaqueAlphaBGRA(uint8_t* bgraPixels, size_t pixelCount) noexcept;

} // namespace fastsnip
