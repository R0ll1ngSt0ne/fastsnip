#pragma once

#include "model/AutoSaveConfig.h"
#include "model/CaptureDocument.h"
#include "storage/AutoSaveCleaner.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fastsnip {

struct AutoSaveResult {
    bool success = false;
    std::wstring savedPath;
    int frameCount = 0;
    bool isEditedSnapshot = false;
};

// Zero-UI-latency background disk persistence queue.
// Owns a dedicated low-priority worker thread with its own COM/D2D/WIC context
// so enqueuing captures never blocks selection or editor responsiveness.
class AutoSaveQueue {
public:
    AutoSaveQueue() = default;
    ~AutoSaveQueue();

    AutoSaveQueue(const AutoSaveQueue&) = delete;
    AutoSaveQueue& operator=(const AutoSaveQueue&) = delete;

    void start();
    // Gracefully drains all pending queued captures to disk before joining the worker thread.
    void shutdown();

    // Non-blocking (<1 ms) enqueue of raw captured frame(s) straight from region selection.
    void enqueueRawCapture(
        const std::vector<FrameBuffer>& frames,
        int playbackFps,
        const AutoSaveConfig& config,
        std::function<void(AutoSaveResult)> onSaved = nullptr);

    // Non-blocking enqueue of a full CaptureDocument (including annotations, crops, torn edges).
    // If `overrideTargetPath` is non-empty and ends with .fsnip, updates that exact layered file atomically.
    void enqueueDocument(
        CaptureDocument doc,
        const AutoSaveConfig& config,
        bool isEditedSnapshot,
        std::function<void(AutoSaveResult)> onSaved = nullptr,
        std::wstring overrideTargetPath = L"");

    // Schedules a background retention cleanup pass (used on startup or manual "Run Cleanup Now").
    void enqueueCleanup(
        const AutoSaveConfig& config,
        std::function<void(CleanupSummary)> onDone = nullptr);

    // Blocks caller until all currently queued jobs finish (useful for tests & verification).
    void waitForIdle();

    size_t pendingJobCount() const;

private:
    struct Job {
        bool isCleanupOnly = false;
        CaptureDocument doc;
        AutoSaveConfig config;
        bool isEditedSnapshot = false;
        uint32_t sequenceId = 0;
        std::wstring overrideTargetPath;
        std::function<void(AutoSaveResult)> onSaved;
        std::function<void(CleanupSummary)> onCleanupDone;
    };

    void workerLoop();
    static std::wstring formatTimestampStem(std::wstring& outDateFolder, uint32_t seqId);

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable idleCv_;
    std::deque<Job> queue_;
    bool running_ = false;
    bool stopping_ = false;
    bool busy_ = false;
    std::thread worker_;
    std::atomic<uint32_t> seqCounter_{0};
    int64_t lastAutoCleanupEpoch_ = 0;
};

} // namespace fastsnip
