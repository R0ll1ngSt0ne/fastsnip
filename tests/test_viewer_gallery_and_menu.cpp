#include "app/ImageViewerRegistry.h"
#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "render/PrintService.h"
#include "storage/FolderGalleryService.h"
#include "storage/ImageFileLoader.h"
#include "ui/EditorCommandController.h"
#include "ui/EditorFeatureDialogs.h"
#include "ui/EditorMenuBar.h"
#include "ui/EditorToolbar.h"
#include "ui/PrintPreviewDialog.h"
#include "ui/ViewerOverlayBar.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <propvarutil.h>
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

void testExifMappingAndAnimatedGifRoundTrip() {
    CHECK(ImageFileLoader::wicTransformForExifOrientation(1) == WICBitmapTransformRotate0);
    CHECK(ImageFileLoader::wicTransformForExifOrientation(2) == WICBitmapTransformFlipHorizontal);
    CHECK(ImageFileLoader::wicTransformForExifOrientation(3) == WICBitmapTransformRotate180);
    CHECK(ImageFileLoader::wicTransformForExifOrientation(4) == WICBitmapTransformFlipVertical);
    CHECK(ImageFileLoader::wicTransformForExifOrientation(5) == (WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal));
    CHECK(ImageFileLoader::wicTransformForExifOrientation(6) == WICBitmapTransformRotate90);
    CHECK(ImageFileLoader::wicTransformForExifOrientation(7) == (WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal));
    CHECK(ImageFileLoader::wicTransformForExifOrientation(8) == WICBitmapTransformRotate270);

    CHECK(ImageFileLoader::isSupportedImageExtension(L".webp"));
    CHECK(ImageFileLoader::isSupportedImageExtension(L".tiff"));
    CHECK(ImageFileLoader::isSupportedImageExtension(L".ico"));
    CHECK(!ImageFileLoader::isSupportedImageExtension(L".fsnip"));
    CHECK(ImageFileLoader::isSupportedViewerExtension(L".fsnip"));

    D2DContext d2d;
    CHECK(d2d.initialize());

    // Build 3-frame animation, save as animated GIF, reload with ImageFileLoader
    FrameBuffer f1, f2, f3;
    f1.allocate(40, 30); f1.clear(20, 20, 220, 255);
    f2.allocate(40, 30); f2.clear(20, 220, 20, 255);
    f3.allocate(40, 30); f3.clear(220, 40, 20, 255);
    CaptureDocument src;
    src.loadFrames({f1, f2, f3}, 10);

    const fs::path gifPath = fs::temp_directory_path() / L"fastsnip_anim_test.gif";
    std::error_code ec;
    fs::remove(gifPath, ec);
    Exporter exporter(d2d);
    CHECK(exporter.saveAnimatedGif(src, gifPath.wstring()));

    CaptureDocument loaded;
    CHECK(ImageFileLoader::loadImageFile(d2d.wicFactory(), gifPath.wstring(), loaded, true));
    CHECK(loaded.frameCount() == 3);
    CHECK(loaded.isExternalViewerFile());
    CHECK(loaded.metadata().formatName == L"GIF");
    CHECK(loaded.metadata().fileSizeBytes > 0);
    CHECK(loaded.frameAt(0).image().width == 40 && loaded.frameAt(0).image().height == 30);

    fs::remove(gifPath, ec);
}

void testFolderGalleryNaturalSortAndPrefetch() {
    const fs::path dir = fs::temp_directory_path() / L"fastsnip_gallery_unit_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    auto touch = [&](const wchar_t* name) {
        std::ofstream ofs(dir / name, std::ios::binary);
        ofs << "x";
    };
    touch(L"shot10.png");
    touch(L"shot2.png");
    touch(L"shot1.jpg");
    touch(L"readme.txt");
    touch(L"shot3.webp");

    FolderGalleryService gallery;
    CHECK(gallery.setCurrentFile((dir / L"shot2.png").wstring()));
    CHECK(gallery.hasGallery());
    CHECK(gallery.count() == 4); // txt excluded
    CHECK(gallery.currentIndex() == 1);
    CHECK(gallery.positionLabel() == L"2 / 4");

    // Natural Explorer order: shot1.jpg -> shot2.png -> shot3.webp -> shot10.png
    CHECK(fs::path(*gallery.previousPath()).filename().wstring() == L"shot1.jpg");
    CHECK(fs::path(*gallery.nextPath()).filename().wstring() == L"shot3.webp");
    CHECK(fs::path(*gallery.firstPath()).filename().wstring() == L"shot1.jpg");
    CHECK(fs::path(*gallery.lastPath()).filename().wstring() == L"shot10.png");

    // Bounded prefetch cache stores & retrieves neighbor doc cleanly
    FrameBuffer fb;
    fb.allocate(16, 16);
    fb.clear(10, 20, 30, 255);
    CaptureDocument pref;
    pref.loadFrames({fb}, 30);
    const std::wstring nextP = *gallery.nextPath();
    gallery.storePrefetched(nextP, std::move(pref));
    CHECK(gallery.isPrefetched(nextP));
    auto taken = gallery.takePrefetched(nextP);
    CHECK(taken.has_value() && taken->frameCount() == 1);
    CHECK(!gallery.isPrefetched(nextP));

    fs::remove_all(dir, ec);
}

