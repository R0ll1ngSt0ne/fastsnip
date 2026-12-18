#include "ui/pdf/PdfCanvasRenderer.h"

#include "render/CanvasRenderer.h"
#include "ui/EditorTheme.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

PdfCanvasRenderer::PdfCanvasRenderer(D2DContext& d2d) : d2d_(d2d) {}

void PdfCanvasRenderer::clearGpuCache() {
    gpuBitmaps_.clear();
}

void PdfCanvasRenderer::pruneGpuCacheIfNeeded() {
    if (gpuBitmaps_.size() > 180) {
        gpuBitmaps_.clear();
    }
}

ID2D1Bitmap* PdfCanvasRenderer::bitmapForSurface(
    ID2D1RenderTarget* rt,
    const std::shared_ptr<const PdfRenderedSurface>& surface) {
    if (!rt || !surface || !surface->buffer.isValid()) return nullptr;
    auto it = gpuBitmaps_.find(surface->id);
    if (it != gpuBitmaps_.end()) {
        return it->second.Get();
    }
    ComPtr<ID2D1Bitmap> bmp = CanvasRenderer::createBitmapFromBuffer(rt, surface->buffer);
    if (!bmp) return nullptr;
    ID2D1Bitmap* raw = bmp.Get();
    gpuBitmaps_.emplace(surface->id, std::move(bmp));
    return raw;
}

