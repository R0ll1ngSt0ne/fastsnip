#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "ui/SettingsWindow.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>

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
namespace fs = std::filesystem;

void testSettingsAllFourTabsRenderCleanly() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    SettingsWindow sw(GetModuleHandleW(nullptr), d2d);
    Exporter exp(d2d);

    AppConfig cfg;
    cfg.autoSave.folderPath = L"C:\\Users\\micha\\Pictures\\FastSnip";
    cfg.autoSave.format = AutoSaveFormat::LayeredFsnip;
    cfg.autoSave.burstMode = BurstAutoSaveMode::SubfolderPngs;
    FolderUsageStats stats;
    stats.captureCount = 42;
    stats.totalBytes = 128ULL * 1024ULL * 1024ULL;

    const char* dumpDirEnv = std::getenv("FASTSNIP_DUMP_UI_QA");
    const std::pair<SettingsCategory, const wchar_t*> tabs[] = {
        {SettingsCategory::GeneralCapture, L"settings_tab1_general.png"},
        {SettingsCategory::AutoSaveQueue, L"settings_tab2_autosave.png"},
        {SettingsCategory::RetentionCleanup, L"settings_tab3_retention.png"},
        {SettingsCategory::UpdatesAbout, L"settings_tab4_updates.png"},
    };

    const int w = 884;
    const int h = 670;
    for (const auto& [cat, fname] : tabs) {
        sw.setStateForPreview(cfg, true, true, L"1.3.2", L"1.4.0", cat, stats);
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
        CHECK(fb.isValid());

        if (dumpDirEnv && *dumpDirEnv) {
            fs::path outDir(dumpDirEnv);
            std::error_code ec;
            fs::create_directories(outDir, ec);
            FrameDocument tmpDoc(std::move(fb));
            CHECK(exp.saveFrameToFile(tmpDoc, (outDir / fname).wstring()));
        }
    }
}

void testSettingsClickSurvivesReentrantRender() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    SettingsWindow sw(GetModuleHandleW(nullptr), d2d);

    constexpr int w = 884;
    constexpr int h = 670;
    Microsoft::WRL::ComPtr<IWICBitmap> wicBmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wicBmp)));
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt;
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &rt)));

    bool viewerRegCalled = false;
    bool openDefaultsCalled = false;
    SettingsCallbacks cb;
    cb.onViewerRegistryToggled = [&](bool enable) {
        viewerRegCalled = enable;
        // Simulate re-entrant WM_PAINT clearing and rebuilding hits_ mid-callback!
        rt->BeginDraw();
        sw.renderToTarget(rt.Get(), w, h, false);
        CHECK(SUCCEEDED(rt->EndDraw()));
    };
    cb.onOpenDefaultAppsSettings = [&]() {
        openDefaultsCalled = true;
        // Simulate ShellExecuteW pumping WM_PAINT/WM_MOUSELEAVE mid-callback!
        rt->BeginDraw();
        sw.renderToTarget(rt.Get(), w, h, false);
        CHECK(SUCCEEDED(rt->EndDraw()));
    };
    sw.setCallbacks(std::move(cb));

    AppConfig cfg;
    FolderUsageStats stats;
    sw.setStateForPreview(cfg, true, true, L"2.0.0", L"", SettingsCategory::GeneralCapture, stats);

    rt->BeginDraw();
    sw.renderToTarget(rt.Get(), w, h, false);
    CHECK(SUCCEEDED(rt->EndDraw()));

    // Click hitId 106 ("Set as Default Image Viewer...") and verify it survives re-entrant hits_ rebuilds
    // and safely runs ctx.showToast afterwards without throwing std::bad_function_call!
    auto btnRect = sw.hitRectForId(106);
    CHECK(btnRect.has_value());
    CHECK(sw.dispatchClickAt((btnRect->left + btnRect->right) * 0.5f, (btnRect->top + btnRect->bottom) * 0.5f));
    CHECK(viewerRegCalled);
    CHECK(openDefaultsCalled);
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("SettingsWindow renders all 4 tabs cleanly", testSettingsAllFourTabsRenderCleanly);
        fastsnip_test::registerTest("SettingsWindow click callback survives re-entrant render", testSettingsClickSurvivesReentrantRender);
    }
} gReg;

} // namespace
