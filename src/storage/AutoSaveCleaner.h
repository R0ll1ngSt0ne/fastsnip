#pragma once

#include "model/AutoSaveConfig.h"

#include <cstdint>

namespace fastsnip {

struct CleanupSummary {
    int removedItems = 0;
    uint64_t freedBytes = 0;
    int remainingItems = 0;
    uint64_t remainingBytes = 0;
};

struct FolderUsageStats {
    int captureCount = 0;
    uint64_t totalBytes = 0;
};

class AutoSaveCleaner {
public:
    // Read-only scan returning count and byte size of FastSnip-managed captures in `config.folderPath`.
    static FolderUsageStats inspect(const AutoSaveConfig& config);

    // Scans `config.folderPath` (and any YYYY-MM-DD daily subfolders) and deletes ONLY
    // FastSnip-named capture files/burst directories violating maxAgeDays, maxCaptures,
    // or maxFolderSizeMB. Never deletes unrelated user files.
    static CleanupSummary run(const AutoSaveConfig& config, int64_t nowEpochSec = 0);

    static int64_t currentEpochSeconds() noexcept;
};

} // namespace fastsnip
