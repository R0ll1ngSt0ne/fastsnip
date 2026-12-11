#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "storage/AutoSaveCleaner.h"
#include "storage/AutoSaveQueue.h"
#include "storage/LayeredDocumentIO.h"
#include "storage/RecentCapturesService.h"

#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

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

struct TempDirGuard {
    fs::path path;
    explicit TempDirGuard(const wchar_t* tag) {
        path = fs::temp_directory_path() / (std::wstring(L"fastsnip_v13_") + tag);
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path, ec);
    }
    ~TempDirGuard() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

FrameBuffer makeFrame(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    FrameBuffer fb;
    fb.allocate(w, h);
    fb.clear(b, g, r, 255);
    return fb;
}

void testSelectivePartialEraserAndDynamicArrowMask() {
    FrameDocument doc(makeFrame(300, 200, 30, 35, 45));

    // 1. Pen squiggle from (20, 50) to (220, 50)
    Annotation pen;
    pen.kind = AnnotationKind::Pen;
    pen.strokeWidth = 4.0f;
    pen.points = {{20.0f, 50.0f}, {120.0f, 50.0f}, {220.0f, 50.0f}};
    doc.addAnnotation(pen);

    // 2. Structured Arrow from (20, 130) to (220, 130)
    Annotation arrow;
    arrow.kind = AnnotationKind::Arrow;
    arrow.strokeWidth = 6.0f;
    arrow.start = {20.0f, 130.0f};
    arrow.end = {220.0f, 130.0f};
    const uint64_t arrowId = doc.addAnnotation(arrow);

    // Erase a circular bite strictly in the middle of the Pen stroke (x=120, y=50, r=20)
    CHECK(doc.eraseDrawingPortionsAt({120.0f, 50.0f}, 20.0f));
    // Pen should now be split into 2 separate surviving pieces; Arrow untouched!
    int penPieces = 0;
    for (const auto& a : doc.annotations()) {
        if (a.kind == AnnotationKind::Pen) ++penPieces;
    }
    CHECK(penPieces == 2);
    const Annotation* intactArrow = doc.findAnnotation(arrowId);
    CHECK(intactArrow != nullptr && intactArrow->maskStrokes.empty());

    // Now erase a circular bite through the Arrow shaft (x=120, y=130, r=18)
    CHECK(doc.eraseDrawingSegment({115.0f, 130.0f}, {125.0f, 130.0f}, 18.0f, false));
    Annotation* maskedArrow = doc.findAnnotation(arrowId);
    CHECK(maskedArrow != nullptr);
    CHECK(maskedArrow->kind == AnnotationKind::Arrow);
    CHECK(maskedArrow->maskStrokes.size() == 1);
    CHECK(maskedArrow->maskStrokes[0].points.size() == 2);

    // Future arrow alterations: translating the arrow moves its dynamic mask along with it!
    const float prevMaskX = maskedArrow->maskStrokes[0].points[0].x;
    maskedArrow->translate({15.0f, -10.0f});
    CHECK(std::abs(maskedArrow->maskStrokes[0].points[0].x - (prevMaskX + 15.0f)) < 1e-4f);

    // Reshaping & resizing the arrow (rotating 90 deg downward and doubling length from 200px to 400px)
    // dynamically transforms its mask via drift-free 2D similarity transform!
    Annotation cleanArrow;
    cleanArrow.kind = AnnotationKind::Arrow;
    cleanArrow.color = {255, 40, 40, 255};
    cleanArrow.strokeWidth = 8.0f;
    cleanArrow.start = {60.0f, 60.0f};
    cleanArrow.end = {160.0f, 60.0f}; // 100px horizontal
    MaskStroke midBite;
    midBite.radius = 12.0f;
    midBite.points = {{110.0f, 60.0f}}; // exact midpoint
    cleanArrow.maskStrokes.push_back(midBite);

    Annotation reshaped = cleanArrow;
    reshaped.reshapeFrom(cleanArrow, HandleKind::End, {60.0f, 260.0f}, false); // 200px vertical (2x scale, 90 deg)
    CHECK(std::abs(reshaped.end.x - 60.0f) < 1e-3f && std::abs(reshaped.end.y - 260.0f) < 1e-3f);
    CHECK(reshaped.maskStrokes.size() == 1);
    CHECK(std::abs(reshaped.maskStrokes[0].radius - 24.0f) < 1e-3f);
    CHECK(std::abs(reshaped.maskStrokes[0].points[0].x - 60.0f) < 1e-2f);
    CHECK(std::abs(reshaped.maskStrokes[0].points[0].y - 160.0f) < 1e-2f);

    // Now widen the reshaped arrow and verify Direct2D pixel rendering punches out ONLY the masked midpoint!
    reshaped.strokeWidth = 18.0f;
    FrameDocument renderDoc(makeFrame(160, 300, 10, 20, 30));
    renderDoc.addAnnotation(reshaped);
    D2DContext d2d;
    CHECK(d2d.initialize());
    Exporter exp(d2d);
    const FrameBuffer out = exp.renderFrame(renderDoc);
    CHECK(out.isValid());
    // Sample shaft before mask (60, 95) -> bright red arrow painted!
    const uint32_t shaftPx = out.sampleArgb(60, 95);
    CHECK(((shaftPx >> 16) & 0xFF) > 180);
    // Sample right inside dynamic mask center (60, 160) -> untouched dark background (R ~= 10)!
    const uint32_t holePx = out.sampleArgb(60, 160);
    CHECK(((holePx >> 16) & 0xFF) < 35);
    // Sample shaft/head past mask (60, 235) -> bright red arrow painted!
    const uint32_t tipPx = out.sampleArgb(60, 235);
    CHECK(((tipPx >> 16) & 0xFF) > 180);

    // Also verify Rect corner resize dynamically remaps maskStrokes
    Annotation rectAnn;
    rectAnn.kind = AnnotationKind::Rect;
    rectAnn.filled = true;
    rectAnn.start = {10.0f, 10.0f};
    rectAnn.end = {110.0f, 110.0f};
    MaskStroke rectMask;
    rectMask.radius = 10.0f;
    rectMask.points = {{60.0f, 60.0f}}; // center of 100x100 rect
    rectAnn.maskStrokes.push_back(rectMask);
    Annotation resizedRect = rectAnn;
    resizedRect.reshapeFrom(rectAnn, HandleKind::BottomRight, {210.0f, 210.0f}, false); // 200x200 rect
    CHECK(std::abs(resizedRect.maskStrokes[0].points[0].x - 110.0f) < 1e-2f);
    CHECK(std::abs(resizedRect.maskStrokes[0].points[0].y - 110.0f) < 1e-2f);
    CHECK(std::abs(resizedRect.maskStrokes[0].radius - 20.0f) < 1e-2f);
}

