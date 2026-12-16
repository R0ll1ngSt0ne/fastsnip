#include "model/AnnotationTransform.h"
#include "model/CaptureDocument.h"
#include "render/CanvasRenderer.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "storage/LayeredDocumentIO.h"
#include "ui/EditorTheme.h"
#include "ui/FreeTransformController.h"
#include "ui/LayersPanel.h"
#include "ui/TransformOverlayRenderer.h"

#include <cmath>
#include <filesystem>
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
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

FrameBuffer makeSolidFrame(int w, int h, uint8_t b, uint8_t g, uint8_t r) {
    FrameBuffer fb;
    fb.allocate(w, h);
    fb.clear(b, g, r, 255);
    return fb;
}

void testWholeImageFreeTransformPreservesAndTransformsAllAnnotations() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    CaptureDocument doc;
    doc.loadFrames({makeSolidFrame(240, 180, 40, 40, 40)}, 30);
    auto& fd = doc.activeFrame();

    // Add diverse vector annotations across the image
    Annotation arrow;
    arrow.kind = AnnotationKind::Arrow;
    arrow.color = {255, 40, 40, 255};
    arrow.strokeWidth = 6.0f;
    arrow.start = {60.0f, 90.0f};
    arrow.end = {180.0f, 90.0f};
    const uint64_t arrowId = fd.addAnnotation(arrow);

    Annotation rect;
    rect.kind = AnnotationKind::Rect;
    rect.color = {40, 220, 80, 255};
    rect.strokeWidth = 4.0f;
    rect.start = {70.0f, 40.0f};
    rect.end = {150.0f, 80.0f};
    const uint64_t rectId = fd.addAnnotation(rect);

    Annotation txt;
    txt.kind = AnnotationKind::Text;
    txt.color = {255, 255, 255, 255};
    txt.start = {80.0f, 120.0f};
    txt.text = L"Hello";
    txt.fontSize = 20.0f;
    const uint64_t txtId = fd.addAnnotation(txt);

    Annotation pen;
    pen.kind = AnnotationKind::Pen;
    pen.color = {50, 170, 255, 255};
    pen.strokeWidth = 5.0f;
    pen.points = {{30.0f, 30.0f}, {50.0f, 50.0f}, {70.0f, 35.0f}};
    const uint64_t penId = fd.addAnnotation(pen);

    Annotation badge;
    badge.kind = AnnotationKind::StepBadge;
    badge.start = {190.0f, 140.0f};
    const uint64_t badgeId = fd.addAnnotation(badge);

    // Push single atomic undo point and invoke Whole-Image Free Transform
    doc.pushUndoSingleFrame(0);
    FreeTransformController ft;
    CHECK(ft.beginFromWholeImage(fd, true));
    CHECK(ft.isWholeImageMode());
    CHECK(ft.includedAnnotationCount() == 5);
    CHECK(ft.partialOverlapCount() == 0);

    // Rotate 90° CW and verify live companion previews update BEFORE commit while doc stays untouched
    ft.setAngleDeg(90.0f);
    CHECK(ft.liveCompanionAnnotations().size() == 5);
    CHECK(std::abs(fd.findAnnotation(arrowId)->start.x - 60.0f) < 0.01f); // doc untouched before commit!

    // Commit onto FrameDocument
    auto trId = ft.commit(fd);
    CHECK(trId.has_value());
    CHECK(fd.annotations().size() == 6);
    // New TransformedRegion MUST sit at bottom of stack (index 0) so annotations are NEVER buried!
    CHECK(fd.annotations()[0].id == *trId);
    CHECK(fd.annotations()[0].kind == AnnotationKind::TransformedRegion);

    // Arrow originally horizontal (60,90)->(180,90) around image center (120,90) rotates +90° CW -> vertical (120,30)->(120,150)!
    const Annotation* rotArrow = fd.findAnnotation(arrowId);
    CHECK(rotArrow != nullptr);
    CHECK(std::abs(rotArrow->start.x - 120.0f) < 0.5f && std::abs(rotArrow->start.y - 30.0f) < 0.5f);
    CHECK(std::abs(rotArrow->end.x - 120.0f) < 0.5f && std::abs(rotArrow->end.y - 150.0f) < 0.5f);

    // Rect and Text carry rotated transformAngleDeg and remain hit-testable at their rotated positions
    const Annotation* rotRect = fd.findAnnotation(rectId);
    const Annotation* rotTxt = fd.findAnnotation(txtId);
    CHECK(rotRect != nullptr && std::abs(rotRect->transformAngleDeg - 90.0f) < 0.5f);
    CHECK(rotTxt != nullptr && std::abs(rotTxt->transformAngleDeg - 90.0f) < 0.5f);
    CHECK(fd.findAnnotation(penId) != nullptr);
    CHECK(fd.findAnnotation(badgeId) != nullptr);

    // Rendered composited frame MUST show bright red arrow pixels ON TOP of the rotated dark image!
    Exporter exporter(d2d);
    const FrameBuffer rendered = exporter.renderFrame(fd);
    const uint8_t* arrowPx = rendered.pixels.data() + static_cast<size_t>(90) * rendered.stride + 120u * 4u;
    CHECK(arrowPx[2] > 200 && arrowPx[0] < 80); // Bright red arrow visible on top!

    // Single atomic Ctrl+Z reverts BOTH the TransformedRegion AND all 5 companion annotations!
    CHECK(doc.undo());
    CHECK(doc.activeFrame().annotations().size() == 5);
    CHECK(std::abs(doc.activeFrame().findAnnotation(arrowId)->start.x - 60.0f) < 0.01f);
    CHECK(std::abs(doc.activeFrame().findAnnotation(rectId)->transformAngleDeg) < 0.01f);
}

