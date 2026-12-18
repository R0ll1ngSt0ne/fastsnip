#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "storage/AutoSaveCleaner.h"
#include "storage/AutoSaveQueue.h"
#include "storage/LayeredDocumentIO.h"
#include "storage/RecentCapturesService.h"
#include "ui/RecentCapturesPanel.h"

#include <filesystem>
#include <functional>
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

    FrameBuffer thumb;
    int frameCountHint = 0;
    CHECK(LayeredDocumentIO::readEmbeddedThumbnail(fsnipFile.wstring(), thumb, &frameCountHint));
    CHECK(thumb.isValid() && thumb.width <= 256 && thumb.height <= 256);
    CHECK(frameCountHint == 2);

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

    Exporter exp(d2d);
    CHECK(exp.renderFrame(loaded.frameAt(0)).isValid());
}

void testAsyncRecentCapturesAndLocalThumbCache() {
    TempDirGuard saveDir(L"recents_share");
    TempDirGuard cacheDir(L"recents_cache");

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

    const FolderUsageStats stats = AutoSaveCleaner::inspect(cfg);
    CHECK(stats.captureCount == 1 && stats.totalBytes > 0);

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

    int cacheFiles = 0;
    for (const auto& e : fs::directory_iterator(cacheDir.path)) {
        if (e.is_regular_file()) ++cacheFiles;
    }
    CHECK(cacheFiles == 1);

    // Run async scan #2 (local cache HIT -> fires EXACTLY ONCE with loading=false and valid thumbnail!)
    int hitCallbacks = 0;
    bool sawImmediateHit = false;
    recents.refreshAsync(saveDir.path.wstring(), 16, [&](std::vector<RecentCaptureEntry> list, bool stillLoading) {
        ++hitCallbacks;
        if (!stillLoading && list.size() == 1 && list[0].thumbnail.isValid()) {
            sawImmediateHit = true;
        }
    });
    recents.waitForIdle();
    CHECK(hitCallbacks == 1);
    CHECK(sawImmediateHit);

    CaptureDocument loadedDoc;
    recents.loadCaptureAsync(pass1Entries[0].path, false, [&](CaptureDocument d, std::wstring) {
        loadedDoc = std::move(d);
    });
    recents.waitForIdle();
    CHECK(!loadedDoc.empty() && loadedDoc.frameAt(0).image().width == 180);

    // Verify RecentCapturesPanel unified header (Close X + Open Folder), card Open, and card Delete hit-testing
    D2DContext d2d;
    CHECK(d2d.initialize());
    RecentCapturesPanel panel(d2d);
    panel.setEntries(pass1Entries, false);
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 80.0f, RecentCapturesPanel::kWidth, 600.0f);
    // Close (X) button sits at top-right of header (bounds.right - 30 .. bounds.right - 6, header center +- 12)
    auto closeAct = panel.onClick(bounds.right - 18.0f, bounds.top + 17.0f, bounds);
    CHECK(closeAct.has_value() && closeAct->kind == RecentActionKind::ClosePanel);
    // Open Folder button sits immediately left of Close (bounds.right - 56 .. bounds.right - 32)
    auto folderAct = panel.onClick(bounds.right - 44.0f, bounds.top + 17.0f, bounds);
    CHECK(folderAct.has_value() && folderAct->kind == RecentActionKind::OpenFolder);
    // Card #0 sits at y = 80 + 35 + 10 = 125..213, x = 12..172; Delete button sits at bottom-right (146..168, 189..209)
    auto openAct = panel.onClick(50.0f, 155.0f, bounds);
    CHECK(openAct.has_value() && openAct->kind == RecentActionKind::OpenCapture && openAct->path == pass1Entries[0].path);
    auto delAct = panel.onClick(156.0f, 198.0f, bounds);
    CHECK(delAct.has_value() && delAct->kind == RecentActionKind::DeleteCapture && delAct->path == pass1Entries[0].path);

    // Verify async deleteCaptureAsync removes the file cleanly without blocking
    bool delOk = false;
    std::wstring delPath;
    recents.deleteCaptureAsync(pass1Entries[0].path, [&](bool ok, std::wstring p) {
        delOk = ok;
        delPath = std::move(p);
    });
    recents.waitForIdle();
    recents.shutdown();
    CHECK(delOk && delPath == pass1Entries[0].path);
    CHECK(!fs::exists(pass1Entries[0].path));
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("Layered .fsnip v2 round-trip & embedded thumbnail", testLayeredFsnipRoundTripAndEmbeddedThumb);
        fastsnip_test::registerTest("Async RecentCapturesService & local SSD thumb cache", testAsyncRecentCapturesAndLocalThumbCache);
    }
} gReg;

} // namespace
