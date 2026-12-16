#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "review/ReviewBridge.h"
#include "review/ReviewSession.h"

#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <windows.h>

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

void testReviewUrlDecodingAndClassification() {
    CHECK(isHttpUrl(L"https://example.com/image.png"));
    CHECK(isHttpUrl(L"HTTP://LOCALHOST:8080/test.png"));
    CHECK(!isHttpUrl(L"file:///C:/test.png"));
    CHECK(!isHttpUrl(L"C:\\Work\\test.png"));

    CHECK(isFileUrl(L"file:///C:/Users/Test%20User/my%20frame.png"));
    CHECK(isFileUrl(L"FILE:///D:/a/b.png"));
    CHECK(!isFileUrl(L"https://example.com/a.png"));

    const std::wstring decoded = decodeFileUrlToPath(L"file:///C:/Users/Test%20User/shot%231.png");
    CHECK(decoded == L"C:\\Users\\Test User\\shot#1.png");

    const std::wstring unc = decodeFileUrlToPath(L"file://fileserver/share/img%2001.png");
    CHECK(unc == L"\\\\fileserver\\share\\img 01.png");
}

void testReviewManifestParsingAndGridHitTesting() {
    const std::string json = R"({
      "schemaVersion": 1,
      "sessionId": "rev_test_42",
      "title": "Contact Sheet QA",
      "subtitle": "Check eyes and chin",
      "mode": "grid",
      "images": ["C:\\Temp\\sheet.png"],
      "frameLabels": ["Sheet"],
      "resultPath": "C:\\Temp\\result.json",
      "annotatedImagePath": "C:\\Temp\\annotated.png",
      "doneEventName": "Local\\FastSnipReviewDone_rev_test_42",
      "presetTags": ["Artifact", "Alignment", "Edge/Halo"],
      "grid": {
        "cols": 3,
        "rows": 2,
        "pad": 10,
        "headerH": 20,
        "tileW": 100,
        "tileH": 80,
        "labels": ["T0", "T1", "T2", "T3", "T4", "T5"]
      },
      "preFlags": [
        {"tileIndex": 1, "status": "ai_flag", "note": "Check edge"},
        {"tileIndex": 4, "status": "fix", "note": "Misaligned"}
      ]
    })";

    const auto cfgOpt = parseReviewSessionJson(json);
    CHECK(cfgOpt.has_value());
    const auto& cfg = *cfgOpt;
    CHECK(cfg.sessionId == L"rev_test_42");
    CHECK(cfg.title == L"Contact Sheet QA");
    CHECK(cfg.mode == L"grid");
    CHECK(cfg.images.size() == 1 && cfg.images[0] == L"C:\\Temp\\sheet.png");
    CHECK(cfg.presetTags.size() == 3 && cfg.presetTags[1] == L"Alignment");
    CHECK(cfg.hasGrid());
    CHECK(cfg.grid->totalTiles() == 6);
    CHECK(cfg.preFlags.size() == 2);
    CHECK(cfg.preFlags[0].tileIndex == 1 && cfg.preFlags[0].status == TileFlagStatus::AiFlag);
    CHECK(cfg.preFlags[0].tileLabel == L"T1");
    CHECK(cfg.preFlags[1].tileIndex == 4 && cfg.preFlags[1].status == TileFlagStatus::Fix);

    // Tile 0 occupies x=[10..110], y=[10..110] (header 20 + content 80)
    const RectF r0 = cfg.grid->tileRect(0);
    CHECK(r0.left == 10.0f && r0.top == 10.0f && r0.width() == 100.0f && r0.height() == 100.0f);
    const RectF c0 = cfg.grid->tileContentRect(0);
    CHECK(c0.left == 10.0f && c0.top == 30.0f && c0.width() == 100.0f && c0.height() == 80.0f);

    // Padding gap hit returns nullopt
    CHECK(!cfg.grid->hitTestTile({5.0f, 5.0f}).has_value());
    CHECK(!cfg.grid->hitTestTile({115.0f, 50.0f}).has_value());

    // Center of tile 1 (col=1, row=0 -> x=[120..220], y=[10..110])
    const auto h1 = cfg.grid->hitTestTile({160.0f, 50.0f});
    CHECK(h1.has_value() && *h1 == 1);

    // Center of tile 5 (col=2, row=1 -> x=[230..330], y=[120..220])
    const auto h5 = cfg.grid->hitTestTile({260.0f, 160.0f});
    CHECK(h5.has_value() && *h5 == 5);
}

