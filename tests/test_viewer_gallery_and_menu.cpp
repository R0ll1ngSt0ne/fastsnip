#include "app/ImageViewerRegistry.h"
#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "render/PrintService.h"
#include "storage/FolderGalleryService.h"
#include "storage/ImageFileLoader.h"
#include "ui/EditorFeatureDialogs.h"
#include "ui/EditorMenuBar.h"
#include "ui/EditorToolbar.h"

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

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("ImageFileLoader EXIF orientation & animated GIF round-trip", testExifMappingAndAnimatedGifRoundTrip);
        fastsnip_test::registerTest("ImageFileLoader EXIF 1..8 bit-exact parity & instant EXIF-6 JPEG load", testExifOrientationExactParityAndFastJpegDecode);
        fastsnip_test::registerTest("FolderGalleryService natural sort & bounded prefetch", testFolderGalleryNaturalSortAndPrefetch);
        fastsnip_test::registerTest("PrintService fit layout & EditorFeatureDialogs formatters", testPrintFitPlacementAndFeatureDialogsHelpers);
        fastsnip_test::registerTest("EditorMenuBar, CloneStamp toolbar & ImageViewerRegistry", testMenuBarCloneToolbarAndViewerRegistry);
    }
} gReg;

} // namespace
