#include "storage/AutoSaveQueue.h"

#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "storage/LayeredDocumentIO.h"

#include <windows.h>
#include <objbase.h>

#include <filesystem>
#include <iomanip>
#include <sstream>

namespace fastsnip {

namespace fs = std::filesystem;

namespace {
constexpr int64_t kAutoCleanupThrottleSec = 600; // Run background cleanup at most once every 10 minutes
} // namespace

AutoSaveQueue::~AutoSaveQueue() {
    shutdown();
}

void AutoSaveQueue::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_) return;
    stopping_ = false;
    running_ = true;
    worker_ = std::thread([this]() { workerLoop(); });
}

void AutoSaveQueue::shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_) return;
        stopping_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
    std::lock_guard<std::mutex> lock(mutex_);
    running_ = false;
    stopping_ = false;
}

void AutoSaveQueue::enqueueRawCapture(
    const std::vector<FrameBuffer>& frames,
    int playbackFps,
    const AutoSaveConfig& config,
    std::function<void(AutoSaveResult)> onSaved) {
    if (!config.enabled || config.folderPath.empty() || frames.empty()) return;
    if (frames.size() > 1 && config.burstMode == BurstAutoSaveMode::SkipBursts) return;

    CaptureDocument doc;
    doc.loadFrames(frames, playbackFps);
    enqueueDocument(std::move(doc), config, false, std::move(onSaved));
}

void AutoSaveQueue::enqueueDocument(
    CaptureDocument doc,
    const AutoSaveConfig& config,
    bool isEditedSnapshot,
    std::function<void(AutoSaveResult)> onSaved,
    std::wstring overrideTargetPath) {
    if (!config.enabled || config.folderPath.empty() || doc.empty()) return;
    if (doc.frameCount() > 1 && config.burstMode == BurstAutoSaveMode::SkipBursts && overrideTargetPath.empty()) return;

    Job job;
    job.isCleanupOnly = false;
    job.doc = std::move(doc);
    job.config = config;
    job.isEditedSnapshot = isEditedSnapshot;
    job.sequenceId = ++seqCounter_;
    job.overrideTargetPath = std::move(overrideTargetPath);
    job.onSaved = std::move(onSaved);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_ || stopping_) return;
        queue_.push_back(std::move(job));
    }
    cv_.notify_one();
}

void AutoSaveQueue::enqueueCleanup(
    const AutoSaveConfig& config,
    std::function<void(CleanupSummary)> onDone) {
    if (config.folderPath.empty()) return;

    Job job;
    job.isCleanupOnly = true;
    job.config = config;
    job.onCleanupDone = std::move(onDone);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_ || stopping_) return;
        queue_.push_back(std::move(job));
    }
    cv_.notify_one();
}

void AutoSaveQueue::waitForIdle() {
    std::unique_lock<std::mutex> lock(mutex_);
    idleCv_.wait(lock, [this]() { return queue_.empty() && !busy_; });
}

size_t AutoSaveQueue::pendingJobCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size() + (busy_ ? 1u : 0u);
}

std::wstring AutoSaveQueue::formatTimestampStem(std::wstring& outDateFolder, uint32_t seqId) {
    SYSTEMTIME st{};
    GetLocalTime(&st);

    std::wostringstream dateOss;
    dateOss << std::setfill(L'0')
            << std::setw(4) << st.wYear << L"-"
            << std::setw(2) << st.wMonth << L"-"
            << std::setw(2) << st.wDay;
    outDateFolder = dateOss.str();

    std::wostringstream stemOss;
    stemOss << outDateFolder << L"_"
            << std::setfill(L'0')
            << std::setw(2) << st.wHour << L"-"
            << std::setw(2) << st.wMinute << L"-"
            << std::setw(2) << st.wSecond << L"_"
            << std::setw(3) << (seqId % 1000u);
    return stemOss.str();
}

