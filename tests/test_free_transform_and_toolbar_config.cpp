#include <windows.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include <wrl/client.h>

#include "model/CaptureDocument.h"
#include "model/ToolbarConfig.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "shellext/FsnipShellExtGuids.h"
#include "storage/LayeredDocumentIO.h"
#include "ui/EditorChromeRenderer.h"
#include "ui/EditorMenuBar.h"
#include "ui/EditorToolbar.h"
#include "ui/FreeTransformController.h"
#include "ui/ModifierFeedback.h"
#include "ui/ScaleSliderControl.h"
#include "ui/SettingsWindow.h"
#include "ui/ToolbarContextMenu.h"
#include "ui/TransformOverlayRenderer.h"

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

void testAllMenusSingleLineWithIcons() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    EditorMenuBar bar(d2d);
    MenuBarState ms;
    ms.hasDocument = true;
    ms.isMultiFrame = true;
    ms.canUndo = true;
    ms.canRedo = true;
    ms.hasRegionSelection = true;
    ms.hasAnnotationSelected = true;
    ms.hasImageTransform = true;
    ms.canPasteImage = true;
    ms.hasGallery = true;
    ms.galleryPosition = L"4 / 12";
    bar.layout(1160.0f, ms);
    CHECK(bar.topMenuCount() == 5);

    ComPtr<IWICBitmap> bmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(1160, 480, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp)));
    ComPtr<ID2D1RenderTarget> rt;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));

    // Open EVERY top-level menu (File, Edit, Image, View, Help) and verify zero wrapping, zero overlap, and 100% icons
    for (size_t i = 0; i < bar.topMenuCount(); ++i) {
        const auto r = bar.topMenuRect(i);
        bool consumed = false;
        bar.dismiss();
        bar.onMouseDown((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f, consumed);
        CHECK(consumed && bar.isDropdownOpen() && bar.openMenuIndex() == static_cast<int>(i));
        CHECK(bar.allOpenMenuItemsFitSingleLine());
        CHECK(bar.allOpenMenuItemsHaveIcons());
        if (i == 2) {
            CHECK(bar.hasDropdownAction(MenuActionKind::FreeTransform));
        }
        for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
            EditorPalette::setActiveThemeMode(m);
            rt->BeginDraw();
            rt->Clear(EditorPalette::current().windowBg);
            bar.renderBar(rt.Get(), ms);
            bar.renderOpenDropdown(rt.Get());
            CHECK(SUCCEEDED(rt->EndDraw()));
        }
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);
}

void testScaleSliderPresetMappingAndMagneticSnaps() {
    for (int preset : ScaleSliderControl::kPresetPercents) {
        const double t = ScaleSliderControl::percentToNorm(static_cast<double>(preset));
        const double back = ScaleSliderControl::normToPercent(t);
        CHECK(std::abs(back - static_cast<double>(preset)) < 0.01);
    }

    // Magnetic snap pulls points within ±6 px onto 100%, 150%, 200%
    const double t100 = ScaleSliderControl::percentToNorm(100.0);
    CHECK(ScaleSliderControl::snapPercentFromNorm(t100 + 4.0 / 400.0, 400.0f, false) == 100);
    CHECK(ScaleSliderControl::snapPercentFromNorm(t100 - 4.0 / 400.0, 400.0f, false) == 100);

    const double t150 = ScaleSliderControl::percentToNorm(150.0);
    CHECK(ScaleSliderControl::snapPercentFromNorm(t150 + 3.0 / 400.0, 400.0f, false) == 150);

    // Holding Alt (disableSnap = true) gives smooth continuous values between presets
    const int freeVal = ScaleSliderControl::snapPercentFromNorm(t100 + 6.0 / 400.0, 400.0f, true);
    CHECK(freeVal != 100 && freeVal > 100 && freeVal < 120);
}

