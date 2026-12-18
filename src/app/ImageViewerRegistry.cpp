#include "app/ImageViewerRegistry.h"
#include "app/ResourceIds.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

namespace fastsnip {

namespace {

bool writeHkcuSz(const std::wstring& subkey, const wchar_t* valueName, const std::wstring& value) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    const LONG rc = RegSetValueExW(
        hKey,
        valueName,
        0,
        REG_SZ,
        reinterpret_cast<const BYTE*>(value.c_str()),
        static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}

} // namespace

bool ImageViewerRegistry::isRegisteredAsImageViewer() {
    HKEY hKey = nullptr;
    const std::wstring assocPath = std::wstring(kCapabilitiesPath) + L"\\FileAssociations";
    if (RegOpenKeyExW(HKEY_CURRENT_USER, assocPath.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t val[128] = {};
    DWORD sz = sizeof(val);
    DWORD type = 0;
    const LONG rc = RegQueryValueExW(hKey, L".png", nullptr, &type, reinterpret_cast<BYTE*>(val), &sz);
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS && type == REG_SZ && _wcsicmp(val, kProgIdImage) == 0;
}

bool ImageViewerRegistry::isRegisteredAsPdfReader() {
    HKEY hKey = nullptr;
    const std::wstring assocPath = std::wstring(kCapabilitiesPath) + L"\\FileAssociations";
    if (RegOpenKeyExW(HKEY_CURRENT_USER, assocPath.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t val[128] = {};
    DWORD sz = sizeof(val);
    DWORD type = 0;
    const LONG rc = RegQueryValueExW(hKey, L".pdf", nullptr, &type, reinterpret_cast<BYTE*>(val), &sz);
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS && type == REG_SZ && _wcsicmp(val, kProgIdPdf) == 0;
}

bool ImageViewerRegistry::setRegisteredAsImageViewer(bool enable) {
    bool ok = true;
    const std::wstring fileAssocKey = std::wstring(kCapabilitiesPath) + L"\\FileAssociations";
    if (enable) {
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        const std::wstring exeStr(exePath);
        const std::wstring openCmd = L"\"" + exeStr + L"\" \"%1\"";
        const std::wstring appIconVal = formatExeResourceIconValue(exeStr, kIconIdApp);
        const std::wstring imageIconVal = formatExeResourceIconValue(exeStr, kIconIdImage);

        // 1. Register FastSnip.Image ProgID for standard image formats (explicit default 'open' verb + distinct Image icon!)
        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Image", nullptr, L"FastSnip Image");
        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Image\\DefaultIcon", nullptr, imageIconVal);
        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Image\\shell", nullptr, L"open");
        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Image\\shell\\open", nullptr, L"Open with FastSnip");
        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Image\\shell\\open", L"FriendlyAppName", L"FastSnip");
        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Image\\shell\\open\\command", nullptr, openCmd);

        // 2. Register Applications\FastSnip.exe so Explorer "Open with" lists FastSnip immediately
        ok = ok && writeHkcuSz(L"Software\\Classes\\Applications\\FastSnip.exe", L"FriendlyAppName", L"FastSnip");
        ok = ok && writeHkcuSz(L"Software\\Classes\\Applications\\FastSnip.exe\\DefaultIcon", nullptr, appIconVal);
        ok = ok && writeHkcuSz(L"Software\\Classes\\Applications\\FastSnip.exe\\shell", nullptr, L"open");
        ok = ok && writeHkcuSz(L"Software\\Classes\\Applications\\FastSnip.exe\\shell\\open\\command", nullptr, openCmd);

        // 3. Register Capabilities & FileAssociations for Windows 10/11 Settings -> Default Apps
        ok = ok && writeHkcuSz(kCapabilitiesPath, L"ApplicationName", L"FastSnip");
        ok = ok && writeHkcuSz(
            kCapabilitiesPath,
            L"ApplicationDescription",
            L"Ultra-fast native Windows PDF reader, image viewer, screen capture tool, and layered annotation editor");
        ok = ok && writeHkcuSz(fileAssocKey, L".fsnip", L"FastSnip.Document");
        ok = ok && writeHkcuSz(L"Software\\Classes\\Applications\\FastSnip.exe\\SupportedTypes", L".fsnip", L"");

        for (const wchar_t* ext : kViewerExtensions) {
            ok = ok && writeHkcuSz(fileAssocKey, ext, kProgIdImage);
            ok = ok && writeHkcuSz(L"Software\\Classes\\Applications\\FastSnip.exe\\SupportedTypes", ext, L"");
            // Add to per-user OpenWithProgids so FastSnip appears under every extension's Open With menu
            ok = ok && writeHkcuSz(std::wstring(L"Software\\Classes\\") + ext + L"\\OpenWithProgids", kProgIdImage, L"");
        }

        ok = ok && writeHkcuSz(L"Software\\RegisteredApplications", L"FastSnip", kCapabilitiesPath);
    } else {
        const bool keepPdf = isRegisteredAsPdfReader();
        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\FastSnip.Image");
        HKEY hAssoc = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, fileAssocKey.c_str(), 0, KEY_WRITE, &hAssoc) == ERROR_SUCCESS) {
            RegDeleteValueW(hAssoc, L".fsnip");
            for (const wchar_t* ext : kViewerExtensions) RegDeleteValueW(hAssoc, ext);
            RegCloseKey(hAssoc);
        }
        HKEY hSup = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\Applications\\FastSnip.exe\\SupportedTypes", 0, KEY_WRITE, &hSup) == ERROR_SUCCESS) {
            RegDeleteValueW(hSup, L".fsnip");
            for (const wchar_t* ext : kViewerExtensions) RegDeleteValueW(hSup, ext);
            RegCloseKey(hSup);
        }
        for (const wchar_t* ext : kViewerExtensions) {
            HKEY hOw = nullptr;
            const std::wstring owKey = std::wstring(L"Software\\Classes\\") + ext + L"\\OpenWithProgids";
            if (RegOpenKeyExW(HKEY_CURRENT_USER, owKey.c_str(), 0, KEY_WRITE, &hOw) == ERROR_SUCCESS) {
                RegDeleteValueW(hOw, kProgIdImage);
                RegCloseKey(hOw);
            }
        }
        if (!keepPdf) {
            HKEY hKey = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", 0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
                RegDeleteValueW(hKey, L"FastSnip");
                RegCloseKey(hKey);
            }
            RegDeleteTreeW(HKEY_CURRENT_USER, kCapabilitiesPath);
            RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\Applications\\FastSnip.exe");
        }
    }

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return ok;
}

bool ImageViewerRegistry::setRegisteredAsPdfReader(bool enable) {
    bool ok = true;
    const std::wstring fileAssocKey = std::wstring(kCapabilitiesPath) + L"\\FileAssociations";
    if (enable) {
        wchar_t exePath[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        const std::wstring exeStr(exePath);
        const std::wstring openCmd = L"\"" + exeStr + L"\" \"%1\"";
        const std::wstring appIconVal = formatExeResourceIconValue(exeStr, kIconIdApp);
        const std::wstring pdfIconVal = formatExeResourceIconValue(exeStr, kIconIdPdf);

        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Pdf", nullptr, L"FastSnip PDF Document");
        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Pdf\\DefaultIcon", nullptr, pdfIconVal);
        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Pdf\\shell", nullptr, L"open");
        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Pdf\\shell\\open", nullptr, L"Open with FastSnip");
        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Pdf\\shell\\open", L"FriendlyAppName", L"FastSnip");
        ok = ok && writeHkcuSz(L"Software\\Classes\\FastSnip.Pdf\\shell\\open\\command", nullptr, openCmd);

        ok = ok && writeHkcuSz(L"Software\\Classes\\Applications\\FastSnip.exe", L"FriendlyAppName", L"FastSnip");
        ok = ok && writeHkcuSz(L"Software\\Classes\\Applications\\FastSnip.exe\\DefaultIcon", nullptr, appIconVal);
        ok = ok && writeHkcuSz(L"Software\\Classes\\Applications\\FastSnip.exe\\shell", nullptr, L"open");
        ok = ok && writeHkcuSz(L"Software\\Classes\\Applications\\FastSnip.exe\\shell\\open\\command", nullptr, openCmd);
        ok = ok && writeHkcuSz(L"Software\\Classes\\Applications\\FastSnip.exe\\SupportedTypes", L".pdf", L"");

        ok = ok && writeHkcuSz(kCapabilitiesPath, L"ApplicationName", L"FastSnip");
        ok = ok && writeHkcuSz(
            kCapabilitiesPath,
            L"ApplicationDescription",
            L"Ultra-fast native Windows PDF reader, image viewer, screen capture tool, and layered annotation editor");
        ok = ok && writeHkcuSz(fileAssocKey, L".pdf", kProgIdPdf);
        ok = ok && writeHkcuSz(L"Software\\Classes\\.pdf\\OpenWithProgids", kProgIdPdf, L"");
        ok = ok && writeHkcuSz(L"Software\\RegisteredApplications", L"FastSnip", kCapabilitiesPath);
    } else {
        const bool keepImages = isRegisteredAsImageViewer();
        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\FastSnip.Pdf");
        HKEY hAssoc = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, fileAssocKey.c_str(), 0, KEY_WRITE, &hAssoc) == ERROR_SUCCESS) {
            RegDeleteValueW(hAssoc, L".pdf");
            RegCloseKey(hAssoc);
        }
        HKEY hSup = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\Applications\\FastSnip.exe\\SupportedTypes", 0, KEY_WRITE, &hSup) == ERROR_SUCCESS) {
            RegDeleteValueW(hSup, L".pdf");
            RegCloseKey(hSup);
        }
        HKEY hOw = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\.pdf\\OpenWithProgids", 0, KEY_WRITE, &hOw) == ERROR_SUCCESS) {
            RegDeleteValueW(hOw, kProgIdPdf);
            RegCloseKey(hOw);
        }
        if (!keepImages) {
            HKEY hKey = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", 0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
                RegDeleteValueW(hKey, L"FastSnip");
                RegCloseKey(hKey);
            }
            RegDeleteTreeW(HKEY_CURRENT_USER, kCapabilitiesPath);
            RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\Applications\\FastSnip.exe");
        }
    }

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return ok;
}

