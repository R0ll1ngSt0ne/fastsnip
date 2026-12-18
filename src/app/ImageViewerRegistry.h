#pragma once

#include <array>
#include <string>

namespace fastsnip {

// Per-user (HKCU, zero administrator privileges required) Windows Default Apps / Open With
// registration for FastSnip as a system image viewer across standard image formats.
class ImageViewerRegistry {
public:
    static constexpr std::array<const wchar_t*, 10> kViewerExtensions = {{
        L".png",
        L".jpg",
        L".jpeg",
        L".jfif",
        L".bmp",
        L".gif",
        L".webp",
        L".tif",
        L".tiff",
        L".ico",
    }};

    static constexpr wchar_t kProgIdImage[] = L"FastSnip.Image";
    static constexpr wchar_t kProgIdPdf[] = L"FastSnip.Pdf";
    static constexpr wchar_t kCapabilitiesPath[] = L"Software\\FastSnip\\Capabilities";

    // Returns true if FastSnip is registered under HKCU\Software\RegisteredApplications for images.
    static bool isRegisteredAsImageViewer();

    // Registers or unregisters FastSnip's Windows Default Apps Capabilities & Open With handler
    // strictly under HKCU (never overrides Windows 10/11 UserChoice hashes directly).
    static bool setRegisteredAsImageViewer(bool enable);

    // Independent per-user HKCU Windows Default Apps & Open With registration for .pdf files.
    static bool isRegisteredAsPdfReader();
    static bool setRegisteredAsPdfReader(bool enable);

    // Ensures existing FastSnip.Image / FastSnip.Pdf / Applications\FastSnip.exe keys carry an explicit
    // default 'open' shell verb when registered.
    static void ensureShellVerbSynced();

    // Launches Windows Settings -> Apps -> Default Apps so the user can pick FastSnip in 1 click.
    static bool openWindowsDefaultAppsSettings();
};

} // namespace fastsnip
