#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "ui/EditorTheme.h"
#include "ui/EditorToolbar.h"
#include "ui/LayersPanel.h"
#include "ui/RecentCapturesPanel.h"
#include "ui/SettingsWindow.h"
#include "ui/pdf/PdfNavigationSidebar.h"
#include "ui/pdf/PdfReaderChrome.h"

#include <cstdlib>
#include <cstring>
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

void verifyPaletteWcagAA(const UiPalette& p) {
    // Body text >= 4.5:1 across every surface
    CHECK(EditorPalette::contrastRatio(p.text, p.windowBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.text, p.barBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.text, p.subBarBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.text, p.cardBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.text, p.inputBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.text, p.pillBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.text, p.btnBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.text, p.sidebarActiveBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.text, p.reviewBannerBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.text, p.pausedBannerBg) >= 4.5f);

    // Secondary/muted text >= 4.5:1 on main surfaces
    CHECK(EditorPalette::contrastRatio(p.mutedText, p.windowBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.mutedText, p.barBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.mutedText, p.subBarBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.mutedText, p.cardBg) >= 4.5f);

    // Accent / primary CTA button text >= 4.5:1
    CHECK(EditorPalette::contrastRatio(p.textOnAccent, p.primaryBtn) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.textOnAccent, p.primaryBtnHover) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.textOnAccent, p.btnActive) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.textOnAccent, p.reviewApproveBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.textOnAccent, p.reviewApproveHover) >= 4.5f);

    // Section header accent >= 4.5:1 against card/bar background
    CHECK(EditorPalette::contrastRatio(p.accent, p.cardBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.accent, p.barBg) >= 4.5f);

    // Toast, tooltip & overlay badges >= 4.5:1
    CHECK(EditorPalette::contrastRatio(p.toastText, p.toastBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.tooltipText, p.tooltipBg) >= 4.5f);
    CHECK(EditorPalette::contrastRatio(p.badgeText, p.badgeBg) >= 4.5f);
}

double averageBrightness(const FrameBuffer& fb) {
    double sum = 0.0;
    const size_t total = static_cast<size_t>(fb.width) * static_cast<size_t>(fb.height);
    for (int y = 0; y < fb.height; ++y) {
        const uint8_t* row = fb.pixels.data() + static_cast<size_t>(y) * fb.stride;
        for (int x = 0; x < fb.width; ++x) {
            sum += (0.114 * row[x * 4 + 0] + 0.587 * row[x * 4 + 1] + 0.299 * row[x * 4 + 2]) / 255.0;
        }
    }
    return total > 0 ? (sum / static_cast<double>(total)) : 0.0;
}

FrameBuffer renderSettingsSnapshot(D2DContext& d2d, SettingsWindow& sw, int w, int h) {
    Microsoft::WRL::ComPtr<IWICBitmap> wicBmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wicBmp)));
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt;
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &rt)));
    rt->BeginDraw();
    sw.renderToTarget(rt.Get(), w, h, false);
    CHECK(SUCCEEDED(rt->EndDraw()));

    FrameBuffer fb;
    fb.allocate(w, h);
    WICRect lockRect{0, 0, w, h};
    Microsoft::WRL::ComPtr<IWICBitmapLock> lock;
    CHECK(SUCCEEDED(wicBmp->Lock(&lockRect, WICBitmapLockRead, &lock)));
    UINT stride = 0, bufSize = 0;
    BYTE* ptr = nullptr;
    lock->GetStride(&stride);
    lock->GetDataPointer(&bufSize, &ptr);
    for (int y = 0; y < h; ++y) {
        std::memcpy(fb.pixels.data() + static_cast<size_t>(y) * fb.stride,
                    ptr + static_cast<size_t>(y) * stride,
                    static_cast<size_t>(w) * 4);
    }
    return fb;
}