void testReviewResultJsonSerializationWithGridResolution() {
    ReviewSessionConfig cfg;
    cfg.sessionId = L"sess_ser_1";
    cfg.mode = L"grid";
    ReviewGridSpec g;
    g.cols = 2;
    g.rows = 2;
    g.pad = 10;
    g.headerH = 20;
    g.tileW = 100;
    g.tileH = 100;
    g.labels = {L"F01", L"F02", L"F03", L"F04"};
    cfg.grid = g;

    CaptureDocument doc;
    FrameBuffer fb;
    fb.allocate(230, 270);
    fb.clear(30, 30, 36, 255);
    doc.loadFrames({fb}, 12);

    // Draw a rectangle inside tile 1 ("F02": x=[120..220], content y=[30..130])
    Annotation box;
    box.kind = AnnotationKind::Rect;
    box.start = {140.0f, 50.0f};
    box.end = {190.0f, 90.0f};
    box.color = {255, 60, 60, 255};
    doc.activeFrame().addAnnotation(box);

    // Draw a text callout inside tile 2 ("F03": x=[10..110], content y=[160..260])
    Annotation txt;
    txt.kind = AnnotationKind::Text;
    txt.start = {25.0f, 180.0f};
    txt.text = L"Fix \"halo\" here";
    doc.activeFrame().addAnnotation(txt);

    std::vector<TileFlag> flags = {
        {1, L"F02", TileFlagStatus::Fix, L"Artifact"},
        {2, L"F03", TileFlagStatus::Minor, L"Slight shift"},
        {3, L"F04", TileFlagStatus::None, L""}, // must be omitted
    };

    const std::string out = serializeReviewResultJson(
        cfg, ReviewVerdict::NeedsFix, L"Two tiles need fixes", doc, flags,
        L"C:\\Temp\\annotated.png", {});

    CHECK(out.find("\"verdict\": \"needs_fix\"") != std::string::npos);
    CHECK(out.find("\"summaryComment\": \"Two tiles need fixes\"") != std::string::npos);
    CHECK(out.find("\"tileIndex\": 1") != std::string::npos);
    CHECK(out.find("\"tileLabel\": \"F02\"") != std::string::npos);
    CHECK(out.find("\"tileLocalBounds\"") != std::string::npos);
    CHECK(out.find("\"Fix \\\"halo\\\" here\"") != std::string::npos);
    CHECK(out.find("\"tileLabel\": \"F04\"") == std::string::npos);
}

