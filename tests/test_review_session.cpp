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

struct ReviewSessionTestRegistrar {
    ReviewSessionTestRegistrar() {
        fastsnip_test::registerTest("ReviewSession: URL classification and file:// decoding", testReviewUrlDecodingAndClassification);
        fastsnip_test::registerTest("ReviewSession: JSON manifest parsing and grid hit-testing", testReviewManifestParsingAndGridHitTesting);
        fastsnip_test::registerTest("ReviewSession: Result JSON serialization & tile-local bounds", testReviewResultJsonSerializationWithGridResolution);
        fastsnip_test::registerTest("ReviewBridge: End-to-end load, annotated PNG bake, atomic JSON & Named Event", testReviewBridgeSubmitAndNamedEventWakeup);
    }
} g_reviewSessionTestRegistrar;

} // namespace
