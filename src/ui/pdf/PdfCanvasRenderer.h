#pragma once

#include "pdf/PdfDocument.h"
#include "pdf/PdfPageLayout.h"
#include "pdf/PdfTextSelection.h"
#include "pdf/PdfTileCache.h"
#include "render/D2DContext.h"

#include <cstdint>
#include <d2d1.h>
#include <memory>
#include <string>
#include <unordered_map>
#include <wrl/client.h>

namespace fastsnip {

struct PdfCanvasRenderParams {
    D2D1_RECT_F viewport{};
    float dpiScale = 1.0f;
    bool darkPaper = false;
    bool isFullscreen = false;
    const PdfSearchSnapshot* searchSnap = nullptr;
    int activeMatchIndex = -1;
    const PdfLinkTarget* hoverLink = nullptr;
    std::wstring activeToast;
};

// Dedicated Direct2D PDF viewport compositor:
//   - Manages bounded GPU ID2D1Bitmap cache keyed by PdfRenderedSurface::id
//   - Composites Tier-A instant page previews + Tier-B sharp 512x512 tiles + prefetch dispatch
//   - Draws search match highlights, text selection quads, slim themed scrollbar, URL preview & toasts
class PdfCanvasRenderer {
public:
    static constexpr float kScrollbarW = 12.0f;
    static constexpr int kMaxTileDimPx = 12000;

    explicit PdfCanvasRenderer(D2DContext& d2d);

    void clearGpuCache();
    void pruneGpuCacheIfNeeded();

    ID2D1Bitmap* bitmapForSurface(
        ID2D1RenderTarget* rt,
        const std::shared_ptr<const PdfRenderedSurface>& surface);

    void renderCanvas(
        ID2D1RenderTarget* rt,
        const PdfDocument& doc,
        const PdfPageLayout& layout,
        PdfTileCache& tileCache,
        const PdfTextSelection& selection,
        const PdfCanvasRenderParams& params);

    void renderStatusBadges(
        ID2D1RenderTarget* rt,
        const PdfCanvasRenderParams& params) const;

private:
    void renderPageOverlays(
        ID2D1RenderTarget* rt,
        const PdfDocument& doc,
        const PdfPageLayout& layout,
        const PdfTextSelection& selection,
        const PdfCanvasRenderParams& params,
        int pageIdx,
        D2D1_RECT_F pageRect) const;

    void renderScrollbar(
        ID2D1RenderTarget* rt,
        const PdfPageLayout& layout,
        D2D1_RECT_F vp) const;

    D2DContext& d2d_;
    std::unordered_map<uint64_t, Microsoft::WRL::ComPtr<ID2D1Bitmap>> gpuBitmaps_;
};

} // namespace fastsnip