void testPrintFitPlacementAndFeatureDialogsHelpers() {
    // Landscape image (1600x900) on portrait page (1000x1400) with 100px margins -> avail 800x1200
    const PrintPlacement p = PrintService::computeFitPlacement(1600, 900, 1000, 1400, 100, 100);
    CHECK(p.isValid());
    CHECK(p.width == 800);
    CHECK(p.height == 450);
    CHECK(p.x == 100);
    CHECK(p.y == 100 + (1200 - 450) / 2);

    // Aspect-locked resize helpers
    CHECK(EditorFeatureDialogs::computeAspectLockedHeight(960, 1920, 1080) == 540);
    CHECK(EditorFeatureDialogs::computeAspectLockedWidth(540, 1920, 1080) == 960);

    // Image Info formatter includes transformed & original dimensions + EXIF fields
    ImageInfoSummary info;
    info.rawWidth = 4000;
    info.rawHeight = 3000;
    info.displayWidth = 1500;
    info.displayHeight = 2000;
    info.transform.composeRotateCW(4000, 3000);
    info.transform.setResize(1500, 2000, true, 4000, 3000);
    info.metadata.filePath = L"C:\\Photos\\sunset.jpg";
    info.metadata.formatName = L"JPEG";
    info.metadata.fileSizeBytes = 2u * 1024u * 1024u;
    info.metadata.cameraMake = L"Sony";
    info.metadata.cameraModel = L"ILCE-7M4";
    info.metadata.isoSpeed = L"ISO 200";
    const std::wstring txt = EditorFeatureDialogs::formatImageInfoText(info);
    CHECK(txt.find(L"sunset.jpg") != std::wstring::npos);
    CHECK(txt.find(L"1500 × 2000") != std::wstring::npos);
    CHECK(txt.find(L"4000 × 3000") != std::wstring::npos);
    CHECK(txt.find(L"Rotated 90° CW") != std::wstring::npos);
    CHECK(txt.find(L"ILCE-7M4") != std::wstring::npos);
    CHECK(txt.find(L"ISO 200") != std::wstring::npos);
}

void testMenuBarCloneToolbarAndViewerRegistry() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    EditorMenuBar bar(d2d);
    MenuBarState ms;
    ms.hasDocument = true;
    ms.hasImageTransform = true;
    ms.hasGallery = true;
    ms.galleryPosition = L"2 / 9";
    bar.layout(1160.0f, ms);
    CHECK(bar.topMenuCount() == 5);
    CHECK(!bar.isDropdownOpen());

    // Clicking "Image" top menu (index 2) opens dropdown with Resize, Rotate, Flip, Reset, CloneStamp
    const auto imgRect = bar.topMenuRect(2);
    bool consumed = false;
    auto act = bar.onMouseDown((imgRect.left + imgRect.right) * 0.5f, (imgRect.top + imgRect.bottom) * 0.5f, consumed);
    CHECK(consumed && !act.has_value());
    CHECK(bar.isDropdownOpen() && bar.openMenuIndex() == 2);
    CHECK(bar.hasDropdownAction(MenuActionKind::ResizeImage));
    CHECK(bar.hasDropdownAction(MenuActionKind::RotateCW));
    CHECK(bar.hasDropdownAction(MenuActionKind::FlipHorizontal));
    CHECK(bar.hasDropdownAction(MenuActionKind::ResetTransforms));
    CHECK(bar.hasDropdownAction(MenuActionKind::SelectCloneStampTool));

    // Render MenuBar + Open Dropdown in BOTH Light and Dark themes on a WIC render target
    ComPtr<IWICBitmap> bmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(1160, 420, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp)));
    ComPtr<ID2D1RenderTarget> rt;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));
    for (ThemeMode m : {ThemeMode::Dark, ThemeMode::Light}) {
        EditorPalette::setActiveThemeMode(m);
        rt->BeginDraw();
        rt->Clear(EditorPalette::current().windowBg);
        bar.renderBar(rt.Get(), ms);
        bar.renderOpenDropdown(rt.Get());
        CHECK(SUCCEEDED(rt->EndDraw()));
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);

    // Click outside dismisses open dropdown
    bar.onMouseDown(900.0f, 350.0f, consumed);
    CHECK(consumed && !bar.isDropdownOpen());

    // Clone Stamp contextual toolbar: Edge softness pill + Size slider, zero color swatches!
    EditorToolbar tb(d2d);
    ToolbarState ts;
    ts.activeTool = ToolKind::CloneStamp;
    tb.layout(1200.0f, ts);
    CHECK(!tb.hasColorSwatches());
    CHECK(tb.hasSizeSlider());
    CHECK(tb.hasButtonAction(ToolbarActionKind::CycleCloneSoftness));

    // Viewer Registry covers all 10 standard Windows image extensions
    CHECK(ImageViewerRegistry::kViewerExtensions.size() == 10);
    bool hasPng = false, hasWebp = false, hasTiff = false;
    for (const wchar_t* ext : ImageViewerRegistry::kViewerExtensions) {
        if (wcscmp(ext, L".png") == 0) hasPng = true;
        if (wcscmp(ext, L".webp") == 0) hasWebp = true;
        if (wcscmp(ext, L".tiff") == 0) hasTiff = true;
    }
    CHECK(hasPng && hasWebp && hasTiff);
}

