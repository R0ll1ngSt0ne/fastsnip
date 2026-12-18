#include "pdf/PdfDocument.h"
#include "pdf/PdfPageLayout.h"
#include "pdf/PdfTextSelection.h"
#include "pdf/PdfTileCache.h"
#include "pdf/PdfiumLibrary.h"
#include "render/D2DContext.h"
#include "ui/EditorTheme.h"
#include "ui/pdf/PdfCanvasRenderer.h"

#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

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
namespace fs = std::filesystem;

struct MemPdfWriter : FPDF_FILEWRITE {
    std::vector<uint8_t> bytes;
};

int writePdfBlock(FPDF_FILEWRITE* self, const void* data, unsigned long size) {
    auto* w = static_cast<MemPdfWriter*>(self);
    const auto* p = static_cast<const uint8_t*>(data);
    w->bytes.insert(w->bytes.end(), p, p + size);
    return 1;
}

std::vector<uint8_t> createSampleMultiPagePdf() {
    auto& lib = PdfiumLibrary::instance();
    CHECK(lib.ensureLoaded());
    auto lock = lib.lockApi();
    CHECK(lib.createNewDocument && lib.pageNew && lib.pageObjNewTextObj && lib.textSetText &&
          lib.pageObjTransform && lib.pageObjSetFillColor && lib.pageObjCreateNewRect &&
          lib.pathSetDrawMode && lib.pageInsertObject && lib.pageGenerateContent && lib.saveAsCopy);

    FPDF_DOCUMENT doc = lib.createNewDocument();
    CHECK(doc != nullptr);

    auto addText = [&](FPDF_PAGE page, const std::wstring& str, double x, double y, float sizePts) {
        FPDF_PAGEOBJECT txt = lib.pageObjNewTextObj(doc, "Helvetica", sizePts);
        CHECK(txt != nullptr);
        std::vector<uint16_t> u16(str.size() + 1, 0);
        for (size_t i = 0; i < str.size(); ++i) u16[i] = static_cast<uint16_t>(str[i]);
        CHECK(lib.textSetText(txt, reinterpret_cast<FPDF_WIDESTRING>(u16.data())) != 0);
        lib.pageObjSetFillColor(txt, 15, 20, 30, 255);
        lib.pageObjTransform(txt, 1, 0, 0, 1, x, y);
        lib.pageInsertObject(page, txt);
    };

    // Page 0: Letter portrait with text + bright red rectangle in top-left quadrant
    FPDF_PAGE p0 = lib.pageNew(doc, 0, 612.0, 792.0);
    CHECK(p0 != nullptr);
    FPDF_PAGEOBJECT rect = lib.pageObjCreateNewRect(40.0f, 650.0f, 160.0f, 100.0f);
    CHECK(rect != nullptr);
    lib.pageObjSetFillColor(rect, 220, 40, 40, 255);
    lib.pathSetDrawMode(rect, FPDF_FILLMODE_WINDING, 0);
    lib.pageInsertObject(p0, rect);
    addText(p0, L"Hello FastSnip PDF Reader", 72.0, 560.0, 20.0f);
    addText(p0, L"Visit https://github.com/R0ll1ngSt0ne/fastsnip today", 72.0, 520.0, 14.0f);
    CHECK(lib.pageGenerateContent(p0) != 0);
    lib.closePage(p0);

    // Page 1: Landscape page with search target text
    FPDF_PAGE p1 = lib.pageNew(doc, 1, 792.0, 612.0);
    CHECK(p1 != nullptr);
    addText(p1, L"Second page contains FastSnip target and fastsnip lowercase", 64.0, 480.0, 18.0f);
    CHECK(lib.pageGenerateContent(p1) != 0);
    lib.closePage(p1);

    // Page 2: Third page
    FPDF_PAGE p2 = lib.pageNew(doc, 2, 612.0, 792.0);
    CHECK(p2 != nullptr);
    addText(p2, L"Final appendix page three", 72.0, 700.0, 16.0f);
    CHECK(lib.pageGenerateContent(p2) != 0);
    lib.closePage(p2);

    MemPdfWriter writer{};
    writer.version = 1;
    writer.WriteBlock = writePdfBlock;
    CHECK(lib.saveAsCopy(doc, &writer, 0) != 0);
    lib.closeDocument(doc);
    CHECK(!writer.bytes.empty());
    return writer.bytes;
}