void AutoSaveQueue::workerLoop() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    D2DContext d2d;
    const bool d2dOk = d2d.initialize();
    Exporter exporter(d2d);

    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return !queue_.empty() || stopping_; });
            if (queue_.empty() && stopping_) {
                break;
            }
            job = std::move(queue_.front());
            queue_.pop_front();
            busy_ = true;
        }

        if (job.isCleanupOnly) {
            const CleanupSummary summary = AutoSaveCleaner::run(job.config);
            lastAutoCleanupEpoch_ = AutoSaveCleaner::currentEpochSeconds();
            if (job.onCleanupDone) {
                job.onCleanupDone(summary);
            }
        } else if (d2dOk && !job.doc.empty()) {
            AutoSaveResult res;
            res.frameCount = static_cast<int>(job.doc.frameCount());
            res.isEditedSnapshot = job.isEditedSnapshot;

            std::wstring dateFolder;
            std::wstring stem = formatTimestampStem(dateFolder, job.sequenceId);
            if (job.isEditedSnapshot) {
                stem += L"_edited";
            }

            fs::path targetDir(job.config.folderPath);
            if (job.config.folderLayout == FolderLayout::DailySubfolders) {
                targetDir /= dateFolder;
            }
            std::error_code ec;
            fs::create_directories(targetDir, ec);

            const size_t nFrames = job.doc.frameCount();

            // If updating an existing .fsnip file in place (e.g. closing Editor with edits), save atomically back to it!
            if (!job.overrideTargetPath.empty()) {
                res.success = LayeredDocumentIO::save(d2d, job.doc, job.overrideTargetPath);
                res.savedPath = job.overrideTargetPath;
            } else {
                const bool saveFsnip = (job.config.format == AutoSaveFormat::LayeredFsnip ||
                                        job.config.format == AutoSaveFormat::BothFsnipAndPng);
                const bool saveFlat = (job.config.format == AutoSaveFormat::FlattenedPng ||
                                       job.config.format == AutoSaveFormat::BothFsnipAndPng);

                if (saveFsnip) {
                    const std::wstring fsnipName = (nFrames > 1)
                                                       ? (stem + L"_burst_" + std::to_wstring(nFrames) + L"f.fsnip")
                                                       : (stem + L".fsnip");
                    const fs::path fsnipPath = targetDir / fsnipName;
                    if (LayeredDocumentIO::save(d2d, job.doc, fsnipPath.wstring())) {
                        res.success = true;
                        res.savedPath = fsnipPath.wstring();
                    }
                }

                if (saveFlat) {
                    if (nFrames == 1) {
                        const fs::path outFile = targetDir / (stem + L".png");
                        if (exporter.saveFrameToFile(job.doc.frameAt(0), outFile.wstring())) {
                            res.success = true;
                            if (res.savedPath.empty()) res.savedPath = outFile.wstring();
                        }
                    } else {
                        const std::wstring burstTag = stem + L"_burst_" + std::to_wstring(nFrames) + L"f";
                        switch (job.config.burstMode) {
                            case BurstAutoSaveMode::SubfolderPngs: {
                                const fs::path burstDir = targetDir / burstTag;
                                if (exporter.saveAllFramesPng(job.doc, burstDir.wstring(), L"frame") > 0) {
                                    res.success = true;
                                    if (res.savedPath.empty()) res.savedPath = burstDir.wstring();
                                }
                                break;
                            }
                            case BurstAutoSaveMode::ContactSheetPng: {
                                const fs::path outFile = targetDir / (burstTag + L"_sheet.png");
                                const FrameBuffer sheet = exporter.buildContactSheet(job.doc, 4, 12);
                                if (exporter.saveBufferToFile(sheet, outFile.wstring())) {
                                    res.success = true;
                                    if (res.savedPath.empty()) res.savedPath = outFile.wstring();
                                }
                                break;
                            }
                            case BurstAutoSaveMode::AnimatedGif: {
                                const fs::path outFile = targetDir / (burstTag + L".gif");
                                if (exporter.saveAnimatedGif(job.doc, outFile.wstring())) {
                                    res.success = true;
                                    if (res.savedPath.empty()) res.savedPath = outFile.wstring();
                                }
                                break;
                            }
                            case BurstAutoSaveMode::SubfolderAndGif: {
                                const fs::path burstDir = targetDir / burstTag;
                                const int saved = exporter.saveAllFramesPng(job.doc, burstDir.wstring(), L"frame");
                                const fs::path gifFile = targetDir / (burstTag + L".gif");
                                const bool gifOk = exporter.saveAnimatedGif(job.doc, gifFile.wstring());
                                if (saved > 0 || gifOk) {
                                    res.success = true;
                                    if (res.savedPath.empty()) res.savedPath = burstDir.wstring();
                                }
                                break;
                            }
                            case BurstAutoSaveMode::FirstFrameOnly: {
                                const fs::path outFile = targetDir / (stem + L".png");
                                if (exporter.saveFrameToFile(job.doc.frameAt(0), outFile.wstring())) {
                                    res.success = true;
                                    if (res.savedPath.empty()) res.savedPath = outFile.wstring();
                                }
                                break;
                            }
                            case BurstAutoSaveMode::SkipBursts:
                                break;
                        }
                    }
                }
            }

            if (job.onSaved) {
                job.onSaved(res);
            }

            // Periodic non-blocking retention cleanup on the same low-priority background thread
            const int64_t now = AutoSaveCleaner::currentEpochSeconds();
            if (res.success && (now - lastAutoCleanupEpoch_) >= kAutoCleanupThrottleSec) {
                AutoSaveCleaner::run(job.config, now);
                lastAutoCleanupEpoch_ = now;
            }
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            busy_ = false;
            if (queue_.empty()) {
                idleCv_.notify_all();
            }
        }
    }

    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }
}

} // namespace fastsnip