void testToolbarConfigPersistenceAndLiveVisibility() {
    const fs::path ini = fs::temp_directory_path() / L"fastsnip_toolbar_cfg_test.ini";
    std::error_code ec;
    fs::remove(ini, ec);

    ToolbarConfig cfg = ToolbarConfig::defaults();
    cfg.showArrow = false;
    cfg.showCloneStamp = false;
    cfg.showResizeBtn = true;
    cfg.showRotateButtons = true;
    cfg.showFlipButtons = true;
    cfg.showPrintBtn = true;
    cfg.showImageInfoBtn = true;
    cfg.saveToIni(ini.wstring());

    const ToolbarConfig loaded = ToolbarConfig::loadFromIni(ini.wstring());
    CHECK(loaded == cfg);
    CHECK(!loaded.showArrow && !loaded.showCloneStamp);
    CHECK(loaded.showResizeBtn && loaded.showRotateButtons && loaded.showFlipButtons);
    CHECK(loaded.showPrintBtn && loaded.showImageInfoBtn);
    fs::remove(ini, ec);

    D2DContext d2d;
    CHECK(d2d.initialize());
    EditorToolbar tb(d2d);

    // Default config hides opt-in quick actions & keeps core tools visible
    ToolbarState sDef;
    sDef.config = ToolbarConfig::defaults();
    tb.layout(1280.0f, sDef);
    CHECK(tb.hasToolButton(ToolKind::Transform));
    CHECK(tb.hasToolButton(ToolKind::Arrow));
    CHECK(!tb.hasButtonAction(ToolbarActionKind::ResizeImage));
    CHECK(!tb.hasButtonAction(ToolbarActionKind::RotateCW));
    CHECK(!tb.hasButtonAction(ToolbarActionKind::Print));

    // Customized config reflects exact toggles live
    ToolbarState sCust;
    sCust.config = loaded;
    tb.layout(1280.0f, sCust);
    CHECK(!tb.hasToolButton(ToolKind::Arrow));
    CHECK(!tb.hasToolButton(ToolKind::CloneStamp));
    CHECK(tb.hasButtonAction(ToolbarActionKind::ResizeImage));
    CHECK(tb.hasButtonAction(ToolbarActionKind::RotateCW));
    CHECK(tb.hasButtonAction(ToolbarActionKind::RotateCCW));
    CHECK(tb.hasButtonAction(ToolbarActionKind::FlipHorizontal));
    CHECK(tb.hasButtonAction(ToolbarActionKind::Print));
    CHECK(tb.hasButtonAction(ToolbarActionKind::ImageInfo));

    // SettingsWindow renders the new Toolbar Icons category cleanly in both Light & Dark themes
    SettingsWindow sw(GetModuleHandleW(nullptr), d2d);
    AppConfig appCfg;
    appCfg.toolbar = loaded;
    sw.setStateForPreview(appCfg, false, false, L"2.0.0", L"", SettingsCategory::Toolbar, FolderUsageStats{});
    ComPtr<IWICBitmap> bmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(900, 700, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp)));
    ComPtr<ID2D1RenderTarget> rt;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));
    for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(m);
        rt->BeginDraw();
        sw.renderToTarget(rt.Get(), 900, 700);
        CHECK(SUCCEEDED(rt->EndDraw()));
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);
}

