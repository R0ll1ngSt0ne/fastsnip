#include "app/ImageViewerRegistry.h"
#include "app/ResourceIds.h"
#include "pdf/PdfDocument.h"
#include "pdf/PdfPageLayout.h"
#include "pdf/PdfPrintService.h"
#include "pdf/PdfTextSelection.h"
#include "pdf/PdfTileCache.h"
#include "pdf/PdfiumLibrary.h"
#include "render/D2DContext.h"
#include "ui/EditorTheme.h"
#include "ui/pdf/PdfNavigationSidebar.h"
#include "ui/pdf/PdfReaderChrome.h"

#include <cmath>
#include <filesystem>
#include <functional>
#include <shellapi.h>
#include <stdexcept>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace fastsnip_test {
void registerTest(const char* name, std::function<void()> fn);
}

#define CHECK(cond)                                                                                   \
    do {                                                                                              \
        if (!(cond)) {                                                                                \
            throw std::runtime_error(std::string("Assertion failed at line ") + std::to_string(__LINE__) + ": " #cond); \
        }                                                                                             \
    } while (0)

namespace {

using namespace fastsnip;
using Microsoft::WRL::ComPtr;

void testPdfPageLayoutModesZoomAndCulling() {
    // Guarantee zero-bloat lazy loading: pdfium.dll must NOT be loaded before a PDF is opened.
    CHECK(!PdfiumLibrary::instance().isLoaded());

    PdfPageLayout layout;
    std::vector<PdfPageMetrics> pages;
    pages.push_back({612.0f, 792.0f, L"1"});  // Letter portrait
    pages.push_back({792.0f, 612.0f, L"2"});  // Letter landscape
    pages.push_back({612.0f, 792.0f, L"3"});
    pages.push_back({612.0f, 792.0f, L"4"});
    layout.setPages(pages);

    const float vpW = 1000.0f;
    const float vpH = 800.0f;
    layout.setZoomMode(PdfZoomMode::FitWidth, vpW, vpH);
    CHECK(layout.zoom() > 0.8f && layout.zoom() < 2.0f);
    CHECK(layout.currentPageIndex(vpH) == 0);

    // Continuous scroll stacks pages vertically; page 1 starts below page 0.
    auto r0 = layout.pageRectInViewport(0, vpW, vpH);
    auto r1 = layout.pageRectInViewport(1, vpW, vpH);
    CHECK(r0.has_value() && r1.has_value());
    CHECK(r1->top > r0->bottom);
    CHECK((r1->right - r1->left) > (r0->right - r0->left)); // Landscape wider than portrait

    // Cursor-anchored zoom keeps the document point under (500, 300) fixed.
    const auto hitBefore = layout.hitTest(500.0f, 300.0f, vpW, vpH);
    CHECK(hitBefore.has_value());
    const float normXBefore = hitBefore->localX / hitBefore->pageW;
    const float normYBefore = hitBefore->localY / hitBefore->pageH;
    layout.setZoomAroundPoint(layout.zoom() * 1.5f, 500.0f, 300.0f, vpW, vpH);
    const auto hitAfter = layout.hitTest(500.0f, 300.0f, vpW, vpH);
    CHECK(hitAfter.has_value());
    CHECK(hitAfter->pageIndex == hitBefore->pageIndex);
    CHECK(std::abs((hitAfter->localX / hitAfter->pageW) - normXBefore) < 0.02f);
    CHECK(std::abs((hitAfter->localY / hitAfter->pageH) - normYBefore) < 0.02f);

    // Rotation swaps displayed width & height.
    const auto [w0, h0] = layout.rotatedPageSizePts(0);
    layout.rotateBy(+1, vpW, vpH);
    const auto [w1, h1] = layout.rotatedPageSizePts(0);
    CHECK(std::abs(w1 - h0) < 0.01f && std::abs(h1 - w0) < 0.01f);
    layout.setQuarterTurns(0, vpW, vpH);

    // Two-page facing places page 0 and page 1 side-by-side on the same row.
    layout.setViewMode(PdfViewMode::TwoPageFacing, vpW, vpH);
    auto f0 = layout.pageRectInViewport(0, vpW, vpH);
    auto f1 = layout.pageRectInViewport(1, vpW, vpH);
    CHECK(f0.has_value() && f1.has_value());
    CHECK(f1->left > f0->right);

    // Single-page mode exposes only the active page.
    layout.setViewMode(PdfViewMode::SinglePage, vpW, vpH);
    layout.jumpToPage(2, vpW, vpH);
    CHECK(layout.currentPageIndex(vpH) == 2);
    CHECK(layout.pageRectInViewport(2, vpW, vpH).has_value());
    CHECK(!layout.pageRectInViewport(0, vpW, vpH).has_value());

    // O(log N) culling on a 2,000-page document returns only the small visible band.
    std::vector<PdfPageMetrics> bigDoc(2000, PdfPageMetrics{612.0f, 792.0f, L""});
    layout.setPages(bigDoc);
    layout.setViewMode(PdfViewMode::ContinuousScroll, vpW, vpH);
    layout.setCustomZoom(1.0f, vpW, vpH);
    layout.jumpToPage(1234, vpW, vpH);
    const auto vis = layout.visiblePageIndices(vpW, vpH, 0.0f);
    CHECK(!vis.empty() && vis.size() <= 4);
    CHECK(layout.currentPageIndex(vpH) == 1234);
}

void testPdfPrintRangeParserAndSelectionRanges() {
    auto r1 = PdfPrintService::parsePageRange(L"1-3, 5, 10-8, 5", 12);
    CHECK(r1.size() == 7);
    CHECK(r1[0] == 0 && r1[1] == 1 && r1[2] == 2 && r1[3] == 4 && r1[4] == 7 && r1[5] == 8 && r1[6] == 9);

    auto rOpen = PdfPrintService::parsePageRange(L"-2, 9-", 10);
    CHECK(rOpen.size() == 4);
    CHECK(rOpen[0] == 0 && rOpen[1] == 1 && rOpen[2] == 8 && rOpen[3] == 9);

    CHECK(PdfPrintService::parsePageRange(L"abc", 10).empty());
    CHECK(PdfPrintService::parsePageRange(L"", 10).empty());

    PdfPrintJobSettings job{};
    job.rangeMode = PdfPrintRangeMode::CurrentPage;
    auto cur = PdfPrintService::resolvePagesToPrint(job, 4, 10);
    CHECK(cur.size() == 1 && cur[0] == 4);

    // Cross-page backward drag normalization in PdfTextSelection.
    PdfTextSelection sel;
    sel.beginDrag(3, 12);
    sel.updateDrag(1, 5);
    sel.endDrag();
    CHECK(sel.hasSelection());
    CHECK(sel.startPage() == 1 && sel.endPage() == 3);
    auto p0 = sel.rangeForPage(0, 50);
    auto p1 = sel.rangeForPage(1, 50);
    auto p2 = sel.rangeForPage(2, 40);
    auto p3 = sel.rangeForPage(3, 60);
    CHECK(!p0.has_value());
    CHECK(p1.has_value() && p1->first == 5 && p1->second == 49);
    CHECK(p2.has_value() && p2->first == 0 && p2->second == 39);
    CHECK(p3.has_value() && p3->first == 0 && p3->second == 12);
}

void testPdfChromeAndThemeRenderInLightAndDark() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    PdfReaderChrome chrome(d2d);
    PdfChromeState state{};
    state.hasDocument = true;
    state.sidebarOpen = true;
    state.currentPage1Based = 3;
    state.totalPages = 24;
    state.zoom = 1.25f;

    chrome.layout(1200.0f, 800.0f, state);
    CHECK(chrome.hasAction(PdfChromeActionKind::ToggleSidebar));
    CHECK(chrome.hasAction(PdfChromeActionKind::ToggleSearch));
    CHECK(chrome.hasAction(PdfChromeActionKind::PrintPdf));
    CHECK(chrome.hasAction(PdfChromeActionKind::SnipPageToEditor));

    const D2D1_RECT_F searchBtn = chrome.rectForAction(PdfChromeActionKind::ToggleSearch);
    const auto clicked = chrome.onMouseDown((searchBtn.left + searchBtn.right) * 0.5f,
                                            (searchBtn.top + searchBtn.bottom) * 0.5f);
    CHECK(clicked.has_value() && *clicked == PdfChromeActionKind::ToggleSearch);

    // Fullscreen pill mode
    state.isFullscreen = true;
    chrome.layout(1200.0f, 800.0f, state);
    CHECK(chrome.hasAction(PdfChromeActionKind::ToggleFullscreen));
    CHECK(chrome.hasAction(PdfChromeActionKind::GoToPage));

    // Render top bar in both Light and Dark themes onto WIC offscreen bitmap
    state.isFullscreen = false;
    chrome.layout(1200.0f, 800.0f, state);
    for (ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(mode);
        ComPtr<IWICBitmap> wicBmp;
        CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(1200, 64, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &wicBmp)));
        ComPtr<ID2D1RenderTarget> rt;
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                  D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &rt)));
        rt->BeginDraw();
        rt->Clear(EditorPalette::current().windowBg);
        chrome.render(rt.Get(), 1200.0f, 800.0f, state);
        CHECK(SUCCEEDED(rt->EndDraw()));
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);

    // Tile grid helper math
    auto tiles = PdfTileCache::computeVisibleTilesForPage(0, 1200, 1600, 0, 0, 1200, 1600, 0, false);
    CHECK(tiles.size() == 12); // ceil(1200/512)=3 cols * ceil(1600/512)=4 rows
    CHECK(tiles.back().tileX == 1024 && tiles.back().tileW == 176);
    CHECK(tiles.back().tileY == 1536 && tiles.back().tileH == 64);

    // Sidebar Light & Dark rendering + empty-document safety + registry constants
    PdfNavigationSidebar sidebar(d2d);
    PdfTileCache emptyCache;
    const D2D1_RECT_F sbBounds = D2D1::RectF(0.0f, 0.0f, PdfNavigationSidebar::kWidth, 640.0f);
    for (ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(mode);
        ComPtr<IWICBitmap> wicBmp;
        CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(240, 640, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &wicBmp)));
        ComPtr<ID2D1RenderTarget> rt;
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                  D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &rt)));
        for (PdfSidebarTab tab : {PdfSidebarTab::Thumbnails, PdfSidebarTab::Bookmarks}) {
            sidebar.setActiveTab(tab);
            rt->BeginDraw();
            sidebar.render(rt.Get(), sbBounds, 0, 0, false, emptyCache, nullptr);
            CHECK(SUCCEEDED(rt->EndDraw()));
        }
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);

    // Non-destructive verification of PDF Reader HKCU registry ProgID & API
    CHECK(std::wstring(ImageViewerRegistry::kProgIdPdf) == L"FastSnip.Pdf");
    (void)ImageViewerRegistry::isRegisteredAsPdfReader();
}

