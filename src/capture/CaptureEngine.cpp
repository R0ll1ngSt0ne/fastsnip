#include "capture/CaptureEngine.h"

#include <algorithm>
#include <chrono>
#include <windows.h>

namespace fastsnip {

CaptureEngine::~CaptureEngine() {
    shutdown();
}

bool CaptureEngine::warmUp() {
    return gdi_.initialize();
}

void CaptureEngine::shutdown() {
    cancelBurst();
    cancelTapSession();
    dxgi_.shutdown();
    gdi_.shutdown();
}

CaptureSession CaptureEngine::captureSingle() {
    CaptureSession session;
    LARGE_INTEGER freq{}, t0{}, t1{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    FrameBuffer frame;
    std::vector<MonitorRect> monitors;
    bool ok = gdi_.captureVirtualDesktop(frame, &monitors);
    if (!ok) {
        if (dxgi_.initialize()) {
            ok = dxgi_.captureVirtualDesktop(frame, &monitors);
            dxgi_.shutdown();
        }
    }
    if (ok && frame.isValid()) {
        session.virtualDesktop = frame.virtualOrigin;
        session.monitors = std::move(monitors);
        session.frames.push_back(std::move(frame));
    }

    QueryPerformanceCounter(&t1);
    if (freq.QuadPart > 0) {
        session.captureLatencyMs =
            static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
    }
    return session;
}

bool CaptureEngine::captureTapFrame() {
    FrameBuffer frame;
    std::vector<MonitorRect> monitors;
    if (!gdi_.captureVirtualDesktop(frame, &monitors)) {
        return false;
    }
    if (!tapActive_) {
        tapSession_ = {};
        tapSession_.virtualDesktop = frame.virtualOrigin;
        tapSession_.monitors = std::move(monitors);
        tapSession_.targetFps = 6; // Comfortable review speed for manually tapped keyframes
        tapActive_ = true;
    }
    // Cap tap session at 60 frames to stay RAM-friendly
    if (tapSession_.frames.size() >= 60) {
        return false;
    }
    tapSession_.frames.push_back(std::move(frame));
    return true;
}

CaptureSession CaptureEngine::finishTapSession() {
    tapActive_ = false;
    CaptureSession out = std::move(tapSession_);
    tapSession_ = {};
    return out;
}

void CaptureEngine::cancelTapSession() {
    tapActive_ = false;
    tapSession_ = {};
}

bool CaptureEngine::startBurst(
    int targetFps,
    int maxFrames,
    std::function<void(const BurstProgress&)> onProgress) {
    if (burstRunning_.load()) return false;

    const int clampedFps = std::clamp(targetFps, 5, 60);
    const int clampedMax = std::clamp(maxFrames, 2, 180);

    {
        std::lock_guard<std::mutex> lock(burstMutex_);
        burstSession_ = {};
        burstSession_.targetFps = clampedFps;
        burstSession_.frames.reserve(static_cast<size_t>(clampedMax));
    }

    burstCancel_.store(false);
    burstRunning_.store(true);

    burstThread_ = std::thread([this, clampedFps, clampedMax, onProgress = std::move(onProgress)]() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);

        // Grab an immediate crisp Frame 0 via GDI so zero-motion monitors are seeded instantly
        GdiCaptureBackend workerGdi;
        workerGdi.initialize();

        FrameBuffer seedFrame;
        std::vector<MonitorRect> monitors;
        const bool gotSeed = workerGdi.captureVirtualDesktop(seedFrame, &monitors);

        DxgiCaptureBackend workerDxgi;
        bool useDxgi = workerDxgi.initialize();
        if (useDxgi && gotSeed) {
            workerDxgi.seedUnprimedFromFallback(seedFrame);
        }

        const auto startClock = std::chrono::steady_clock::now();
        const auto framePeriod = std::chrono::microseconds(1000000 / clampedFps);

        int captured = 0;
        if (gotSeed && !burstCancel_.load()) {
            {
                std::lock_guard<std::mutex> lock(burstMutex_);
                burstSession_.virtualDesktop = seedFrame.virtualOrigin;
                burstSession_.monitors = monitors;
                burstSession_.frames.push_back(std::move(seedFrame));
            }
            captured = 1;
            if (onProgress) {
                onProgress({captured, clampedMax, clampedFps, 0.0, useDxgi});
            }
        }

        auto nextDeadline = startClock + framePeriod;

        while (burstRunning_.load() && !burstCancel_.load() && captured < clampedMax) {
            const auto now = std::chrono::steady_clock::now();
            if (now < nextDeadline) {
                const auto waitMs = std::chrono::duration_cast<std::chrono::milliseconds>(nextDeadline - now).count();
                if (waitMs > 2) {
                    Sleep(static_cast<DWORD>(waitMs - 1));
                } else {
                    Sleep(1);
                }
                continue;
            }
            // Catch up cleanly if a frame took slightly longer than framePeriod
            nextDeadline += framePeriod;
            if (nextDeadline < now) {
                nextDeadline = now + framePeriod;
            }

            FrameBuffer frame;
            bool ok = false;
            if (useDxgi) {
                ok = workerDxgi.captureVirtualDesktop(frame, monitors.empty() ? &monitors : nullptr);
                if (!ok) {
                    // Seamless runtime fallback to GDI if DXGI lost access mid-burst
                    useDxgi = false;
                    workerDxgi.shutdown();
                }
            }
            if (!ok) {
                ok = workerGdi.captureVirtualDesktop(frame, monitors.empty() ? &monitors : nullptr);
            }

            if (ok && frame.isValid()) {
                {
                    std::lock_guard<std::mutex> lock(burstMutex_);
                    if (burstSession_.virtualDesktop.isEmpty()) {
                        burstSession_.virtualDesktop = frame.virtualOrigin;
                        burstSession_.monitors = monitors;
                    }
                    burstSession_.frames.push_back(std::move(frame));
                }
                ++captured;
                const double elapsed =
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - startClock).count();
                if (onProgress) {
                    onProgress({captured, clampedMax, clampedFps, elapsed, useDxgi});
                }
            }
        }

        workerDxgi.shutdown();
        workerGdi.shutdown();
        burstRunning_.store(false);
    });

    return true;
}

CaptureSession CaptureEngine::stopBurst() {
    burstRunning_.store(false);
    if (burstThread_.joinable()) {
        burstThread_.join();
    }
    std::lock_guard<std::mutex> lock(burstMutex_);
    CaptureSession out = std::move(burstSession_);
    burstSession_ = {};
    return out;
}

void CaptureEngine::cancelBurst() {
    burstCancel_.store(true);
    burstRunning_.store(false);
    if (burstThread_.joinable()) {
        burstThread_.join();
    }
    std::lock_guard<std::mutex> lock(burstMutex_);
    burstSession_ = {};
}

} // namespace fastsnip
