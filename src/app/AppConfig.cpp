#include "app/AppConfig.h"
#include "shellext/FsnipShellExtGuids.h"

#include <algorithm>
#include <filesystem>
#include <windows.h>
#include <shlobj.h>

namespace fastsnip {

namespace {
constexpr wchar_t kRunRegPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"FastSnip";
} // namespace

std::wstring AppConfig::defaultAutoSaveFolder() {
    PWSTR pictures = nullptr;
    std::wstring folder;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &pictures)) && pictures) {
        folder = std::wstring(pictures) + L"\\FastSnip";
        CoTaskMemFree(pictures);
    } else {
        folder = L"C:\\FastSnip_Captures";
    }
    return folder;
}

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

    // Background Auto-Save Queue settings
    cfg.autoSave.enabled =
        GetPrivateProfileIntW(L"AutoSave", L"Enabled", 1, path.c_str()) != 0;
    cfg.autoSave.saveEditedOnClose =
        GetPrivateProfileIntW(L"AutoSave", L"SaveEditedOnClose", 1, path.c_str()) != 0;
    const int fmtInt = std::clamp<int>(
        GetPrivateProfileIntW(L"AutoSave", L"Format", static_cast<int>(AutoSaveFormat::LayeredFsnip), path.c_str()),
        0, 2);
    cfg.autoSave.format = static_cast<AutoSaveFormat>(fmtInt);
    const std::wstring defFolder = defaultAutoSaveFolder();
    wchar_t folderBuf[1024] = {};
    GetPrivateProfileStringW(L"AutoSave", L"FolderPath", defFolder.c_str(), folderBuf, 1024, path.c_str());
    cfg.autoSave.folderPath = (folderBuf[0] != L'\0') ? std::wstring(folderBuf) : defFolder;

    const int layoutInt = std::clamp<int>(
        GetPrivateProfileIntW(L"AutoSave", L"FolderLayout", static_cast<int>(FolderLayout::Flat), path.c_str()),
        0, 1);
    cfg.autoSave.folderLayout = static_cast<FolderLayout>(layoutInt);

    const int burstModeInt = std::clamp<int>(
        GetPrivateProfileIntW(L"AutoSave", L"BurstMode", static_cast<int>(BurstAutoSaveMode::SubfolderPngs), path.c_str()),
        0, 5);
    cfg.autoSave.burstMode = static_cast<BurstAutoSaveMode>(burstModeInt);

    cfg.autoSave.maxAgeDays = std::clamp<int>(
        GetPrivateProfileIntW(L"AutoSave", L"MaxAgeDays", cfg.autoSave.maxAgeDays, path.c_str()), 0, 3650);
    cfg.autoSave.maxCaptures = std::clamp<int>(
        GetPrivateProfileIntW(L"AutoSave", L"MaxCaptures", cfg.autoSave.maxCaptures, path.c_str()), 0, 100000);
    cfg.autoSave.maxFolderSizeMB = std::clamp<int>(
        GetPrivateProfileIntW(L"AutoSave", L"MaxFolderSizeMB", cfg.autoSave.maxFolderSizeMB, path.c_str()), 0, 1048576);

    // Update settings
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

    WritePrivateProfileStringW(L"AutoSave", L"Enabled", autoSave.enabled ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"AutoSave", L"SaveEditedOnClose", autoSave.saveEditedOnClose ? L"1" : L"0", path.c_str());
    WritePrivateProfileStringW(L"AutoSave", L"Format", std::to_wstring(static_cast<int>(autoSave.format)).c_str(), path.c_str());
    WritePrivateProfileStringW(L"AutoSave", L"FolderPath", autoSave.folderPath.c_str(), path.c_str());
    WritePrivateProfileStringW(L"AutoSave", L"FolderLayout", std::to_wstring(static_cast<int>(autoSave.folderLayout)).c_str(), path.c_str());
    WritePrivateProfileStringW(L"AutoSave", L"BurstMode", std::to_wstring(static_cast<int>(autoSave.burstMode)).c_str(), path.c_str());
    WritePrivateProfileStringW(L"AutoSave", L"MaxAgeDays", std::to_wstring(autoSave.maxAgeDays).c_str(), path.c_str());
    WritePrivateProfileStringW(L"AutoSave", L"MaxCaptures", std::to_wstring(autoSave.maxCaptures).c_str(), path.c_str());
    WritePrivateProfileStringW(L"AutoSave", L"MaxFolderSizeMB", std::to_wstring(autoSave.maxFolderSizeMB).c_str(), path.c_str());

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

bool AppConfig::isFsnipAssociated() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\.fsnip", 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t val[128] = {};
    DWORD sz = sizeof(val);
    DWORD type = 0;
    const LONG rc = RegQueryValueExW(hKey, nullptr, nullptr, &type, reinterpret_cast<BYTE*>(val), &sz);
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS && type == REG_SZ && wcscmp(val, L"FastSnip.Document") == 0;
}

bool AppConfig::setFsnipAssociated(bool enable) {
    auto writeRegStr = [](const std::wstring& subkey, const wchar_t* valueName, const std::wstring& value) -> bool {
        HKEY hKey = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
            return false;
        }
        const LONG rc = RegSetValueExW(
            hKey, valueName, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(value.c_str()),
            static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(hKey);
        return rc == ERROR_SUCCESS;
    };

    using namespace shellext;
    const std::wstring clsidKey = std::wstring(L"Software\\Classes\\CLSID\\") + kThumbnailProviderClsidStr;
    const std::wstring inprocKey = clsidKey + L"\\InprocServer32";
    const std::wstring extShellEx = std::wstring(L"Software\\Classes\\.fsnip\\ShellEx\\") + kThumbnailShellExGuidStr;
    const std::wstring progShellEx = std::wstring(L"Software\\Classes\\FastSnip.Document\\ShellEx\\") + kThumbnailShellExGuidStr;

    bool ok = true;
    if (enable) {
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        const std::wstring exeStr(exePath);
        ok = ok && writeRegStr(L"Software\\Classes\\.fsnip", nullptr, L"FastSnip.Document");
        ok = ok && writeRegStr(L"Software\\Classes\\FastSnip.Document", nullptr, L"FastSnip Layered Capture");
        ok = ok && writeRegStr(L"Software\\Classes\\FastSnip.Document\\DefaultIcon", nullptr, L"\"" + exeStr + L"\",0");
        ok = ok && writeRegStr(L"Software\\Classes\\FastSnip.Document\\shell\\open\\command", nullptr, L"\"" + exeStr + L"\" \"%1\"");

        // Register per-user Windows Explorer IThumbnailProvider shell extension if FastSnipShellExt.dll sits beside FastSnip.exe
        std::error_code ec;
        const std::filesystem::path dllPath = std::filesystem::path(exeStr).parent_path() / kShellExtDllName;
        if (std::filesystem::exists(dllPath, ec)) {
            ok = ok && writeRegStr(clsidKey, nullptr, L"FastSnip Thumbnail Provider");
            ok = ok && writeRegStr(inprocKey, nullptr, dllPath.wstring());
            ok = ok && writeRegStr(inprocKey, L"ThreadingModel", L"Apartment");
            ok = ok && writeRegStr(extShellEx, nullptr, kThumbnailProviderClsidStr);
            ok = ok && writeRegStr(progShellEx, nullptr, kThumbnailProviderClsidStr);
        }
    } else {
        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\.fsnip");
        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\FastSnip.Document");
        RegDeleteTreeW(HKEY_CURRENT_USER, clsidKey.c_str());
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return ok;
}

} // namespace fastsnip