void testFreeTransformHandlesNumericBoxesAndFsnipV4() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    // Build a 120x100 image with a distinct red block at (20,20,40,30) on a blue background
    FrameBuffer img;
    img.allocate(120, 100);
    img.clear(200, 40, 20, 255); // blue BGRA
    for (int y = 20; y < 50; ++y) {
        uint8_t* row = img.pixels.data() + static_cast<size_t>(y) * img.stride;
        for (int x = 20; x < 60; ++x) {
            row[x * 4 + 0] = 10;
            row[x * 4 + 1] = 20;
            row[x * 4 + 2] = 240; // bright red
            row[x * 4 + 3] = 255;
        }
    }

    CaptureDocument doc;
    doc.loadFrames({img}, 30);

    FreeTransformController ft;
    CHECK(ft.beginFromRegion(doc.activeFrame(), PixelRect{20, 20, 40, 30}, true));
    CHECK(ft.isActive());
    CHECK(std::abs(ft.width() - 40.0f) < 0.01f);
    CHECK(std::abs(ft.height() - 30.0f) < 0.01f);
    CHECK(std::abs(ft.center().x - 40.0f) < 0.01f);
    CHECK(std::abs(ft.center().y - 35.0f) < 0.01f);

    TransformViewport vp;
    vp.zoom = 2.0f;
    vp.panX = 100.0f;
    vp.panY = 100.0f;
    vp.viewportRect = D2D1::RectF(0.0f, 0.0f, 900.0f, 700.0f);

    // 1. Hit-test & drag Top Rotation knob with Shift (15° snap!)
    const Vec2 rotScr = vp.canvasToScreen(ft.rotateKnobCanvas(vp.zoom));
    CHECK(ft.hitTestHandle(rotScr, vp) == TransformHandle::Rotate);
    CHECK(ft.onMouseDown(rotScr, vp, false));
    // Drag to the right of center (+90° from top)
    const Vec2 ctrScr = vp.canvasToScreen(ft.center());
    CHECK(ft.onMouseMove({ctrScr.x + 80.0f, ctrScr.y}, vp, true, false));
    CHECK(std::abs(ft.angleDeg() - 90.0f) < 0.5f);
    CHECK(ft.onMouseUp());

    // 2. Click the floating Angle editable numeric box & type exact "37.5" + Enter
    const auto boxes = ft.computeFieldBoxes(vp);
    CHECK(boxes[0].field == TransformField::Angle);
    const Vec2 angleBoxCenter{
        (boxes[0].rect.left + boxes[0].rect.right) * 0.5f,
        (boxes[0].rect.top + boxes[0].rect.bottom) * 0.5f,
    };
    CHECK(ft.hitTestFieldBox(angleBoxCenter, vp) == TransformField::Angle);
    CHECK(ft.onMouseDown(angleBoxCenter, vp, false));
    CHECK(ft.editingField() == TransformField::Angle);
    for (wchar_t ch : std::wstring(L"37.5")) {
        CHECK(ft.onChar(ch));
    }
    bool reqCommit = false, reqCancel = false;
    CHECK(ft.onKeyDown(VK_RETURN, false, false, reqCommit, reqCancel));
    CHECK(!reqCommit && !reqCancel);
    CHECK(std::abs(ft.angleDeg() - 37.5f) < 0.05f);

    // 3. Cycle via Tab into X, Y, W, H numeric boxes and set exact position/dimensions
    CHECK(ft.onKeyDown(VK_TAB, false, false, reqCommit, reqCancel)); // focus Angle
    CHECK(ft.editingField() == TransformField::Angle);
    CHECK(ft.onKeyDown(VK_TAB, false, false, reqCommit, reqCancel)); // -> PosX
    CHECK(ft.editingField() == TransformField::PosX);
    for (wchar_t ch : std::wstring(L"70")) CHECK(ft.onChar(ch));
    CHECK(ft.onKeyDown(VK_TAB, false, false, reqCommit, reqCancel)); // commits X=70 -> PosY
    CHECK(ft.editingField() == TransformField::PosY);
    for (wchar_t ch : std::wstring(L"50")) CHECK(ft.onChar(ch));
    CHECK(ft.onKeyDown(VK_TAB, false, false, reqCommit, reqCancel)); // commits Y=50 -> Width
    CHECK(ft.editingField() == TransformField::Width);
    for (wchar_t ch : std::wstring(L"48")) CHECK(ft.onChar(ch));
    CHECK(ft.onKeyDown(VK_RETURN, false, false, reqCommit, reqCancel)); // commits W=48
    CHECK(std::abs(ft.width() - 48.0f) < 0.1f);
    CHECK(std::abs(ft.center().x - (70.0f + 20.0f)) < 5.0f); // center reflects updated X & W

    // 4. Render TransformOverlayRenderer in both Light & Dark themes (including Shift aspect-link & Alt free-angle cues)
    TransformOverlayRenderer overlay(d2d);
    ComPtr<IWICBitmap> uiBmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(900, 700, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &uiBmp)));
    ComPtr<ID2D1RenderTarget> rt;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(uiBmp.Get(), props, &rt)));
    for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(m);
        for (bool sh : {false, true}) {
            rt->BeginDraw();
            rt->Clear(EditorPalette::current().windowBg);
            overlay.render(rt.Get(), ft, vp, true, sh, !sh);
            CHECK(SUCCEEDED(rt->EndDraw()));
        }
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);

    // 4b. Interactive W↔H Aspect Link icon sits cleanly between W and H boxes and toggles lockAspect on click
    const auto linkRect = ft.computeAspectLinkRect(vp);
    const auto fieldBoxesNow = ft.computeFieldBoxes(vp);
    CHECK(linkRect.left > fieldBoxesNow[3].rect.right);
    CHECK(linkRect.right < fieldBoxesNow[4].rect.left);
    const Vec2 linkCtr{(linkRect.left + linkRect.right) * 0.5f, (linkRect.top + linkRect.bottom) * 0.5f};
    CHECK(ft.hitTestAspectLink(linkCtr, vp));
    CHECK(!ft.isLockAspect());
    CHECK(ft.onMouseDown(linkCtr, vp, false));
    CHECK(ft.isLockAspect());
    CHECK(ft.onMouseDown(linkCtr, vp, false));
    CHECK(!ft.isLockAspect());

    // 5. Commit onto FrameDocument and verify non-destructive cutout + rendered rotated pixels
    auto annId = ft.commit(doc.activeFrame());
    CHECK(annId.has_value());
    CHECK(!ft.isActive());

    // Original base image pixel at (30,30) MUST remain untouched lossless red!
    const uint8_t* rawPx = doc.activeFrame().image().pixels.data() + static_cast<size_t>(30) * doc.activeFrame().image().stride + 30u * 4u;
    CHECK(rawPx[2] == 240 && rawPx[3] == 255);

    // Rendered composited output has transparent hole at cutout (30,30) and bright red at moved center!
    Exporter exporter(d2d);
    const FrameBuffer rendered = exporter.renderFrame(doc.activeFrame());
    const uint8_t* holePx = rendered.pixels.data() + static_cast<size_t>(30) * rendered.stride + 30u * 4u;
    CHECK(holePx[3] == 0);

    const Annotation* committed = doc.activeFrame().findAnnotation(*annId);
    CHECK(committed != nullptr);
    const int dstX = std::clamp(static_cast<int>(std::round(committed->transformCenter.x)), 0, rendered.width - 1);
    const int dstY = std::clamp(static_cast<int>(std::round(committed->transformCenter.y)), 0, rendered.height - 1);
    const uint8_t* movedPx = rendered.pixels.data() + static_cast<size_t>(dstY) * rendered.stride + static_cast<size_t>(dstX) * 4u;
    CHECK(movedPx[2] > 200 && movedPx[3] > 200);

    // 6. Dynamic circular eraser mask attaches non-destructively to TransformedRegion
    CHECK(doc.activeFrame().eraseDrawingPortionsAt(committed->transformCenter, 8.0f));
    CHECK(!doc.activeFrame().findAnnotation(*annId)->maskStrokes.empty());

    // 7. .fsnip v4 round-trip preserves TransformedRegion angle, geometry, cutout, mask & lossless sourcePatch
    const fs::path fsnipPath = fs::temp_directory_path() / L"fastsnip_v4_transform_test.fsnip";
    std::error_code ec;
    fs::remove(fsnipPath, ec);
    CHECK(LayeredDocumentIO::save(d2d, doc, fsnipPath.wstring()));

    CaptureDocument loaded;
    CHECK(LayeredDocumentIO::load(d2d, fsnipPath.wstring(), loaded));
    CHECK(loaded.frameCount() == 1);
    CHECK(loaded.frameAt(0).annotations().size() == 1);
    const Annotation& la = loaded.frameAt(0).annotations()[0];
    CHECK(la.kind == AnnotationKind::TransformedRegion);
    CHECK(std::abs(la.transformAngleDeg - 37.5f) < 0.05f);
    CHECK(la.sourcePatch.width == 40 && la.sourcePatch.height == 30);
    CHECK(la.eraseSourceCutout);
    CHECK(!la.maskStrokes.empty());

    // 8. Verify FastSnipShellExt.dll v4 thumbnail provider renders a valid HBITMAP
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const fs::path dllPath = fs::path(exePath).parent_path() / L"FastSnipShellExt.dll";
    if (fs::exists(dllPath, ec)) {
        HMODULE hMod = LoadLibraryW(dllPath.c_str());
        CHECK(hMod != nullptr);
        using DllGetClassObjectFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, LPVOID*);
        auto fn = reinterpret_cast<DllGetClassObjectFn>(GetProcAddress(hMod, "DllGetClassObject"));
        CHECK(fn != nullptr);
        {
            ComPtr<IClassFactory> cf;
            CHECK(SUCCEEDED(fn(shellext::kThumbnailProviderClsid, IID_PPV_ARGS(&cf))));
            ComPtr<IThumbnailProvider> tp;
            CHECK(SUCCEEDED(cf->CreateInstance(nullptr, IID_PPV_ARGS(&tp))));
            ComPtr<IInitializeWithStream> init;
            CHECK(SUCCEEDED(tp.As(&init)));
            ComPtr<IStream> strm;
            CHECK(SUCCEEDED(SHCreateStreamOnFileEx(fsnipPath.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &strm)));
            CHECK(SUCCEEDED(init->Initialize(strm.Get(), STGM_READ)));
            HBITMAP hbmp = nullptr;
            WTS_ALPHATYPE alpha = WTSAT_UNKNOWN;
            CHECK(SUCCEEDED(tp->GetThumbnail(256, &hbmp, &alpha)));
            CHECK(hbmp != nullptr);
            DeleteObject(hbmp);
        }
        FreeLibrary(hMod);
    }

    fs::remove(fsnipPath, ec);
}

