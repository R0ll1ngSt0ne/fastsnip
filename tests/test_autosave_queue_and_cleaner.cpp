#include "model/AutoSaveConfig.h"
#include "storage/AutoSaveCleaner.h"
#include "storage/AutoSaveQueue.h"

#include <chrono>
#include <filesystem>
#include <fstream>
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
        path = fs::temp_directory_path() / (std::wstring(L"fastsnip_test_") + tag);
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path, ec);
    }
    ~TempDirGuard() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

FrameBuffer makeTestFrame(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    FrameBuffer fb;
    fb.allocate(w, h);
    fb.clear(b, g, r, 255);
    return fb;
}

void writeDummyFile(const fs::path& p, size_t sizeBytes) {
    fs::create_directories(p.parent_path());
    std::ofstream ofs(p, std::ios::binary);
    std::string data(sizeBytes, 'A');
    ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
}

void testAutoSaveNamingPredicates() {
    CHECK(AutoSaveConfig::isFastSnipEntryName(L"2026-12-11_14-22-05_001.png"));
    CHECK(AutoSaveConfig::isFastSnipEntryName(L"2026-12-11_14-22-05_002_burst_12f"));
    CHECK(AutoSaveConfig::isFastSnipEntryName(L"2026-12-11_14-22-05_003_edited.png"));
    CHECK(!AutoSaveConfig::isFastSnipEntryName(L"my_important_notes.txt"));
    CHECK(!AutoSaveConfig::isFastSnipEntryName(L"2026-12-11"));
    CHECK(!AutoSaveConfig::isFastSnipEntryName(L"screenshot.png"));

    CHECK(AutoSaveConfig::isDailyDateFolderName(L"2026-12-11"));
    CHECK(!AutoSaveConfig::isDailyDateFolderName(L"2026-12-11_14-22-05"));
    CHECK(!AutoSaveConfig::isDailyDateFolderName(L"VacationPhotos"));
}

void testBackgroundAutoSaveQueueModes() {
    TempDirGuard tmp(L"autosave_queue");

    AutoSaveQueue queue;
    queue.start();

    AutoSaveConfig cfg;
    cfg.enabled = true;
    cfg.format = AutoSaveFormat::FlattenedPng;
    cfg.folderPath = tmp.path.wstring();
    cfg.folderLayout = FolderLayout::Flat;
    cfg.maxAgeDays = 0;
    cfg.maxCaptures = 0;
    cfg.maxFolderSizeMB = 0;

    std::vector<FrameBuffer> single = {makeTestFrame(160, 90, 220, 60, 40)};
    std::vector<FrameBuffer> burst = {
        makeTestFrame(120, 80, 255, 0, 0),
        makeTestFrame(120, 80, 0, 255, 0),
        makeTestFrame(120, 80, 0, 0, 255),
    };

    const auto t0 = std::chrono::steady_clock::now();

    // 1. Single capture
    AutoSaveResult singleRes;
    queue.enqueueRawCapture(single, 30, cfg, [&](AutoSaveResult r) { singleRes = std::move(r); });

    // 2. Burst as SubfolderPngs
    AutoSaveConfig subCfg = cfg;
    subCfg.burstMode = BurstAutoSaveMode::SubfolderPngs;
    AutoSaveResult subRes;
    queue.enqueueRawCapture(burst, 30, subCfg, [&](AutoSaveResult r) { subRes = std::move(r); });

    // 3. Burst as ContactSheetPng
    AutoSaveConfig sheetCfg = cfg;
    sheetCfg.burstMode = BurstAutoSaveMode::ContactSheetPng;
    AutoSaveResult sheetRes;
    queue.enqueueRawCapture(burst, 30, sheetCfg, [&](AutoSaveResult r) { sheetRes = std::move(r); });

    // 4. Burst as AnimatedGif in DailySubfolders layout
    AutoSaveConfig gifCfg = cfg;
    gifCfg.folderLayout = FolderLayout::DailySubfolders;
    gifCfg.burstMode = BurstAutoSaveMode::AnimatedGif;
    AutoSaveResult gifRes;
    queue.enqueueRawCapture(burst, 15, gifCfg, [&](AutoSaveResult r) { gifRes = std::move(r); });

    // 5. Burst skipped cleanly
    AutoSaveConfig skipCfg = cfg;
    skipCfg.burstMode = BurstAutoSaveMode::SkipBursts;
    bool skipCalled = false;
    queue.enqueueRawCapture(burst, 30, skipCfg, [&](AutoSaveResult) { skipCalled = true; });

    const double enqueueMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "    [Bench] Enqueued 4 background auto-save jobs (single + 3 burst modes) in "
              << enqueueMs << "ms on UI thread\n";

    queue.waitForIdle();
    queue.shutdown();

    CHECK(singleRes.success && fs::exists(singleRes.savedPath));
    CHECK(subRes.success && fs::is_directory(subRes.savedPath));
    CHECK(fs::exists(fs::path(subRes.savedPath) / L"frame_001.png"));
    CHECK(fs::exists(fs::path(subRes.savedPath) / L"frame_003.png"));
    CHECK(sheetRes.success && fs::exists(sheetRes.savedPath));
    CHECK(gifRes.success && fs::exists(gifRes.savedPath));
    CHECK(fs::path(gifRes.savedPath).extension() == L".gif");
    CHECK(!skipCalled);
}