void testPdfDocumentRenderSearchSelectionLinksAndUnicodePath() {
    CHECK(PdfDocument::isPdfExtension(L"manual.pdf"));
    CHECK(PdfDocument::isPdfExtension(L"C:\\Docs\\SPEC.PDF"));
    CHECK(!PdfDocument::isPdfExtension(L"photo.png"));

    const std::vector<uint8_t> pdfBytes = createSampleMultiPagePdf();

    // Write to a Unicode-named temp file to verify Win32 CreateFileW + memory-mapped I/O.
    const fs::path tempPath = fs::temp_directory_path() / L"fastsnip_pdf_tëst_üñîçødê.pdf";
    {
        std::ofstream ofs(tempPath, std::ios::binary | std::ios::trunc);
        CHECK(ofs.good());
        ofs.write(reinterpret_cast<const char*>(pdfBytes.data()), static_cast<std::streamsize>(pdfBytes.size()));
    }

    PdfDocument doc;
    CHECK(doc.openFile(tempPath.wstring()) == PdfOpenStatus::Ok);
    CHECK(doc.isOpen());
    CHECK(doc.pageCount() == 3);
    CHECK(std::abs(doc.pageMetrics(0).widthPts - 612.0f) < 1.0f);
    CHECK(std::abs(doc.pageMetrics(1).widthPts - 792.0f) < 1.0f);
    CHECK(doc.metadata().fileSizeBytes == pdfBytes.size());

    // 1. Full-page render & red rectangle pixel verification
    const FrameBuffer full = doc.renderFullPage(0, 612, 792);
    CHECK(full.isValid() && full.width == 612 && full.height == 792);
    // Red rect is at PDF x=[40..200], y=[650..750] => top-left screen y=[42..142], x=[40..200]
    const int sampleX = 100;
    const int sampleY = 90;
    const uint8_t* px = full.pixels.data() + sampleY * full.stride + sampleX * 4;
    CHECK(px[2] > 180 && px[1] < 80 && px[0] < 80 && px[3] == 255); // Red in BGRA

    // 2. Sub-tile render must match the exact corresponding pixel in full-page render
    const FrameBuffer tile = doc.renderPageTile(0, 612, 792, 64, 64, 128, 128);
    CHECK(tile.isValid() && tile.width == 128 && tile.height == 128);
    const uint8_t* tpx = tile.pixels.data() + (sampleY - 64) * tile.stride + (sampleX - 64) * 4;
    CHECK(tpx[2] > 180 && tpx[1] < 80 && tpx[0] < 80 && tpx[3] == 255);

    // 3. Dark reading paper filter maps white background to dark slate
    PdfRenderOptions darkOpts{};
    darkOpts.invertColors = true;
    const FrameBuffer darkPage = doc.renderFullPage(0, 306, 396, darkOpts);
    CHECK(darkPage.isValid());
    const uint8_t* bgPx = darkPage.pixels.data() + 5 * darkPage.stride + 5 * 4;
    CHECK(bgPx[2] < 45 && bgPx[1] < 45 && bgPx[0] < 55 && bgPx[3] == 255);

    // 4. Text extraction, word/line selection, and cross-page clipboard extraction
    const std::wstring page0Text = doc.extractFullPageText(0);
    CHECK(page0Text.find(L"FastSnip") != std::wstring::npos);

    PdfTextSelection sel;
    sel.selectAllOnPage(0, doc.charCount(0));
    const std::wstring extracted = sel.extractText(doc);
    CHECK(extracted.find(L"Hello FastSnip PDF Reader") != std::wstring::npos);

    // 5. Coordinate round-trip across rotations
    for (int rot = 0; rot < 4; ++rot) {
        const float w = (rot == 1 || rot == 3) ? 792.0f : 612.0f;
        const float h = (rot == 1 || rot == 3) ? 612.0f : 792.0f;
        const PdfRectPts rectPts{72.0f, 550.0f, 200.0f, 580.0f};
        float dl = 0, dt = 0, dr = 0, db = 0;
        CHECK(doc.pageRectToDeviceRect(0, w, h, rot, rectPts, dl, dt, dr, db));
        float pxOut = 0, pyOut = 0;
        CHECK(doc.deviceToPagePoint(0, w, h, rot, (dl + dr) * 0.5f, (dt + db) * 0.5f, pxOut, pyOut));
        CHECK(std::abs(pxOut - 136.0f) < 2.0f && std::abs(pyOut - 565.0f) < 2.0f);
    }

    // 6. Search (case-insensitive vs case-sensitive)
    const auto ciHits = doc.searchPage(1, L"FastSnip", false, false);
    const auto csHits = doc.searchPage(1, L"FastSnip", true, false);
    CHECK(ciHits.size() == 2);
    CHECK(csHits.size() == 1);
    CHECK(!ciHits[0].rects.empty());

    // 7. Auto-detected web link hit-testing
    const auto urlHits = doc.searchPage(0, L"github.com", false, false);
    CHECK(!urlHits.empty() && !urlHits[0].rects.empty());
    const PdfRectPts ur = urlHits[0].rects[0];
    const PdfLinkTarget link = doc.hitTestLink(0, (ur.left + ur.right) * 0.5f, (ur.bottom + ur.top) * 0.5f);
    CHECK(link.kind == PdfLinkKind::ExternalUri);
    CHECK(link.uri.find(L"github.com/R0ll1ngSt0ne/fastsnip") != std::wstring::npos);

    // 8. Async PdfTileCache preview, sharp tile, thumbnail, and background document search
    std::atomic<int> tileReadyCount{0};
    std::atomic<int> searchReadyCount{0};
    PdfTileCache cache;
    cache.attach(
        &doc,
        [&]() { tileReadyCount.fetch_add(1); },
        [&]() { searchReadyCount.fetch_add(1); });

    const auto tiles = PdfTileCache::computeVisibleTilesForPage(0, 612, 792, 0, 0, 512, 512, 0, false);
    cache.setVisibleWork({0}, tiles, {1}, 0, false);
    cache.setVisibleThumbnails({0, 1}, 0, false);
    cache.startSearch(L"FastSnip", false, false, 0);

    bool allReady = false;
    for (int i = 0; i < 200; ++i) {
        const auto prev = cache.findPreview(0, 0, false);
        const auto tileSurf = cache.findTile(0, 612, 792, 0, 0, 0, false);
        const auto thumb = cache.findThumbnail(0, 0, false);
        const auto snap = cache.searchSnapshot();
        if (prev && tileSurf && thumb && !snap.inProgress && snap.matches.size() == 4) {
            allReady = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    CHECK(allReady);

    // 8b. Headless Direct2D PdfCanvasRenderer test with cached tiles, search highlights, selection & hover link
    D2DContext d2d;
    CHECK(d2d.initialize());
    PdfPageLayout layout;
    layout.setPages(doc.pages());
    layout.setZoomMode(PdfZoomMode::FitWidth, 900.0f, 700.0f);
    PdfCanvasRenderer canvasRenderer(d2d);
    const PdfSearchSnapshot snap = cache.searchSnapshot();
    for (ThemeMode tm : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(tm);
        Microsoft::WRL::ComPtr<IWICBitmap> wicBmp;
        CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(900, 700, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &wicBmp)));
        Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt;
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                  D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &rt)));
        canvasRenderer.clearGpuCache();
        PdfCanvasRenderParams rp{};
        rp.viewport = D2D1::RectF(0.0f, 0.0f, 900.0f, 700.0f);
        rp.dpiScale = 1.0f;
        rp.darkPaper = (tm == ThemeMode::Dark);
        rp.searchSnap = &snap;
        rp.activeMatchIndex = 0;
        rp.hoverLink = &link;
        rp.activeToast = L"Opened test PDF";
        rt->BeginDraw();
        rt->Clear(EditorPalette::current().windowBg);
        canvasRenderer.renderCanvas(rt.Get(), doc, layout, cache, sel, rp);
        canvasRenderer.renderStatusBadges(rt.Get(), rp);
        CHECK(SUCCEEDED(rt->EndDraw()));
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);
    cache.stop();

    // 9. Error statuses for missing / corrupt PDFs
    doc.close();
    CHECK(doc.openFromMemory({'N', 'O', 'T', 'P', 'D', 'F'}, L"bad.pdf") == PdfOpenStatus::InvalidFormat);
    CHECK(doc.openFile((fs::temp_directory_path() / L"fastsnip_nonexistent_12345.pdf").wstring()) == PdfOpenStatus::FileNotFound);

    std::error_code ec;
    fs::remove(tempPath, ec);
}

struct RegisterPdfDocTests {
    RegisterPdfDocTests() {
        fastsnip_test::registerTest("PdfDocument rendering, tiling, dark paper, text, links, search & PdfTileCache", testPdfDocumentRenderSearchSelectionLinksAndUnicodePath);
    }
} g_regPdfDoc;

} // namespace
