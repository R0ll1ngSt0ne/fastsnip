#include "model/CaptureDocument.h"
#include "render/CanvasRenderer.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "ui/CanvasToolController.h"

#include <cmath>
#include <cstring>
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

FrameBuffer makeFrame(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    FrameBuffer fb;
    fb.allocate(w, h);
    fb.clear(b, g, r, 255);
    return fb;
}

FrameBuffer renderWithDraft(D2DContext& d2d, const CanvasRenderer& renderer, const FrameDocument& fd, const Annotation* draft) {
    const int w = fd.image().width;
    const int h = fd.image().height;
    Microsoft::WRL::ComPtr<IWICBitmap> wicBmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wicBmp)));
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt;
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &rt)));
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    RenderOptions ro;
    ro.activeDraftAnnotation = draft;
    renderer.renderDocument(rt.Get(), fd, nullptr, nullptr, ro);
    CHECK(SUCCEEDED(rt->EndDraw()));

    FrameBuffer out;
    out.allocate(w, h);
    WICRect lockRect{0, 0, w, h};
    Microsoft::WRL::ComPtr<IWICBitmapLock> lock;
    CHECK(SUCCEEDED(wicBmp->Lock(&lockRect, WICBitmapLockRead, &lock)));
    UINT stride = 0, bufSize = 0;
    BYTE* ptr = nullptr;
    lock->GetStride(&stride);
    lock->GetDataPointer(&bufSize, &ptr);
    for (int y = 0; y < h; ++y) {
        std::memcpy(out.pixels.data() + static_cast<size_t>(y) * out.stride,
                    ptr + static_cast<size_t>(y) * stride,
                    static_cast<size_t>(w) * 4);
    }
    return out;
}

void testSelectivePartialEraserAndDynamicArrowMask() {
    FrameDocument doc(makeFrame(300, 200, 30, 35, 45));

    Annotation pen;
    pen.kind = AnnotationKind::Pen;
    pen.strokeWidth = 4.0f;
    pen.points = {{20.0f, 50.0f}, {120.0f, 50.0f}, {220.0f, 50.0f}};
    const uint64_t penId = doc.addAnnotation(pen);

    Annotation arrow;
    arrow.kind = AnnotationKind::Arrow;
    arrow.strokeWidth = 6.0f;
    arrow.start = {20.0f, 130.0f};
    arrow.end = {220.0f, 130.0f};
    const uint64_t arrowId = doc.addAnnotation(arrow);

    // Erasing a Pen stroke attaches a non-destructive mask WITHOUT splitting or altering spline points!
    CHECK(doc.eraseDrawingPortionsAt({120.0f, 50.0f}, 20.0f));
    const Annotation* maskedPen = doc.findAnnotation(penId);
    CHECK(maskedPen != nullptr);
    CHECK(maskedPen->points.size() == 3);
    CHECK(std::abs(maskedPen->points[1].x - 120.0f) < 1e-4f);
    CHECK(maskedPen->maskStrokes.size() == 1);
    const Annotation* intactArrow = doc.findAnnotation(arrowId);
    CHECK(intactArrow != nullptr && intactArrow->maskStrokes.empty());

    CHECK(doc.eraseDrawingSegment({115.0f, 130.0f}, {125.0f, 130.0f}, 18.0f, false));
    Annotation* maskedArrow = doc.findAnnotation(arrowId);
    CHECK(maskedArrow != nullptr && maskedArrow->maskStrokes.size() == 1);

    const float prevMaskX = maskedArrow->maskStrokes[0].points[0].x;
    maskedArrow->translate({15.0f, -10.0f});
    CHECK(std::abs(maskedArrow->maskStrokes[0].points[0].x - (prevMaskX + 15.0f)) < 1e-4f);

    // Reshaping & resizing the arrow (rotating 90 deg and doubling length) transforms its dynamic mask!
    Annotation cleanArrow;
    cleanArrow.kind = AnnotationKind::Arrow;
    cleanArrow.color = {255, 40, 40, 255};
    cleanArrow.strokeWidth = 8.0f;
    cleanArrow.start = {60.0f, 60.0f};
    cleanArrow.end = {160.0f, 60.0f};
    MaskStroke midBite;
    midBite.radius = 12.0f;
    midBite.points = {{110.0f, 60.0f}};
    cleanArrow.maskStrokes.push_back(midBite);

    Annotation reshaped = cleanArrow;
    reshaped.reshapeFrom(cleanArrow, HandleKind::End, {60.0f, 260.0f}, false);
    CHECK(std::abs(reshaped.maskStrokes[0].radius - 24.0f) < 1e-3f);
    CHECK(std::abs(reshaped.maskStrokes[0].points[0].x - 60.0f) < 1e-2f);
    CHECK(std::abs(reshaped.maskStrokes[0].points[0].y - 160.0f) < 1e-2f);

    reshaped.strokeWidth = 18.0f;
    FrameDocument renderDoc(makeFrame(160, 300, 10, 20, 30));
    renderDoc.addAnnotation(reshaped);
    D2DContext d2d;
    CHECK(d2d.initialize());
    Exporter exp(d2d);
    const FrameBuffer out = exp.renderFrame(renderDoc);
    CHECK(out.isValid());
    CHECK(((out.sampleArgb(60, 95) >> 16) & 0xFF) > 180);
    CHECK(((out.sampleArgb(60, 160) >> 16) & 0xFF) < 35);
    CHECK(((out.sampleArgb(60, 235) >> 16) & 0xFF) > 180);

    // Rect corner resize remaps attached maskStrokes proportionally
    Annotation rectAnn;
    rectAnn.kind = AnnotationKind::Rect;
    rectAnn.filled = true;
    rectAnn.start = {10.0f, 10.0f};
    rectAnn.end = {110.0f, 110.0f};
    MaskStroke rectMask;
    rectMask.radius = 10.0f;
    rectMask.points = {{60.0f, 60.0f}};
    rectAnn.maskStrokes.push_back(rectMask);
    Annotation resizedRect = rectAnn;
    resizedRect.reshapeFrom(rectAnn, HandleKind::BottomRight, {210.0f, 210.0f}, false);
    CHECK(std::abs(resizedRect.maskStrokes[0].points[0].x - 110.0f) < 1e-2f);
    CHECK(std::abs(resizedRect.maskStrokes[0].points[0].y - 110.0f) < 1e-2f);
    CHECK(std::abs(resizedRect.maskStrokes[0].radius - 20.0f) < 1e-2f);
}