void testExifOrientationExactParityAndFastJpegDecode() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    IWICImagingFactory* wic = d2d.wicFactory();
    CHECK(wic != nullptr);

    // 1. Verify ALL 8 EXIF Orientations match WIC's reference IWICBitmapFlipRotator bit-for-bit!
    FrameBuffer src;
    src.allocate(7, 5);
    for (int y = 0; y < src.height; ++y) {
        uint8_t* row = src.pixels.data() + static_cast<size_t>(y) * src.stride;
        for (int x = 0; x < src.width; ++x) {
            row[x * 4 + 0] = static_cast<uint8_t>(x * 30 + 11);
            row[x * 4 + 1] = static_cast<uint8_t>(y * 45 + 17);
            row[x * 4 + 2] = static_cast<uint8_t>((x * 7 + y * 13) & 0xFF);
            row[x * 4 + 3] = 255;
        }
    }

    ComPtr<IWICBitmap> wicSrc;
    CHECK(SUCCEEDED(wic->CreateBitmapFromMemory(
        static_cast<UINT>(src.width),
        static_cast<UINT>(src.height),
        GUID_WICPixelFormat32bppBGRA,
        static_cast<UINT>(src.stride),
        static_cast<UINT>(src.pixels.size()),
        src.pixels.data(),
        &wicSrc)));

    for (int orient = 1; orient <= 8; ++orient) {
        const FrameBuffer fastOut = ImageFileLoader::applyExifOrientation(src, orient);

        ComPtr<IWICBitmapFlipRotator> rot;
        CHECK(SUCCEEDED(wic->CreateBitmapFlipRotator(&rot)));
        CHECK(SUCCEEDED(rot->Initialize(wicSrc.Get(), ImageFileLoader::wicTransformForExifOrientation(orient))));
        UINT rw = 0, rh = 0;
        CHECK(SUCCEEDED(rot->GetSize(&rw, &rh)));
        CHECK(fastOut.width == static_cast<int>(rw) && fastOut.height == static_cast<int>(rh));

        FrameBuffer refOut;
        refOut.allocate(static_cast<int>(rw), static_cast<int>(rh));
        CHECK(SUCCEEDED(rot->CopyPixels(nullptr, static_cast<UINT>(refOut.stride), static_cast<UINT>(refOut.pixels.size()), refOut.pixels.data())));
        CHECK(fastOut.pixels == refOut.pixels);
    }

    // 2. Regression test for the 47-second EXIF-6 JPEG re-decode bug:
    // encode a 2048x1536 JPEG with EXIF Orientation=6 (90° CW) and verify fast single-pass load + thumbnail.
    const fs::path jpgPath = fs::temp_directory_path() / L"fastsnip_exif6_perf_test.jpg";
    std::error_code ec;
    fs::remove(jpgPath, ec);
    {
        FrameBuffer big;
        big.allocate(2048, 1536);
        big.clear(40, 40, 40, 255);
        // Paint bright red block in source top-left (should land at top-right after 90° CW EXIF=6)
        for (int y = 0; y < 64; ++y) {
            uint8_t* r = big.pixels.data() + static_cast<size_t>(y) * big.stride;
            for (int x = 0; x < 64; ++x) {
                r[x * 4 + 0] = 10;
                r[x * 4 + 1] = 10;
                r[x * 4 + 2] = 245;
                r[x * 4 + 3] = 255;
            }
        }

        ComPtr<IWICStream> stream;
        CHECK(SUCCEEDED(wic->CreateStream(&stream)));
        CHECK(SUCCEEDED(stream->InitializeFromFilename(jpgPath.c_str(), GENERIC_WRITE)));
        ComPtr<IWICBitmapEncoder> enc;
        CHECK(SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &enc)));
        CHECK(SUCCEEDED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache)));
        ComPtr<IWICBitmapFrameEncode> frame;
        CHECK(SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)));
        CHECK(SUCCEEDED(frame->Initialize(nullptr)));
        CHECK(SUCCEEDED(frame->SetSize(static_cast<UINT>(big.width), static_cast<UINT>(big.height))));
        WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR;
        CHECK(SUCCEEDED(frame->SetPixelFormat(&pf)));

        ComPtr<IWICMetadataQueryWriter> metaW;
        CHECK(SUCCEEDED(frame->GetMetadataQueryWriter(&metaW)));
        PROPVARIANT pv{};
        PropVariantInit(&pv);
        pv.vt = VT_UI2;
        pv.uiVal = 6;
        CHECK(SUCCEEDED(metaW->SetMetadataByName(L"/app1/ifd/{ushort=274}", &pv)));
        PropVariantClear(&pv);

        ComPtr<IWICBitmap> bigBmp;
        CHECK(SUCCEEDED(wic->CreateBitmapFromMemory(
            static_cast<UINT>(big.width), static_cast<UINT>(big.height),
            GUID_WICPixelFormat32bppBGRA, static_cast<UINT>(big.stride),
            static_cast<UINT>(big.pixels.size()), big.pixels.data(), &bigBmp)));
        ComPtr<IWICFormatConverter> toBgr;
        CHECK(SUCCEEDED(wic->CreateFormatConverter(&toBgr)));
        CHECK(SUCCEEDED(toBgr->Initialize(bigBmp.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)));
        CHECK(SUCCEEDED(frame->WriteSource(toBgr.Get(), nullptr)));
        CHECK(SUCCEEDED(frame->Commit()));
        CHECK(SUCCEEDED(enc->Commit()));
    }

    const auto t0 = std::chrono::steady_clock::now();
    CaptureDocument loaded;
    CHECK(ImageFileLoader::loadImageFile(wic, jpgPath.wstring(), loaded, true));
    const double loadMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CHECK(loaded.metadata().exifOrientation == 6);
    CHECK(loaded.frameAt(0).image().width == 1536 && loaded.frameAt(0).image().height == 2048);
    CHECK(loadMs < 1500.0); // Was >15,000-47,000 ms with streaming IWICBitmapFlipRotator!
    // Source top-left red block MUST appear at destination top-right (x=1510, y=20)
    const auto& rotImg = loaded.frameAt(0).image();
    const uint8_t* trPx = rotImg.pixels.data() + static_cast<size_t>(20) * rotImg.stride + 1510u * 4u;
    CHECK(trPx[2] > 200 && trPx[0] < 60);

    const auto t1 = std::chrono::steady_clock::now();
    FrameBuffer thumb;
    CHECK(ImageFileLoader::loadThumbnailPremul(wic, jpgPath.wstring(), 144, 90, thumb));
    const double thumbMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
    CHECK(thumb.isValid() && thumb.width < thumb.height && thumb.height <= 90);
    CHECK(thumbMs < 1500.0);

    fs::remove(jpgPath, ec);
}

