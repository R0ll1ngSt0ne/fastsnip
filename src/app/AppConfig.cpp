#include "app/AppConfig.h"

#include <algorithm>
#include <filesystem>
#include <windows.h>
#include <shlobj.h>

namespace fastsnip {

namespace {
constexpr wchar_t kRunRegPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"FastSnip";
} // namespace

std::wstring AppConfig::configFilePath() {
    PWSTR appData = nullptr;
    std::wstring folder;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData)) && appData) {
        folder = std::wstring(appData) + L"\\FastSnip";
        CoTaskMemFree(appData);
    } else {
        folder = L".";
    }
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    return folder + L"\\config.ini";
}

AppConfig AppConfig::load() {
    AppConfig cfg;
    const std::wstring path = configFilePath();
    cfg.burstFps = std::clamp<int>(
        GetPrivateProfileIntW(L"Capture", L"BurstFps", cfg.burstFps, path.c_str()), 5, 60);
    cfg.maxBurstFrames = std::clamp<int>(
        GetPrivateProfileIntW(L"Capture", L"MaxBurstFrames", cfg.maxBurstFrames, path.c_str()), 10, 180);
    cfg.autoCopyOnSelect =
        GetPrivateProfileIntW(L"Capture", L"AutoCopyOnSelect", 1, path.c_str()) != 0;
    cfg.openEditorByDefault =
        GetPrivateProfileIntW(L"Capture", L"OpenEditorByDefault", 1, path.c_str()) != 0;

    cfg.autoCheckUpdates =
        GetPrivateProfileIntW(L"Updates", L"AutoCheck", 1, path.c_str()) != 0;

    wchar_t epochBuf[64] = {};
    if (GetPrivateProfileStringW(L"Updates", L"LastCheckEpoch", L"0", epochBuf, 64, path.c_str()) > 0) {
        try {
            cfg.lastUpdateCheckEpoch = std::stoll(epochBuf);
        } catch (...) {
            cfg.lastUpdateCheckEpoch = 0;
        }
    }

    wchar_t verBuf[64] = {};
    if (GetPrivateProfileStringW(L"Updates", L"LastNotifiedVersion", L"", verBuf, 64, path.c_str()) > 0) {
        cfg.lastNotifiedVersion = verBuf;
    }
    return cfg;
}

void AppConfig::save() const {
    const std::wstring path = configFilePath();
    WritePrivateProfileStringW(L"Capture", L"BurstFps", std::to_wstring(burstFps).c_str(), path.c_str());
    WritePrivateProfileStringW(L"Capture", L"MaxBurstFrames", std::to_wstring(maxBurstFrames).c_str(), path.c_str());
    WritePrivateProfileStringW(L"Capture", L"AutoCopyOnSelect", autoCopyOnSelect ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"Capture", L"OpenEditorByDefault", openEditorByDefault ? L"1" : L"0", path.c_str());

    WritePrivateProfileStringW(L"Updates", L"AutoCheck", autoCheckUpdates ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"Updates", L"LastCheckEpoch", std::to_wstring(lastUpdateCheckEpoch).c_str(), path.c_str());
    WritePrivateProfileStringW(L"Updates", L"LastNotifiedVersion", lastNotifiedVersion.c_str(), path.c_str());
}

bool AppConfig::isAutoStartEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    const LONG rc = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, nullptr, &size);
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS && type == REG_SZ && size > 2;
}

bool AppConfig::setAutoStartEnabled(bool enable) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegPath, 0, KEY_WRITE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    LONG rc = ERROR_SUCCESS;
    if (enable) {
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        const std::wstring cmd = std::wstring(L"\"") + exePath + L"\"";
        rc = RegSetValueExW(
            hKey,
            kRunValueName,
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(cmd.c_str()),
            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(hKey, kRunValueName);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}

} // namespace fastsnip
