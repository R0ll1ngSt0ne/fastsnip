#pragma once

#include "model/CaptureDocument.h"
#include "render/D2DContext.h"

#include <string>
#include <vector>
#include <windows.h>

namespace fastsnip {

class Exporter {
public:
    explicit Exporter(D2DContext& ctx);

    // Rasterizes a FrameDocument (image + tear edge + shadow + annotations) to premultiplied BGRA.
    FrameBuffer renderFrame(const FrameDocument& doc) const;

    // Rasterizes only a rectangular sub-region (in image-pixel coordinates) of a FrameDocument.
    FrameBuffer renderFrameRegion(const FrameDocument& doc, const PixelRect& region) const;

    // Encodes a premultiplied BGRA FrameBuffer into in-memory PNG bytes.
    std::vector<uint8_t> encodePngBytes(const FrameBuffer& premulBgra) const;

    // Copies rendered frame (or a selected sub-region) to Windows clipboard (PNG + CF_DIB).
    bool copyFrameToClipboard(HWND owner, const FrameDocument& doc) const;
    bool copyFrameRegionToClipboard(HWND owner, const FrameDocument& doc, const PixelRect& region) const;
    bool copyBufferToClipboard(HWND owner, const FrameBuffer& premulBgra) const;

    // Reads an image from the Windows clipboard (PNG -> CF_DIBV5/CF_DIB) into a straight-alpha BGRA FrameBuffer.
    FrameBuffer readImageFromClipboard(HWND owner) const;
    // Returns true if the clipboard currently contains a pasteable image (PNG, CF_DIB, or CF_DIBV5).
    static bool clipboardHasImage() noexcept;

    // Saves a single frame or buffer to .png, .jpg/.jpeg, or .bmp (detected from extension).
    bool saveFrameToFile(const FrameDocument& doc, const std::wstring& filePath) const;
    bool saveBufferToFile(const FrameBuffer& premulBgra, const std::wstring& filePath) const;

    // Multi-frame batch exports:
    // 1. Saves numbered PNG sequence: <folder>\<prefix>_001.png, ...
    int saveAllFramesPng(
        const CaptureDocument& doc,
        const std::wstring& folderPath,
        const std::wstring& prefix) const;

    // 2. Composes all frames into a single labeled contact-sheet grid (premultiplied BGRA).
    FrameBuffer buildContactSheet(const CaptureDocument& doc, int maxCols = 4, int paddingPx = 12) const;

    // 3. Saves all frames as a looping Animated GIF using native Windows WIC GIF encoder.
    bool saveAnimatedGif(const CaptureDocument& doc, const std::wstring& filePath) const;

private:
    D2DContext& ctx_;
};

} // namespace fastsnip