void testLayeredFsnipRoundTripAndEmbeddedThumb() {
    TempDirGuard tmp(L"fsnip_io");
    D2DContext d2d;
    CHECK(d2d.initialize());

    CaptureDocument src;
    src.loadFrames({makeFrame(240, 150, 40, 90, 180), makeFrame(240, 150, 180, 90, 40)}, 24);

    TearBorderConfig tb;
    tb.bottom = true;
    tb.left = true;
    tb.seed = 777u;
    src.setTearBorderActiveOrAll(tb, true);

    Annotation arrow;
    arrow.kind = AnnotationKind::Arrow;
    arrow.color = {255, 214, 10, 255};
    arrow.strokeWidth = 8.0f;
    arrow.start = {25.0f, 35.0f};
    arrow.end = {180.0f, 110.0f};
    MaskStroke ms;
    ms.radius = 12.0f;
    ms.points = {{90.0f, 65.0f}, {110.0f, 75.0f}};
    arrow.maskStrokes.push_back(ms);
    src.frameAt(0).addAnnotation(arrow);

    Annotation txt;
    txt.kind = AnnotationKind::Text;
    txt.start = {30.0f, 20.0f};
    txt.text = L"Godot Hitbox Bug #1";
    txt.fontSize = 24.0f;
    src.frameAt(0).addAnnotation(txt);

    const fs::path fsnipFile = tmp.path / L"2026-12-11_15-10-00_001_burst_2f.fsnip";
    CHECK(LayeredDocumentIO::save(d2d, src, fsnipFile.wstring()));
    CHECK(fs::exists(fsnipFile));

    // Fast header-only thumbnail read (used for SMB network shares!)
    FrameBuffer thumb;
    int frameCountHint = 0;
    CHECK(LayeredDocumentIO::readEmbeddedThumbnail(fsnipFile.wstring(), thumb, &frameCountHint));
    CHECK(thumb.isValid() && thumb.width <= 144 && thumb.height <= 90);
    CHECK(frameCountHint == 2);

    // Full layered load preserves frames, tear borders, text, arrow, AND dynamic arrow mask!
    CaptureDocument loaded;
    CHECK(LayeredDocumentIO::load(d2d, fsnipFile.wstring(), loaded));
    CHECK(loaded.frameCount() == 2);
    CHECK(loaded.playbackFps() == 24);
    CHECK(loaded.frameAt(0).tearBorder().bottom && loaded.frameAt(0).tearBorder().left);
    CHECK(loaded.frameAt(0).tearBorder().seed == 777u);
    CHECK(loaded.frameAt(0).annotations().size() == 2);
    CHECK(loaded.frameAt(0).annotations()[0].kind == AnnotationKind::Arrow);
    CHECK(loaded.frameAt(0).annotations()[0].maskStrokes.size() == 1);
    CHECK(loaded.frameAt(0).annotations()[1].text == L"Godot Hitbox Bug #1");

    // Verify rendering a masked arrow via Exporter succeeds cleanly
    Exporter exp(d2d);
    const FrameBuffer rendered = exp.renderFrame(loaded.frameAt(0));
    CHECK(rendered.isValid());
}