void testInteractiveEraserControllerAndMultiMask() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    CanvasRenderer renderer(d2d);

    CaptureDocument doc;
    doc.loadFrames({makeFrame(320, 220, 15, 20, 30)});
    CanvasToolController tools;
    ToolEventOutcome out;

    tools.setActiveTool(doc, ToolKind::Arrow, out);
    tools.setStrokeWidth(doc, 10.0f);
    tools.onPointerDown(doc, {30.0f, 120.0f}, 1.0f);
    tools.onPointerMove(doc, {290.0f, 120.0f}, false);
    tools.onPointerUp(doc, 1);

    tools.setActiveTool(doc, ToolKind::EraseAnnotation, out);
    tools.onPointerDown(doc, {110.0f, 80.0f}, 1.0f);
    tools.onPointerMove(doc, {110.0f, 120.0f}, false);
    tools.onPointerMove(doc, {110.0f, 150.0f}, false);

    // Live preview DURING drag must immediately carve the mask (no stale draft Arrow ghost!)
    CHECK(tools.activeDraft() == nullptr);
    const FrameBuffer midDragImg = renderWithDraft(d2d, renderer, doc.activeFrame(), tools.activeDraft());
    CHECK(((midDragImg.sampleArgb(110, 120) >> 16) & 0xFF) < 35);

    // Off-arrow drag pass must never lose maskStrokes
    tools.onPointerMove(doc, {110.0f, 185.0f}, false);
    tools.onPointerUp(doc, 2);
    CHECK(doc.activeFrame().annotations()[0].maskStrokes.size() == 1);

    // Drag #2 + Drag #3 click-dot accumulate cleanly with Drag #1
    tools.onPointerDown(doc, {200.0f, 70.0f}, 1.0f);
    tools.onPointerMove(doc, {200.0f, 120.0f}, false);
    tools.onPointerMove(doc, {200.0f, 185.0f}, false);
    tools.onPointerUp(doc, 3);

    tools.onPointerDown(doc, {245.0f, 120.0f}, 1.0f);
    tools.onPointerUp(doc, 4);

    CHECK(doc.activeFrame().annotations()[0].maskStrokes.size() == 3);
    const FrameBuffer afterDrag3 = renderWithDraft(d2d, renderer, doc.activeFrame(), tools.activeDraft());
    CHECK(((afterDrag3.sampleArgb(110, 120) >> 16) & 0xFF) < 35);
    CHECK(((afterDrag3.sampleArgb(155, 120) >> 16) & 0xFF) > 180);
    CHECK(((afterDrag3.sampleArgb(200, 120) >> 16) & 0xFF) < 35);
    CHECK(((afterDrag3.sampleArgb(245, 120) >> 16) & 0xFF) < 35);

    // Pen non-destructive masking + off-stroke drift preserves exact original spline points
    tools.setActiveTool(doc, ToolKind::Pen, out);
    tools.setStrokeWidth(doc, 6.0f);
    tools.onPointerDown(doc, {40.0f, 50.0f}, 1.0f);
    for (int x = 44; x <= 260; x += 4) tools.onPointerMove(doc, {static_cast<float>(x), 50.0f}, false);
    tools.onPointerUp(doc, 5);
    const size_t origPenPts = doc.activeFrame().annotations().back().points.size();

    tools.setActiveTool(doc, ToolKind::EraseAnnotation, out);
    tools.onPointerDown(doc, {150.0f, 20.0f}, 1.0f);
    tools.onPointerMove(doc, {150.0f, 50.0f}, false);
    tools.onPointerMove(doc, {150.0f, 80.0f}, false);
    tools.onPointerMove(doc, {150.0f, 100.0f}, false);
    tools.onPointerUp(doc, 6);

    int penCount = 0;
    size_t penMasks1 = 0;
    for (const auto& a : doc.activeFrame().annotations()) {
        if (a.kind == AnnotationKind::Pen) {
            ++penCount;
            CHECK(a.points.size() == origPenPts);
            penMasks1 = a.maskStrokes.size();
        }
    }
    CHECK(penCount == 1);
    CHECK(penMasks1 == 1);
    const FrameBuffer afterPen = renderWithDraft(d2d, renderer, doc.activeFrame(), tools.activeDraft());
    CHECK(((afterPen.sampleArgb(80, 50) >> 16) & 0xFF) > 180);
    CHECK(((afterPen.sampleArgb(150, 50) >> 16) & 0xFF) < 35);
    CHECK(((afterPen.sampleArgb(220, 50) >> 16) & 0xFF) > 180);

    // Fast single-jump swipe adds a 2nd accumulated mask stroke on Pen without affecting Arrow masks
    tools.onPointerDown(doc, {85.0f, 25.0f}, 1.0f);
    tools.onPointerMove(doc, {85.0f, 75.0f}, false);
    tools.onPointerUp(doc, 7);
    int penCount2 = 0;
    size_t penMasks2 = 0;
    for (const auto& a : doc.activeFrame().annotations()) {
        if (a.kind == AnnotationKind::Pen) {
            ++penCount2;
            CHECK(a.points.size() == origPenPts);
            penMasks2 = a.maskStrokes.size();
        }
    }
    CHECK(penCount2 == 1);
    CHECK(penMasks2 == 2);
    CHECK(doc.activeFrame().annotations()[0].maskStrokes.size() == 3);
    const FrameBuffer afterPen2 = renderWithDraft(d2d, renderer, doc.activeFrame(), tools.activeDraft());
    CHECK(((afterPen2.sampleArgb(55, 50) >> 16) & 0xFF) > 180);
    CHECK(((afterPen2.sampleArgb(85, 50) >> 16) & 0xFF) < 35);
    CHECK(((afterPen2.sampleArgb(118, 50) >> 16) & 0xFF) > 180);
    CHECK(((afterPen2.sampleArgb(150, 50) >> 16) & 0xFF) < 35);
    CHECK(((afterPen2.sampleArgb(220, 50) >> 16) & 0xFF) > 180);

    // 180-deg back-and-forth hairpin scrub + separate click-dot on Arrow both render cleanly
    CaptureDocument doc2;
    doc2.loadFrames({makeFrame(320, 220, 15, 20, 30)});
    CanvasToolController t2;
    t2.setActiveTool(doc2, ToolKind::Arrow, out);
    t2.setStrokeWidth(doc2, 12.0f);
    t2.onPointerDown(doc2, {30.0f, 110.0f}, 1.0f);
    t2.onPointerMove(doc2, {290.0f, 110.0f}, false);
    t2.onPointerUp(doc2, 10);

    t2.setActiveTool(doc2, ToolKind::EraseAnnotation, out);
    t2.onPointerDown(doc2, {100.0f, 110.0f}, 1.0f);
    t2.onPointerMove(doc2, {115.0f, 110.0f}, false);
    t2.onPointerMove(doc2, {105.0f, 110.0f}, false);
    t2.onPointerUp(doc2, 11);

    t2.onPointerDown(doc2, {210.0f, 110.0f}, 1.0f);
    t2.onPointerUp(doc2, 12);

    const FrameBuffer img2 = renderWithDraft(d2d, renderer, doc2.activeFrame(), t2.activeDraft());
    CHECK(doc2.activeFrame().annotations()[0].maskStrokes.size() == 2);
    CHECK(((img2.sampleArgb(105, 110) >> 16) & 0xFF) < 35);
    CHECK(((img2.sampleArgb(160, 110) >> 16) & 0xFF) > 180);
    CHECK(((img2.sampleArgb(210, 110) >> 16) & 0xFF) < 35);

    // 6. Freehand Pen quadratic Bezier smoothing MUST be preserved after partial erasing!
    // Raw 3-point V-shape {(20,160), (150,20), (280,160)} has exact midpoint Bezier crest at (164, 67),
    // NOT a sharp jagged triangle peaking at (150, 20)!
    FrameDocument curveDoc(makeFrame(320, 200, 15, 20, 30));
    Annotation curvedPen;
    curvedPen.kind = AnnotationKind::Pen;
    curvedPen.color = {255, 59, 48, 255};
    curvedPen.strokeWidth = 8.0f;
    curvedPen.points = {{20.0f, 160.0f}, {150.0f, 20.0f}, {280.0f, 160.0f}};
    curveDoc.addAnnotation(curvedPen);

    const FrameBuffer beforeCurve = renderWithDraft(d2d, renderer, curveDoc, nullptr);
    CHECK(((beforeCurve.sampleArgb(150, 25) >> 16) & 0xFF) < 35);  // Sharp triangle vertex is empty
    CHECK(((beforeCurve.sampleArgb(164, 67) >> 16) & 0xFF) > 180); // Exact smooth Bezier crest is red!

    // Erase a small bite right on the smooth Bezier crest (164, 67) AND verify untouched spline points
    CHECK(curveDoc.eraseDrawingPortionsAt({25.0f, 155.0f}, 12.0f));
    CHECK(curveDoc.annotations().size() == 1);
    CHECK(curveDoc.annotations()[0].points.size() == 3);
    CHECK(curveDoc.annotations()[0].maskStrokes.size() == 1);
    const FrameBuffer afterCurve = renderWithDraft(d2d, renderer, curveDoc, nullptr);
    CHECK(((afterCurve.sampleArgb(25, 155) >> 16) & 0xFF) < 35);   // Left tail erased cleanly
    CHECK(((afterCurve.sampleArgb(150, 25) >> 16) & 0xFF) < 35);   // STILL NOT flattened into spiky triangle!
    CHECK(((afterCurve.sampleArgb(164, 67) >> 16) & 0xFF) > 180);  // Exact smooth Bezier crest 100% preserved!
    // Verify untouched right side (x >= 70) stayed 100.0% pixel-identical (0.00px distortion!)
    int diffPixels = 0;
    for (int y = 0; y < 200; ++y) {
        for (int x = 70; x < 320; ++x) {
            const int r0 = (beforeCurve.sampleArgb(x, y) >> 16) & 0xFF;
            const int r1 = (afterCurve.sampleArgb(x, y) >> 16) & 0xFF;
            if (std::abs(r0 - r1) > 2) ++diffPixels;
        }
    }
    CHECK(diffPixels == 0);

    // Also verify erasing directly on the curved Bezier crest hits & masks cleanly
    CHECK(curveDoc.eraseDrawingPortionsAt({164.0f, 67.0f}, 12.0f));
    CHECK(curveDoc.annotations()[0].maskStrokes.size() == 2);
    const FrameBuffer afterCrestBite = renderWithDraft(d2d, renderer, curveDoc, nullptr);
    CHECK(((afterCrestBite.sampleArgb(164, 67) >> 16) & 0xFF) < 35);
    CHECK(((afterCrestBite.sampleArgb(240, 120) >> 16) & 0xFF) > 180);
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("Selective circular partial eraser & dynamic arrow mask", testSelectivePartialEraserAndDynamicArrowMask);
        fastsnip_test::registerTest("Interactive eraser live preview & multi-mask accumulation", testInteractiveEraserControllerAndMultiMask);
    }
} gReg;

} // namespace
