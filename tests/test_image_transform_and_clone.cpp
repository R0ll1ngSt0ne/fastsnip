#include "model/CaptureDocument.h"
#include "model/ImageTransform.h"
#include "render/CanvasRenderer.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "shellext/FsnipShellExtGuids.h"
#include "storage/LayeredDocumentIO.h"
#include "ui/CanvasToolController.h"

#include <windows.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include <wrl/client.h>

#include <cmath>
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
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

void setPixelBgra(FrameBuffer& fb, int x, int y, uint8_t b, uint8_t g, uint8_t r, uint8_t a = 255) {
    uint8_t* p = fb.pixels.data() + static_cast<size_t>(y) * fb.stride + static_cast<size_t>(x) * 4u;
    p[0] = b;
    p[1] = g;
    p[2] = r;
    p[3] = a;
}

FrameBuffer makeQuadrantTestBuffer(int w, int h) {
    FrameBuffer fb;
    fb.allocate(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const bool right = x >= w / 2;
            const bool bottom = y >= h / 2;
            if (!right && !bottom) setPixelBgra(fb, x, y, 20, 20, 240);      // TL = Red
            else if (right && !bottom) setPixelBgra(fb, x, y, 20, 220, 20); // TR = Green
            else if (!right && bottom) setPixelBgra(fb, x, y, 240, 40, 20); // BL = Blue
            else setPixelBgra(fb, x, y, 20, 230, 240);                      // BR = Yellow
        }
    }
    return fb;
}

void testImageTransformAlgebraAndLosslessPixels() {
    ImageTransform xf;
    CHECK(xf.isIdentity());

    // 4x Rotate CW returns to identity
    for (int i = 0; i < 4; ++i) xf.composeRotateCW(100, 60);
    CHECK(xf.isIdentity());

    // Flip H + Flip V + Rotate 180 returns to identity
    xf.composeFlipH(100, 60);
    xf.composeFlipV(100, 60);
    xf.composeRotate180(100, 60);
    CHECK(xf.isIdentity());

    // Verify exact pixel placement under FlipH followed by Rotate 90 CW:
    // Raw TL (Red) -> FlipH puts Red at TR -> Rotate 90 CW puts Red at BR!
    const FrameBuffer raw = makeQuadrantTestBuffer(40, 20);
    ImageTransform combo;
    combo.composeFlipH(40, 20);
    combo.composeRotateCW(40, 20);
    const FrameBuffer xformed = applyTransformToBuffer(raw, combo);
    CHECK(xformed.width == 20 && xformed.height == 40);

    // Check BR quadrant of xformed is Red (R=240, G=20, B=20)
    const uint32_t brPx = xformed.sampleArgb(15, 35);
    CHECK(((brPx >> 16) & 0xFF) == 240);
    CHECK(((brPx >> 8) & 0xFF) == 20);
    CHECK((brPx & 0xFF) == 20);

    // Verify non-destructive resize chain keeps raw pixels bit-for-bit intact
    CaptureDocument doc;
    doc.loadFrames({raw}, 30);
    const auto originalBytes = doc.activeFrame().image().pixels;
    CHECK(doc.resizeActiveOrAll(80, 40, true, false));
    CHECK(doc.activeFrame().displayWidth() == 80 && doc.activeFrame().displayHeight() == 40);
    CHECK(doc.activeFrame().image().width == 40 && doc.activeFrame().image().height == 20);
    CHECK(doc.activeFrame().image().pixels == originalBytes);

    CHECK(doc.resizeActiveOrAll(20, 10, true, false));
    CHECK(doc.activeFrame().displayWidth() == 20 && doc.activeFrame().displayHeight() == 10);
    CHECK(doc.activeFrame().image().pixels == originalBytes);

    CHECK(doc.resetTransformActiveOrAll(false));
    CHECK(doc.activeFrame().transform().isIdentity());
    CHECK(doc.activeFrame().displayWidth() == 40 && doc.activeFrame().displayHeight() == 20);
    CHECK(doc.activeFrame().image().pixels == originalBytes);
}