void testRetentionCleanerCountSizeAgeAndSafety() {
    TempDirGuard tmp(L"autosave_cleaner");

    // Create an unrelated user file that MUST NEVER be deleted by retention cleanup
    const fs::path unrelated = tmp.path / L"keep_my_godot_notes.txt";
    writeDummyFile(unrelated, 4096);

    // Create 5 FastSnip captures (including one burst directory and one inside a daily subfolder)
    const fs::path f1 = tmp.path / L"2026-10-01_10-00-01_001.png";
    const fs::path f2 = tmp.path / L"2026-10-02_10-00-02_002_burst_2f" / L"frame_001.png";
    const fs::path f3 = tmp.path / L"2026-10-03" / L"2026-10-03_10-00-03_003.png";
    const fs::path f4 = tmp.path / L"2026-10-04_10-00-04_004.png";
    const fs::path f5 = tmp.path / L"2026-10-05_10-00-05_005.png";

    writeDummyFile(f1, 600 * 1024);
    writeDummyFile(f2, 600 * 1024);
    writeDummyFile(f3, 600 * 1024);
    writeDummyFile(f4, 600 * 1024);
    writeDummyFile(f5, 600 * 1024);

    // 1. Test Max Captures = 3 (prunes oldest 2: f1 and f2 burst dir)
    AutoSaveConfig cfg;
    cfg.folderPath = tmp.path.wstring();
    cfg.maxAgeDays = 0;
    cfg.maxCaptures = 3;
    cfg.maxFolderSizeMB = 0;

    const CleanupSummary s1 = AutoSaveCleaner::run(cfg);
    CHECK(s1.removedItems == 2);
    CHECK(s1.remainingItems == 3);
    CHECK(!fs::exists(f1));
    CHECK(!fs::exists(f2.parent_path()));
    CHECK(fs::exists(f3));
    CHECK(fs::exists(f4));
    CHECK(fs::exists(f5));
    CHECK(fs::exists(unrelated));

    // 2. Test Max Folder Size = 1 MB (each remaining file is 600 KB -> 1.8 MB total -> prunes oldest 2 leaving f5 + removes empty daily dir)
    cfg.maxCaptures = 0;
    cfg.maxFolderSizeMB = 1;
    const CleanupSummary s2 = AutoSaveCleaner::run(cfg);
    CHECK(s2.removedItems == 2);
    CHECK(s2.remainingItems == 1);
    CHECK(!fs::exists(f3));
    CHECK(!fs::exists(f3.parent_path())); // empty daily folder pruned cleanly!
    CHECK(!fs::exists(f4));
    CHECK(fs::exists(f5));
    CHECK(fs::exists(unrelated));

    // 3. Test Max Age = 7 days using a simulated clock 10 days in the future
    cfg.maxAgeDays = 7;
    cfg.maxFolderSizeMB = 0;
    const int64_t futureNow = AutoSaveCleaner::currentEpochSeconds() + 10LL * 86400LL;
    const CleanupSummary s3 = AutoSaveCleaner::run(cfg, futureNow);
    CHECK(s3.removedItems == 1);
    CHECK(s3.remainingItems == 0);
    CHECK(!fs::exists(f5));
    CHECK(fs::exists(unrelated)); // Unrelated user file STILL safe!
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("AutoSave naming & safety predicates", testAutoSaveNamingPredicates);
        fastsnip_test::registerTest("Background AutoSaveQueue non-blocking & burst modes", testBackgroundAutoSaveQueueModes);
        fastsnip_test::registerTest("AutoSaveCleaner count/size/age retention & file safety", testRetentionCleanerCountSizeAgeAndSafety);
    }
} gReg;

} // namespace