void testThemeResolutionWcagAndLiveLightDarkRendering() {
    // 1. Default config theme MUST be System
    AppConfig defCfg;
    CHECK(defCfg.themeMode == ThemeMode::System);

    // 2. System/Light/Dark resolution matrix
    CHECK(EditorPalette::resolveIsDark(ThemeMode::Dark, true));
    CHECK(EditorPalette::resolveIsDark(ThemeMode::Dark, false));
    CHECK(!EditorPalette::resolveIsDark(ThemeMode::Light, true));
    CHECK(!EditorPalette::resolveIsDark(ThemeMode::Light, false));
    CHECK(!EditorPalette::resolveIsDark(ThemeMode::System, true));
    CHECK(EditorPalette::resolveIsDark(ThemeMode::System, false));

    // 3. WCAG AA contrast verification across BOTH Light & Dark semantic palettes
    verifyPaletteWcagAA(EditorPalette::lightPalette());
    verifyPaletteWcagAA(EditorPalette::darkPalette());

    // 4. Live mode switching + real Direct2D pixel brightness verification in Light vs Dark
    const ThemeMode prevMode = EditorPalette::activeThemeMode();
    D2DContext d2d;
    CHECK(d2d.initialize());
    SettingsWindow sw(GetModuleHandleW(nullptr), d2d);
    EditorToolbar tb(d2d);

    AppConfig cfg;
    cfg.autoSave.folderPath = L"C:\\Captures";
    FolderUsageStats stats{12, 8ULL * 1024ULL * 1024ULL};

    EditorPalette::setActiveThemeMode(ThemeMode::Light);
    CHECK(!EditorPalette::isDark());
    cfg.themeMode = ThemeMode::Light;
    sw.setStateForPreview(cfg, true, true, L"1.7.0", L"", SettingsCategory::GeneralCapture, stats);
    const FrameBuffer lightSnap = renderSettingsSnapshot(d2d, sw, 884, 670);
    const double lightLuma = averageBrightness(lightSnap);
    CHECK(lightLuma > 0.75);

    // Also render EditorToolbar in Light mode
    {
        ToolbarState st;
        st.activeTool = ToolKind::Arrow;
        tb.layout(1160.0f, st);
        Microsoft::WRL::ComPtr<IWICBitmap> bmp;
        CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(1160, 80, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp)));
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt;
        CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));
        rt->BeginDraw();
        tb.render(rt.Get(), st);
        CHECK(SUCCEEDED(rt->EndDraw()));
    }

    EditorPalette::setActiveThemeMode(ThemeMode::Dark);
    CHECK(EditorPalette::isDark());
    cfg.themeMode = ThemeMode::Dark;
    sw.setStateForPreview(cfg, true, true, L"1.7.0", L"", SettingsCategory::GeneralCapture, stats);
    const FrameBuffer darkSnap = renderSettingsSnapshot(d2d, sw, 884, 670);
    const double darkLuma = averageBrightness(darkSnap);
    CHECK(darkLuma < 0.25);

    EditorPalette::setActiveThemeMode(prevMode);
}

void testToolbarSettingsIconPreviewsLightDark() {
    const ThemeMode prevMode = EditorPalette::activeThemeMode();
    D2DContext d2d;
    CHECK(d2d.initialize());
    SettingsWindow sw(GetModuleHandleW(nullptr), d2d);

    AppConfig cfg;
    cfg.toolbar = ToolbarConfig::defaults();
    FolderUsageStats stats{};

    auto countDistinctChipColors = [](const FrameBuffer& fb, int x0, int y0, int w, int h) -> int {
        int diffCount = 0;
        const uint8_t* corner = fb.pixels.data() + static_cast<size_t>(y0) * fb.stride + static_cast<size_t>(x0) * 4u;
        for (int y = y0; y < y0 + h && y < fb.height; ++y) {
            const uint8_t* row = fb.pixels.data() + static_cast<size_t>(y) * fb.stride;
            for (int x = x0; x < x0 + w && x < fb.width; ++x) {
                const uint8_t* p = row + static_cast<size_t>(x) * 4u;
                const int d = std::abs(int(p[0]) - int(corner[0])) +
                              std::abs(int(p[1]) - int(corner[1])) +
                              std::abs(int(p[2]) - int(corner[2]));
                if (d > 45) ++diffCount;
            }
        }
        return diffCount;
    };

    for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(m);
        cfg.themeMode = m;
        sw.setStateForPreview(cfg, true, true, L"2.0.0", L"", SettingsCategory::Toolbar, stats);
        const FrameBuffer snap = renderSettingsSnapshot(d2d, sw, 884, 720);
        const double luma = averageBrightness(snap);
        if (m == ThemeMode::Light) CHECK(luma > 0.75);
        else CHECK(luma < 0.25);

        // Leading icon rail starts at sidebar(210) + pagePad(24) + cardPad(16) = 250;
        // verify icon pixels are painted inside the "Transforms & Image Editing" card rail.
        const int paintedIconPixels = countDistinctChipColors(snap, 250, 210, 48, 360);
        CHECK(paintedIconPixels > 300);
    }

    EditorPalette::setActiveThemeMode(prevMode);
}