void testReviewBridgeSubmitAndNamedEventWakeup() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    Exporter exp(d2d);
    ReviewBridge bridge(d2d);

    const fs::path tmpDir = fs::temp_directory_path() /
        (L"fastsnip_review_ut_" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir, ec);

    // Create a 230x270 source grid image on disk
    FrameBuffer src;
    src.allocate(230, 270);
    src.clear(45, 52, 68, 255);
    const fs::path srcPng = tmpDir / L"sheet.png";
    CHECK(exp.saveBufferToFile(src, srcPng.wstring()));

    // Build a file:// URL to verify file:// decoding inside manifest loader!
    std::wstring srcUrl = L"file:///";
    for (wchar_t c : srcPng.wstring()) {
        srcUrl.push_back(c == L'\\' ? L'/' : c);
    }

    const fs::path resultPath = tmpDir / L"result.json";
    const fs::path annotatedPath = tmpDir / L"annotated.png";
    const std::wstring eventName = L"Local\\FastSnipUnitTestReviewDone_" + std::to_wstring(GetCurrentProcessId());

    HANDLE hEvent = CreateEventW(nullptr, TRUE, FALSE, eventName.c_str());
    CHECK(hEvent != nullptr);

    const fs::path manifestPath = tmpDir / L"session.json";
    {
        auto esc = [](const std::wstring& w) {
            std::string u = wideToUtf8(w);
            std::string r;
            for (char c : u) {
                if (c == '\\') r += "\\\\";
                else if (c == '"') r += "\\\"";
                else r.push_back(c);
            }
            return r;
        };
        std::ofstream ofs(manifestPath, std::ios::binary | std::ios::trunc);
        ofs << "{\n"
            << "  \"schemaVersion\": 1,\n"
            << "  \"sessionId\": \"ut_bridge_1\",\n"
            << "  \"title\": \"Unit Test Grid\",\n"
            << "  \"mode\": \"grid\",\n"
            << "  \"images\": [\"" << esc(srcUrl) << "\"],\n"
            << "  \"resultPath\": \"" << esc(resultPath.wstring()) << "\",\n"
            << "  \"annotatedImagePath\": \"" << esc(annotatedPath.wstring()) << "\",\n"
            << "  \"doneEventName\": \"" << esc(eventName) << "\",\n"
            << "  \"grid\": {\"cols\": 2, \"rows\": 2, \"pad\": 10, \"headerH\": 20, \"tileW\": 100, \"tileH\": 100, \"labels\": [\"A\",\"B\",\"C\",\"D\"]},\n"
            << "  \"preFlags\": [{\"tileIndex\": 0, \"status\": \"ai_flag\", \"note\": \"Suspect\"}]\n"
            << "}\n";
    }

    const ReviewLoadResult loaded = bridge.loadReviewManifestSync(manifestPath.wstring());
    CHECK(loaded.ok);
    CHECK(loaded.reviewConfig.has_value());
    CHECK(loaded.doc.frameCount() == 1);
    CHECK(loaded.doc.activeFrame().image().width == 230);
    CHECK(loaded.doc.activeFrame().image().height == 270);

    CaptureDocument doc = loaded.doc;
    Annotation arrow;
    arrow.kind = AnnotationKind::Arrow;
    arrow.start = {130.0f, 50.0f};
    arrow.end = {180.0f, 95.0f};
    doc.activeFrame().addAnnotation(arrow);

    std::vector<TileFlag> flags = {
        {0, L"A", TileFlagStatus::Fix, L"Artifact"},
    };

    const ReviewSubmitResult sub = bridge.submitReviewResult(
        *loaded.reviewConfig, ReviewVerdict::NeedsFix, L"Fix tile A", doc, flags);
    CHECK(sub.ok);
    CHECK(fs::exists(resultPath));
    CHECK(fs::exists(annotatedPath));
    CHECK(fs::file_size(annotatedPath) > 200);

    // Verify Named Event fired instantaneously!
    CHECK(WaitForSingleObject(hEvent, 1000) == WAIT_OBJECT_0);
    CloseHandle(hEvent);

    std::ifstream ifs(resultPath, std::ios::binary);
    std::ostringstream ss;
    ss << ifs.rdbuf();
    const std::string resJson = ss.str();
    CHECK(resJson.find("\"verdict\": \"needs_fix\"") != std::string::npos);
    CHECK(resJson.find("\"tileLabel\": \"A\"") != std::string::npos);
    CHECK(resJson.find("\"tileLabel\": \"B\"") != std::string::npos); // arrow sits inside tile 1 ("B")

    fs::remove_all(tmpDir, ec);
}

