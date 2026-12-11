#pragma once

#include "capture/CapturedFrame.h"
#include "capture/DxgiCaptureBackend.h"
#include "capture/GdiCaptureBackend.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>

namespace fastsnip {

struct BurstProgress {
    int frameCount = 0;
    int maxFrames = 90;
    int targetFps = 30;
    double elapsedSec = 0.0;
    bool usingDxgi = false;
};

class CaptureEngine {
public:
    CaptureEngine() = default;
    ~CaptureEngine();

    CaptureEngine(const CaptureEngine&) = delete;
    CaptureEngine& operator=(const CaptureEngine&) = delete;

    // Pre-warms capture surfaces so PrintScreen reacts in <15ms.
    bool warmUp();
    void shutdown();

    // Instant single-frame capture of entire virtual desktop.
    CaptureSession captureSingle();

    // Multi-tap capture session (Ctrl+PrintScreen repeatedly, then finish).
    bool isTapSessionActive() const noexcept { return tapActive_; }
    int tapFrameCount() const noexcept { return static_cast<int>(tapSession_.frames.size()); }
    bool captureTapFrame();
    CaptureSession finishTapSession();
    void cancelTapSession();

    // Threaded rapid burst capture (Shift+PrintScreen to start/stop).
    bool isBurstActive() const noexcept { return burstRunning_.load(); }
    bool startBurst(int targetFps, int maxFrames, std::function<void(const BurstProgress&)> onProgress);
    CaptureSession stopBurst();
    void cancelBurst();

private:
    GdiCaptureBackend gdi_;
    DxgiCaptureBackend dxgi_;

    // Multi-tap session state (UI thread only)
    bool tapActive_ = false;
    CaptureSession tapSession_;

    // Timed rapid burst state
    std::atomic<bool> burstRunning_{false};
    std::atomic<bool> burstCancel_{false};
    std::thread burstThread_;
    std::mutex burstMutex_;
    CaptureSession burstSession_;
};

} // namespace fastsnip