void testEmptyDocumentToolbarDisablingAndContextMenu() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    EditorToolbar tb(d2d);
    tb.setTopOffset(EditorMenuBar::kHeight);

    // 1. When NO image is open in the Editor, all document-dependent buttons MUST be disabled
    //    and Row 2 hides color swatches / brush sliders while keeping Recents, Settings, Fullscreen, Paste enabled.
    ToolbarState emptySt;
    emptySt.hasDocument = false;
    emptySt.canPasteImage = true;
    emptySt.canUndo = false;
    emptySt.canRedo = false;
    emptySt.config = ToolbarConfig::allEditingVisible();
    tb.layout(1280.0f, emptySt);

    CHECK(!tb.isToolButtonEnabled(ToolKind::Select));
    CHECK(!tb.isToolButtonEnabled(ToolKind::Arrow));
    CHECK(!tb.isToolButtonEnabled(ToolKind::Pen));
    CHECK(!tb.isToolButtonEnabled(ToolKind::Transform));
    CHECK(!tb.isToolButtonEnabled(ToolKind::Crop));
    CHECK(!tb.isToolButtonEnabled(ToolKind::Tear));
    CHECK(!tb.isButtonEnabled(ToolbarActionKind::ResizeImage));
    CHECK(!tb.isButtonEnabled(ToolbarActionKind::RotateCW));
    CHECK(!tb.isButtonEnabled(ToolbarActionKind::FlipHorizontal));
    CHECK(!tb.isButtonEnabled(ToolbarActionKind::Print));
    CHECK(!tb.isButtonEnabled(ToolbarActionKind::ImageInfo));
    CHECK(!tb.isButtonEnabled(ToolbarActionKind::Copy));
    CHECK(!tb.isButtonEnabled(ToolbarActionKind::Save));
    CHECK(!tb.isButtonEnabled(ToolbarActionKind::ZoomIn));
    CHECK(!tb.isButtonEnabled(ToolbarActionKind::ZoomOut));
    CHECK(!tb.isButtonEnabled(ToolbarActionKind::ZoomFit));
    CHECK(!tb.isButtonEnabled(ToolbarActionKind::TogglePixelGrid));
    CHECK(!tb.hasColorSwatches());
    CHECK(!tb.hasSizeSlider());

    // Document-independent controls MUST stay enabled even with no image loaded
    CHECK(tb.isButtonEnabled(ToolbarActionKind::ToggleRecents));
    CHECK(tb.isButtonEnabled(ToolbarActionKind::OpenSettings));
    CHECK(tb.isButtonEnabled(ToolbarActionKind::ToggleFullscreen));
    CHECK(tb.isButtonEnabled(ToolbarActionKind::PasteImage));

    // 2. Right-clicking Row 1 hit-tests exact ToolbarSlot and opens themed ToolbarContextMenu
    const float row1MidY = EditorMenuBar::kHeight + EditorToolbar::kPrimaryH * 0.5f;
    // Recents is at x=[10..42], Select at [50..82], Arrow at [84..116]
    const auto recSlot = tb.hitTestPrimarySlot(24.0f, row1MidY);
    const auto arrowSlot = tb.hitTestPrimarySlot(96.0f, row1MidY);
    CHECK(recSlot.has_value() && *recSlot == ToolbarSlot::Recents);
    CHECK(arrowSlot.has_value() && *arrowSlot == ToolbarSlot::Arrow);
    CHECK(!tb.hitTestPrimarySlot(96.0f, EditorMenuBar::kHeight + EditorToolbar::kPrimaryH + 16.0f).has_value());

    ToolbarContextMenu menu(d2d);
    ToolbarConfig cfg = ToolbarConfig::defaults();
    menu.openAt(96.0f, row1MidY, 1280.0f, 760.0f, *arrowSlot, cfg);
    CHECK(menu.isOpen());
    CHECK(menu.allItemsFitSingleLine());
    CHECK(menu.hasAction(ToolbarMenuActionKind::HideSlot, ToolbarSlot::Arrow));
    CHECK(menu.hasAction(ToolbarMenuActionKind::ToggleSlot, ToolbarSlot::ResizeBtn));
    CHECK(menu.hasAction(ToolbarMenuActionKind::ToggleSlot, ToolbarSlot::RotateButtons));
    CHECK(menu.hasAction(ToolbarMenuActionKind::ShowAllEditingIcons));
    CHECK(menu.hasAction(ToolbarMenuActionKind::RestoreDefaults));
    CHECK(menu.hasAction(ToolbarMenuActionKind::OpenCustomizeSettings));

    // Render in Light & Dark modes on a WIC target
    ComPtr<IWICBitmap> bmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(1280, 760, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp)));
    ComPtr<ID2D1RenderTarget> rt;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));
    for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(m);
        rt->BeginDraw();
        rt->Clear(EditorPalette::current().windowBg);
        tb.render(rt.Get(), emptySt);
        menu.render(rt.Get());
        CHECK(SUCCEEDED(rt->EndDraw()));
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);

    // Clicking "Hide Arrow" returns HideSlot(Arrow) and dismisses the menu
    auto hideRect = menu.rectForAction(ToolbarMenuActionKind::HideSlot, ToolbarSlot::Arrow);
    CHECK(hideRect.has_value());
    bool consumed = false;
    auto act = menu.onMouseDown((hideRect->left + hideRect->right) * 0.5f, (hideRect->top + hideRect->bottom) * 0.5f, consumed);
    CHECK(consumed && act.has_value());
    CHECK(act->kind == ToolbarMenuActionKind::HideSlot && act->slot == ToolbarSlot::Arrow);
    CHECK(!menu.isOpen());
}