void testPerSheetModeTriggerRules() {
    ReviewSessionConfig single;
    single.mode = L"single";
    single.images = {L"a.png"};
    CHECK(!single.isCompareMode());
    CHECK(!single.isPerSheetMode());

    ReviewSessionConfig grid;
    grid.mode = L"grid";
    grid.images = {L"sheet.png"};
    CHECK(!grid.isCompareMode());
    CHECK(!grid.isPerSheetMode());

    ReviewSessionConfig compareImplicit;
    compareImplicit.mode = L"single";
    compareImplicit.images = {L"before.png", L"after.png"};
    CHECK(compareImplicit.isCompareMode());
    CHECK(!compareImplicit.isPerSheetMode());
    CHECK(compareImplicit.frameLabelFor(0) == L"Before");
    CHECK(compareImplicit.frameLabelFor(1) == L"After");

    ReviewSessionConfig compareExplicit;
    compareExplicit.mode = L"compare";
    compareExplicit.images = {L"a.png", L"b.png", L"c.png"};
    CHECK(compareExplicit.isCompareMode());
    CHECK(!compareExplicit.isPerSheetMode());

    ReviewSessionConfig twoSheetsExplicit;
    twoSheetsExplicit.mode = L"sheets";
    twoSheetsExplicit.images = {L"s1.png", L"s2.png"};
    CHECK(!twoSheetsExplicit.isCompareMode());
    CHECK(twoSheetsExplicit.isPerSheetMode());
    CHECK(twoSheetsExplicit.frameLabelFor(0) == L"Frame 1");
    CHECK(twoSheetsExplicit.frameLabelFor(1) == L"Frame 2");

    ReviewSessionConfig threeSheetsAuto;
    threeSheetsAuto.mode = L"single";
    threeSheetsAuto.images = {L"s1.png", L"s2.png", L"s3.png"};
    CHECK(!threeSheetsAuto.isCompareMode());
    CHECK(threeSheetsAuto.isPerSheetMode());
}