void testUnifiedTransformRemapsAnnotationsAndUndo() {
    CaptureDocument doc;
    doc.loadFrames({makeQuadrantTestBuffer(100, 60)}, 30);

    Annotation arrow;
    arrow.kind = AnnotationKind::Arrow;
    arrow.start = {10.0f, 20.0f};
    arrow.end = {80.0f, 50.0f};
    arrow.strokeWidth = 4.0f;
    MaskStroke ms;
    ms.radius = 8.0f;
    ms.points = {{40.0f, 30.0f}};
    arrow.maskStrokes.push_back(ms);
    const uint64_t arrowId = doc.activeFrame().addAnnotation(arrow);

    // Rotate 90 CW: (100x60) -> (60x100), point (10, 20) -> (60-20, 10) = (40, 10)
    CHECK(doc.rotateActiveOrAll(1, false));
    CHECK(doc.activeFrame().displayWidth() == 60 && doc.activeFrame().displayHeight() == 100);
    const Annotation* a1 = doc.activeFrame().findAnnotation(arrowId);
    CHECK(a1 != nullptr);
    CHECK(std::abs(a1->start.x - 40.0f) < 0.01f && std::abs(a1->start.y - 10.0f) < 0.01f);
    CHECK(std::abs(a1->end.x - 10.0f) < 0.01f && std::abs(a1->end.y - 80.0f) < 0.01f);
    CHECK(std::abs(a1->maskStrokes[0].points[0].x - 30.0f) < 0.01f &&
          std::abs(a1->maskStrokes[0].points[0].y - 40.0f) < 0.01f);

    // Resize 2x: (60x100) -> (120x200), strokeWidth & mask radius scale 2x
    CHECK(doc.resizeActiveOrAll(120, 200, true, false));
    const Annotation* a2 = doc.activeFrame().findAnnotation(arrowId);
    CHECK(a2 != nullptr);
    CHECK(std::abs(a2->start.x - 80.0f) < 0.01f && std::abs(a2->start.y - 20.0f) < 0.01f);
    CHECK(std::abs(a2->strokeWidth - 8.0f) < 0.05f);
    CHECK(std::abs(a2->maskStrokes[0].radius - 16.0f) < 0.05f);

    // Reset transforms restores original coordinates & stroke width cleanly!
    CHECK(doc.resetTransformActiveOrAll(false));
    const Annotation* a3 = doc.activeFrame().findAnnotation(arrowId);
    CHECK(a3 != nullptr);
    CHECK(std::abs(a3->start.x - 10.0f) < 0.05f && std::abs(a3->start.y - 20.0f) < 0.05f);
    CHECK(std::abs(a3->end.x - 80.0f) < 0.05f && std::abs(a3->end.y - 50.0f) < 0.05f);
    CHECK(std::abs(a3->strokeWidth - 4.0f) < 0.05f);

    // Undo restores the 120x200 transformed state atomically
    CHECK(doc.undo());
    CHECK(doc.activeFrame().displayWidth() == 120 && doc.activeFrame().displayHeight() == 200);
    CHECK(doc.redo());
    CHECK(doc.activeFrame().transform().isIdentity());
}