void testVectorIconCatalogAndUnifiedPaneChrome() {
    const ThemeMode prevMode = EditorPalette::activeThemeMode();
    D2DContext d2d;
    CHECK(d2d.initialize());

    struct NamedIcon {
        IconId id;
        const wchar_t* name;
    };
    static constexpr NamedIcon kAllIcons[] = {
        {IconId::Select, L"Select"}, {IconId::Pen, L"Pen"}, {IconId::Highlighter, L"Highlt"},
        {IconId::Arrow, L"Arrow"}, {IconId::Line, L"Line"}, {IconId::Rect, L"Rect"},
        {IconId::Ellipse, L"Ellipse"}, {IconId::Text, L"Text"}, {IconId::StepBadge, L"Step"},
        {IconId::Pixelate, L"Pixel"}, {IconId::CloneStamp, L"Clone"}, {IconId::Eraser, L"Eraser"},
        {IconId::Crop, L"Crop"}, {IconId::Tear, L"Tear"}, {IconId::Undo, L"Undo"},
        {IconId::Redo, L"Redo"}, {IconId::Copy, L"Copy"}, {IconId::Save, L"Save"},
        {IconId::ContactSheet, L"Strip"}, {IconId::SaveAll, L"SaveAll"}, {IconId::Gif, L"GIF"},
        {IconId::Play, L"Play"}, {IconId::Pause, L"Pause"}, {IconId::Trash, L"Trash"},
        {IconId::Grid, L"Grid"}, {IconId::Settings, L"Set"}, {IconId::Recents, L"Recents"},
        {IconId::Folder, L"Folder"}, {IconId::ColorPicker, L"Picker"}, {IconId::TransformRegion, L"Xform"},
        {IconId::Resize, L"Resize"}, {IconId::RotateCW, L"RotCW"}, {IconId::RotateCCW, L"RotCCW"},
        {IconId::Rotate180, L"Rot180"}, {IconId::FlipH, L"FlipH"}, {IconId::FlipV, L"FlipV"},
        {IconId::ResetTransform, L"Reset"}, {IconId::Print, L"Print"}, {IconId::Info, L"Info"},
        {IconId::Paste, L"Paste"}, {IconId::Fullscreen, L"Full"}, {IconId::NewSnip, L"Snip"},
        {IconId::ZoomIn, L"Zoom+"}, {IconId::ZoomOut, L"Zoom-"}, {IconId::Zoom100, L"100%"},
        {IconId::ZoomFit, L"FitPg"}, {IconId::Keyboard, L"Keys"}, {IconId::Update, L"Update"},
        {IconId::CloseIcon, L"Close"}, {IconId::SelectAllIcon, L"SelAll"}, {IconId::ArrowLeft, L"Left"},
        {IconId::ArrowRight, L"Right"}, {IconId::Layers, L"Layers"}, {IconId::Eye, L"Eye"},
        {IconId::EyeOff, L"EyeOff"}, {IconId::MoveUp, L"Up"}, {IconId::MoveDown, L"Down"},
        {IconId::Lock, L"Lock"}, {IconId::Sidebar, L"Side"}, {IconId::Search, L"Search"},
        {IconId::Bookmark, L"Bookmk"}, {IconId::SinglePage, L"Single"}, {IconId::ContinuousScroll, L"Scroll"},
        {IconId::TwoPageSpread, L"Spread"}, {IconId::FitWidth, L"FitW"}, {IconId::Moon, L"Moon"},
        {IconId::PdfDoc, L"PdfDoc"},
    };

    // 1. Verify EVERY vector icon renders visible high-contrast ink in BOTH Light & Dark themes
    //    and handles non-square bounding boxes without collapsing.
    for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
        EditorPalette::setActiveThemeMode(m);
        const UiPalette& pal = EditorPalette::current();
        const int cols = 12;
        const int rows = (static_cast<int>(std::size(kAllIcons)) + cols - 1) / cols;
        const int cellW = 72;
        const int cellH = 56;
        const int sheetW = cols * cellW;
        const int sheetH = rows * cellH;

        Microsoft::WRL::ComPtr<IWICBitmap> bmp;
        CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(sheetW, sheetH, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp)));
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt;
        CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));

        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> fg, muted, border;
        rt->CreateSolidColorBrush(pal.text, &fg);
        rt->CreateSolidColorBrush(pal.mutedText, &muted);
        rt->CreateSolidColorBrush(pal.subtleLine, &border);
        auto lblFmt = d2d.createTextFormat(10.0f, false);
        if (lblFmt) {
            lblFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            lblFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }

        rt->BeginDraw();
        rt->Clear(pal.barBg);
        for (size_t i = 0; i < std::size(kAllIcons); ++i) {
            const int col = static_cast<int>(i) % cols;
            const int row = static_cast<int>(i) / cols;
            const float x0 = static_cast<float>(col * cellW);
            const float y0 = static_cast<float>(row * cellH);
            rt->DrawRectangle(D2D1::RectF(x0, y0, x0 + cellW, y0 + cellH), border.Get(), 0.5f);
            drawVectorIcon(rt.Get(), d2d.d2dFactory(), kAllIcons[i].id,
                           centeredIconBox(x0 + cellW * 0.5f, y0 + 21.0f, IconSize::kToolbar), fg.Get());
            if (lblFmt) {
                rt->DrawTextW(kAllIcons[i].name, static_cast<UINT32>(wcslen(kAllIcons[i].name)), lblFmt.Get(),
                              D2D1::RectF(x0 + 2.0f, y0 + 36.0f, x0 + cellW - 2.0f, y0 + cellH - 2.0f), muted.Get());
            }
        }
        CHECK(SUCCEEDED(rt->EndDraw()));

        // Verify every single icon cell actually painted distinct foreground pixels
        WICRect wr{0, 0, sheetW, sheetH};
        Microsoft::WRL::ComPtr<IWICBitmapLock> lock;
        CHECK(SUCCEEDED(bmp->Lock(&wr, WICBitmapLockRead, &lock)));
        UINT stride = 0, sz = 0;
        BYTE* ptr = nullptr;
        lock->GetStride(&stride);
        lock->GetDataPointer(&sz, &ptr);
        const uint8_t bgB = ptr[0], bgG = ptr[1], bgR = ptr[2];
        for (size_t i = 0; i < std::size(kAllIcons); ++i) {
            const int col = static_cast<int>(i) % cols;
            const int row = static_cast<int>(i) / cols;
            int ink = 0;
            for (int y = row * cellH + 6; y < row * cellH + 36; ++y) {
                const BYTE* rp = ptr + static_cast<size_t>(y) * stride;
                for (int x = col * cellW + 18; x < col * cellW + 54; ++x) {
                    const int diff = std::abs(int(rp[x * 4 + 0]) - int(bgB)) +
                                     std::abs(int(rp[x * 4 + 1]) - int(bgG)) +
                                     std::abs(int(rp[x * 4 + 2]) - int(bgR));
                    if (diff > 60) ++ink;
                }
            }
            CHECK(ink >= 14);
        }

        // Optional visual inspection export when FASTSNIP_VISUAL_AUDIT_DIR is set
        if (const char* dumpDir = std::getenv("FASTSNIP_VISUAL_AUDIT_DIR"); dumpDir && dumpDir[0] != '\0') {
            FrameBuffer fb;
            fb.allocate(sheetW, sheetH);
            for (int y = 0; y < sheetH; ++y) {
                std::memcpy(fb.pixels.data() + static_cast<size_t>(y) * fb.stride,
                            ptr + static_cast<size_t>(y) * stride,
                            static_cast<size_t>(sheetW) * 4);
            }
            Exporter exp(d2d);
            const std::filesystem::path outPath =
                std::filesystem::path(dumpDir) / (m == ThemeMode::Light ? L"icons_light.png" : L"icons_dark.png");
            exp.saveBufferToFile(fb, outPath.wstring());
        }
    }

    // 2. Verify symmetrical pane toggle placement in EditorToolbar:
    //    Recents toggle is anchored on the far left edge; Layers toggle is anchored on the far right edge
    //    (right of Copy/Save and left of Settings), directly above the right-docked Layers panel.
    EditorToolbar tb(d2d);
    ToolbarState ts;
    ts.config = ToolbarConfig::defaults();
    ts.recentsOpen = true;
    ts.layersOpen = true;
    ts.canUndo = true;
    ts.canRedo = true;
    tb.layout(1200.0f, ts);
    const D2D1_RECT_F recR = tb.rectForAction(ToolbarActionKind::ToggleRecents);
    const D2D1_RECT_F layR = tb.rectForAction(ToolbarActionKind::ToggleLayers);
    const D2D1_RECT_F saveR = tb.rectForAction(ToolbarActionKind::Save);
    const D2D1_RECT_F setR = tb.rectForAction(ToolbarActionKind::OpenSettings);
    CHECK(recR.left < 20.0f);
    CHECK(layR.left > saveR.right);
    CHECK(layR.right < setR.left);

    // 3. Optional composite Light & Dark chrome showcase (EditorToolbar + PdfReaderChrome + Recents + Layers)
    if (const char* dumpDir = std::getenv("FASTSNIP_VISUAL_AUDIT_DIR"); dumpDir && dumpDir[0] != '\0') {
        PdfReaderChrome pdfChrome(d2d);
        PdfChromeState pcs;
        pcs.hasDocument = true;
        pcs.sidebarOpen = true;
        pcs.zoomMode = PdfZoomMode::FitWidth;
        pcs.currentPage1Based = 2;
        pcs.totalPages = 12;
        pcs.zoom = 1.19f;
        pdfChrome.layout(1200.0f, 800.0f, pcs);

        RecentCapturesPanel recPanel(d2d);
        LayersPanel layPanel(d2d);
        FrameBuffer dummy;
        dummy.allocate(320, 200);
        dummy.clear(40, 40, 40, 255);
        FrameDocument fd(dummy);

        for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
            EditorPalette::setActiveThemeMode(m);
            const int w = 1200, h = 420;
            Microsoft::WRL::ComPtr<IWICBitmap> bmp;
            CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp)));
            D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.0f, 96.0f);
            Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt;
            CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt)));
            rt->BeginDraw();
            rt->Clear(EditorPalette::current().windowBg);
            pdfChrome.render(rt.Get(), 1200.0f, 800.0f, pcs);
            tb.setTopOffset(52.0f);
            tb.layout(1200.0f, ts);
            tb.render(rt.Get(), ts);
            recPanel.render(rt.Get(), D2D1::RectF(0.0f, 132.0f, RecentCapturesPanel::kWidth, 420.0f));
            layPanel.render(rt.Get(), D2D1::RectF(1200.0f - LayersPanel::kWidth, 132.0f, 1200.0f, 420.0f), &fd, std::nullopt);
            CHECK(SUCCEEDED(rt->EndDraw()));

            WICRect wr{0, 0, w, h};
            Microsoft::WRL::ComPtr<IWICBitmapLock> lock;
            CHECK(SUCCEEDED(bmp->Lock(&wr, WICBitmapLockRead, &lock)));
            UINT stride = 0, sz = 0;
            BYTE* ptr = nullptr;
            lock->GetStride(&stride);
            lock->GetDataPointer(&sz, &ptr);
            FrameBuffer fb;
            fb.allocate(w, h);
            for (int y = 0; y < h; ++y) {
                std::memcpy(fb.pixels.data() + static_cast<size_t>(y) * fb.stride,
                            ptr + static_cast<size_t>(y) * stride,
                            static_cast<size_t>(w) * 4);
            }
            Exporter exp(d2d);
            const std::filesystem::path outPath =
                std::filesystem::path(dumpDir) / (m == ThemeMode::Light ? L"chrome_light.png" : L"chrome_dark.png");
            exp.saveBufferToFile(fb, outPath.wstring());
        }
    }

    EditorPalette::setActiveThemeMode(prevMode);
}

struct UiThemeTestRegistrar {
    UiThemeTestRegistrar() {
        fastsnip_test::registerTest("UiTheme: System/Light/Dark resolution, WCAG AA contrast & Light/Dark render", testThemeResolutionWcagAndLiveLightDarkRendering);
        fastsnip_test::registerTest("Settings Toolbar Icons: matching Light/Dark vector icon previews", testToolbarSettingsIconPreviewsLightDark);
        fastsnip_test::registerTest("VectorIcons & Unified Pane Chrome: all 67 icons + symmetrical pane toggles", testVectorIconCatalogAndUnifiedPaneChrome);
    }
} g_uiThemeTestRegistrar;

} // namespace
