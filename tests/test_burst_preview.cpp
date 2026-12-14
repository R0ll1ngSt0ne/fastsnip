#include "ui/BurstPreviewComposer.h"
#include "ui/OverlayHudRenderer.h"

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

FrameBuffer makeSolidFrame(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    FrameBuffer fb;
    fb.allocate(w, h);
    fb.clear(b, g, r, 255);
    return fb;
}

void fillRect(FrameBuffer& fb, int rx, int ry, int rw, int rh, uint8_t r, uint8_t g, uint8_t b) {
    for (int y = ry; y < ry + rh && y < fb.height; ++y) {
        if (y < 0) continue;
        uint8_t* row = fb.pixels.data() + static_cast<size_t>(y) * fb.stride;
        for (int x = rx; x < rx + rw && x < fb.width; ++x) {
            if (x < 0) continue;
            row[x * 4 + 0] = b;
            row[x * 4 + 1] = g;
            row[x * 4 + 2] = r;
            row[x * 4 + 3] = 255;
        }
    }
}

void verifyPremultipliedInvariant(const FrameBuffer& bmp) {
    for (int y = 0; y < bmp.height; ++y) {
        const uint8_t* row = bmp.pixels.data() + static_cast<size_t>(y) * bmp.stride;
        for (int x = 0; x < bmp.width; ++x) {
            const uint8_t b = row[x * 4 + 0];
            const uint8_t g = row[x * 4 + 1];
            const uint8_t r = row[x * 4 + 2];
            const uint8_t a = row[x * 4 + 3];
            CHECK(b <= a);
            CHECK(g <= a);
            CHECK(r <= a);
        }
    }
}

void testIdenticalFramesProduceNoMotion() {
    FrameBuffer f0 = makeSolidFrame(160, 120, 30, 40, 50);
    FrameBuffer f1 = makeSolidFrame(160, 120, 30, 40, 50);
    const BurstOutlineOverlay out = BurstPreviewComposer::buildStartEndOutlineOverlay(f0, f1);
    CHECK(!out.hasMotion());
    CHECK(out.changedPixels == 0);
}

void testMovingObjectSeparatesStartCyanAndEndAmberOutlines() {
    FrameBuffer startFb = makeSolidFrame(240, 160, 24, 32, 44);
    FrameBuffer endFb = makeSolidFrame(240, 160, 24, 32, 44);

    // Bright object at left in Start frame, moved right in End frame
    fillRect(startFb, 20, 30, 36, 44, 240, 240, 240);
    fillRect(endFb, 150, 70, 36, 44, 240, 240, 240);

    const BurstOutlineOverlay out = BurstPreviewComposer::buildStartEndOutlineOverlay(startFb, endFb);
    CHECK(out.hasMotion());
    CHECK(out.scale == 1);
    CHECK(out.startEdgePixels > 50);
    CHECK(out.endEdgePixels > 50);
    CHECK(out.motionBounds.x == 20);
    CHECK(out.motionBounds.y == 30);
    CHECK(out.motionBounds.right() == 186);
    CHECK(out.motionBounds.bottom() == 114);
    verifyPremultipliedInvariant(out.bitmap);

    // Start box left border pixel (20, 50) should be Cyan (B > R, high alpha)
    const uint32_t startEdge = out.bitmap.sampleArgb(20, 50);
    const uint8_t sA = static_cast<uint8_t>((startEdge >> 24) & 0xFF);
    const uint8_t sR = static_cast<uint8_t>((startEdge >> 16) & 0xFF);
    const uint8_t sB = static_cast<uint8_t>(startEdge & 0xFF);
    CHECK(sA > 200);
    CHECK(sB > sR + 100);

    // End box right border pixel (185, 90) should be Amber (R > B, high alpha)
    const uint32_t endEdge = out.bitmap.sampleArgb(185, 90);
    const uint8_t eA = static_cast<uint8_t>((endEdge >> 24) & 0xFF);
    const uint8_t eR = static_cast<uint8_t>((endEdge >> 16) & 0xFF);
    const uint8_t eB = static_cast<uint8_t>(endEdge & 0xFF);
    CHECK(eA > 200);
    CHECK(eR > eB + 100);

    // Outer contrast halo pixel just outside Start box (19, 50) should be dark semi-opaque
    const uint32_t haloPx = out.bitmap.sampleArgb(19, 50);
    const uint8_t hA = static_cast<uint8_t>((haloPx >> 24) & 0xFF);
    const uint8_t hR = static_cast<uint8_t>((haloPx >> 16) & 0xFF);
    CHECK(hA > 100);
    CHECK(hR < 30);
}