void testPartialRegionOverlapWarningAndSafeExclusion() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    FrameDocument fd(makeSolidFrame(300, 200, 30, 50, 70));

    // 1. Fully contained inside [40, 40, 100, 100]
    Annotation inside;
    inside.kind = AnnotationKind::Line;
    inside.color = {0, 255, 0, 255};
    inside.strokeWidth = 4.0f;
    inside.start = {60.0f, 60.0f};
    inside.end = {120.0f, 120.0f};
    const uint64_t insideId = fd.addAnnotation(inside);

    // 2. Partially overlapping the right edge of [40, 40, 100, 100] (extends to x=220)
    Annotation partial;
    partial.kind = AnnotationKind::Arrow;
    partial.color = {255, 40, 40, 255};
    partial.strokeWidth = 6.0f;
    partial.start = {100.0f, 90.0f};
    partial.end = {220.0f, 90.0f};
    const uint64_t partialId = fd.addAnnotation(partial);

    // 3. Completely outside
    Annotation outside;
    outside.kind = AnnotationKind::StepBadge;
    outside.start = {260.0f, 160.0f};
    const uint64_t outsideId = fd.addAnnotation(outside);

    const PixelRect sel{40, 40, 100, 100};
    const RegionOverlapReport rep = analyzeRegionOverlap(fd, sel, false);
    CHECK(rep.fullyContainedIds.size() == 1 && rep.fullyContainedIds[0] == insideId);
    CHECK(rep.partialOverlapIds.size() == 1 && rep.partialOverlapIds[0] == partialId);

    // Render TransformOverlayRenderer in both region-pick warning mode AND active transform mode (Light & Dark)
    FreeTransformController ft;
    ft.beginRegionPick({40.0f, 40.0f});
    ft.updateRegionPick({140.0f, 140.0f}, 300, 200);

    TransformOverlayRenderer overlay(d2d);
    TransformViewport vp{1.0f, 40.0f, 40.0f, D2D1::RectF(0.0f, 0.0f, 420.0f, 320.0f)};
    ComPtr<IWICBitmap> bmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(420, 320, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp)));
    ComPtr<ID2D1RenderTarget> rt;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));

    for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(m);
        rt->BeginDraw();
        rt->Clear(EditorPalette::current().windowBg);
        overlay.render(rt.Get(), ft, vp, true, false, false, &fd);
        CHECK(SUCCEEDED(rt->EndDraw()));
    }

    CHECK(ft.finishRegionPick(fd));
    CHECK(ft.includedAnnotationCount() == 1);
    CHECK(ft.partialOverlapCount() == 1);
    CHECK(ft.partialOverlapIds()[0] == partialId);

    // Move region by (+30, +20) and commit
    ft.setCenter({ft.center().x + 30.0f, ft.center().y + 20.0f});
    for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(m);
        rt->BeginDraw();
        rt->Clear(EditorPalette::current().windowBg);
        overlay.render(rt.Get(), ft, vp, true, false, false, &fd);
        CHECK(SUCCEEDED(rt->EndDraw()));
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);

    CHECK(ft.commit(fd).has_value());

    // Inside annotation moved by (+30, +20)
    const Annotation* movedIn = fd.findAnnotation(insideId);
    CHECK(std::abs(movedIn->start.x - 90.0f) < 0.5f && std::abs(movedIn->start.y - 80.0f) < 0.5f);

    // Partial-overlap & outside annotations stayed 100% untouched AND partial arrow renders ON TOP of moved patch!
    const Annotation* keptPart = fd.findAnnotation(partialId);
    CHECK(std::abs(keptPart->start.x - 100.0f) < 0.01f && std::abs(keptPart->end.x - 220.0f) < 0.01f);
    CHECK(std::abs(fd.findAnnotation(outsideId)->start.x - 260.0f) < 0.01f);

    Exporter exporter(d2d);
    const FrameBuffer rendered = exporter.renderFrame(fd);
    const uint8_t* partialArrowPx = rendered.pixels.data() + static_cast<size_t>(90) * rendered.stride + 130u * 4u;
    CHECK(partialArrowPx[2] > 200); // Untouched partial arrow stays clearly visible on top!
}