void testViewerOverlayBarLayoutAndMenuToggle() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    // 1. EditorMenuBar View dropdown includes Clean Viewer Mode (Ctrl+E) single-line with vector icon
    EditorMenuBar bar(d2d);
    MenuBarState ms;
    ms.hasDocument = true;
    ms.hasGallery = true;
    ms.viewerMode = false;
    ms.galleryPosition = L"255 / 1389";
    bar.layout(1200.0f, ms);
    const auto viewRect = bar.topMenuRect(3);
    bool consumed = false;
    bar.onMouseDown((viewRect.left + viewRect.right) * 0.5f, (viewRect.top + viewRect.bottom) * 0.5f, consumed);
    CHECK(consumed && bar.isDropdownOpen() && bar.openMenuIndex() == 3);
    CHECK(bar.hasDropdownAction(MenuActionKind::ToggleViewerMode));
    CHECK(bar.allOpenMenuItemsFitSingleLine());
    CHECK(bar.allOpenMenuItemsHaveIcons());

    // 2. ViewerOverlayBar without gallery hides Prev/Next but keeps Zoom, Rotate, Copy, Print, Info, Fullscreen, Edit
    ViewerOverlayBar vbar(d2d);
    ViewerBarState vs;
    vs.hasDocument = true;
    vs.hasGallery = false;
    vs.isMultiFrame = false;
    vs.zoom = 1.0f;
    const D2D1_RECT_F vp = D2D1::RectF(0.0f, 0.0f, 1280.0f, 760.0f);
    vbar.layout(vp, vs);
    CHECK(!vbar.hasAction(ViewerBarActionKind::PrevImage));
    CHECK(!vbar.hasAction(ViewerBarActionKind::NextImage));
    CHECK(vbar.hasAction(ViewerBarActionKind::ZoomOut));
    CHECK(vbar.hasAction(ViewerBarActionKind::Zoom100));
    CHECK(vbar.hasAction(ViewerBarActionKind::ZoomIn));
    CHECK(vbar.hasAction(ViewerBarActionKind::ZoomFit));
    CHECK(vbar.hasAction(ViewerBarActionKind::RotateCW));
    CHECK(vbar.hasAction(ViewerBarActionKind::CopyImage));
    CHECK(vbar.hasAction(ViewerBarActionKind::PrintImage));
    CHECK(vbar.hasAction(ViewerBarActionKind::ImageInfo));
    CHECK(vbar.hasAction(ViewerBarActionKind::ToggleFullscreen));
    CHECK(vbar.hasAction(ViewerBarActionKind::EnterEditMode));

    const auto editRc = vbar.rectForAction(ViewerBarActionKind::EnterEditMode);
    const auto editAct = vbar.onMouseDown((editRc.left + editRc.right) * 0.5f, (editRc.top + editRc.bottom) * 0.5f);
    CHECK(editAct.has_value() && *editAct == ViewerBarActionKind::EnterEditMode);
    CHECK(!vbar.onMouseDown(400.0f, 200.0f).has_value()); // Open canvas area passes through for panning

    // 3. With folder gallery active: edge chevrons + Prev/Next controls work and render in both Dark & Light themes
    vs.hasGallery = true;
    vs.positionLabel = L"255 / 1389";
    vbar.layout(vp, vs);
    CHECK(vbar.hasAction(ViewerBarActionKind::PrevImage));
    CHECK(vbar.hasAction(ViewerBarActionKind::NextImage));

    const auto leftHit = vbar.onMouseDown(26.0f, 350.0f);
    const auto rightHit = vbar.onMouseDown(1254.0f, 350.0f);
    CHECK(leftHit.has_value() && *leftHit == ViewerBarActionKind::PrevImage);
    CHECK(rightHit.has_value() && *rightHit == ViewerBarActionKind::NextImage);
    CHECK(vbar.isPointOverControls(26.0f, 350.0f));
    CHECK(!vbar.isPointOverControls(640.0f, 300.0f));

    // Render bar + hover tooltip cleanly in Dark and Light themes
    vbar.onMouseMove((editRc.left + editRc.right) * 0.5f, (editRc.top + editRc.bottom) * 0.5f);
    ComPtr<IWICBitmap> bmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(1280, 760, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp)));
    ComPtr<ID2D1RenderTarget> rt;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));
    for (ThemeMode m : {ThemeMode::Dark, ThemeMode::Light}) {
        EditorPalette::setActiveThemeMode(m);
        rt->BeginDraw();
        rt->Clear(EditorPalette::current().windowBg);
        vbar.render(rt.Get(), vs);
        vbar.renderTooltip(rt.Get(), 1280.0f);
        CHECK(SUCCEEDED(rt->EndDraw()));
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);
}

