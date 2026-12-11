#include "capture/DxgiCaptureBackend.h"

#include <algorithm>
#include <cstring>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

DxgiCaptureBackend::~DxgiCaptureBackend() {
    shutdown();
}

void DxgiCaptureBackend::shutdown() {
    outputs_.clear();
    virtualDesktop_ = {};
    initialized_ = false;
}

bool DxgiCaptureBackend::initialize() {
    shutdown();

    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        return false;
    }

    int minX = INT_MAX;
    int minY = INT_MAX;
    int maxX = INT_MIN;
    int maxY = INT_MIN;

    for (UINT adapterIdx = 0;; ++adapterIdx) {
        ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(adapterIdx, &adapter) == DXGI_ERROR_NOT_FOUND) {
            break;
        }

        DXGI_ADAPTER_DESC1 adapterDesc{};
        adapter->GetDesc1(&adapterDesc);
        if (adapterDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
            continue;
        }

        // Check if this adapter has any attached desktop outputs before creating a D3D11 device
        std::vector<ComPtr<IDXGIOutput1>> attachedOutputs;
        for (UINT outIdx = 0;; ++outIdx) {
            ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(outIdx, &output) == DXGI_ERROR_NOT_FOUND) {
                break;
            }
            DXGI_OUTPUT_DESC od{};
            output->GetDesc(&od);
            if (!od.AttachedToDesktop) continue;
            ComPtr<IDXGIOutput1> output1;
            if (SUCCEEDED(output.As(&output1))) {
                attachedOutputs.push_back(output1);
            }
        }
        if (attachedOutputs.empty()) continue;

        D3D_FEATURE_LEVEL fl{};
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        HRESULT hr = D3D11CreateDevice(
            adapter.Get(),
            D3D_DRIVER_TYPE_UNKNOWN,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            levels,
            2,
            D3D11_SDK_VERSION,
            &device,
            &fl,
            &context);
        if (FAILED(hr)) continue;

        for (auto& out1 : attachedOutputs) {
            DXGI_OUTPUT_DESC od{};
            out1->GetDesc(&od);

            ComPtr<IDXGIOutputDuplication> dup;
            hr = out1->DuplicateOutput(device.Get(), &dup);
            if (FAILED(hr)) {
                // If any output fails to duplicate (e.g., unsupported format / RDP), fail cleanly to GDI fallback
                shutdown();
                return false;
            }

            OutputDuplicator entry;
            entry.desktopBounds = {
                od.DesktopCoordinates.left,
                od.DesktopCoordinates.top,
                od.DesktopCoordinates.right - od.DesktopCoordinates.left,
                od.DesktopCoordinates.bottom - od.DesktopCoordinates.top,
            };
            entry.isPrimary = (od.DesktopCoordinates.left == 0 && od.DesktopCoordinates.top == 0);
            entry.device = device;
            entry.context = context;
            entry.duplication = dup;

            minX = std::min(minX, entry.desktopBounds.x);
            minY = std::min(minY, entry.desktopBounds.y);
            maxX = std::max(maxX, entry.desktopBounds.right());
            maxY = std::max(maxY, entry.desktopBounds.bottom());

            outputs_.push_back(std::move(entry));
        }
    }

    if (outputs_.empty() || maxX <= minX || maxY <= minY) {
        shutdown();
        return false;
    }

    virtualDesktop_ = {minX, minY, maxX - minX, maxY - minY};
    initialized_ = true;
    return true;
}

void DxgiCaptureBackend::seedUnprimedFromFallback(const FrameBuffer& fallbackFrame) {
    if (!initialized_ || !fallbackFrame.isValid()) return;
    for (auto& out : outputs_) {
        if (out.hasGpuFrame) continue;
        const PixelRect local{
            out.desktopBounds.x - fallbackFrame.virtualOrigin.x,
            out.desktopBounds.y - fallbackFrame.virtualOrigin.y,
            out.desktopBounds.width,
            out.desktopBounds.height,
        };
        FrameBuffer cropped = fallbackFrame.crop(local);
        if (cropped.width == out.desktopBounds.width && cropped.height == out.desktopBounds.height) {
            out.fallbackPixels = std::move(cropped.pixels);
        }
    }
}

bool DxgiCaptureBackend::ensureTextures(OutputDuplicator& out, const D3D11_TEXTURE2D_DESC& srcDesc) {
    if (out.gpuCache && out.staging) {
        D3D11_TEXTURE2D_DESC existing{};
        out.staging->GetDesc(&existing);
        if (existing.Width == srcDesc.Width && existing.Height == srcDesc.Height &&
            existing.Format == srcDesc.Format) {
            return true;
        }
    }

    D3D11_TEXTURE2D_DESC gpuDesc = srcDesc;
    gpuDesc.BindFlags = 0;
    gpuDesc.MiscFlags = 0;
    gpuDesc.Usage = D3D11_USAGE_DEFAULT;
    gpuDesc.CPUAccessFlags = 0;
    gpuDesc.MipLevels = 1;
    gpuDesc.ArraySize = 1;

    out.gpuCache.Reset();
    if (FAILED(out.device->CreateTexture2D(&gpuDesc, nullptr, &out.gpuCache))) {
        return false;
    }

    D3D11_TEXTURE2D_DESC stgDesc = gpuDesc;
    stgDesc.Usage = D3D11_USAGE_STAGING;
    stgDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    out.staging.Reset();
    if (FAILED(out.device->CreateTexture2D(&stgDesc, nullptr, &out.staging))) {
        return false;
    }
    return true;
}

