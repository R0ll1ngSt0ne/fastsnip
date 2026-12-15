#include "render/D2DContext.h"
#include "ui/OverlayHudRenderer.h"
#include "ui/PrecisionCursorController.h"

#include <functional>
#include <stdexcept>
#include <string>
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

void testPrecisionCursorNormalPassthroughAndClamping() {
    PrecisionCursorController ctrl;
    CHECK(!ctrl.isActive());

    const auto r1 = ctrl.onOsMouseMove(420, 310, 1920, 1080);
    CHECK(r1.moved);
    CHECK(!r1.shouldWarpOsCursor);
    CHECK(r1.cursorX == 420 && r1.cursorY == 310);

    // Same coordinate -> no move
    const auto r2 = ctrl.onOsMouseMove(420, 310, 1920, 1080);
    CHECK(!r2.moved);
    CHECK(!r2.shouldWarpOsCursor);

    // Out-of-bounds OS coordinate clamps safely to [0..maxW-1] x [0..maxH-1]
    const auto r3 = ctrl.onOsMouseMove(5000, -10, 1920, 1080);
    CHECK(r3.cursorX == 1919 && r3.cursorY == 0);
}

void testPrecisionCursorSymmetricFractionalSlowdownAndEchoSuppression() {
    PrecisionCursorController ctrl(0.20f);
    ctrl.reset(500, 300);
    CHECK(ctrl.setActive(true, 500, 300));
    CHECK(ctrl.isActive());

    // Self-generated warp echo at (500, 300) is ignored with zero drift
    const auto echo0 = ctrl.onOsMouseMove(500, 300, 1920, 1080);
    CHECK(!echo0.moved && !echo0.shouldWarpOsCursor);

    // 1-pixel physical nudges right: symmetric llround crosses at nudge #3 (0.6 -> +1) and #8 (1.6 -> +2)
    int steppedAtFirst = -1;
    int steppedAtSecond = -1;
    for (int i = 1; i <= 10; ++i) {
        // Simulate OS cursor moving +1 px from the last synced position
        const auto mv = ctrl.onOsMouseMove(ctrl.cursorX() + 1, 300, 1920, 1080);
        if (mv.cursorX == 501 && steppedAtFirst < 0) steppedAtFirst = i;
        if (mv.cursorX == 502 && steppedAtSecond < 0) steppedAtSecond = i;
        if (mv.shouldWarpOsCursor) {
            // Simulate the resulting WM_MOUSEMOVE echo after SetCursorPos(mv.cursorX, mv.cursorY)
            const auto echo = ctrl.onOsMouseMove(mv.cursorX, mv.cursorY, 1920, 1080);
            CHECK(!echo.moved && !echo.shouldWarpOsCursor);
        }
    }
    CHECK(steppedAtFirst == 3);
    CHECK(steppedAtSecond == 8);
    CHECK(ctrl.cursorX() == 502 && ctrl.cursorY() == 300);

    // Symmetric behavior moving left from a fresh anchor (500, 300)
    ctrl.reset(500, 300);
    ctrl.setActive(true, 500, 300);
    int leftFirst = -1;
    int leftSecond = -1;
    for (int i = 1; i <= 10; ++i) {
        const auto mv = ctrl.onOsMouseMove(ctrl.cursorX() - 1, 300, 1920, 1080);
        if (mv.cursorX == 499 && leftFirst < 0) leftFirst = i;
        if (mv.cursorX == 498 && leftSecond < 0) leftSecond = i;
    }
    CHECK(leftFirst == 3);
    CHECK(leftSecond == 8);
    CHECK(ctrl.cursorX() == 498 && ctrl.cursorY() == 300);

    // Larger single-frame delta (+25, -15) scales cleanly by 0.20x -> (+5, -3)
    ctrl.reset(500, 300);
    ctrl.setActive(true, 500, 300);
    const auto big = ctrl.onOsMouseMove(525, 285, 1920, 1080);
    CHECK(big.moved);
    CHECK(big.shouldWarpOsCursor);
    CHECK(big.cursorX == 505 && big.cursorY == 297);
}

void testPrecisionCursorMidDragEngageDisengageAndEdgeClamping() {
    PrecisionCursorController ctrl(0.20f);

    // Aim normally to (400, 300), engage Alt, nudge +15/-10 -> (403, 298)
    ctrl.onOsMouseMove(400, 300, 1920, 1080);
    CHECK(ctrl.setActive(true, 400, 300));
    const auto slow1 = ctrl.onOsMouseMove(415, 290, 1920, 1080);
    CHECK(slow1.cursorX == 403 && slow1.cursorY == 298);

    // Release Alt -> 0 px jump, normal drag to (1200, 700)
    CHECK(ctrl.setActive(false, slow1.cursorX, slow1.cursorY));
    CHECK(ctrl.cursorX() == 403 && ctrl.cursorY() == 298);
    const auto fast = ctrl.onOsMouseMove(1200, 700, 1920, 1080);
    CHECK(!fast.shouldWarpOsCursor);
    CHECK(fast.cursorX == 1200 && fast.cursorY == 700);

    // Re-engage Alt near destination -> nudge +5/+5 -> (1201, 701)
    CHECK(ctrl.setActive(true, fast.cursorX, fast.cursorY));
    const auto slow2 = ctrl.onOsMouseMove(1205, 705, 1920, 1080);
    CHECK(slow2.cursorX == 1201 && slow2.cursorY == 701);

    // Edge clamping at (0, 0): moving back right immediately accumulates smoothly
    ctrl.reset(0, 0);
    ctrl.setActive(true, 0, 0);
    const auto edgeIn = ctrl.onOsMouseMove(10, 5, 1920, 1080);
    CHECK(edgeIn.cursorX == 2 && edgeIn.cursorY == 1);
}

