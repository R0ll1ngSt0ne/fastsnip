#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "ui/CanvasToolController.h"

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

FrameBuffer makeQuadrantFrame(int w, int h) {
    FrameBuffer fb;
    fb.allocate(w, h);
    for (int y = 0; y < h; ++y) {
        uint8_t* row = fb.pixels.data() + static_cast<size_t>(y) * fb.stride;
        for (int x = 0; x < w; ++x) {
            const bool right = (x >= w / 2);
            const bool bottom = (y >= h / 2);
            uint8_t r = 20, g = 20, b = 20;
            if (!right && !bottom) { r = 220; g = 30; b = 30; }       // TL: Red
            else if (right && !bottom) { r = 30; g = 210; b = 40; }   // TR: Green
            else if (!right && bottom) { r = 30; g = 60; b = 220; }   // BL: Blue
            else { r = 230; g = 210; b = 30; }                        // BR: Yellow
            row[x * 4 + 0] = b;
            row[x * 4 + 1] = g;
            row[x * 4 + 2] = r;
            row[x * 4 + 3] = 255;
        }
    }
    return fb;
}

void testSelectToolRegionDragMoveResizeAndAnnotations() {
    CaptureDocument doc;
    doc.loadFrames({makeQuadrantFrame(200, 140), makeQuadrantFrame(200, 140)}, 30);

    // Add an annotation in the top-left corner
    Annotation rectAnn;
    rectAnn.kind = AnnotationKind::Rect;
    rectAnn.start = {10.0f, 10.0f};
    rectAnn.end = {50.0f, 40.0f};
    rectAnn.filled = true;
    rectAnn.color = {255, 255, 255, 255};
    const uint64_t annId = doc.activeFrame().addAnnotation(std::move(rectAnn));

    CanvasToolController tools;
    ToolEventOutcome out;
    tools.setActiveTool(doc, ToolKind::Select, out);

    // 1. Clicking existing annotation selects the annotation (NOT a region marquee)
    tools.onPointerDown(doc, {30.0f, 25.0f}, 1.0f);
    tools.onPointerUp(doc, 1);
    CHECK(tools.selectedAnnotationId().has_value());
    CHECK(*tools.selectedAnnotationId() == annId);
    CHECK(!tools.hasRegionSelection());

    // 2. Dragging on empty canvas creates a rectangular region selection & clears annotation selection
    tools.onPointerDown(doc, {80.0f, 40.0f}, 1.0f);
    tools.onPointerMove(doc, {160.0f, 100.0f}, false);
    tools.onPointerUp(doc, 2);
    CHECK(!tools.selectedAnnotationId().has_value());
    CHECK(tools.hasRegionSelection());
    CHECK(tools.regionSelection().x == 80);
    CHECK(tools.regionSelection().y == 40);
    CHECK(tools.regionSelection().width == 80);
    CHECK(tools.regionSelection().height == 60);

    // 3. Dragging interior moves the selection cleanly
    CHECK(tools.hitTestRegionSelection({120.0f, 70.0f}, 1.0f) == RegionDragMode::Moving);
    tools.onPointerDown(doc, {120.0f, 70.0f}, 1.0f);
    tools.onPointerMove(doc, {130.0f, 80.0f}, false);
    tools.onPointerUp(doc, 3);
    CHECK(tools.regionSelection().x == 90);
    CHECK(tools.regionSelection().y == 50);
    CHECK(tools.regionSelection().width == 80);
    CHECK(tools.regionSelection().height == 60);

    // 4. Dragging bottom-right handle resizes the selection
    CHECK(tools.hitTestRegionSelection({170.0f, 110.0f}, 1.0f) == RegionDragMode::ResizeBR);
    tools.onPointerDown(doc, {170.0f, 110.0f}, 1.0f);
    tools.onPointerMove(doc, {190.0f, 125.0f}, false);
    tools.onPointerUp(doc, 4);
    CHECK(tools.regionSelection().x == 90);
    CHECK(tools.regionSelection().y == 50);
    CHECK(tools.regionSelection().width == 100);
    CHECK(tools.regionSelection().height == 75);

    // 5. Frame switch preserves & clamps region selection
    tools.clearForFrameSwitch(200, 140);
    CHECK(tools.hasRegionSelection());
    CHECK(tools.regionSelection().width == 100);

    // 6. Shift+Drag over an annotation forces marquee creation instead of dragging the annotation
    tools.onPointerDown(doc, {15.0f, 15.0f}, 1.0f, true);
    tools.onPointerMove(doc, {55.0f, 55.0f}, false);
    tools.onPointerUp(doc, 5);
    CHECK(tools.hasRegionSelection());
    CHECK(!tools.selectedAnnotationId().has_value());
    CHECK(tools.regionSelection().x == 15);
    CHECK(tools.regionSelection().y == 15);
    CHECK(tools.regionSelection().width == 40);
    CHECK(tools.regionSelection().height == 40);

    // 7. Escape clears region selection
    ToolEventOutcome escOut;
    CHECK(tools.handleEscape(doc, escOut));
    CHECK(!tools.hasRegionSelection());

    // 8. Ctrl+A selects entire image; Crop to Selection crops with atomic undo
    tools.selectAllImage(doc);
    CHECK(tools.hasRegionSelection());
    CHECK(tools.regionSelection().width == 200);
    CHECK(tools.regionSelection().height == 140);

    // Shrink and crop to selection
    tools.onPointerDown(doc, {200.0f, 140.0f}, 1.0f);
    tools.onPointerMove(doc, {100.0f, 70.0f}, false);
    tools.onPointerUp(doc, 6);
    CHECK(tools.regionSelection().width == 100);
    CHECK(tools.regionSelection().height == 70);
    tools.cropToRegionSelection(doc);
    CHECK(!tools.hasRegionSelection());
    CHECK(doc.activeFrame().image().width == 100);
    CHECK(doc.activeFrame().image().height == 70);
    CHECK(doc.undo());
    CHECK(doc.activeFrame().image().width == 200);
    CHECK(doc.activeFrame().image().height == 140);

    // 9. Switching away from Select clears region selection
    tools.selectAllImage(doc);
    CHECK(tools.hasRegionSelection());
    tools.setActiveTool(doc, ToolKind::Arrow, out);
    CHECK(!tools.hasRegionSelection());
}

