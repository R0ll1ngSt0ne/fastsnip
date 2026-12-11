#pragma once

#include "capture/ICaptureBackend.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <vector>

namespace fastsnip {

class DxgiCaptureBackend final : public ICaptureBackend {
public:
    DxgiCaptureBackend() = default;
    ~DxgiCaptureBackend() override;

    DxgiCaptureBackend(const DxgiCaptureBackend&) = delete;
    DxgiCaptureBackend& operator=(const DxgiCaptureBackend&) = delete;

    bool initialize() override;
    void shutdown() override;
    bool captureVirtualDesktop(FrameBuffer& outFrame, std::vector<MonitorRect>* outMonitors = nullptr) override;
    const char* name() const noexcept override { return "DXGI-DesktopDuplication"; }

    // Seed any unprimed static monitor textures from an existing virtual desktop snapshot
    // so monitors with zero screen motion never appear black on frame 0.
    void seedUnprimedFromFallback(const FrameBuffer& fallbackFrame);

private:
    struct OutputDuplicator {
        PixelRect desktopBounds;
        bool isPrimary = false;
        Microsoft::WRL::ComPtr<ID3D11Device> device;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
        Microsoft::WRL::ComPtr<IDXGIOutputDuplication> duplication;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> gpuCache;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
        bool hasGpuFrame = false;
        std::vector<uint8_t> fallbackPixels; // BGRA fallback if monitor is totally static on first frame
    };

    bool ensureTextures(OutputDuplicator& out, const D3D11_TEXTURE2D_DESC& srcDesc);

    std::vector<OutputDuplicator> outputs_;
    PixelRect virtualDesktop_{};
    bool initialized_ = false;
};

} // namespace fastsnip