void testDistinctDocumentShellIconResources() {
    CHECK(formatExeResourceIconValue(L"C:\\Apps\\FastSnip.exe", kIconIdApp) == L"\"C:\\Apps\\FastSnip.exe\",-101");
    CHECK(formatExeResourceIconValue(L"C:\\Apps\\FastSnip.exe", kIconIdImage) == L"\"C:\\Apps\\FastSnip.exe\",-102");
    CHECK(formatExeResourceIconValue(L"C:\\Apps\\FastSnip.exe", kIconIdPdf) == L"\"C:\\Apps\\FastSnip.exe\",-103");
    CHECK(formatExeResourceIconValue(L"C:\\Apps\\FastSnip.exe", kIconIdFsnip) == L"\"C:\\Apps\\FastSnip.exe\",-104");

    wchar_t testExeBuf[MAX_PATH] = {};
    CHECK(GetModuleFileNameW(nullptr, testExeBuf, MAX_PATH) > 0);
    const auto fastSnipExe = std::filesystem::path(testExeBuf).parent_path() / L"FastSnip.exe";
    CHECK(std::filesystem::exists(fastSnipExe));

    HMODULE hMod = LoadLibraryExW(fastSnipExe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    CHECK(hMod != nullptr);

    auto hashIconPixels = [](HICON hIcon) -> uint64_t {
        ICONINFO ii{};
        CHECK(GetIconInfo(hIcon, &ii) != FALSE);
        BITMAP bm{};
        CHECK(GetObjectW(ii.hbmColor, sizeof(bm), &bm) > 0);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = bm.bmWidth;
        bi.bmiHeader.biHeight = -bm.bmHeight;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        std::vector<uint8_t> px(static_cast<size_t>(bm.bmWidth) * static_cast<size_t>(bm.bmHeight) * 4u, 0);
        HDC dc = GetDC(nullptr);
        CHECK(GetDIBits(dc, ii.hbmColor, 0, static_cast<UINT>(bm.bmHeight), px.data(), &bi, DIB_RGB_COLORS) > 0);
        ReleaseDC(nullptr, dc);
        DeleteObject(ii.hbmColor);
        DeleteObject(ii.hbmMask);
        uint64_t h = 14695981039346656037ull;
        for (uint8_t b : px) {
            h ^= b;
            h *= 1099511628211ull;
        }
        return h;
    };

    std::vector<uint64_t> hashes;
    for (int id : {kIconIdApp, kIconIdImage, kIconIdPdf, kIconIdFsnip}) {
        CHECK(FindResourceW(hMod, MAKEINTRESOURCEW(id), RT_GROUP_ICON) != nullptr);
        HICON hLarge = nullptr;
        HICON hSmall = nullptr;
        const UINT extracted = ExtractIconExW(fastSnipExe.c_str(), -id, &hLarge, &hSmall, 1);
        CHECK(extracted >= 1u && hLarge != nullptr && hSmall != nullptr);
        hashes.push_back(hashIconPixels(hLarge));
        DestroyIcon(hLarge);
        DestroyIcon(hSmall);
    }
    FreeLibrary(hMod);

    // Confirm every document type renders a genuinely distinct icon.
    for (size_t i = 0; i < hashes.size(); ++i) {
        for (size_t j = i + 1; j < hashes.size(); ++j) {
            CHECK(hashes[i] != hashes[j]);
        }
    }
}

struct RegisterPdfLayoutTests {
    RegisterPdfLayoutTests() {
        fastsnip_test::registerTest("PdfPageLayout modes, zoom anchor, rotation, and O(log N) culling", testPdfPageLayoutModesZoomAndCulling);
        fastsnip_test::registerTest("PdfPrintService page ranges and PdfTextSelection normalization", testPdfPrintRangeParserAndSelectionRanges);
        fastsnip_test::registerTest("PdfReaderChrome layout, hit-testing, and Light/Dark rendering", testPdfChromeAndThemeRenderInLightAndDark);
        fastsnip_test::registerTest("Distinct per-document Windows shell icon resources (-101..-104)", testDistinctDocumentShellIconResources);
    }
} g_regPdfLayout;

} // namespace