void testCloneStampRenderingEraserAndFsnipV3RoundTrip() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    // Build a 120x60 image: left half solid Red (240, 20, 20), right half solid Blue (20, 40, 240)
    FrameBuffer fb;
    fb.allocate(120, 60);
    for (int y = 0; y < 60; ++y) {
        for (int x = 0; x < 120; ++x) {
            if (x < 60) setPixelBgra(fb, x, y, 20, 20, 240);
            else setPixelBgra(fb, x, y, 240, 40, 20);
        }
    }

    CaptureDocument doc;
    doc.loadFrames({fb}, 30);

    CanvasToolController tools;
    ToolEventOutcome out;
    tools.setActiveTool(doc, ToolKind::CloneStamp, out);
    tools.setStrokeWidth(doc, 10.0f); // diameter = 25px

    // Dragging without Alt+Click first warns user and creates zero annotations
    auto warnOut = tools.onPointerDown(doc, {90.0f, 30.0f}, 1.0f, false, false);
    CHECK(!warnOut.toastMessage.empty());
    CHECK(doc.activeFrame().annotations().empty());

    // Alt+Click at (30, 30) on Red half sets clone source
    auto pickOut = tools.onPointerDown(doc, {30.0f, 30.0f}, 1.0f, false, true);
    CHECK(tools.hasCloneSource());
    CHECK(!pickOut.toastMessage.empty());

    // Paint at (90, 30) on Blue half -> clones Red pixels over Blue!
    tools.onPointerDown(doc, {90.0f, 30.0f}, 1.0f, false, false);
    tools.onPointerMove(doc, {94.0f, 30.0f}, false);
    tools.onPointerUp(doc, 1u);
    CHECK(doc.activeFrame().annotations().size() == 1);
    CHECK(doc.activeFrame().annotations()[0].kind == AnnotationKind::CloneStamp);

    Exporter exporter(d2d);
    const FrameBuffer rendered = exporter.renderFrame(doc.activeFrame());
    CHECK(rendered.isValid());
    const uint32_t clonedPx = rendered.sampleArgb(90, 30);
    CHECK(((clonedPx >> 16) & 0xFF) > 200); // Red cloned onto right half!
    CHECK((clonedPx & 0xFF) < 60);

    // Base raw pixels at (90, 30) MUST remain untouched Blue!
    const uint32_t rawRight = doc.activeFrame().image().sampleArgb(90, 30);
    CHECK((rawRight & 0xFF) == 240 && ((rawRight >> 16) & 0xFF) == 20);

    // Selective circular eraser masks away the CloneStamp non-destructively!
    CHECK(doc.activeFrame().eraseDrawingPortionsAt({90.0f, 30.0f}, 14.0f));
    const FrameBuffer erasedRendered = exporter.renderFrame(doc.activeFrame());
    const uint32_t erasedPx = erasedRendered.sampleArgb(90, 30);
    CHECK((erasedPx & 0xFF) > 200); // Original Blue revealed cleanly!

    // Apply non-destructive Rotate 90 CW + Resize, save as .fsnip v3, reload, and check thumbnail provider!
    CHECK(doc.rotateActiveOrAll(1, false));
    CHECK(doc.resizeActiveOrAll(90, 180, true, false));

    const fs::path tmpFile = fs::temp_directory_path() / L"fastsnip_v3_test.fsnip";
    std::error_code ec;
    fs::remove(tmpFile, ec);
    CHECK(LayeredDocumentIO::save(d2d, doc, tmpFile.wstring()));

    CaptureDocument loaded;
    CHECK(LayeredDocumentIO::load(d2d, tmpFile.wstring(), loaded));
    CHECK(loaded.frameCount() == 1);
    CHECK(loaded.activeFrame().image().width == 120 && loaded.activeFrame().image().height == 60);
    CHECK(loaded.activeFrame().displayWidth() == 90 && loaded.activeFrame().displayHeight() == 180);
    CHECK(loaded.activeFrame().transform().rotationQuarterTurns == 1);
    CHECK(loaded.activeFrame().annotations().size() == 1);
    CHECK(loaded.activeFrame().annotations()[0].kind == AnnotationKind::CloneStamp);
    CHECK(!loaded.activeFrame().annotations()[0].maskStrokes.empty());

    // Verify FastSnipShellExt.dll reads v3 .fsnip thumbnails seamlessly (and respects transform aspect!)
    wchar_t exeBuf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exeBuf, MAX_PATH);
    const fs::path dllPath = fs::path(exeBuf).parent_path() / shellext::kShellExtDllName;
    if (fs::exists(dllPath, ec)) {
        HMODULE hMod = LoadLibraryW(dllPath.c_str());
        CHECK(hMod != nullptr);
        {
            using DllGetClassObjectFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, LPVOID*);
            auto fn = reinterpret_cast<DllGetClassObjectFn>(GetProcAddress(hMod, "DllGetClassObject"));
            CHECK(fn != nullptr);
            ComPtr<IClassFactory> cf;
            CHECK(SUCCEEDED(fn(shellext::kThumbnailProviderClsid, IID_PPV_ARGS(&cf))));
            ComPtr<IInitializeWithStream> initStream;
            CHECK(SUCCEEDED(cf->CreateInstance(nullptr, IID_PPV_ARGS(&initStream))));
            ComPtr<IStream> fileStream;
            CHECK(SUCCEEDED(SHCreateStreamOnFileEx(tmpFile.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE, 0, FALSE, nullptr, &fileStream)));
            CHECK(SUCCEEDED(initStream->Initialize(fileStream.Get(), STGM_READ)));
            ComPtr<IThumbnailProvider> tp;
            CHECK(SUCCEEDED(initStream.As(&tp)));
            HBITMAP hbmp = nullptr;
            WTS_ALPHATYPE alphaType = WTSAT_UNKNOWN;
            CHECK(SUCCEEDED(tp->GetThumbnail(256, &hbmp, &alphaType)));
            CHECK(hbmp != nullptr);
            BITMAP bm{};
            CHECK(GetObjectW(hbmp, sizeof(bm), &bm) == sizeof(bm));
            // Portrait display aspect (90x180 -> height > width!) proves shell extension honored v3 transform!
            CHECK(bm.bmHeight > bm.bmWidth);
            DeleteObject(hbmp);
        }
        FreeLibrary(hMod);
    }

    fs::remove(tmpFile, ec);
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("ImageTransform algebra & lossless resize/reset", testImageTransformAlgebraAndLosslessPixels);
        fastsnip_test::registerTest("Unified canvas transform remaps annotations & undo", testUnifiedTransformRemapsAnnotationsAndUndo);
        fastsnip_test::registerTest("CloneStamp rendering, circular eraser & .fsnip v3 round-trip", testCloneStampRenderingEraserAndFsnipV3RoundTrip);
    }
} gReg;

} // namespace