void testAsyncRecentCapturesAndLocalThumbCache() {
    TempDirGuard saveDir(L"recents_share");
    TempDirGuard cacheDir(L"recents_cache");

    // Populate folder via AutoSaveQueue in default LayeredFsnip mode
    AutoSaveQueue queue;
    queue.start();
    AutoSaveConfig cfg;
    cfg.enabled = true;
    cfg.format = AutoSaveFormat::LayeredFsnip;
    cfg.folderPath = saveDir.path.wstring();

    AutoSaveResult savedRes;
    queue.enqueueRawCapture({makeFrame(180, 120, 50, 200, 120)}, 30, cfg, [&](AutoSaveResult r) {
        savedRes = std::move(r);
    });
    queue.waitForIdle();
    queue.shutdown();

    CHECK(savedRes.success && fs::exists(savedRes.savedPath));
    CHECK(fs::path(savedRes.savedPath).extension() == L".fsnip");

    // Folder usage inspector sees the managed .fsnip capture
    const FolderUsageStats stats = AutoSaveCleaner::inspect(cfg);
    CHECK(stats.captureCount == 1 && stats.totalBytes > 0);

    // Run RecentCapturesService async scan #1 (cache miss -> populates local cache)
    RecentCapturesService recents;
    recents.start(cacheDir.path.wstring());

    std::vector<RecentCaptureEntry> pass1Entries;
    recents.refreshAsync(saveDir.path.wstring(), 16, [&](std::vector<RecentCaptureEntry> list, bool) {
        pass1Entries = std::move(list);
    });
    recents.waitForIdle();

    CHECK(pass1Entries.size() == 1);
    CHECK(pass1Entries[0].thumbnail.isValid());
    CHECK(pass1Entries[0].badge == L"LAYER");

    // Verify local cache file was created on local disk
    int cacheFiles = 0;
    for (const auto& e : fs::directory_iterator(cacheDir.path)) {
        if (e.is_regular_file()) ++cacheFiles;
    }
    CHECK(cacheFiles == 1);

    // Run async scan #2 (local cache HIT -> instant callback with valid thumbnail)
    bool sawImmediateHit = false;
    recents.refreshAsync(saveDir.path.wstring(), 16, [&](std::vector<RecentCaptureEntry> list, bool stillLoading) {
        if (!stillLoading && list.size() == 1 && list[0].thumbnail.isValid()) {
            sawImmediateHit = true;
        }
    });
    recents.waitForIdle();
    CHECK(sawImmediateHit);

    // Async load of the clicked .fsnip entry
    CaptureDocument loadedDoc;
    recents.loadCaptureAsync(pass1Entries[0].path, false, [&](CaptureDocument d, std::wstring) {
        loadedDoc = std::move(d);
    });
    recents.waitForIdle();
    recents.shutdown();

    CHECK(!loadedDoc.empty() && loadedDoc.frameAt(0).image().width == 180);
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("Selective circular partial eraser & dynamic arrow mask", testSelectivePartialEraserAndDynamicArrowMask);
        fastsnip_test::registerTest("Layered .fsnip v2 round-trip & embedded thumbnail", testLayeredFsnipRoundTripAndEmbeddedThumb);
        fastsnip_test::registerTest("Async RecentCapturesService & local SSD thumb cache", testAsyncRecentCapturesAndLocalThumbCache);
    }
} gReg;

} // namespace
