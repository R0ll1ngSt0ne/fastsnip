#include "capture/GdiCaptureBackend.h"

#include <cstring>

namespace fastsnip {

PixelRect queryVirtualDesktopBounds() {
    return {
        GetSystemMetrics(SM_XVIRTUALSCREEN),
        GetSystemMetrics(SM_YVIRTUALSCREEN),
        GetSystemMetrics(SM_CXVIRTUALSCREEN),
        GetSystemMetrics(SM_CYVIRTUALSCREEN),
    };
}

std::vector<MonitorRect> queryMonitors() {
    std::vector<MonitorRect> result;
    EnumDisplayMonitors(
        nullptr,
        nullptr,
        [](HMONITOR hMon, HDC, LPRECT, LPARAM data) -> BOOL {
            auto* list = reinterpret_cast<std::vector<MonitorRect>*>(data);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hMon, &mi)) {
                MonitorRect m;
                m.bounds = {
                    mi.rcMonitor.left,
                    mi.rcMonitor.top,
                    mi.rcMonitor.right - mi.rcMonitor.left,
                    mi.rcMonitor.bottom - mi.rcMonitor.top,
                };
                m.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
                list->push_back(m);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&result));
    return result;
}

void forceOpaqueAlphaBGRA(uint8_t* bgraPixels, size_t pixelCount) noexcept {
    if (!bgraPixels || pixelCount == 0) return;
    size_t i = 0;
    // Process 2 BGRA pixels (8 bytes) per iteration
    if ((reinterpret_cast<uintptr_t>(bgraPixels) & 7u) == 0) {
        auto* p64 = reinterpret_cast<uint64_t*>(bgraPixels);
        const size_t pairs = pixelCount / 2;
        for (size_t k = 0; k < pairs; ++k) {
            p64[k] |= 0xFF000000FF000000ULL;
        }
        i = pairs * 2;
    }
    for (; i < pixelCount; ++i) {
        bgraPixels[i * 4 + 3] = 0xFF;
    }
}

GdiCaptureBackend::~GdiCaptureBackend() {
    shutdown();
}

bool GdiCaptureBackend::initialize() {
    const PixelRect vr = queryVirtualDesktopBounds();
    if (vr.isEmpty()) return false;
    return ensureSurface(vr.width, vr.height);
}

void GdiCaptureBackend::shutdown() {
    if (memDC_) {
        if (oldBmp_) {
            SelectObject(memDC_, oldBmp_);
            oldBmp_ = nullptr;
        }
        DeleteDC(memDC_);
        memDC_ = nullptr;
    }
    if (dib_) {
        DeleteObject(dib_);
        dib_ = nullptr;
    }
    dibBits_ = nullptr;
    surfW_ = 0;
    surfH_ = 0;
}

bool GdiCaptureBackend::ensureSurface(int width, int height) {
    if (memDC_ && dib_ && dibBits_ && surfW_ == width && surfH_ == height) {
        return true;
    }
    shutdown();

    HDC screenDC = GetDC(nullptr);
    if (!screenDC) return false;

    memDC_ = CreateCompatibleDC(screenDC);
    if (!memDC_) {
        ReleaseDC(nullptr, screenDC);
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    dib_ = CreateDIBSection(screenDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screenDC);

    if (!dib_ || !bits) {
        shutdown();
        return false;
    }

    oldBmp_ = SelectObject(memDC_, dib_);
    dibBits_ = static_cast<uint8_t*>(bits);
    surfW_ = width;
    surfH_ = height;
    return true;
}

bool GdiCaptureBackend::captureVirtualDesktop(FrameBuffer& outFrame, std::vector<MonitorRect>* outMonitors) {
    const PixelRect vr = queryVirtualDesktopBounds();
    if (vr.isEmpty()) return false;
    if (!ensureSurface(vr.width, vr.height)) return false;

    HDC screenDC = GetDC(nullptr);
    if (!screenDC) return false;

    const BOOL ok = BitBlt(memDC_, 0, 0, vr.width, vr.height, screenDC, vr.x, vr.y, SRCCOPY | CAPTUREBLT);
    ReleaseDC(nullptr, screenDC);
    if (!ok) return false;

    outFrame.allocate(vr.width, vr.height);
    outFrame.virtualOrigin = vr;

    LARGE_INTEGER freq{}, counter{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    outFrame.timestampUs = freq.QuadPart > 0
                               ? static_cast<uint64_t>((counter.QuadPart * 1000000ULL) / static_cast<uint64_t>(freq.QuadPart))
                               : 0;

    const size_t totalBytes = static_cast<size_t>(vr.width) * static_cast<size_t>(vr.height) * 4;
    std::memcpy(outFrame.pixels.data(), dibBits_, totalBytes);
    forceOpaqueAlphaBGRA(outFrame.pixels.data(), static_cast<size_t>(vr.width) * static_cast<size_t>(vr.height));

    if (outMonitors) {
        *outMonitors = queryMonitors();
    }
    return true;
}

} // namespace fastsnip
