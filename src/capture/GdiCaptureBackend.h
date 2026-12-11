#pragma once

#include "capture/ICaptureBackend.h"

#include <windows.h>

namespace fastsnip {

class GdiCaptureBackend final : public ICaptureBackend {
public:
    GdiCaptureBackend() = default;
    ~GdiCaptureBackend() override;

    GdiCaptureBackend(const GdiCaptureBackend&) = delete;
    GdiCaptureBackend& operator=(const GdiCaptureBackend&) = delete;

    bool initialize() override;
    void shutdown() override;
    bool captureVirtualDesktop(FrameBuffer& outFrame, std::vector<MonitorRect>* outMonitors = nullptr) override;
    const char* name() const noexcept override { return "GDI-Prewarmed"; }

private:
    bool ensureSurface(int width, int height);

    HDC memDC_ = nullptr;
    HBITMAP dib_ = nullptr;
    HGDIOBJ oldBmp_ = nullptr;
    uint8_t* dibBits_ = nullptr;
    int surfW_ = 0;
    int surfH_ = 0;
};

} // namespace fastsnip
