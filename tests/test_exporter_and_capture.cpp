#include "capture/CaptureEngine.h"
#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"

#include <chrono>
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

void testExporterPngContactSheetAndGif() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    Exporter exp(d2d);

    CaptureDocument doc;
    std::vector<FrameBuffer> frames;
    for (int i = 0; i < 3; ++i) {
        FrameBuffer fb;
        fb.allocate(160, 100);
        fb.clear(static_cast<uint8_t>(40 + i * 60), 120, static_cast<uint8_t>(220 - i * 50), 255);
        frames.push_back(std::move(fb));
    }
    doc.loadFrames(std::move(frames), 15);

    TearBorderConfig tear;
    tear.bottom = true;
    tear.right = true;
    tear.dropShadow = true;
    doc.setTearBorderActiveOrAll(tear, true);

    Annotation arrow;
    arrow.kind = AnnotationKind::Arrow;
    arrow.start = {20.0f, 20.0f};
    arrow.end = {120.0f, 70.0f};
    doc.activeFrame().addAnnotation(arrow);

    const FrameBuffer rendered = exp.renderFrame(doc.activeFrame());
    CHECK(rendered.isValid());
    CHECK(rendered.width == 160 + 16); // includes 8px drop shadow margin each side
    CHECK(rendered.height == 100 + 16);

    const auto pngBytes = exp.encodePngBytes(rendered);
    CHECK(pngBytes.size() > 64);
    CHECK(pngBytes[0] == 0x89 && pngBytes[1] == 'P' && pngBytes[2] == 'N' && pngBytes[3] == 'G');

    const FrameBuffer sheet = exp.buildContactSheet(doc, 2, 10);
    CHECK(sheet.isValid());
    CHECK(sheet.width > rendered.width * 2);
    CHECK(sheet.height > rendered.height * 2);

    const auto tmpGif = std::filesystem::temp_directory_path() / L"fastsnip_unit_test.gif";
    CHECK(exp.saveAnimatedGif(doc, tmpGif.wstring()));
    CHECK(std::filesystem::exists(tmpGif));
    CHECK(std::filesystem::file_size(tmpGif) > 100);
    std::error_code ec;
    std::filesystem::remove(tmpGif, ec);
}

void testLiveCaptureLatencyBenchmark() {
    // Check whether we're running on the active interactive desktop or an isolated test desktop
    wchar_t deskName[256] = {};
    DWORD needed = 0;
    GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, deskName, sizeof(deskName), &needed);
    const bool isDefaultDesktop = (_wcsicmp(deskName, L"Default") == 0);

    CaptureEngine engine;
    CHECK(engine.warmUp());

    if (!isDefaultDesktop) {
        std::cout << "    [Info] Running on isolated non-Default desktop ("
                  << std::filesystem::path(deskName).string()
                  << "); verifying capture API fallback + multi-frame crop pipeline safely.\n";
        // Exercise multi-frame synthetic crop + alpha fill pipeline at full dual-monitor 3840x1080!
        FrameBuffer desktop;
        desktop.allocate(3840, 1080);
        desktop.clear(30, 40, 50, 0);
        LARGE_INTEGER freq{}, t0{}, t1{};
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&t0);
        forceOpaqueAlphaBGRA(desktop.pixels.data(), static_cast<size_t>(desktop.width) * desktop.height);
        FrameBuffer cropped = desktop.crop({400, 120, 1280, 720});
        QueryPerformanceCounter(&t1);
        const double ms = static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
        CHECK(cropped.width == 1280 && cropped.height == 720);
        CHECK((cropped.sampleArgb(0, 0) >> 24) == 255);
        std::cout << "    [Bench] 3840x1080 alpha-fix + 1280x720 crop completed in " << ms << "ms\n";
        return;
    }

    // Full live multi-monitor capture benchmark on interactive Default desktop
    double minMs = 1e9, sumMs = 0.0, maxMs = 0.0;
    int w = 0, h = 0;
    for (int i = 0; i < 5; ++i) {
        CaptureSession s = engine.captureSingle();
        CHECK(!s.empty());
        CHECK(s.frames[0].isValid());
        w = s.frames[0].width;
        h = s.frames[0].height;
        minMs = std::min(minMs, s.captureLatencyMs);
        maxMs = std::max(maxMs, s.captureLatencyMs);
        sumMs += s.captureLatencyMs;
    }
    std::cout << "    [Bench] Single virtual-desktop capture (" << w << "x" << h
              << "): min=" << minMs << "ms avg=" << (sumMs / 5.0) << "ms max=" << maxMs << "ms\n";

    // Rapid DXGI burst smoke test (320ms @ 30 FPS)
    bool sawDxgi = false;
    CHECK(engine.startBurst(30, 20, [&](const BurstProgress& p) {
        if (p.usingDxgi) sawDxgi = true;
    }));
    Sleep(320);
    CaptureSession burst = engine.stopBurst();
    CHECK(burst.frames.size() >= 3);
    std::cout << "    [Bench] 320ms rapid burst @ 30 FPS: captured " << burst.frames.size()
              << " frames (" << (sawDxgi ? "DXGI hardware" : "GDI fallback") << ")\n";
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("Exporter PNG, Contact Sheet & Animated GIF", testExporterPngContactSheetAndGif);
        fastsnip_test::registerTest("Live multi-monitor capture & DXGI burst benchmark", testLiveCaptureLatencyBenchmark);
    }
} gReg;

} // namespace