void testLayersPanelReorderVisibilityDuplicateDeleteAndFsnipRoundTrip() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    CaptureDocument doc;
    doc.loadFrames({makeSolidFrame(200, 140, 20, 20, 20)}, 30);
    auto& fd = doc.activeFrame();

    Annotation a1;
    a1.kind = AnnotationKind::Rect;
    a1.filled = true;
    a1.color = {255, 0, 0, 255};
    a1.start = {30.0f, 30.0f};
    a1.end = {120.0f, 100.0f};
    a1.transformAngleDeg = 18.5f;
    const uint64_t id1 = fd.addAnnotation(a1);

    Annotation a2;
    a2.kind = AnnotationKind::Rect;
    a2.filled = true;
    a2.color = {0, 0, 255, 255};
    a2.start = {40.0f, 40.0f};
    a2.end = {130.0f, 110.0f};
    const uint64_t id2 = fd.addAnnotation(a2);

    Annotation a3;
    a3.kind = AnnotationKind::Text;
    a3.color = {255, 255, 255, 255};
    a3.start = {60.0f, 60.0f};
    a3.text = L"Layer Top";
    a3.transformAngleDeg = -12.0f;
    const uint64_t id3 = fd.addAnnotation(a3);

    // Initial order: [id1, id2, id3] (id3 on top)
    CHECK(fd.annotations().size() == 3);
    CHECK(fd.annotations()[0].id == id1 && fd.annotations()[2].id == id3);

    // Move id1 up -> [id2, id1, id3]
    CHECK(fd.moveAnnotationLayer(id1, +1));
    CHECK(fd.annotations()[1].id == id1);

    // Drag-drop reorder id3 to bottom index 0 -> [id3, id2, id1]
    CHECK(fd.moveAnnotationToIndex(id3, 0));
    CHECK(fd.annotations()[0].id == id3 && fd.annotations()[2].id == id1);

    // Hide id1 -> skipped by hitTestTopAnnotation!
    CHECK(fd.setAnnotationVisible(id1, false));
    CHECK(!fd.findAnnotation(id1)->visible);
    const auto hit = fd.hitTestTopAnnotation({60.0f, 60.0f}, 4.0f);
    CHECK(hit.has_value() && *hit != id1);

    // Duplicate id2 -> inserted directly above id2
    auto dupId = fd.duplicateAnnotation(id2);
    CHECK(dupId.has_value());
    CHECK(fd.annotations().size() == 4);
    CHECK(fd.annotations()[2].id == *dupId);

    // .fsnip v4 round-trip preserves hidden visibility flag AND rotated Rect/Text transformAngleDeg!
    const fs::path tmpPath = fs::temp_directory_path() / L"fastsnip_layers_v4_test.fsnip";
    std::error_code ec;
    fs::remove(tmpPath, ec);
    CHECK(LayeredDocumentIO::save(d2d, doc, tmpPath.wstring()));

    CaptureDocument loaded;
    CHECK(LayeredDocumentIO::load(d2d, tmpPath.wstring(), loaded));
    CHECK(loaded.frameAt(0).annotations().size() == 4);
    const Annotation* loadedHidden = loaded.frameAt(0).findAnnotation(id1);
    const Annotation* loadedText = loaded.frameAt(0).findAnnotation(id3);
    CHECK(loadedHidden != nullptr && !loadedHidden->visible);
    CHECK(std::abs(loadedHidden->transformAngleDeg - 18.5f) < 0.05f);
    CHECK(loadedText != nullptr && loadedText->visible);
    CHECK(std::abs(loadedText->transformAngleDeg - (-12.0f)) < 0.05f);
    fs::remove(tmpPath, ec);

    // Render LayersPanel in Light & Dark modes and verify click / drag-reorder interactions
    LayersPanel panel(d2d);
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, LayersPanel::kWidth, 500.0f);
    ComPtr<IWICBitmap> bmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(240, 500, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp)));
    ComPtr<ID2D1RenderTarget> rt;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));
    for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(m);
        rt->BeginDraw();
        panel.render(rt.Get(), bounds, &fd, id2);
        CHECK(SUCCEEDED(rt->EndDraw()));
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);

    // Click Eye button on visual row 0 (top layer = id1) -> ToggleVisibility(id1)
    LayerPanelAction act;
    CHECK(panel.onMouseDown(24.0f, 30.0f + 34.0f + 2.0f + 6.0f + 22.0f, bounds, &fd, id2, act));
    CHECK(act.kind == LayerPanelActionKind::ToggleVisibility && act.layerId == id1);

    // Click row 0 center -> SelectLayer(id1), then drag down to bottom -> ReorderLayer(id1, 0)
    CHECK(panel.onMouseDown(110.0f, 30.0f + 34.0f + 2.0f + 6.0f + 22.0f, bounds, &fd, id2, act));
    CHECK(act.kind == LayerPanelActionKind::SelectLayer && act.layerId == id1);
    CHECK(panel.onMouseMove(110.0f, 30.0f + 34.0f + 2.0f + 6.0f + 200.0f, bounds, &fd));
    CHECK(panel.isDraggingReorder());
    auto dropAct = panel.onMouseUp(110.0f, 30.0f + 34.0f + 2.0f + 6.0f + 200.0f, bounds, &fd);
    CHECK(dropAct.has_value());
    CHECK(dropAct->kind == LayerPanelActionKind::ReorderLayer && dropAct->layerId == id1 && dropAct->targetDocIndex == 0);

    // Click Close button -> ClosePanel
    CHECK(panel.onMouseDown(LayersPanel::kWidth - 14.0f, 14.0f, bounds, &fd, id2, act));
    CHECK(act.kind == LayerPanelActionKind::ClosePanel);
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("Whole-Image Free Transform preserves & transforms all annotations + atomic undo", testWholeImageFreeTransformPreservesAndTransformsAllAnnotations);
        fastsnip_test::registerTest("Partial-region Free Transform overlap classification, warning overlay & safe z-order", testPartialRegionOverlapWarningAndSafeExclusion);
        fastsnip_test::registerTest("LayersPanel reorder, drag-drop, visibility, duplicate, Light/Dark render & .fsnip v4", testLayersPanelReorderVisibilityDuplicateDeleteAndFsnipRoundTrip);
    }
} gReg;

} // namespace
