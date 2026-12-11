#pragma once

#include <string>

namespace fastsnip {

struct AppConfig {
    int burstFps = 30;
    int maxBurstFrames = 90;
    bool autoCopyOnSelect = true;
    bool openEditorByDefault = true;

    static std::wstring configFilePath();
    static AppConfig load();
    void save() const;

    static bool isAutoStartEnabled();
    static bool setAutoStartEnabled(bool enable);
};

} // namespace fastsnip