void testPerToolIndependentSizes() {
    FrameBuffer fb;
    fb.allocate(120, 120);
    fb.clear(20, 40, 60, 255);
    CaptureDocument doc;
    doc.loadFrames({fb}, 30);

    CanvasToolController tools;
    ToolEventOutcome out;

    // 1. Set Clone Stamp to 32 -> MUST NOT affect Pen, Arrow, or Eraser!
    tools.setActiveTool(doc, ToolKind::Pen, out);
    const float penDefault = tools.strokeWidth();
    tools.setStrokeWidth(doc, 3.0f);
    CHECK(std::abs(tools.strokeWidth() - 3.0f) < 0.01f);

    tools.setActiveTool(doc, ToolKind::CloneStamp, out);
    tools.setStrokeWidth(doc, 32.0f);
    CHECK(std::abs(tools.strokeWidth() - 32.0f) < 0.01f);

    tools.setActiveTool(doc, ToolKind::EraseAnnotation, out);
    tools.setStrokeWidth(doc, 14.0f);
    CHECK(std::abs(tools.strokeWidth() - 14.0f) < 0.01f);
    // Cycling eraser modes preserves the Eraser tool's own size!
    tools.cycleEraserMode();
    CHECK(std::abs(tools.strokeWidth() - 14.0f) < 0.01f);

    // Switching back to Pen & CloneStamp restores each tool's independent size!
    tools.setActiveTool(doc, ToolKind::Pen, out);
    CHECK(std::abs(tools.strokeWidth() - 3.0f) < 0.01f);
    CHECK(std::abs(penDefault - 4.0f) < 0.01f);

    tools.setActiveTool(doc, ToolKind::CloneStamp, out);
    CHECK(std::abs(tools.strokeWidth() - 32.0f) < 0.01f);

    // 2. Selecting & resizing an existing annotation in Select mode MUST NOT pollute any drawing tool's size!
    Annotation arrow;
    arrow.kind = AnnotationKind::Arrow;
    arrow.start = {20.0f, 20.0f};
    arrow.end = {90.0f, 20.0f};
    arrow.strokeWidth = 18.0f;
    const uint64_t aid = doc.activeFrame().addAnnotation(arrow);

    tools.setActiveTool(doc, ToolKind::Select, out);
    tools.onPointerDown(doc, {55.0f, 20.0f}, 1.0f);
    CHECK(tools.selectedAnnotationId() == aid);
    CHECK(std::abs(tools.strokeWidth() - 18.0f) < 0.01f);
    tools.setStrokeWidth(doc, 24.0f);
    CHECK(std::abs(doc.activeFrame().findAnnotation(aid)->strokeWidth - 24.0f) < 0.01f);

    // Pen (3.0), Arrow (4.0), CloneStamp (32.0), and Eraser (14.0) remain completely untouched!
    CHECK(std::abs(tools.strokeWidthForTool(ToolKind::Pen) - 3.0f) < 0.01f);
    CHECK(std::abs(tools.strokeWidthForTool(ToolKind::Arrow) - 4.0f) < 0.01f);
    CHECK(std::abs(tools.strokeWidthForTool(ToolKind::CloneStamp) - 32.0f) < 0.01f);
    CHECK(std::abs(tools.strokeWidthForTool(ToolKind::EraseAnnotation) - 14.0f) < 0.01f);
}