void testIsolatedSpeckleIgnoredAndDownscaleDampeningWorks() {
    FrameBuffer startFb = makeSolidFrame(120, 80, 50, 50, 50);
    FrameBuffer endFb = makeSolidFrame(120, 80, 50, 50, 50);
    fillRect(endFb, 60, 40, 1, 1, 255, 255, 255); // single-pixel noise

    const BurstOutlineOverlay quiet = BurstPreviewComposer::buildStartEndOutlineOverlay(startFb, endFb);
    CHECK(!quiet.hasMotion());

    // Now test full-screen change dampening + forced 2x downscale via low pixel threshold
    FrameBuffer dark = makeSolidFrame(100, 80, 10, 10, 10);
    FrameBuffer bright = makeSolidFrame(100, 80, 230, 230, 230);
    fillRect(bright, 0, 0, 10, 10, 10, 10, 10); // small unchanged corner so a boundary exists
    const BurstOutlineOverlay pan = BurstPreviewComposer::buildStartEndOutlineOverlay(dark, bright, 48, 2000);
    CHECK(pan.hasMotion());
    CHECK(pan.scale == 2);
    CHECK(pan.bitmap.width == 50);
    CHECK(pan.bitmap.height == 40);
    CHECK(pan.alphaScale <= 0.40f);
    verifyPremultipliedInvariant(pan.bitmap);
}

void testBurstPreviewModesAndHudBarHitTesting() {
    CHECK(nextBurstPreviewMode(BurstPreviewMode::StartEndMerge) == BurstPreviewMode::Alternate);
    CHECK(nextBurstPreviewMode(BurstPreviewMode::Alternate) == BurstPreviewMode::Single);
    CHECK(nextBurstPreviewMode(BurstPreviewMode::Single) == BurstPreviewMode::StartEndMerge);

    CaptureSession session;
    session.virtualDesktop = {0, 0, 1920, 1080};
    session.monitors.push_back({{0, 0, 1920, 1080}, true});
    session.frames.push_back(makeSolidFrame(16, 16, 0, 0, 0));
    session.frames.push_back(makeSolidFrame(16, 16, 255, 255, 255));

    const OverlayHudLayout layout = OverlayHudRenderer::computeMultiFrameBarLayout(session, 1920, 1080, false);
    CHECK(layout.showHint);
    CHECK(!layout.dockedAtBottom);
    CHECK(layout.barRect.left >= 0.0f && layout.barRect.right <= 1920.0f);

    auto centerHit = [&](D2D1_RECT_F r) {
        return OverlayHudRenderer::hitTestMultiFrameBar(layout, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f);
    };
    CHECK(centerHit(layout.startEndBtn) == OverlayHudAction::ModeStartEnd);
    CHECK(centerHit(layout.alternateBtn) == OverlayHudAction::ModeAlternate);
    CHECK(centerHit(layout.singleBtn) == OverlayHudAction::ModeSingle);
    CHECK(centerHit(layout.prevBtn) == OverlayHudAction::PrevFrame);
    CHECK(centerHit(layout.playBtn) == OverlayHudAction::TogglePlay);
    CHECK(centerHit(layout.nextBtn) == OverlayHudAction::NextFrame);
    CHECK(centerHit(layout.dockBtn) == OverlayHudAction::ToggleDockEdge);
    CHECK(OverlayHudRenderer::hitTestMultiFrameBar(layout, 5.0f, 5.0f) == OverlayHudAction::None);

    // Bottom-docked Multi-Frame bar sits cleanly near bottom of primary monitor
    const OverlayHudLayout botLayout = OverlayHudRenderer::computeMultiFrameBarLayout(session, 1920, 1080, true);
    CHECK(botLayout.dockedAtBottom);
    CHECK(botLayout.barRect.top > 980.0f && botLayout.barRect.bottom <= 1080.0f);

    // Narrow monitor gracefully drops hint text while preserving all interactive buttons
    CaptureSession narrow = session;
    narrow.virtualDesktop = {0, 0, 760, 600};
    narrow.monitors[0].bounds = {0, 0, 760, 600};
    const OverlayHudLayout narrowLayout = OverlayHudRenderer::computeMultiFrameBarLayout(narrow, 760, 600, false);
    CHECK(!narrowLayout.showHint);
    CHECK(narrowLayout.dockBtn.right <= narrowLayout.barRect.right);
}

