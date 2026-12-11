#pragma once

#include "model/AutoSaveConfig.h"

#include <cstdint>
#include <string>

namespace fastsnip {

struct AppConfig {
    int burstFps = 30;
    int maxBurstFrames = 90;
    bool autoCopyOnSelect = true;
    bool openEditorByDefault = true;

    // Background auto-save queue & retention settings
    AutoSaveConfig autoSave{};

    // Lightweight update checker settings
    bool autoCheckUpdates = true;
    int64_t lastUpdateCheckEpoch = 0;
    std::wstring lastNotifiedVersion;

    static std::wstring defaultAutoSaveFolder();
    static std::wstring configFilePath();
    static AppConfig load();
    void save() const;

    static bool isAutoStartEnabled();
    static bool setAutoStartEnabled(bool enable);
};

} // namespace fastsnip