void testCleanViewerModeKeyboardRouting() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    struct MockHost final : IEditorCommandHost {
        explicit MockHost(D2DContext& ctx) : film(ctx) {}
        CaptureDocument doc;
        CanvasToolController toolsCtrl;
        FilmstripBar film;
        std::wstring backedPath;
        uint64_t saveSig = 0;
        bool viewer = true;
        bool fullscreen = false;
        bool gallery = true;
        bool hidden = false;
        int lastGalleryDelta = 0;
        int galleryNavCount = 0;
        int fitCount = 0;
        int zoom100Count = 0;
        float lastZoomFactor = 1.0f;

        HWND editorHwnd() const noexcept override { return nullptr; }
        CaptureDocument& document() noexcept override { return doc; }
        CanvasToolController& tools() noexcept override { return toolsCtrl; }
        FilmstripBar& filmstrip() noexcept override { return film; }
        std::wstring& backedFilePath() noexcept override { return backedPath; }
        uint64_t& lastManualSaveSignature() noexcept override { return saveSig; }
        bool toggleRecentsPanel() override { return false; }
        bool toggleLayersPanel() override { return false; }
        void openSettingsDialog() override {}
        void requestNewCapture() override {}
        void requestCheckUpdates() override {}
        void requestOpenDocumentPath(const std::wstring&) override {}
        void loadPastedDocument(CaptureDocument) override {}
        void hideEditorWindow() override { hidden = true; }
        bool isViewerMode() const noexcept override { return viewer; }
        void setViewerMode(bool enable) override { viewer = enable; }
        void toggleViewerMode() override { viewer = !viewer; }
        void toggleFullscreen() override { fullscreen = !fullscreen; }
        bool isFullscreen() const noexcept override { return fullscreen; }
        bool hasFolderGallery() const noexcept override { return gallery; }
        void navigateGallery(int delta) override { lastGalleryDelta = delta; ++galleryNavCount; }
        std::wstring appVersionString() const override { return L"2.2.0"; }
        void applyToolOutcome(const ToolEventOutcome&) override {}
        void invalidateCanvasCache() override {}
        void clearOnionSkinCache() override {}
        void refreshWindowTitle() override {}
        void triggerRepaint() override {}
        void showStatusToast(const std::wstring&) override {}
        void flashBrushSizeHud() override {}
        void zoomStepCentered(float factor) override { lastZoomFactor = factor; }
        void resetZoom100() override { ++zoom100Count; }
        void fitCanvasToWindow() override { ++fitCount; }
        void togglePixelGrid() override {}
        void toggleOnionSkin() override {}
        void togglePlayback() override {}
        void syncPlaybackTimer() override {}
        void setSpacePanHeld(bool) override {}
        bool tryUndoDocumentSwap() override { return false; }
        bool tryRedoDocumentSwap() override { return false; }
        bool tryResumePausedReview() override { return false; }
        void startFreeTransform(bool) override {}
        void handleFreeTransformToolbarAction(ToolbarActionKind) override {}
        bool commitActiveFreeTransformIfNeeded() override { return false; }
        bool cancelActiveFreeTransform() override { return false; }
        bool isFreeTransformActive() const noexcept override { return false; }
    };

    MockHost host(d2d);
    FrameBuffer fb;
    fb.allocate(100, 80);
    fb.clear(20, 40, 60, 255);
    host.doc.loadFrames({fb}, 30);
    host.doc.mutableMetadata().isExternalViewerFile = true;

    EditorCommandController ctrl(d2d);

    // 1. In Clean Viewer Mode, drawing tool keys are suppressed
    const ToolKind initialTool = host.toolsCtrl.activeTool();
    for (WPARAM k : {WPARAM('V'), WPARAM('A'), WPARAM('P'), WPARAM('R'), WPARAM('X'), WPARAM('C'), WPARAM('S')}) {
        ctrl.handleKeyDown(host, k, false, false, false);
        CHECK(host.toolsCtrl.activeTool() == initialTool);
    }

    // 2. Photo browsing shortcuts (Right/Left/PageDown/PageUp/Space/Backspace/Home/End)
    ctrl.handleKeyDown(host, VK_RIGHT, false, false, false);
    CHECK(host.lastGalleryDelta == 1 && host.galleryNavCount == 1);
    ctrl.handleKeyDown(host, VK_LEFT, false, false, false);
    CHECK(host.lastGalleryDelta == -1 && host.galleryNavCount == 2);
    ctrl.handleKeyDown(host, VK_NEXT, false, false, false);
    CHECK(host.lastGalleryDelta == 1 && host.galleryNavCount == 3);
    ctrl.handleKeyDown(host, VK_PRIOR, false, false, false);
    CHECK(host.lastGalleryDelta == -1 && host.galleryNavCount == 4);
    ctrl.handleKeyDown(host, VK_SPACE, false, false, false);
    CHECK(host.lastGalleryDelta == 1 && host.galleryNavCount == 5);
    ctrl.handleKeyDown(host, VK_BACK, false, false, false);
    CHECK(host.lastGalleryDelta == -1 && host.galleryNavCount == 6);
    ctrl.handleKeyDown(host, VK_HOME, false, false, false);
    CHECK(host.lastGalleryDelta == -2 && host.galleryNavCount == 7);
    ctrl.handleKeyDown(host, VK_END, false, false, false);
    CHECK(host.lastGalleryDelta == 2 && host.galleryNavCount == 8);

    // 3. Zoom & Fullscreen & Esc in Viewer Mode
    ctrl.handleKeyDown(host, '0', false, false, false);
    CHECK(host.fitCount == 1);
    ctrl.handleKeyDown(host, '1', false, false, false);
    CHECK(host.zoom100Count == 1);
    ctrl.handleKeyDown(host, VK_OEM_PLUS, false, false, false);
    CHECK(host.lastZoomFactor > 1.0f);
    ctrl.handleKeyDown(host, VK_F11, false, false, false);
    CHECK(host.fullscreen);
    ctrl.handleKeyDown(host, VK_ESCAPE, false, false, false);
    CHECK(!host.fullscreen && !host.hidden);

    // 4. Press 'E' -> switches ON Edit Mode; now 'P' selects Pen tool; Ctrl+E returns to Viewer Mode
    ctrl.handleKeyDown(host, 'E', false, false, false);
    CHECK(!host.viewer);
    ctrl.handleKeyDown(host, 'P', false, false, false);
    CHECK(host.toolsCtrl.activeTool() == ToolKind::Pen);
    ctrl.handleKeyDown(host, 'E', true, false, false);
    CHECK(host.viewer);

    // 5. Esc closes Viewer window when not fullscreen
    ctrl.handleKeyDown(host, VK_ESCAPE, false, false, false);
    CHECK(host.hidden);
}