void testHelpPillDodgesCursorAndSelection() {
    CaptureSession session;
    session.virtualDesktop = {0, 0, 1920, 1080};
    session.monitors.push_back({{0, 0, 1920, 1080}, true});
    const PixelRect emptySel{};

    // 1. Cursor in center of screen -> stays at top
    const auto p1 = OverlayHudRenderer::computeHelpPillPlacement(session, 1920, 1080, 960.0f, 540.0f, false, emptySel, false);
    CHECK(p1.visible);
    CHECK(!p1.atBottom);
    CHECK(p1.rect.top < 40.0f);

    // 2. Cursor approaches top-center pixels under the bar -> dodges immediately to bottom!
    const auto p2 = OverlayHudRenderer::computeHelpPillPlacement(session, 1920, 1080, 960.0f, 20.0f, false, emptySel, false);
    CHECK(p2.visible);
    CHECK(p2.atBottom);
    CHECK(p2.rect.top > 1000.0f);

    // 3. Hysteresis: cursor moves to upper-mid screen -> stays calmly at bottom without bouncing
    const auto p3 = OverlayHudRenderer::computeHelpPillPlacement(session, 1920, 1080, 960.0f, 300.0f, false, emptySel, true);
    CHECK(p3.visible);
    CHECK(p3.atBottom);

    // 4. Cursor approaches bottom-center -> dodges back to top!
    const auto p4 = OverlayHudRenderer::computeHelpPillPlacement(session, 1920, 1080, 960.0f, 1050.0f, false, emptySel, true);
    CHECK(p4.visible);
    CHECK(!p4.atBottom);

    // 5. Full-height selection covering BOTH top and bottom slots -> hides completely so zero pixels are covered
    const PixelRect tallSel{800, 0, 320, 1080};
    const auto p5 = OverlayHudRenderer::computeHelpPillPlacement(session, 1920, 1080, 960.0f, 540.0f, true, tallSel, false);
    CHECK(!p5.visible);
}

struct BurstPreviewTestRegistrar {
    BurstPreviewTestRegistrar() {
        fastsnip_test::registerTest("BurstPreview: identical frames produce no motion", testIdenticalFramesProduceNoMotion);
        fastsnip_test::registerTest("BurstPreview: Start Cyan and End Amber motion outlines", testMovingObjectSeparatesStartCyanAndEndAmberOutlines);
        fastsnip_test::registerTest("BurstPreview: isolated speckle ignored and full-pan dampening/downscale", testIsolatedSpeckleIgnoredAndDownscaleDampeningWorks);
        fastsnip_test::registerTest("BurstPreview: mode cycle and multi-frame HUD bar hit-testing", testBurstPreviewModesAndHudBarHitTesting);
        fastsnip_test::registerTest("OverlayHud: help pill auto-dodges cursor & selection without blocking pixels", testHelpPillDodgesCursorAndSelection);
    }
} g_burstPreviewTestRegistrar;

} // namespace
