#pragma once

#include "model/SemVer.h"

#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace fastsnip {

struct UpdateCheckResult {
    bool success = false;
    bool updateAvailable = false;
    SemVer currentVersion{};
    SemVer latestVersion{};
    std::wstring releaseUrl;
    bool isManual = false;
};

// Lightweight, GitHub-API-free update checker using a single WinHTTP HEAD request
// against github.com/<owner>/<repo>/releases/latest with redirects disabled.
class UpdateChecker {
public:
    UpdateChecker(std::wstring repoOwner, std::wstring repoName, SemVer currentVersion);
    ~UpdateChecker();

    UpdateChecker(const UpdateChecker&) = delete;
    UpdateChecker& operator=(const UpdateChecker&) = delete;

    // Launches a background HEAD request if one is not already in flight.
    // Returns false if a check is already running.
    bool checkAsync(bool isManual, std::function<void(UpdateCheckResult)> onComplete);

    // Synchronous check helper (safe to call from worker thread).
    UpdateCheckResult checkSync(bool isManual) const;

    // Waits cleanly for any in-flight check thread to finish on shutdown.
    void shutdown();

    static int64_t currentEpochSeconds() noexcept;

private:
    std::wstring repoOwner_;
    std::wstring repoName_;
    SemVer currentVersion_;

    std::atomic<bool> inFlight_{false};
    std::atomic<bool> cancelling_{false};
    std::thread worker_;
};

} // namespace fastsnip
