#pragma once

#include "capture/CapturedFrame.h"
#include "model/CaptureDocument.h"
#include "model/ImageMetadata.h"

#include <string>
#include <vector>
#include <wincodec.h>

namespace fastsnip {

// High-speed native WIC image decoder for Windows image viewer mode:
//   - Supports PNG, JPG/JPEG/JFIF, BMP, GIF (with multi-frame canvas compositing),
//     WebP, TIFF, ICO, WDP/HDP, AVIF, and HEIC (whenever installed WIC codecs exist).
//   - Decodes sequentially in a single pass and applies EXIF Orientation (1..8) via
//     L1-cache-tiled in-memory transforms (avoiding WIC's O(W*H) JPEG re-decode stall).
//   - Extracts rich ImageMetadata (format, file size, DPI, EXIF camera/date/ISO/shutter/aperture/focal length).
class ImageFileLoader {
public:
    // Lowercase extension check (with leading dot, e.g. L".png") for disk image formats.
    static bool isSupportedImageExtension(const std::wstring& lowerExt) noexcept;

    // Lowercase extension check including .fsnip layered projects (for Explorer / Folder Gallery).
    static bool isSupportedViewerExtension(const std::wstring& lowerExt) noexcept;

    // Maps EXIF Orientation tag (1..8) to WICBitmapTransformOptions (rotation applied before flip).
    static WICBitmapTransformOptions wicTransformForExifOrientation(int exifOrientation) noexcept;

    // Fast L1-cache-tiled in-memory EXIF Orientation (1..8) transform on a 32-bit BGRA FrameBuffer.
    static FrameBuffer applyExifOrientation(const FrameBuffer& src, int exifOrientation);

    // Human-readable format name for a WIC container GUID or extension fallback.
    static std::wstring formatNameForContainer(const GUID& containerGuid, const std::wstring& filePath);

    // Loads a disk image (single-frame or multi-frame animated GIF / TIFF) into CaptureDocument
    // with EXIF auto-orientation and populated ImageMetadata.
    static bool loadImageFile(
        IWICImagingFactory* wic,
        const std::wstring& filePath,
        CaptureDocument& outDoc,
        bool markAsExternalViewer = true);

    // Decodes a scaled premultiplied BGRA thumbnail (respecting EXIF orientation) for the Recents sidebar.
    static bool loadThumbnailPremul(
        IWICImagingFactory* wic,
        const std::wstring& filePath,
        int maxW,
        int maxH,
        FrameBuffer& outThumb);
};

} // namespace fastsnip