void ImageViewerRegistry::ensureShellVerbSynced() {
    auto readDefaultValue = [](const wchar_t* keyPath, std::wstring& out) -> bool {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, keyPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
            return false;
        }
        wchar_t val[512] = {};
        DWORD sz = sizeof(val);
        DWORD type = 0;
        const LONG rc = RegQueryValueExW(hKey, nullptr, nullptr, &type, reinterpret_cast<BYTE*>(val), &sz);
        RegCloseKey(hKey);
        if (rc != ERROR_SUCCESS || type != REG_SZ) return false;
        out = val;
        return true;
    };

    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const std::wstring exeStr(exePath);

    auto needsSync = [&](const wchar_t* progId, int expectedIconId) -> bool {
        std::wstring verb;
        const std::wstring shellKey = std::wstring(L"Software\\Classes\\") + progId + L"\\shell";
        if (!readDefaultValue(shellKey.c_str(), verb) || _wcsicmp(verb.c_str(), L"open") != 0) {
            return true;
        }
        std::wstring curIcon;
        const std::wstring iconKey = std::wstring(L"Software\\Classes\\") + progId + L"\\DefaultIcon";
        const std::wstring expectedIcon = formatExeResourceIconValue(exeStr, expectedIconId);
        if (!readDefaultValue(iconKey.c_str(), curIcon) || _wcsicmp(curIcon.c_str(), expectedIcon.c_str()) != 0) {
            return true;
        }
        return false;
    };

    if (isRegisteredAsImageViewer() && needsSync(kProgIdImage, kIconIdImage)) {
        setRegisteredAsImageViewer(true);
    }
    if (isRegisteredAsPdfReader() && needsSync(kProgIdPdf, kIconIdPdf)) {
        setRegisteredAsPdfReader(true);
    }
}

bool ImageViewerRegistry::openWindowsDefaultAppsSettings() {
    HINSTANCE res = ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(res) > 32;
}

} // namespace fastsnip