void testPrecisionOverlayHudDirect2DRenderSmoke() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    OverlayHudRenderer hud(d2d);

    Microsoft::WRL::ComPtr<IWICBitmap> wicBmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(320, 240, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wicBmp)));
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt;
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &rt)));

    FrameBuffer fb;
    fb.allocate(320, 240);
    fb.clear(40, 80, 120, 255);
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bmp;
    const D2D1_BITMAP_PROPERTIES bmpProps = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    CHECK(SUCCEEDED(rt->CreateBitmap(D2D1::SizeU(320, 240), fb.pixels.data(), static_cast<UINT32>(fb.stride), bmpProps, &bmp)));

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0.1f, 0.1f, 0.1f, 1.0f));
    hud.drawPrecisionCrosshair(rt.Get(), 160.0f, 120.0f);
    const PixelRect singlePx{159, 119, 1, 1};
    hud.drawMagnifier(rt.Get(), bmp.Get(), fb, 320, 240, 0.0f, 0.0f, nullptr, 0.0f, nullptr, 1, true, &singlePx);
    hud.drawMagnifier(rt.Get(), bmp.Get(), fb, 320, 240, 160.0f, 120.0f, nullptr, 0.0f, nullptr, 1, true, &singlePx);
    CHECK(SUCCEEDED(rt->EndDraw()));

    // Verify 1x1 single-pixel crop produces an exact 1x1 buffer
    const FrameBuffer onePx = fb.crop(singlePx);
    CHECK(onePx.isValid() && onePx.width == 1 && onePx.height == 1);
}

void testLoupeGeometryIsStrictlyPixelCornerBased() {
    // Interior cursor at pixel corner (100, 200) -> srcRect is [92..108] x [192..208] (zero +0.5px pixel-center shift!)
    const LoupeGeometry g = OverlayHudRenderer::computeLoupeGeometry(1920, 1080, 1920, 1080, 100.0f, 200.0f, true);
    CHECK(std::fabs(g.srcRect.left - 92.0f) < 1e-4f);
    CHECK(std::fabs(g.srcRect.top - 192.0f) < 1e-4f);
    CHECK(std::fabs(g.srcRect.right - 108.0f) < 1e-4f);
    CHECK(std::fabs(g.srcRect.bottom - 208.0f) < 1e-4f);
    CHECK(std::fabs(g.cornerScreenX - (g.loupeRect.left + 64.0f)) < 1e-4f);
    CHECK(std::fabs(g.cornerScreenY - (g.loupeRect.top + 64.0f)) < 1e-4f);

    // Near top-left screen edge (2, 3) -> corner crosshair still aligns exactly on grid boundary (2, 3)
    const LoupeGeometry edge = OverlayHudRenderer::computeLoupeGeometry(1920, 1080, 1920, 1080, 2.0f, 3.0f, false);
    CHECK(std::fabs(edge.srcRect.left - 0.0f) < 1e-4f);
    CHECK(std::fabs(edge.srcRect.top - 0.0f) < 1e-4f);
    CHECK(std::fabs(edge.cornerScreenX - (edge.loupeRect.left + 16.0f)) < 1e-4f);
    CHECK(std::fabs(edge.cornerScreenY - (edge.loupeRect.top + 24.0f)) < 1e-4f);
}

struct RegisterPrecisionCursorTests {
    RegisterPrecisionCursorTests() {
        fastsnip_test::registerTest("PrecisionCursor: normal 1:1 passthrough and boundary clamping", testPrecisionCursorNormalPassthroughAndClamping);
        fastsnip_test::registerTest("PrecisionCursor: symmetric 0.2x fractional slowdown and warp-echo suppression", testPrecisionCursorSymmetricFractionalSlowdownAndEchoSuppression);
        fastsnip_test::registerTest("PrecisionCursor: seamless mid-drag Alt engage/disengage with 0px jump", testPrecisionCursorMidDragEngageDisengageAndEdgeClamping);
        fastsnip_test::registerTest("PrecisionCursor: Direct2D precision crosshair and aligned 8x loupe render", testPrecisionOverlayHudDirect2DRenderSmoke);
        fastsnip_test::registerTest("PrecisionCursor: 8x loupe geometry is strictly pixel-corner based", testLoupeGeometryIsStrictlyPixelCornerBased);
    }
} gRegisterPrecisionCursorTests;

} // namespace