void testPrintPlacementModesDevModePreservationAndPreviewRender() {
    // 1. Standard Letter @ 600 DPI with asymmetric printer offsets (matching Canon G600 Letter):
    //    PHYSICAL 5100x6600, HORZ 4800, VERT 6411, OFF (151, 70)
    PrinterPaperMetrics letter;
    letter.pageW = 4800;
    letter.pageH = 6411;
    letter.physicalW = 5100;
    letter.physicalH = 6600;
    letter.offsetX = 151;
    letter.offsetY = 70;
    letter.dpiX = 600;
    letter.dpiY = 600;
    letter.dmPaperSize = DMPAPER_LETTER;
    letter.isBorderless = false;
    letter.paperLabel = PrinterDevModeSession::formatPaperLabel(letter);
    CHECK(letter.paperLabel == L"Letter (8.5\" × 11.0\")");

    // FitToPage with 0" extra margin fills full 4800px printable width and centers symmetrically on physical 6600px height!
    PrintJobSettings fitZero;
    fitZero.scaleMode = PrintScaleMode::FitToPage;
    fitZero.extraMarginInches = 0.0f;
    fitZero.centerOnPhysicalPaper = true;
    const PrintPlacement pFit = PrintService::computePlacement(1545, 2000, 96.0f, 96.0f, letter, fitZero);
    CHECK(pFit.isValid());
    CHECK(pFit.width == 4800);
    CHECK(pFit.x == 0);
    CHECK(pFit.srcX == 0 && pFit.srcY == 0 && pFit.srcWidth == 1545 && pFit.srcHeight == 2000);
    // Physical top margin = offsetY + y; physical bottom margin = physicalH - (offsetY + y + height) -> equal within 1 px!
    const int physTop = letter.offsetY + pFit.y;
    const int physBot = letter.physicalH - (letter.offsetY + pFit.y + pFit.height);
    CHECK(std::abs(physTop - physBot) <= 1);

    // Borderless Letter fills edge-to-edge with zero margin shrink
    PrinterPaperMetrics borderless = letter;
    borderless.pageW = 5100;
    borderless.pageH = 6600;
    borderless.offsetX = 0;
    borderless.offsetY = 0;
    borderless.isBorderless = true;
    const PrintPlacement pB = PrintService::computePlacement(850, 1100, 100.0f, 100.0f, borderless, fitZero);
    CHECK(pB.x == 0 && pB.y == 0 && pB.width == 5100 && pB.height == 6600);

    // FillPage on wider image center-crops horizontally while filling full printable height & width
    PrintJobSettings fillSet;
    fillSet.scaleMode = PrintScaleMode::FillPage;
    fillSet.extraMarginInches = 0.0f;
    const PrintPlacement pFill = PrintService::computePlacement(2000, 1000, 96.0f, 96.0f, borderless, fillSet);
    CHECK(pFill.isValid() && pFill.x == 0 && pFill.y == 0 && pFill.width == 5100 && pFill.height == 6600);
    CHECK(pFill.srcWidth < 2000 && pFill.srcHeight == 1000 && pFill.srcX > 0);

    // CustomScale 50% produces half dimensions centered cleanly
    PrintJobSettings customHalf;
    customHalf.scaleMode = PrintScaleMode::CustomScale;
    customHalf.customScalePercent = 50.0f;
    const PrintPlacement pHalf = PrintService::computePlacement(850, 1100, 100.0f, 100.0f, borderless, customHalf);
    CHECK(std::abs(pHalf.width - 2550) <= 1 && std::abs(pHalf.height - 3300) <= 1);
    CHECK(pHalf.srcWidth == 850 && pHalf.srcHeight == 1100);

    // ActualSize @ 300 DPI for 1500x1200 image -> 5" x 4" = 3000 x 2400 px at 600 DPI
    PrintJobSettings actualSet;
    actualSet.scaleMode = PrintScaleMode::ActualSize;
    const PrintPlacement pAct = PrintService::computePlacement(1500, 1200, 300.0f, 300.0f, borderless, actualSet);
    CHECK(pAct.width == 3000 && pAct.height == 2400 && pAct.srcWidth == 1500 && pAct.srcHeight == 1200);

    // 2. Real printer full DEVMODE session preserves vendor dmDriverExtra bytes across orientation edits (read-only)
    const auto printers = PrinterDevModeSession::enumeratePrinters();
    if (!printers.empty()) {
        std::wstring target = PrinterDevModeSession::defaultPrinterName();
        if (target.empty()) target = printers.front();
        PrinterDevModeSession sess;
        if (sess.loadForPrinter(target)) {
            const WORD origExtra = sess.driverExtraBytes();
            CHECK(sess.applyOrientation(DMORIENT_PORTRAIT));
            CHECK(sess.driverExtraBytes() == origExtra); // NEVER wipe vendor dmDriverExtra to 0!
            CHECK(sess.orientation() == DMORIENT_PORTRAIT);
            const PrinterPaperMetrics pm = sess.queryPaperMetrics();
            CHECK(pm.isValid());
        }
    }

    // 3. Direct2D PrintPreviewDialog::renderPreview renders cleanly in BOTH Dark & Light themes
    D2DContext d2d;
    CHECK(d2d.initialize());
    ComPtr<IWICBitmap> bmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(460, 500, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp)));
    ComPtr<ID2D1RenderTarget> rt;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));
    for (ThemeMode m : {ThemeMode::Dark, ThemeMode::Light}) {
        EditorPalette::setActiveThemeMode(m);
        rt->BeginDraw();
        rt->Clear(EditorPalette::current().windowBg);
        PrintPreviewDialog::renderPreview(
            d2d, rt.Get(), nullptr, D2D1::RectF(0, 0, 460, 500),
            1545, 2000, 96.0f, 96.0f, letter, fitZero);
        CHECK(SUCCEEDED(rt->EndDraw()));
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("ImageFileLoader EXIF orientation & animated GIF round-trip", testExifMappingAndAnimatedGifRoundTrip);
        fastsnip_test::registerTest("ImageFileLoader EXIF 1..8 bit-exact parity & instant EXIF-6 JPEG load", testExifOrientationExactParityAndFastJpegDecode);
        fastsnip_test::registerTest("FolderGalleryService natural sort & bounded prefetch", testFolderGalleryNaturalSortAndPrefetch);
        fastsnip_test::registerTest("PrintService fit layout & EditorFeatureDialogs formatters", testPrintFitPlacementAndFeatureDialogsHelpers);
        fastsnip_test::registerTest("EditorMenuBar, CloneStamp toolbar & ImageViewerRegistry", testMenuBarCloneToolbarAndViewerRegistry);
        fastsnip_test::registerTest("ViewerOverlayBar layout, hit-testing, Light/Dark render & View menu toggle", testViewerOverlayBarLayoutAndMenuToggle);
        fastsnip_test::registerTest("Clean Photo Viewer Mode keyboard routing & on-demand Edit toggle", testCleanViewerModeKeyboardRouting);
        fastsnip_test::registerTest("PrintService full DEVMODE preservation, layout modes & PrintPreviewDialog render", testPrintPlacementModesDevModePreservationAndPreviewRender);
    }
} gReg;

} // namespace
