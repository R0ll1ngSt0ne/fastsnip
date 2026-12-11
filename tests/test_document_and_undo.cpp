#include "model/CaptureDocument.h"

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

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("Multi-frame crop & atomic Undo/Redo", testMultiFrameCropAndUndo);
        fastsnip_test::registerTest("Copy annotations to all & deleteFrame undo", testCopyAnnotationsAndDeleteFrame);
    }
} gReg;

} // namespace
