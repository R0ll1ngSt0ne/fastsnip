#pragma once

#include "capture/CapturedFrame.h"
#include "model/CaptureDocument.h"
#include "render/D2DContext.h"

#include <string>

namespace fastsnip {

// Binary serializer/deserializer for Snagit-style layered FastSnip documents (.fsnip).
// Stores an embedded quick-preview thumbnail at the start of the file (for instant SMB preview),
// lossless PNG-compressed base pixels for every frame, TornBorderConfig, and all editable vector
// annotation layers (Pen, Highlighter, Arrow, Line, Rect, Ellipse, Text, StepBadge, Pixelate, PixelErase).
class LayeredDocumentIO {
public:
    static constexpr wchar_t kExtension[] = L".fsnip";

    // Atomically writes `doc` to `filePath` (writes .tmp then renames).
    static bool save(D2DContext& d2d, const CaptureDocument& doc, const std::wstring& filePath);

    // Reads full multi-frame layered document back into `outDoc` with every annotation layer editable.
    static bool load(D2DContext& d2d, const std::wstring& filePath, CaptureDocument& outDoc);

    // Fast header-only reader that extracts ONLY the embedded preview thumbnail (~15 KB read)
    // without decoding full frames — ideal for scanning network shares!
    static bool readEmbeddedThumbnail(const std::wstring& filePath, FrameBuffer& outThumb, int* outFrameCount = nullptr);
};

} // namespace fastsnip