bool DxgiCaptureBackend::captureVirtualDesktop(FrameBuffer& outFrame, std::vector<MonitorRect>* outMonitors) {
    if (!initialized_ || outputs_.empty()) return false;

    outFrame.allocate(virtualDesktop_.width, virtualDesktop_.height);
    outFrame.clear(0, 0, 0, 255);
    outFrame.virtualOrigin = virtualDesktop_;

    for (auto& out : outputs_) {
        DXGI_OUTDUPL_FRAME_INFO frameInfo{};
        ComPtr<IDXGIResource> desktopRes;
        // Wait briefly only if we haven't acquired any frame yet and have no fallback seed
        const UINT timeoutMs = (!out.hasGpuFrame && out.fallbackPixels.empty()) ? 40u : 0u;
        const HRESULT hr = out.duplication->AcquireNextFrame(timeoutMs, &frameInfo, &desktopRes);

        if (hr == DXGI_ERROR_ACCESS_LOST || hr == DXGI_ERROR_INVALID_CALL) {
            shutdown();
            return false;
        }

        if (SUCCEEDED(hr)) {
            ComPtr<ID3D11Texture2D> desktopTex;
            if (SUCCEEDED(desktopRes.As(&desktopTex))) {
                D3D11_TEXTURE2D_DESC desc{};
                desktopTex->GetDesc(&desc);
                // Only standard 8-bit BGRA/RGBA SDR textures supported directly; if HDR float16, let GDI fallback handle cleanly
                if (desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM &&
                    desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) {
                    out.duplication->ReleaseFrame();
                    shutdown();
                    return false;
                }
                if (ensureTextures(out, desc)) {
                    if (frameInfo.LastPresentTime.QuadPart != 0 || !out.hasGpuFrame) {
                        out.context->CopyResource(out.gpuCache.Get(), desktopTex.Get());
                        out.hasGpuFrame = true;
                        out.fallbackPixels.clear();
                    }
                }
            }
            out.duplication->ReleaseFrame();
        } else if (hr != DXGI_ERROR_WAIT_TIMEOUT) {
            shutdown();
            return false;
        }

        const int dstOffX = out.desktopBounds.x - virtualDesktop_.x;
        const int dstOffY = out.desktopBounds.y - virtualDesktop_.y;

        if (out.hasGpuFrame && out.gpuCache && out.staging) {
            D3D11_TEXTURE2D_DESC stgDesc{};
            out.staging->GetDesc(&stgDesc);
            out.context->CopyResource(out.staging.Get(), out.gpuCache.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(out.context->Map(out.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
                const int copyW = std::min({out.desktopBounds.width,
                                            virtualDesktop_.width - dstOffX,
                                            static_cast<int>(stgDesc.Width)});
                const int copyH = std::min({out.desktopBounds.height,
                                            virtualDesktop_.height - dstOffY,
                                            static_cast<int>(stgDesc.Height)});
                const size_t rowBytes = static_cast<size_t>(std::max(0, copyW)) * 4;
                const auto* srcBase = static_cast<const uint8_t*>(mapped.pData);

                for (int row = 0; row < copyH; ++row) {
                    uint8_t* dstRow = outFrame.pixels.data() +
                                      static_cast<size_t>(dstOffY + row) * outFrame.stride +
                                      static_cast<size_t>(dstOffX) * 4;
                    std::memcpy(dstRow, srcBase + static_cast<size_t>(row) * mapped.RowPitch, rowBytes);
                    forceOpaqueAlphaBGRA(dstRow, static_cast<size_t>(copyW));
                }
                out.context->Unmap(out.staging.Get(), 0);
            }
        } else if (!out.fallbackPixels.empty()) {
            const int copyW = std::min(out.desktopBounds.width, virtualDesktop_.width - dstOffX);
            const int copyH = std::min(out.desktopBounds.height, virtualDesktop_.height - dstOffY);
            const size_t rowBytes = static_cast<size_t>(copyW) * 4;
            const size_t srcStride = static_cast<size_t>(out.desktopBounds.width) * 4;
            for (int row = 0; row < copyH; ++row) {
                uint8_t* dstRow = outFrame.pixels.data() +
                                  static_cast<size_t>(dstOffY + row) * outFrame.stride +
                                  static_cast<size_t>(dstOffX) * 4;
                std::memcpy(dstRow, out.fallbackPixels.data() + static_cast<size_t>(row) * srcStride, rowBytes);
            }
        } else {
            // Monitor never presented yet and no seed -> let caller fall back cleanly
            return false;
        }
    }

    LARGE_INTEGER freq{}, counter{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    outFrame.timestampUs = freq.QuadPart > 0
                               ? static_cast<uint64_t>((counter.QuadPart * 1000000ULL) / static_cast<uint64_t>(freq.QuadPart))
                               : 0;

    if (outMonitors) {
        outMonitors->clear();
        outMonitors->reserve(outputs_.size());
        for (const auto& out : outputs_) {
            outMonitors->push_back({out.desktopBounds, out.isPrimary});
        }
    }
    return true;
}

} // namespace fastsnip
