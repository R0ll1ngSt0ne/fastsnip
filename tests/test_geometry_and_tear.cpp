#include "model/Annotation.h"
#include "model/Geometry.h"
#include "model/TearEffect.h"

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

void testGeometryHelpers() {
    CHECK(std::abs(distancePointToSegment({5.0f, 3.0f}, {0.0f, 0.0f}, {10.0f, 0.0f}) - 3.0f) < 1e-4f);
    CHECK(std::abs(distancePointToSegment({-4.0f, 3.0f}, {0.0f, 0.0f}, {10.0f, 0.0f}) - 5.0f) < 1e-4f);

    const Vec2 snapped = snapAngle45({0.0f, 0.0f}, {100.0f, 8.0f});
    CHECK(std::abs(snapped.y) < 1e-3f);
    CHECK(snapped.x > 99.0f);

    const Vec2 sq = constrainSquare({10.0f, 20.0f}, {50.0f, 32.0f});
    CHECK(std::abs((sq.x - 10.0f) - 40.0f) < 1e-4f);
    CHECK(std::abs((sq.y - 20.0f) - 40.0f) < 1e-4f);
}

void testAnnotationHitTestAndTranslate() {
    Annotation arrow;
    arrow.kind = AnnotationKind::Arrow;
    arrow.start = {10.0f, 10.0f};
    arrow.end = {110.0f, 10.0f};
    arrow.strokeWidth = 4.0f;

    CHECK(arrow.hitTest({60.0f, 12.0f}, 6.0f));
    CHECK(!arrow.hitTest({60.0f, 45.0f}, 6.0f));

    arrow.translate({5.0f, -5.0f});
    CHECK(std::abs(arrow.start.x - 15.0f) < 1e-4f);
    CHECK(std::abs(arrow.start.y - 5.0f) < 1e-4f);
    CHECK(std::abs(arrow.end.x - 115.0f) < 1e-4f);
}

void testTornBorderPolygonDeterminism() {
    TearBorderConfig cfg;
    cfg.top = true;
    cfg.bottom = true;
    cfg.left = false;
    cfg.right = true;
    cfg.toothSize = 14.0f;
    cfg.toothDepth = 10.0f;
    cfg.seed = 999u;

    const auto p1 = buildTornBorderPolygon(400.0f, 300.0f, cfg);
    const auto p2 = buildTornBorderPolygon(400.0f, 300.0f, cfg);
    CHECK(p1.size() > 40);
    CHECK(p1.size() == p2.size());
    for (size_t i = 0; i < p1.size(); ++i) {
        CHECK(std::abs(p1[i].x - p2[i].x) < 1e-5f);
        CHECK(std::abs(p1[i].y - p2[i].y) < 1e-5f);
        CHECK(p1[i].x >= -0.01f && p1[i].x <= 400.01f);
        CHECK(p1[i].y >= -0.01f && p1[i].y <= 300.01f);
    }
}

void testSplitTearHorizontalAndVertical() {
    FrameBuffer src;
    src.allocate(200, 160);
    src.clear(80, 140, 220, 255);

    SplitTearCut hCut;
    hCut.axis = TearAxis::Horizontal;
    hCut.startPos = 50.0f;
    hCut.endPos = 100.0f;
    hCut.gapPx = 6.0f;
    hCut.toothDepth = 8.0f;

    const FrameBuffer hRes = applySplitTearToBuffer(src, hCut);
    CHECK(hRes.isValid());
    CHECK(hRes.width == 200);
    CHECK(hRes.height == 160 - 50 + 6);

    // Top-left and bottom-right corners remain opaque; middle gap contains transparent pixels
    CHECK((hRes.sampleArgb(10, 5) >> 24) == 255);
    CHECK((hRes.sampleArgb(10, hRes.height - 5) >> 24) == 255);
    bool foundTransparentSeam = false;
    for (int y = 40; y < 65; ++y) {
        if ((hRes.sampleArgb(100, y) >> 24) == 0) {
            foundTransparentSeam = true;
            break;
        }
    }
    CHECK(foundTransparentSeam);

    SplitTearCut vCut;
    vCut.axis = TearAxis::Vertical;
    vCut.startPos = 60.0f;
    vCut.endPos = 120.0f;
    vCut.gapPx = 4.0f;
    const FrameBuffer vRes = applySplitTearToBuffer(src, vCut);
    CHECK(vRes.isValid());
    CHECK(vRes.height == 160);
    CHECK(vRes.width == 200 - 60 + 4);
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("Geometry helpers", testGeometryHelpers);
        fastsnip_test::registerTest("Annotation hitTest & translate", testAnnotationHitTestAndTranslate);
        fastsnip_test::registerTest("Torn border polygon determinism", testTornBorderPolygonDeterminism);
        fastsnip_test::registerTest("Split-tear horizontal & vertical stitch", testSplitTearHorizontalAndVertical);
    }
} gReg;

} // namespace
