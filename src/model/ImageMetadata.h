#pragma once

#include <cstdint>
#include <string>

namespace fastsnip {

// Technical & EXIF metadata associated with a loaded or captured document.
struct ImageMetadata {
    std::wstring filePath;
    std::wstring formatName; // e.g. L"PNG", L"JPEG", L"GIF", L"WebP", L"FastSnip Layered (.fsnip)"
    uint64_t fileSizeBytes = 0;
    int bitsPerPixel = 32;
    double dpiX = 96.0;
    double dpiY = 96.0;
    int exifOrientation = 1; // 1 = Normal, 2..8 = auto-oriented on load

    // Optional camera EXIF metadata (populated when present in JPEG/TIFF/WebP/etc.)
    std::wstring cameraMake;
    std::wstring cameraModel;
    std::wstring dateTaken;
    std::wstring exposureTime;
    std::wstring fNumber;
    std::wstring isoSpeed;
    std::wstring focalLength;

    // True when opened as a standalone external image file (viewer mode).
    // Guarantees FastSnip NEVER duplicates external photos into the screenshot auto-save folder.
    bool isExternalViewerFile = false;

    bool hasExifCameraData() const noexcept {
        return !cameraMake.empty() || !cameraModel.empty() || !dateTaken.empty() ||
               !exposureTime.empty() || !fNumber.empty() || !isoSpeed.empty() || !focalLength.empty();
    }
};

} // namespace fastsnip