void PdfCanvasRenderer::renderCanvas(
    ID2D1RenderTarget* rt,
    const PdfDocument& doc,
    const PdfPageLayout& layout,
    PdfTileCache& tileCache,
    const PdfTextSelection& selection,
    const PdfCanvasRenderParams& params) {
    if (!rt) return;

    const D2D1_RECT_F vp = params.viewport;
    const float vpW = std::max(1.0f, vp.right - vp.left);
    const float vpH = std::max(1.0f, vp.bottom - vp.top);
    const UiPalette& pal = EditorPalette::current();

    rt->PushAxisAlignedClip(vp, D2D1_ANTIALIAS_MODE_ALIASED);

    if (!doc.isOpen()) {
        ComPtr<ID2D1SolidColorBrush> mutedBrush;
        rt->CreateSolidColorBrush(pal.mutedText, &mutedBrush);
        ComPtr<IDWriteTextFormat> fmt = d2d_.createTextFormat(15.0f, false);
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const wchar_t* hint = L"Drop a PDF here or press Ctrl+O to open";
        rt->DrawText(hint, static_cast<UINT32>(wcslen(hint)), fmt.Get(), vp, mutedBrush.Get());
        rt->PopAxisAlignedClip();
        return;
    }

    ComPtr<ID2D1SolidColorBrush> shadowBrush, paperBrush, borderBrush;
    rt->CreateSolidColorBrush(pal.canvasShadow, &shadowBrush);
    rt->CreateSolidColorBrush(
        params.darkPaper ? D2D1::ColorF(0.105f, 0.115f, 0.14f, 1.0f) : D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f),
        &paperBrush);
    rt->CreateSolidColorBrush(pal.border, &borderBrush);

    const auto visPages = layout.visiblePageIndices(vpW, vpH, 0.0f);
    const int rot = layout.quarterTurns();

    std::vector<int> missingPreviews;
    std::vector<PdfTileRequest> missingTiles;
    std::vector<int> prefetchPages;

    for (int pageIdx : visPages) {
        auto relRc = layout.pageRectInViewport(pageIdx, vpW, vpH);
        if (!relRc) continue;

        const D2D1_RECT_F pageRect = D2D1::RectF(
            vp.left + relRc->left,
            vp.top + relRc->top,
            vp.left + relRc->right,
            vp.top + relRc->bottom);
        const float pageDipW = pageRect.right - pageRect.left;
        const float pageDipH = pageRect.bottom - pageRect.top;

        // Soft page elevation shadow + clean paper backdrop
        const D2D1_RECT_F shadowR = D2D1::RectF(
            pageRect.left - 1.0f, pageRect.top + 3.0f,
            pageRect.right + 2.0f, pageRect.bottom + 5.0f);
        rt->FillRectangle(shadowR, shadowBrush.Get());
        rt->FillRectangle(pageRect, paperBrush.Get());

        // Tier A: instant full-page preview (eliminates blank flashes while scrolling)
        if (auto prevSurf = tileCache.findPreview(pageIdx, rot, params.darkPaper)) {
            if (ID2D1Bitmap* bmp = bitmapForSurface(rt, prevSurf)) {
                rt->DrawBitmap(bmp, pageRect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            }
        } else {
            missingPreviews.push_back(pageIdx);
        }

        // Tier B: razor-sharp physical-pixel viewport tiles
        int fullPxW = std::max(1, static_cast<int>(std::lround(pageDipW * params.dpiScale)));
        int fullPxH = std::max(1, static_cast<int>(std::lround(pageDipH * params.dpiScale)));
        const int maxDim = std::max(fullPxW, fullPxH);
        if (maxDim > kMaxTileDimPx) {
            const float clampRatio = static_cast<float>(kMaxTileDimPx) / static_cast<float>(maxDim);
            fullPxW = std::max(1, static_cast<int>(std::lround(static_cast<float>(fullPxW) * clampRatio)));
            fullPxH = std::max(1, static_cast<int>(std::lround(static_cast<float>(fullPxH) * clampRatio)));
        }

        const float visLocalL = std::max(0.0f, vp.left - pageRect.left);
        const float visLocalT = std::max(0.0f, vp.top - pageRect.top);
        const float visLocalR = std::min(pageDipW, vp.right - pageRect.left);
        const float visLocalB = std::min(pageDipH, vp.bottom - pageRect.top);

        const float dipToPxX = static_cast<float>(fullPxW) / std::max(1.0f, pageDipW);
        const float dipToPxY = static_cast<float>(fullPxH) / std::max(1.0f, pageDipH);

        const auto tiles = PdfTileCache::computeVisibleTilesForPage(
            pageIdx,
            fullPxW,
            fullPxH,
            static_cast<int>(std::floor(visLocalL * dipToPxX)),
            static_cast<int>(std::floor(visLocalT * dipToPxY)),
            static_cast<int>(std::ceil(visLocalR * dipToPxX)),
            static_cast<int>(std::ceil(visLocalB * dipToPxY)),
            rot,
            params.darkPaper);

        for (const auto& t : tiles) {
            if (auto tileSurf = tileCache.findTile(t.pageIndex, t.fullW, t.fullH, t.tileCol, t.tileRow, rot, params.darkPaper)) {
                if (ID2D1Bitmap* bmp = bitmapForSurface(rt, tileSurf)) {
                    const float dx0 = pageRect.left + (static_cast<float>(t.tileX) / dipToPxX);
                    const float dy0 = pageRect.top + (static_cast<float>(t.tileY) / dipToPxY);
                    const float dx1 = pageRect.left + (static_cast<float>(t.tileX + t.tileW) / dipToPxX);
                    const float dy1 = pageRect.top + (static_cast<float>(t.tileY + t.tileH) / dipToPxY);
                    rt->DrawBitmap(bmp, D2D1::RectF(dx0, dy0, dx1, dy1), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                }
            } else {
                missingTiles.push_back(t);
            }
        }

        renderPageOverlays(rt, doc, layout, selection, params, pageIdx, pageRect);
        rt->DrawRectangle(pageRect, borderBrush.Get(), 1.0f);
    }

    if (!visPages.empty()) {
        const int firstVis = visPages.front();
        const int lastVis = visPages.back();
        if (firstVis > 0) prefetchPages.push_back(firstVis - 1);
        if (lastVis + 1 < doc.pageCount()) prefetchPages.push_back(lastVis + 1);
        if (lastVis + 2 < doc.pageCount()) prefetchPages.push_back(lastVis + 2);
    }
    tileCache.setVisibleWork(std::move(missingPreviews), std::move(missingTiles), std::move(prefetchPages), rot, params.darkPaper);

    renderScrollbar(rt, layout, vp);
    rt->PopAxisAlignedClip();
}

void PdfCanvasRenderer::renderPageOverlays(
    ID2D1RenderTarget* rt,
    const PdfDocument& doc,
    const PdfPageLayout& layout,
    const PdfTextSelection& selection,
    const PdfCanvasRenderParams& params,
    int pageIdx,
    D2D1_RECT_F pageRect) const {
    const float pageW = pageRect.right - pageRect.left;
    const float pageH = pageRect.bottom - pageRect.top;
    const int rot = layout.quarterTurns();

    // 1. Search highlight rectangles
    if (params.searchSnap && !params.searchSnap->matches.empty()) {
        ComPtr<ID2D1SolidColorBrush> matchBrush, activeMatchBrush, activeBorderBrush;
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.84f, 0.15f, 0.36f), &matchBrush);
        rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.52f, 0.08f, 0.55f), &activeMatchBrush);
        rt->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.42f, 0.0f, 0.92f), &activeBorderBrush);

        for (size_t i = 0; i < params.searchSnap->matches.size(); ++i) {
            const auto& m = params.searchSnap->matches[i];
            if (m.pageIndex != pageIdx) continue;
            const bool isActive = (static_cast<int>(i) == params.activeMatchIndex);
            for (const auto& pr : m.rects) {
                float l = 0, t = 0, r = 0, b = 0;
                if (doc.pageRectToDeviceRect(pageIdx, pageW, pageH, rot, pr, l, t, r, b)) {
                    const D2D1_RECT_F dr = D2D1::RectF(
                        pageRect.left + l - 1.0f, pageRect.top + t - 1.0f,
                        pageRect.left + r + 1.0f, pageRect.top + b + 1.0f);
                    rt->FillRoundedRectangle(D2D1::RoundedRect(dr, 2.0f, 2.0f),
                                             isActive ? activeMatchBrush.Get() : matchBrush.Get());
                    if (isActive) {
                        rt->DrawRoundedRectangle(D2D1::RoundedRect(dr, 2.0f, 2.0f), activeBorderBrush.Get(), 1.2f);
                    }
                }
            }
        }
    }

    // 2. Active text selection rectangles
    if (selection.hasSelection()) {
        const int totalChars = doc.charCount(pageIdx);
        if (auto range = selection.rangeForPage(pageIdx, totalChars)) {
            const auto rects = doc.textRectsForRange(pageIdx, range->first, range->second);
            if (!rects.empty()) {
                const UiPalette& pal = EditorPalette::current();
                D2D1_COLOR_F selCol = pal.accent;
                selCol.a = 0.30f;
                ComPtr<ID2D1SolidColorBrush> selBrush;
                rt->CreateSolidColorBrush(selCol, &selBrush);
                for (const auto& pr : rects) {
                    float l = 0, t = 0, r = 0, b = 0;
                    if (doc.pageRectToDeviceRect(pageIdx, pageW, pageH, rot, pr, l, t, r, b)) {
                        rt->FillRectangle(
                            D2D1::RectF(pageRect.left + l, pageRect.top + t, pageRect.left + r, pageRect.top + b),
                            selBrush.Get());
                    }
                }
            }
        }
    }
}

