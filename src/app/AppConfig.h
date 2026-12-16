#pragma once

#include "model/AutoSaveConfig.h"
#include "model/ToolbarConfig.h"
#include "ui/EditorTheme.h"

#include <cstdint>
#include <string>

namespace fastsnip {

struct AppConfig {
    ThemeMode themeMode = ThemeMode::System;
    int burstFps = 30;
    int maxBurstFrames = 90;
    bool autoCopyOnSelect = true;
    bool openEditorByDefault = true;
    bool runElevated = false;

    // Background auto-save queue & retention settings
    AutoSaveConfig autoSave{};

    // Configurable Row 1 editor toolbar icons
    ToolbarConfig toolbar{};

    // Lightweight update checker settings
    bool autoCheckUpdates = true;
    int64_t lastUpdateCheckEpoch = 0;
    std::wstring lastNotifiedVersion;

    static std::wstring defaultAutoSaveFolder();
    static std::wstring configFilePath();
    static AppConfig load();
    void save() const;

    static bool isRunKeyAutoStartEnabled();
    static bool isAutoStartEnabled(bool checkElevatedTask = true);
    static bool setAutoStartEnabled(bool enable, bool useElevatedTask = false);

    // Per-user (HKEY_CURRENT_USER\Software\Classes) .fsnip shell file association — zero admin required!
    static bool isFsnipAssociated();
    static bool setFsnipAssociated(bool enable);
    static void ensureFsnipShellRegistrationSynced(const std::wstring& appVersion);
};

} // namespace fastsnip
