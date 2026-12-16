#include "render/D2DContext.h"
#include "ui/EditorTheme.h"
#include "ui/EditorToolbar.h"
#include "ui/SettingsWindow.h"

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

struct UiThemeTestRegistrar {
    UiThemeTestRegistrar() {
        fastsnip_test::registerTest("UiTheme: System/Light/Dark resolution, WCAG AA contrast & Light/Dark render", testThemeResolutionWcagAndLiveLightDarkRendering);
        fastsnip_test::registerTest("Settings Toolbar Icons: matching Light/Dark vector icon previews", testToolbarSettingsIconPreviewsLightDark);
    }
} g_uiThemeTestRegistrar;

} // namespace
