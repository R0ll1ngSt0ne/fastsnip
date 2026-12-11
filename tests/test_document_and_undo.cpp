#include "model/CaptureDocument.h"
#include "ui/CanvasToolController.h"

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

namespace {

using namespace fastsnip;

FrameBuffer makeSolidFrame(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    FrameBuffer fb;
    fb.allocate(w, h);
    fb.clear(b, g, r, 255);
    return fb;
}

void testMultiFrameCropAndUndo() {
    CaptureDocument doc;
    std::vector<FrameBuffer> frames;
    frames.push_back(makeSolidFrame(320, 240, 255, 0, 0));
    frames.push_back(makeSolidFrame(320, 240, 0, 255, 0));
    frames.push_back(makeSolidFrame(320, 240, 0, 0, 255));
    doc.loadFrames(std::move(frames), 30);

    CHECK(doc.frameCount() == 3);

    Annotation ann;
    ann.kind = AnnotationKind::Rect;
    ann.start = {60.0f, 50.0f};
    ann.end = {120.0f, 110.0f};
    doc.frameAt(0).addAnnotation(ann);

    // Crop all 3 frames identically to (40, 30, 160, 120)
    CHECK(doc.cropActiveOrAll({40, 30, 160, 120}, true));
    for (size_t i = 0; i < 3; ++i) {
        CHECK(doc.frameAt(i).image().width == 160);
        CHECK(doc.frameAt(i).image().height == 120);
    }
    // Verify annotation shifted cleanly by (-40, -30)
    CHECK(std::abs(doc.frameAt(0).annotations()[0].start.x - 20.0f) < 1e-4f);
    CHECK(std::abs(doc.frameAt(0).annotations()[0].start.y - 20.0f) < 1e-4f);

    // Undo restores ALL 3 frames and original annotation coordinates
    CHECK(doc.undo());
    for (size_t i = 0; i < 3; ++i) {
        CHECK(doc.frameAt(i).image().width == 320);
        CHECK(doc.frameAt(i).image().height == 240);
    }
    CHECK(std::abs(doc.frameAt(0).annotations()[0].start.x - 60.0f) < 1e-4f);

    // Redo reapplies batch crop
    CHECK(doc.redo());
    CHECK(doc.frameAt(2).image().width == 160);
}

void testCopyAnnotationsAndDeleteFrame() {
    CaptureDocument doc;
    std::vector<FrameBuffer> frames;
    frames.push_back(makeSolidFrame(120, 120, 10, 20, 30));
    frames.push_back(makeSolidFrame(120, 120, 40, 50, 60));
    frames.push_back(makeSolidFrame(120, 120, 70, 80, 90));
    doc.loadFrames(std::move(frames), 15);

    Annotation badge;
    badge.kind = AnnotationKind::StepBadge;
    badge.start = {30.0f, 30.0f};
    doc.activeFrame().addAnnotation(badge);

    doc.copyAnnotationsFromActiveToAll();
    CHECK(doc.frameAt(0).annotations().size() == 1);
    CHECK(doc.frameAt(1).annotations().size() == 1);
    CHECK(doc.frameAt(2).annotations().size() == 1);

    CHECK(doc.deleteFrame(1));
    CHECK(doc.frameCount() == 2);
    CHECK(doc.undo());
    CHECK(doc.frameCount() == 3);
}

void testStepBadgeAutoRenumberingAndUndo() {
    CaptureDocument doc;
    doc.loadFrames({makeSolidFrame(400, 300, 20, 25, 35)});

    std::vector<uint64_t> ids;
    for (int i = 0; i < 5; ++i) {
        Annotation b;
        b.kind = AnnotationKind::StepBadge;
        b.start = {40.0f + static_cast<float>(i) * 60.0f, 100.0f};
        ids.push_back(doc.activeFrame().addAnnotation(b));
    }
    CHECK(doc.activeFrame().nextStepNumber() == 6);

    // Delete step #2 (middle badge): 3, 4, 5 must immediately renumber to 2, 3, 4!
    doc.pushUndoSingleFrame(0);
    CHECK(doc.activeFrame().removeAnnotation(ids[1]));
    CHECK(doc.activeFrame().annotations().size() == 4);
    CHECK(doc.activeFrame().annotations()[0].stepNumber == 1);
    CHECK(doc.activeFrame().annotations()[1].stepNumber == 2);
    CHECK(doc.activeFrame().annotations()[2].stepNumber == 3);
    CHECK(doc.activeFrame().annotations()[3].stepNumber == 4);
    CHECK(doc.activeFrame().nextStepNumber() == 5);

    // Next created badge must be #5
    Annotation extra;
    extra.kind = AnnotationKind::StepBadge;
    extra.start = {340.0f, 180.0f};
    const uint64_t extraId = doc.activeFrame().addAnnotation(extra);
    CHECK(doc.activeFrame().findAnnotation(extraId)->stepNumber == 5);

    // Whole-object eraser removing badge #1 must renumber remaining to 1, 2, 3, 4
    CHECK(doc.activeFrame().eraseAnnotationsAt({40.0f, 100.0f}, 18.0f));
    CHECK(doc.activeFrame().annotations().size() == 4);
    for (int i = 0; i < 4; ++i) {
        CHECK(doc.activeFrame().annotations()[static_cast<size_t>(i)].stepNumber == i + 1);
    }
    CHECK(doc.activeFrame().nextStepNumber() == 5);

    // Undo restores exact original 1, 2, 3, 4, 5 numbering
    CHECK(doc.undo());
    CHECK(doc.activeFrame().annotations().size() == 5);
    for (int i = 0; i < 5; ++i) {
        CHECK(doc.activeFrame().annotations()[static_cast<size_t>(i)].stepNumber == i + 1);
    }
    CHECK(doc.activeFrame().nextStepNumber() == 6);
}

void testCanvasAutoExpandOutOfBoundsAndUndo() {
    CaptureDocument doc;
    doc.loadFrames({makeSolidFrame(200, 150, 220, 40, 60)});

    // Place an existing arrow with a mask inside bounds so we verify coordinate & mask shifting
    Annotation insideArrow;
    insideArrow.kind = AnnotationKind::Arrow;
    insideArrow.strokeWidth = 6.0f;
    insideArrow.start = {40.0f, 50.0f};
    insideArrow.end = {120.0f, 50.0f};
    MaskStroke ms;
    ms.radius = 8.0f;
    ms.points = {{80.0f, 50.0f}};
    insideArrow.maskStrokes.push_back(ms);
    const uint64_t insideId = doc.activeFrame().addAnnotation(insideArrow);

    // 1. Place a StepBadge outside top-left at (-40, -30) via CanvasToolController
    CanvasToolController tools;
    ToolEventOutcome out;
    tools.setActiveTool(doc, ToolKind::StepBadge, out);
    const ToolEventOutcome placeOut = tools.onPointerDown(doc, {-40.0f, -30.0f}, 1.0f);
    CHECK(placeOut.canvasExpansion.expanded());
    CHECK(placeOut.canvasExpansion.padLeft > 40);
    CHECK(placeOut.canvasExpansion.padTop > 30);
    CHECK(placeOut.canvasExpansion.padRight == 0);
    CHECK(placeOut.canvasExpansion.padBottom == 0);
    CHECK(placeOut.invalidateBitmap);
    CHECK(placeOut.titleChanged);

    const int padL = placeOut.canvasExpansion.padLeft;
    const int padT = placeOut.canvasExpansion.padTop;
    const auto& img1 = doc.activeFrame().image();
    CHECK(img1.width == 200 + padL);
    CHECK(img1.height == 150 + padT);

    // Expanded top-left padding must be transparent (alpha == 0), original image shifted to (padL, padT)
    CHECK((img1.sampleArgb(2, 2) >> 24) == 0);
    CHECK(((img1.sampleArgb(padL + 10, padT + 10) >> 16) & 0xFF) == 220);
    CHECK((img1.sampleArgb(padL + 10, padT + 10) >> 24) == 255);

    // Existing arrow and its mask must have shifted by (padL, padT)
    const Annotation* shifted = doc.activeFrame().findAnnotation(insideId);
    CHECK(shifted != nullptr);
    CHECK(std::abs(shifted->start.x - (40.0f + static_cast<float>(padL))) < 1e-4f);
    CHECK(std::abs(shifted->start.y - (50.0f + static_cast<float>(padT))) < 1e-4f);
    CHECK(std::abs(shifted->maskStrokes[0].points[0].x - (80.0f + static_cast<float>(padL))) < 1e-4f);

    // Undo restores exact original 200x150 dimensions and arrow position!
    CHECK(doc.undo());
    CHECK(doc.activeFrame().image().width == 200);
    CHECK(doc.activeFrame().image().height == 150);
    CHECK(std::abs(doc.activeFrame().findAnnotation(insideId)->start.x - 40.0f) < 1e-4f);

    // 2. Dragging a new Arrow beyond right/bottom expands padRight & padBottom without shifting (0, 0)
    tools.setActiveTool(doc, ToolKind::Arrow, out);
    tools.onPointerDown(doc, {180.0f, 130.0f}, 1.0f);
    tools.onPointerMove(doc, {260.0f, 210.0f}, false);
    const ToolEventOutcome arrowOut = tools.onPointerUp(doc, 1);
    CHECK(arrowOut.canvasExpansion.padLeft == 0);
    CHECK(arrowOut.canvasExpansion.padTop == 0);
    CHECK(arrowOut.canvasExpansion.padRight >= 60);
    CHECK(arrowOut.canvasExpansion.padBottom >= 60);
    CHECK(((doc.activeFrame().image().sampleArgb(10, 10) >> 16) & 0xFF) == 220);
    CHECK((doc.activeFrame().image().sampleArgb(doc.activeFrame().image().width - 2, doc.activeFrame().image().height - 2) >> 24) == 0);

    // 3. Moving an existing annotation outside bounds in Select mode expands on mouse-up
    tools.setActiveTool(doc, ToolKind::Select, out);
    tools.onPointerDown(doc, {40.0f, 50.0f}, 1.0f);
    tools.onPointerMove(doc, {-25.0f, 50.0f}, false);
    const ToolEventOutcome moveOut = tools.onPointerUp(doc, 2);
    CHECK(moveOut.canvasExpansion.padLeft > 0);
    CHECK(moveOut.invalidateBitmap);
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("Multi-frame crop & atomic Undo/Redo", testMultiFrameCropAndUndo);
        fastsnip_test::registerTest("Copy annotations to all & deleteFrame undo", testCopyAnnotationsAndDeleteFrame);
        fastsnip_test::registerTest("Step badge auto-renumbering on delete & Undo", testStepBadgeAutoRenumberingAndUndo);
        fastsnip_test::registerTest("Auto-expand canvas for out-of-bounds annotations & Undo", testCanvasAutoExpandOutOfBoundsAndUndo);
    }
} gReg;

} // namespace
