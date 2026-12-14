#include "ui/EditorViewport.h"

#include <cmath>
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

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) <= (eps))

namespace {

using namespace fastsnip;

void testZoomToFitShows100WhenFittingOrZoomsOutToFit() {
    EditorViewport vp;
    const D2D1_RECT_F canvas = D2D1::RectF(200.0f, 86.0f, 1200.0f, 686.0f); // 1000x600 canvas

    // 1. Small screenshot well inside canvas -> exact 100%
    vp.zoomToFit(canvas, 400, 300);
    CHECK_NEAR(vp.zoom(), 1.0f, 1e-5f);
    CHECK(vp.isAutoFitActive());

    // 2. Screenshot that fits with comfortable >=8px padding per side -> still exact 100% (no blurry 97% downscale)
    vp.zoomToFit(canvas, 980, 580);
    CHECK_NEAR(vp.zoom(), 1.0f, 1e-5f);

    // 3. Screenshot wider than canvas -> zooms out smoothly to fit width with breathing margin
    vp.zoomToFit(canvas, 2000, 400);
    CHECK_NEAR(vp.zoom(), (1000.0f - 48.0f) / 2000.0f, 1e-4f);
    CHECK(vp.zoom() < 1.0f);

    // 4. Screenshot taller than canvas -> zooms out smoothly to fit height with breathing margin
    vp.zoomToFit(canvas, 400, 1800);
    CHECK_NEAR(vp.zoom(), (600.0f - 48.0f) / 1800.0f, 1e-4f);

    // 5. Screenshot larger in both dimensions -> constrained by tighter axis
    vp.zoomToFit(canvas, 2560, 1440);
    const float expectedFit = std::min((1000.0f - 48.0f) / 2560.0f, (600.0f - 48.0f) / 1440.0f);
    CHECK_NEAR(vp.zoom(), expectedFit, 1e-4f);
}

void testZoomToFitGuardsMinimizedAndDeferredResize() {
    EditorViewport vp;
    // Exact reproduction of minimized (IsIconic) editor where GetClientRect returned 0x0 and
    // canvasViewport() clamped to a degenerate 20x20 rect, previously yielding 64/210 = ~30.4% zoom!
    const D2D1_RECT_F minimizedCanvas = D2D1::RectF(200.0f, 86.0f, 220.0f, 106.0f);
    const D2D1_RECT_F zeroCanvas = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    const D2D1_RECT_F restoredCanvas = D2D1::RectF(200.0f, 86.0f, 1200.0f, 740.0f); // 1000x654

    vp.zoomToFit(minimizedCanvas, 210, 180);
    CHECK_NEAR(vp.zoom(), 1.0f, 1e-5f);
    CHECK(vp.isAutoFitActive());

    vp.zoomToFit(zeroCanvas, 500, 400);
    CHECK_NEAR(vp.zoom(), 1.0f, 1e-5f);
    CHECK(vp.isAutoFitActive());

    // Restoring the window snaps a fitting capture to 100%
    vp.onViewportResized(restoredCanvas, 500, 400);
    CHECK_NEAR(vp.zoom(), 1.0f, 1e-5f);

    // Oversized capture opened while minimized starts safely at 100%, then snaps to exact fit upon restore
    vp.zoomToFit(minimizedCanvas, 2560, 1440);
    CHECK_NEAR(vp.zoom(), 1.0f, 1e-5f);
    vp.onViewportResized(restoredCanvas, 2560, 1440);
    const float expectedOversized = std::min((1000.0f - 48.0f) / 2560.0f, (654.0f - 48.0f) / 1440.0f);
    CHECK_NEAR(vp.zoom(), expectedOversized, 1e-4f);

    // Subsequent minimize resize event MUST NOT corrupt zoom
    vp.onViewportResized(minimizedCanvas, 2560, 1440);
    CHECK_NEAR(vp.zoom(), expectedOversized, 1e-4f);

    // Expanding canvas (e.g. maximizing or hiding Recents) while still auto-fit snaps up to 100% once it fits
    const D2D1_RECT_F bigCanvas = D2D1::RectF(0.0f, 86.0f, 2800.0f, 1600.0f);
    vp.onViewportResized(bigCanvas, 2560, 1440);
    CHECK_NEAR(vp.zoom(), 1.0f, 1e-5f);
}

void testManualZoomAndPanDisarmAutoFitUntilFitRequested() {
    EditorViewport vp;
    const D2D1_RECT_F canvas = D2D1::RectF(200.0f, 86.0f, 1200.0f, 686.0f);

    vp.zoomToFit(canvas, 2000, 1000);
    CHECK(vp.isAutoFitActive());

    // Manual zoom disarms auto-fit so window resizes preserve user's chosen zoom
    vp.setZoomCentered(2.25f, 700.0f, 386.0f, canvas, 2000, 1000);
    CHECK(!vp.isAutoFitActive());
    vp.onViewportResized(D2D1::RectF(0.0f, 86.0f, 2400.0f, 1400.0f), 2000, 1000);
    CHECK_NEAR(vp.zoom(), 2.25f, 1e-5f);

    // Re-calling zoomToFit re-arms auto-fit
    vp.zoomToFit(canvas, 2000, 1000);
    CHECK(vp.isAutoFitActive());

    // Explicit pan also disarms auto-fit
    vp.beginPan(500.0f, 300.0f, false);
    vp.endPan();
    CHECK(!vp.isAutoFitActive());
    const float zAfterPan = vp.zoom();
    vp.onViewportResized(D2D1::RectF(0.0f, 86.0f, 2400.0f, 1400.0f), 2000, 1000);
    CHECK_NEAR(vp.zoom(), zAfterPan, 1e-5f);

    // Explicit reset100 disarms auto-fit
    vp.zoomToFit(canvas, 2000, 1000);
    vp.reset100();
    CHECK(!vp.isAutoFitActive());
    vp.onViewportResized(canvas, 2000, 1000);
    CHECK_NEAR(vp.zoom(), 1.0f, 1e-5f);
}

void testInitialWindowSizeRespectsHighDpiFrameAndSmallMonitors() {
    // 1. 200% DPI display with taller native titlebar/borders: resulting canvas must fit 800x600 at exact 100%
    EditorWindowSizingInput hiDpi;
    hiDpi.imgW = 800;
    hiDpi.imgH = 600;
    hiDpi.workW = 1920;
    hiDpi.workH = 1040;
    hiDpi.nonClientW = 32;
    hiDpi.nonClientH = 78;
    hiDpi.chromeW = 200.0f;
    hiDpi.chromeH = 86.0f + 26.0f;
    const EditorWindowSize sz = EditorViewport::computeInitialWindowSize(hiDpi);
    const float canvasW = static_cast<float>(sz.width - hiDpi.nonClientW) - hiDpi.chromeW;
    const float canvasH = static_cast<float>(sz.height - hiDpi.nonClientH) - hiDpi.chromeH;

    EditorViewport vp;
    vp.zoomToFit(D2D1::RectF(0.0f, 0.0f, canvasW, canvasH), hiDpi.imgW, hiDpi.imgH);
    CHECK_NEAR(vp.zoom(), 1.0f, 1e-5f);

    // 2. Small portrait / compact monitor where workW - 44 < 1020 must clamp cleanly without UB
    EditorWindowSizingInput smallMon;
    smallMon.imgW = 400;
    smallMon.imgH = 300;
    smallMon.workW = 800;
    smallMon.workH = 600;
    const EditorWindowSize smallSz = EditorViewport::computeInitialWindowSize(smallMon);
    CHECK(smallSz.width <= smallMon.workW - 44);
    CHECK(smallSz.height <= smallMon.workH - 44);
    CHECK(smallSz.width >= 320);
    CHECK(smallSz.height >= 240);
}

struct RegisterViewportZoomTests {
    RegisterViewportZoomTests() {
        fastsnip_test::registerTest("EditorViewport: zoomToFit shows 100% when fitting or zooms out to fit", testZoomToFitShows100WhenFittingOrZoomsOutToFit);
        fastsnip_test::registerTest("EditorViewport: minimized/degenerate viewport guards prevent ~30% initial zoom", testZoomToFitGuardsMinimizedAndDeferredResize);
        fastsnip_test::registerTest("EditorViewport: manual zoom/pan disarms auto-fit until Fit is requested", testManualZoomAndPanDisarmAutoFitUntilFitRequested);
        fastsnip_test::registerTest("EditorViewport: initial window size accounts for high-DPI frame & small monitors", testInitialWindowSizeRespectsHighDpiFrameAndSmallMonitors);
    }
} gRegisterViewportZoomTests;

} // namespace