void testModifierFeedbackAcrossAllTools() {
    // 1. Free Transform scaling + Shift -> ASPECT LINKED (W ↔ H)
    {
        EditorModifierContext ctx;
        ctx.hasDocument = true;
        ctx.freeTransformActive = true;
        ctx.freeTransformHandle = TransformHandle::ScaleBR;
        ctx.shiftHeld = true;
        const auto b = resolveEditorModifierBadges(ctx);
        CHECK(b.size() == 1 && b[0].keyLabel == L"SHIFT" && b[0].effectText.find(L"ASPECT LINKED") != std::wstring::npos);
    }
    // 2. Free Transform rotating + Shift -> 15° ANGLE SNAP; + Alt -> FREE ANGLE
    {
        EditorModifierContext ctx;
        ctx.hasDocument = true;
        ctx.freeTransformActive = true;
        ctx.freeTransformHandle = TransformHandle::Rotate;
        ctx.shiftHeld = true;
        auto b = resolveEditorModifierBadges(ctx);
        CHECK(b.size() == 1 && b[0].effectText.find(L"15°") != std::wstring::npos);

        ctx.shiftHeld = false;
        ctx.altHeld = true;
        b = resolveEditorModifierBadges(ctx);
        CHECK(b.size() == 1 && b[0].keyLabel == L"ALT" && b[0].tone == ModifierTone::Emerald);
    }
    // 3. Free Transform move + Shift -> AXIS LOCK
    {
        EditorModifierContext ctx;
        ctx.hasDocument = true;
        ctx.freeTransformActive = true;
        ctx.freeTransformHandle = TransformHandle::Move;
        ctx.shiftHeld = true;
        const auto b = resolveEditorModifierBadges(ctx);
        CHECK(b.size() == 1 && b[0].effectText.find(L"AXIS LOCK") != std::wstring::npos);
    }
    // 4. Clone Stamp + Alt -> CLICK TO PICK SOURCE
    {
        EditorModifierContext ctx;
        ctx.hasDocument = true;
        ctx.activeTool = ToolKind::CloneStamp;
        ctx.altHeld = true;
        const auto b = resolveEditorModifierBadges(ctx);
        CHECK(b.size() == 1 && b[0].keyLabel == L"ALT" && b[0].effectText.find(L"PICK SOURCE") != std::wstring::npos);
    }
    // 5. Arrow + Shift -> 45° ANGLE SNAP; Rect + Shift -> 1:1 SQUARE / CIRCLE
    {
        EditorModifierContext ctx;
        ctx.hasDocument = true;
        ctx.activeTool = ToolKind::Arrow;
        ctx.shiftHeld = true;
        auto b = resolveEditorModifierBadges(ctx);
        CHECK(b.size() == 1 && b[0].effectText.find(L"45°") != std::wstring::npos);

        ctx.activeTool = ToolKind::Rect;
        b = resolveEditorModifierBadges(ctx);
        CHECK(b.size() == 1 && b[0].effectText.find(L"1:1") != std::wstring::npos);
    }
    // 6. Pen + Ctrl -> WHEEL / RIGHT-DRAG RESIZE; Space -> PAN CANVAS
    {
        EditorModifierContext ctx;
        ctx.hasDocument = true;
        ctx.activeTool = ToolKind::Pen;
        ctx.hasAdjustableControlSize = true;
        ctx.ctrlHeld = true;
        auto b = resolveEditorModifierBadges(ctx);
        CHECK(b.size() == 1 && b[0].keyLabel == L"CTRL");

        ctx.spaceHeld = true;
        b = resolveEditorModifierBadges(ctx);
        CHECK(b.size() == 1 && b[0].keyLabel == L"SPACE");
    }

    // 7. Render EditorChromeRenderer status bar & cursor overlays with live modifier pills in Light & Dark modes
    D2DContext d2d;
    CHECK(d2d.initialize());
    EditorChromeRenderer chrome(d2d);
    FrameBuffer fb;
    fb.allocate(64, 64);
    fb.clear(30, 60, 120, 255);
    CaptureDocument doc;
    doc.loadFrames({fb}, 30);
    CanvasToolController tools;
    ToolEventOutcome out;
    tools.setActiveTool(doc, ToolKind::CloneStamp, out);

    EditorChromeState st;
    st.clientW = 1100;
    st.clientH = 680;
    st.cursorInCanvas = true;
    st.cursorScreenX = 300.0f;
    st.cursorScreenY = 240.0f;
    st.altHeld = true;
    st.activeModifiers = {{L"ALT", L"CLICK TO PICK SOURCE", ModifierTone::Amber}, {L"CTRL", L"WHEEL / RIGHT-DRAG RESIZE", ModifierTone::Accent}};

    ComPtr<IWICBitmap> bmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(1100, 680, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp)));
    ComPtr<ID2D1RenderTarget> rt;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));
    for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(m);
        rt->BeginDraw();
        rt->Clear(EditorPalette::current().windowBg);
        chrome.renderBrushCursorOverlay(rt.Get(), tools, st);
        chrome.renderStatusBar(rt.Get(), doc, tools, st);
        CHECK(SUCCEEDED(rt->EndDraw()));
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("EditorMenuBar all 5 menus single-line & 100% icons", testAllMenusSingleLineWithIcons);
        fastsnip_test::registerTest("ScaleSliderControl preset mapping & magnetic snap", testScaleSliderPresetMappingAndMagneticSnaps);
        fastsnip_test::registerTest("ToolbarConfig INI persistence & live EditorToolbar visibility", testToolbarConfigPersistenceAndLiveVisibility);
        fastsnip_test::registerTest("FreeTransform handles, editable value boxes & .fsnip v4 round-trip", testFreeTransformHandlesNumericBoxesAndFsnipV4);
        fastsnip_test::registerTest("Empty-document toolbar disabling & ToolbarContextMenu", testEmptyDocumentToolbarDisablingAndContextMenu);
        fastsnip_test::registerTest("Per-tool independent sizes (CloneStamp vs Pen vs Eraser vs Select)", testPerToolIndependentSizes);
        fastsnip_test::registerTest("Live ModifierFeedback pills, W-H link icon & Chrome render", testModifierFeedbackAcrossAllTools);
    }
} gReg;

} // namespace