void testExporterRenderFrameRegionMatchesExactPixelsAndAnnotations() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    Exporter exporter(d2d);

    FrameDocument fd(makeQuadrantFrame(200, 120));
    // Place a solid white box inside bottom-right quadrant at [120..160) x [70..100)
    Annotation box;
    box.kind = AnnotationKind::Rect;
    box.start = {120.0f, 70.0f};
    box.end = {160.0f, 100.0f};
    box.filled = true;
    box.color = {255, 255, 255, 255};
    fd.addAnnotation(std::move(box));

    // Crop right across the quadrant boundary [80..170) x [40..110) => 90 x 70
    const FrameBuffer region = exporter.renderFrameRegion(fd, {80, 40, 90, 70});
    CHECK(region.isValid());
    CHECK(region.width == 90);
    CHECK(region.height == 70);

    // Local (5, 5) corresponds to image (85, 45) -> TL Red quadrant
    const uint32_t tl = region.sampleArgb(5, 5);
    CHECK(((tl >> 16) & 0xFF) > 190);
    CHECK(((tl >> 8) & 0xFF) < 60);

    // Local (50, 5) corresponds to image (130, 45) -> TR Green quadrant
    const uint32_t tr = region.sampleArgb(50, 5);
    CHECK(((tr >> 8) & 0xFF) > 180);
    CHECK(((tr >> 16) & 0xFF) < 60);

    // Local (5, 45) corresponds to image (85, 85) -> BL Blue quadrant
    const uint32_t bl = region.sampleArgb(5, 45);
    CHECK((bl & 0xFF) > 190);
    CHECK(((bl >> 16) & 0xFF) < 60);

    // Local (60, 45) corresponds to image (140, 85) -> inside annotation over Yellow quadrant (brighter/blended)
    const uint32_t annPx = region.sampleArgb(60, 45);
    CHECK(((annPx >> 16) & 0xFF) > 200);
    CHECK(((annPx >> 8) & 0xFF) > 200);

    // Also verify shadowPad compensation when torn border dropShadow is enabled
    TearBorderConfig tear;
    tear.top = true;
    tear.dropShadow = true;
    fd.setTearBorder(tear);
    const FrameBuffer regionWithShadow = exporter.renderFrameRegion(fd, {80, 40, 90, 70});
    CHECK(regionWithShadow.isValid());
    CHECK(regionWithShadow.width == 90);
    CHECK(regionWithShadow.height == 70);
    const uint32_t blShadow = regionWithShadow.sampleArgb(5, 45);
    CHECK((blShadow & 0xFF) > 190);
}

struct RegionSelectionTestRegistrar {
    RegionSelectionTestRegistrar() {
        fastsnip_test::registerTest("RegionSelection: marquee drag, move, resize, Shift-override, Ctrl+A, crop", testSelectToolRegionDragMoveResizeAndAnnotations);
        fastsnip_test::registerTest("RegionSelection: Exporter::renderFrameRegion crops exact annotated pixels", testExporterRenderFrameRegionMatchesExactPixelsAndAnnotations);
    }
} g_regionSelectionTestRegistrar;

} // namespace