void testMultiSheetSerializationSortingAndCancel() {
    ReviewSessionConfig cfg;
    cfg.sessionId = L"multi_ser_1";
    cfg.mode = L"sheets";
    cfg.images = {L"s0.png", L"s1.png", L"s2.png"};
    cfg.frameLabels = {L"Sheet A", L"Sheet B", L"Sheet C"};
    ReviewGridSpec g;
    g.cols = 2;
    g.rows = 1;
    g.pad = 10;
    g.headerH = 20;
    g.tileW = 100;
    g.tileH = 100;
    g.labels = {L"Tile0", L"Tile1"};
    cfg.grid = g;

    // Complete out of order: 2 (NeedsFix), 0 (Approve with grid), 1 (Approve with whitespace note)
    ReviewSheetResult s2;
    s2.frameIndex = 2;
    s2.frameLabel = L"Sheet C";
    s2.verdict = ReviewVerdict::NeedsFix;
    s2.note = L"Fix cuff edge";
    s2.annotatedImagePath = L"C:\\Temp\\ann_f2.png";
    Annotation a2;
    a2.id = 20;
    a2.kind = AnnotationKind::Arrow;
    a2.start = {30.0f, 40.0f};
    a2.end = {80.0f, 90.0f};
    s2.annotations.push_back(a2);

    ReviewSheetResult s0;
    s0.frameIndex = 0;
    s0.frameLabel = L"Sheet A";
    s0.verdict = ReviewVerdict::Approve;
    s0.note = L"Looks good overall";
    s0.annotatedImagePath = L"C:\\Temp\\ann_f0.png";
    s0.tileFlags.push_back({1, L"Tile1", TileFlagStatus::Fix, L"Minor seam"});
    Annotation a0;
    a0.id = 10;
    a0.kind = AnnotationKind::Rect;
    a0.start = {135.0f, 45.0f}; // inside Tile1 (x=[120..220], content y=[30..130])
    a0.end = {185.0f, 95.0f};
    s0.annotations.push_back(a0);

    ReviewSheetResult s1;
    s1.frameIndex = 1;
    s1.frameLabel = L"Sheet B";
    s1.verdict = ReviewVerdict::Approve;
    s1.note = L"   \n\t  "; // whitespace-only must be omitted from aggregated summaryComment
    s1.annotatedImagePath = L"C:\\Temp\\ann_f1.png";

    const std::string out = serializeMultiSheetReviewResultJson(
        cfg, ReviewVerdict::NeedsFix, {s2, s0, s1}, L"C:\\Temp\\ann_f2.png");

    CHECK(out.find("\"verdict\": \"needs_fix\"") != std::string::npos);
    CHECK(out.find("\"summaryComment\": \"[Sheet A] Looks good overall\\n\\n[Sheet C] Fix cuff edge\"") != std::string::npos);
    CHECK(out.find("\"annotatedImagePath\": \"C:\\\\Temp\\\\ann_f2.png\"") != std::string::npos);
    CHECK(out.find("\"annotatedFramePaths\": [\"C:\\\\Temp\\\\ann_f0.png\", \"C:\\\\Temp\\\\ann_f1.png\", \"C:\\\\Temp\\\\ann_f2.png\"]") != std::string::npos);

    // sheetResults must be sorted 0 -> 1 -> 2
    const size_t posS0 = out.find("\"frameIndex\": 0, \"frameLabel\": \"Sheet A\"");
    const size_t posS1 = out.find("\"frameIndex\": 1, \"frameLabel\": \"Sheet B\"");
    const size_t posS2 = out.find("\"frameIndex\": 2, \"frameLabel\": \"Sheet C\"");
    CHECK(posS0 != std::string::npos && posS1 != std::string::npos && posS2 != std::string::npos);
    CHECK(posS0 < posS1 && posS1 < posS2);
    CHECK(out.find("\"annotationCount\": 1") != std::string::npos);
    CHECK(out.find("\"annotationCount\": 0") != std::string::npos);

    // Tile flag & tileLocalBounds emitted for sheet 0 only
    CHECK(out.find("\"tileLabel\": \"Tile1\"") != std::string::npos);
    CHECK(out.find("\"tileLocalBounds\"") != std::string::npos);
    // Annotation on sheet 2 keeps stable original frameIndex 2 and frameLabel "Sheet C"
    const size_t ann2Pos = out.find("\"frameIndex\": 2, \"frameLabel\": \"Sheet C\", \"id\": 20");
    CHECK(ann2Pos != std::string::npos);
    CHECK(out.find("\"tileLocalBounds\"", ann2Pos) == std::string::npos);

    // All-approved multi-sheet emits top-level verdict "approve"
    s2.verdict = ReviewVerdict::Approve;
    const std::string allOk = serializeMultiSheetReviewResultJson(
        cfg, ReviewVerdict::Approve, {s2, s0, s1}, L"C:\\Temp\\ann_f0.png");
    CHECK(allOk.find("\"verdict\": \"approve\"") != std::string::npos);

    // Cancel emits clean empty arrays & empty paths
    const std::string cancelled = serializeMultiSheetReviewResultJson(
        cfg, ReviewVerdict::Cancel, {s2, s0}, L"C:\\Temp\\ann_f2.png");
    CHECK(cancelled.find("\"verdict\": \"cancel\"") != std::string::npos);
    CHECK(cancelled.find("\"summaryComment\": \"\"") != std::string::npos);
    CHECK(cancelled.find("\"annotatedImagePath\": \"\"") != std::string::npos);
    CHECK(cancelled.find("\"annotatedFramePaths\": []") != std::string::npos);
    CHECK(cancelled.find("\"sheetResults\": []") != std::string::npos);
    CHECK(cancelled.find("\"tileFlags\": []") != std::string::npos);
    CHECK(cancelled.find("\"annotations\": []") != std::string::npos);
}

