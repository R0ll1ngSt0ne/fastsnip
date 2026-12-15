#include "app/AppConfig.h"
#include "app/ElevationService.h"
#include "render/D2DContext.h"
#include "ui/EditorTheme.h"
#include "ui/SettingsWindow.h"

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

void testScheduledTaskXmlGenerationAndEscaping() {
    const std::wstring xml = ElevationService::buildScheduledTaskXml(
        L"C:\\Users\\A&B\\Programs\\FastSnip\\FastSnip.exe",
        L"PC\\Dev<User>");

    CHECK(xml.find(L"<RunLevel>HighestAvailable</RunLevel>") != std::wstring::npos);
    CHECK(xml.find(L"<LogonType>InteractiveToken</LogonType>") != std::wstring::npos);
    CHECK(xml.find(L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit>") != std::wstring::npos);
    CHECK(xml.find(L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>") != std::wstring::npos);
    CHECK(xml.find(L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>") != std::wstring::npos);
    CHECK(xml.find(L"<LogonTrigger>") != std::wstring::npos);
    CHECK(xml.find(L"<Command>C:\\Users\\A&amp;B\\Programs\\FastSnip\\FastSnip.exe</Command>") != std::wstring::npos);
    CHECK(xml.find(L"<WorkingDirectory>C:\\Users\\A&amp;B\\Programs\\FastSnip</WorkingDirectory>") != std::wstring::npos);
    CHECK(xml.find(L"<UserId>PC\\Dev&lt;User&gt;</UserId>") != std::wstring::npos);
}

void testExecutablePathAndMutexHandoffHelper() {
    const std::wstring exe = ElevationService::currentExecutablePath();
    CHECK(!exe.empty());
    std::error_code ec;
    CHECK(std::filesystem::exists(exe, ec));

    // Unused mutex name should return immediately without waiting
    CHECK(ElevationService::waitForInstanceHandoff(L"Local\\FastSnipNonExistentTestMutex_98765", 200));
}

void testSettingsWindowRendersElevatedAndStandardStates() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    Microsoft::WRL::ComPtr<IWICBitmap> wicBmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(900, 720, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wicBmp)));
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt;
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &rt)));

    SettingsWindow win(GetModuleHandleW(nullptr), d2d);
    AppConfig cfg;
    cfg.runElevated = true;
    FolderUsageStats stats{};

    for (ThemeMode mode : {ThemeMode::Dark, ThemeMode::Light}) {
        EditorPalette::setActiveThemeMode(mode);
        for (bool elevated : {false, true}) {
            win.setStateForPreview(cfg, true, true, L"1.10.0", L"", SettingsCategory::GeneralCapture, stats, elevated);
            rt->BeginDraw();
            win.renderToTarget(rt.Get(), 900, 720, false);
            CHECK(SUCCEEDED(rt->EndDraw()));
        }
    }
    EditorPalette::setActiveThemeMode(ThemeMode::System);
}

struct RegisterElevationServiceTests {
    RegisterElevationServiceTests() {
        fastsnip_test::registerTest("ElevationService: Task Scheduler XML attributes & XML escaping", testScheduledTaskXmlGenerationAndEscaping);
        fastsnip_test::registerTest("ElevationService: executable path lookup & non-blocking mutex handoff", testExecutablePathAndMutexHandoffHelper);
        fastsnip_test::registerTest("ElevationService: SettingsWindow renders elevated & standard modes cleanly", testSettingsWindowRendersElevatedAndStandardStates);
    }
} gRegisterElevationServiceTests;

} // namespace