void PdfCanvasRenderer::renderScrollbar(
    ID2D1RenderTarget* rt,
    const PdfPageLayout& layout,
    D2D1_RECT_F vp) const {
    const float vpH = vp.bottom - vp.top;
    const float maxSy = layout.maxScrollY(vpH);
    if (maxSy <= 1.0f) return;

    const UiPalette& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> thumbBrush;
    rt->CreateSolidColorBrush(pal.scrollbarThumb, &thumbBrush);

    const float trackH = std::max(1.0f, vpH - 8.0f);
    const float thumbH = std::max(32.0f, trackH * (vpH / (vpH + maxSy)));
    const float thumbTop = vp.top + 4.0f + (trackH - thumbH) * (layout.scrollY() / maxSy);
    const D2D1_RECT_F thumbR = D2D1::RectF(vp.right - kScrollbarW + 3.0f, thumbTop, vp.right - 3.0f, thumbTop + thumbH);
    rt->FillRoundedRectangle(D2D1::RoundedRect(thumbR, 3.0f, 3.0f), thumbBrush.Get());
}

void PdfCanvasRenderer::renderStatusBadges(
    ID2D1RenderTarget* rt,
    const PdfCanvasRenderParams& params) const {
    if (!rt) return;
    const D2D1_RECT_F vp = params.viewport;
    const UiPalette& pal = EditorPalette::current();

    if (params.hoverLink && params.hoverLink->isValid()) {
        std::wstring label;
        if (params.hoverLink->kind == PdfLinkKind::ExternalUri) {
            label = params.hoverLink->uri;
        } else if (params.hoverLink->kind == PdfLinkKind::InternalDest) {
            label = L"Go to Page " + std::to_wstring(params.hoverLink->pageIndex + 1);
        }
        if (!label.empty()) {
            ComPtr<IDWriteTextFormat> fmt = d2d_.createTextFormat(11.5f, false);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            ComPtr<IDWriteTextLayout> tl;
            d2d_.dwriteFactory()->CreateTextLayout(label.c_str(), static_cast<UINT32>(label.size()), fmt.Get(), 520.0f, 24.0f, &tl);
            DWRITE_TEXT_METRICS tm{};
            float w = 160.0f;
            if (tl && SUCCEEDED(tl->GetMetrics(&tm))) w = std::min(520.0f, tm.width + 20.0f);

            const D2D1_RECT_F pill = D2D1::RectF(vp.left + 12.0f, vp.bottom - 34.0f, vp.left + 12.0f + w, vp.bottom - 10.0f);
            ComPtr<ID2D1SolidColorBrush> bg, border, fg;
            rt->CreateSolidColorBrush(pal.tooltipBg, &bg);
            rt->CreateSolidColorBrush(pal.border, &border);
            rt->CreateSolidColorBrush(pal.tooltipText, &fg);
            rt->FillRoundedRectangle(D2D1::RoundedRect(pill, 6.0f, 6.0f), bg.Get());
            rt->DrawRoundedRectangle(D2D1::RoundedRect(pill, 6.0f, 6.0f), border.Get(), 1.0f);
            rt->DrawText(label.c_str(), static_cast<UINT32>(label.size()), fmt.Get(),
                         D2D1::RectF(pill.left + 8.0f, pill.top, pill.right - 8.0f, pill.bottom), fg.Get());
        }
    }

    if (!params.activeToast.empty()) {
        ComPtr<IDWriteTextFormat> fmt = d2d_.createTextFormat(12.5f, true);
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        ComPtr<IDWriteTextLayout> tl;
        d2d_.dwriteFactory()->CreateTextLayout(params.activeToast.c_str(), static_cast<UINT32>(params.activeToast.size()), fmt.Get(), 560.0f, 28.0f, &tl);
        DWRITE_TEXT_METRICS tm{};
        float w = 200.0f;
        if (tl && SUCCEEDED(tl->GetMetrics(&tm))) w = std::min(560.0f, tm.width + 28.0f);

        const float cx = (vp.left + vp.right) * 0.5f;
        const float bottomY = params.isFullscreen ? (vp.bottom - 68.0f) : (vp.bottom - 18.0f);
        const D2D1_RECT_F tr = D2D1::RectF(cx - w * 0.5f, bottomY - 30.0f, cx + w * 0.5f, bottomY);
        ComPtr<ID2D1SolidColorBrush> bg, fg;
        rt->CreateSolidColorBrush(pal.toastBg, &bg);
        rt->CreateSolidColorBrush(pal.toastText, &fg);
        rt->FillRoundedRectangle(D2D1::RoundedRect(tr, 8.0f, 8.0f), bg.Get());
        rt->DrawText(params.activeToast.c_str(), static_cast<UINT32>(params.activeToast.size()), fmt.Get(), tr, fg.Get());
    }
}

} // namespace fastsnip