void testReviewBridgeMultiSheetProgressiveSubmitAndCancel() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    Exporter exp(d2d);
    ReviewBridge bridge(d2d);

    const fs::path tmpDir = fs::temp_directory_path() /
        (L"fastsnip_multisheet_ut_" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir, ec);

    std::vector<fs::path> srcPaths;
    for (int i = 0; i < 3; ++i) {
        FrameBuffer fb;
        fb.allocate(160 + i * 20, 120);
        fb.clear(static_cast<uint8_t>(30 + i * 40), 50, 80, 255);
        fs::path p = tmpDir / (L"sheet_" + std::to_wstring(i) + L".png");
        CHECK(exp.saveBufferToFile(fb, p.wstring()));
        srcPaths.push_back(p);
    }

    const fs::path resultPath = tmpDir / L"result.json";
    const fs::path annotatedPath = tmpDir / L"annotated.png";
    const std::wstring eventName = L"Local\\FastSnipUnitTestMultiSheetDone_" + std::to_wstring(GetCurrentProcessId());
    HANDLE hEvent = CreateEventW(nullptr, TRUE, FALSE, eventName.c_str());
    CHECK(hEvent != nullptr);

    auto esc = [](const std::wstring& w) {
        std::string u = wideToUtf8(w);
        std::string r;
        for (char c : u) {
            if (c == '\\') r += "\\\\";
            else if (c == '"') r += "\\\"";
            else r.push_back(c);
        }
        return r;
    };
    const fs::path manifestPath = tmpDir / L"session.json";
    {
        std::ofstream ofs(manifestPath, std::ios::binary | std::ios::trunc);
        ofs << "{\n"
            << "  \"schemaVersion\": 1,\n"
            << "  \"sessionId\": \"ut_multi_1\",\n"
            << "  \"title\": \"3-Sheet Audit\",\n"
            << "  \"mode\": \"single\",\n"
            << "  \"images\": [\"" << esc(srcPaths[0].wstring()) << "\", \""
            << esc(srcPaths[1].wstring()) << "\", \"" << esc(srcPaths[2].wstring()) << "\"],\n"
            << "  \"frameLabels\": [\"Idle\", \"Walk\", \"Talk\"],\n"
            << "  \"resultPath\": \"" << esc(resultPath.wstring()) << "\",\n"
            << "  \"annotatedImagePath\": \"" << esc(annotatedPath.wstring()) << "\",\n"
            << "  \"doneEventName\": \"" << esc(eventName) << "\"\n"
            << "}\n";
    }

    const ReviewLoadResult loaded = bridge.loadReviewManifestSync(manifestPath.wstring());
    CHECK(loaded.ok && loaded.reviewConfig.has_value());
    CHECK(loaded.reviewConfig->isPerSheetMode());
    CHECK(loaded.doc.frameCount() == 3);

    CaptureDocument doc = loaded.doc;
    Annotation mark;
    mark.kind = AnnotationKind::Rect;
    mark.start = {20.0f, 20.0f};
    mark.end = {90.0f, 70.0f};
    doc.frameAt(2).addAnnotation(mark);

    // Save progressively out of order: sheet 2 (NeedsFix), sheet 0 (Approve), sheet 1 (Approve)
    const std::wstring png2 = bridge.saveSingleReviewSheetPng(*loaded.reviewConfig, 2, doc.frameAt(2), {});
    const std::wstring png0 = bridge.saveSingleReviewSheetPng(*loaded.reviewConfig, 0, doc.frameAt(0), {});
    const std::wstring png1 = bridge.saveSingleReviewSheetPng(*loaded.reviewConfig, 1, doc.frameAt(1), {});
    CHECK(!png0.empty() && fs::exists(png0));
    CHECK(!png1.empty() && fs::exists(png1));
    CHECK(!png2.empty() && fs::exists(png2));

    std::vector<ReviewSheetResult> completed = {
        {2, L"Talk", ReviewVerdict::NeedsFix, L"Fix mouth sync", png2, {}, doc.frameAt(2).annotations()},
        {0, L"Idle", ReviewVerdict::Approve, L"", png0, {}, {}},
        {1, L"Walk", ReviewVerdict::Approve, L"", png1, {}, {}},
    };

    const ReviewSubmitResult sub = bridge.submitMultiSheetReviewResult(
        *loaded.reviewConfig, ReviewVerdict::NeedsFix, completed);
    CHECK(sub.ok);
    CHECK(sub.annotatedImagePath == png2);
    CHECK(fs::exists(resultPath));
    CHECK(fs::exists(annotatedPath)); // legacy annotated.png copy exists!
    CHECK(fs::file_size(annotatedPath) == fs::file_size(png2));
    CHECK(WaitForSingleObject(hEvent, 1000) == WAIT_OBJECT_0);

    {
        std::ifstream ifs(resultPath, std::ios::binary);
        std::ostringstream ss;
        ss << ifs.rdbuf();
        const std::string resJson = ss.str();
        CHECK(resJson.find("\"verdict\": \"needs_fix\"") != std::string::npos);
        CHECK(resJson.find("\"sheetResults\"") != std::string::npos);
        CHECK(resJson.find("[Talk] Fix mouth sync") != std::string::npos);
        const size_t p0 = resJson.find("\"frameLabel\": \"Idle\"");
        const size_t p1 = resJson.find("\"frameLabel\": \"Walk\"");
        const size_t p2 = resJson.find("\"frameLabel\": \"Talk\"");
        CHECK(p0 != std::string::npos && p1 != std::string::npos && p2 != std::string::npos);
        CHECK(p0 < p1 && p1 < p2);
    }

    // Verify Cancel path writes clean cancel JSON and still wakes Named Event
    ResetEvent(hEvent);
    const ReviewSubmitResult cancelSub = bridge.submitMultiSheetReviewResult(
        *loaded.reviewConfig, ReviewVerdict::Cancel, {});
    CHECK(cancelSub.ok);
    CHECK(WaitForSingleObject(hEvent, 1000) == WAIT_OBJECT_0);
    {
        std::ifstream ifs(resultPath, std::ios::binary);
        std::ostringstream ss;
        ss << ifs.rdbuf();
        const std::string cancelJson = ss.str();
        CHECK(cancelJson.find("\"verdict\": \"cancel\"") != std::string::npos);
        CHECK(cancelJson.find("\"sheetResults\": []") != std::string::npos);
    }

    CloseHandle(hEvent);
    fs::remove_all(tmpDir, ec);
}

struct ReviewSessionTestRegistrar {
    ReviewSessionTestRegistrar() {
        fastsnip_test::registerTest("ReviewSession: URL classification and file:// decoding", testReviewUrlDecodingAndClassification);
        fastsnip_test::registerTest("ReviewSession: JSON manifest parsing and grid hit-testing", testReviewManifestParsingAndGridHitTesting);
        fastsnip_test::registerTest("ReviewSession: Result JSON serialization & tile-local bounds", testReviewResultJsonSerializationWithGridResolution);
        fastsnip_test::registerTest("ReviewBridge: End-to-end load, annotated PNG bake, atomic JSON & Named Event", testReviewBridgeSubmitAndNamedEventWakeup);
        fastsnip_test::registerTest("ReviewSession: Per-sheet vs single/grid/compare trigger rules", testPerSheetModeTriggerRules);
        fastsnip_test::registerTest("ReviewSession: Multi-sheet JSON sorting, aggregation & cancel payload", testMultiSheetSerializationSortingAndCancel);
        fastsnip_test::registerTest("ReviewBridge: Progressive per-sheet PNG export, legacy copy & Named Event", testReviewBridgeMultiSheetProgressiveSubmitAndCancel);
    }
} g_reviewSessionTestRegistrar;

} // namespace
