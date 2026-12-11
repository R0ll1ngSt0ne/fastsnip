#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "shellext/FsnipShellExtGuids.h"
#include "storage/LayeredDocumentIO.h"

#include <filesystem>
#include <fstream>
#include <functional>
#include <propsys.h>
#include <shlwapi.h>
#include <stdexcept>
#include <string>
#include <thumbcache.h>
#include <vector>
#include <windows.h>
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

struct TempDirGuard {
    fs::path path;
    explicit TempDirGuard(const wchar_t* tag) {
        path = fs::temp_directory_path() / (std::wstring(L"fastsnip_shellext_") + tag);
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path, ec);
    }
    ~TempDirGuard() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

FrameBuffer makeSolidFrame(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    FrameBuffer fb;
    fb.allocate(w, h);
    fb.clear(b, g, r, 255);
    return fb;
}

using PfnDllGetClassObject = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
using PfnDllCanUnloadNow = HRESULT(STDAPICALLTYPE*)();

void testShellExtensionThumbnailProvider() {
    TempDirGuard tmp(L"thumb_test");

    // 1. Save an annotated .fsnip (400x200 blue canvas with a thick bright-red center rect)
    D2DContext d2d;
    CHECK(d2d.initialize());
    CaptureDocument doc;
    doc.loadFrames({makeSolidFrame(400, 200, 20, 40, 210)}, 30);
    Annotation box;
    box.kind = AnnotationKind::Rect;
    box.color = {255, 30, 30, 255};
    box.filled = true;
    box.strokeWidth = 10.0f;
    box.start = {100.0f, 40.0f};
    box.end = {300.0f, 160.0f};
    doc.activeFrame().addAnnotation(box);

    const fs::path fsnipPath = tmp.path / L"annotated_preview.fsnip";
    CHECK(LayeredDocumentIO::save(d2d, doc, fsnipPath.wstring()));

    // 2. Also save an unannotated 400x200 .fsnip to exercise the high-res PNG path
    CaptureDocument plainDoc;
    plainDoc.loadFrames({makeSolidFrame(400, 200, 30, 210, 80)}, 30);
    const fs::path plainPath = tmp.path / L"plain_preview.fsnip";
    CHECK(LayeredDocumentIO::save(d2d, plainDoc, plainPath.wstring()));

    // 3. Load FastSnipShellExt.dll directly beside fastsnip_tests.exe
    wchar_t exePath[MAX_PATH] = {};
    CHECK(GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0);
    const fs::path dllPath = fs::path(exePath).parent_path() / shellext::kShellExtDllName;
    CHECK(fs::exists(dllPath));

    HMODULE hDll = LoadLibraryW(dllPath.c_str());
    CHECK(hDll != nullptr);

    auto pGetClassObject = reinterpret_cast<PfnDllGetClassObject>(GetProcAddress(hDll, "DllGetClassObject"));
    auto pCanUnloadNow = reinterpret_cast<PfnDllCanUnloadNow>(GetProcAddress(hDll, "DllCanUnloadNow"));
    CHECK(pGetClassObject != nullptr && pCanUnloadNow != nullptr);
    CHECK(pCanUnloadNow() == S_OK);

    {
        ComPtr<IClassFactory> factory;
        CHECK(SUCCEEDED(pGetClassObject(shellext::kThumbnailProviderClsid, IID_PPV_ARGS(&factory))));
        CHECK(factory != nullptr);
        CHECK(pCanUnloadNow() == S_FALSE);

        // Helper to invoke IInitializeWithStream + IThumbnailProvider::GetThumbnail
        auto renderThumb = [&](const fs::path& filePath, UINT cx, int& outW, int& outH, uint32_t& centerBgra) -> HRESULT {
            ComPtr<IInitializeWithStream> initStream;
            CHECK(SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&initStream))));
            ComPtr<IThumbnailProvider> provider;
            CHECK(SUCCEEDED(initStream.As(&provider)));

            ComPtr<IStream> strm;
            CHECK(SUCCEEDED(SHCreateStreamOnFileEx(
                filePath.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE, FILE_ATTRIBUTE_NORMAL, FALSE, nullptr, &strm)));
            CHECK(SUCCEEDED(initStream->Initialize(strm.Get(), STGM_READ)));
            // Second Initialize call MUST fail with ERROR_ALREADY_INITIALIZED per Windows Shell contract
            CHECK(initStream->Initialize(strm.Get(), STGM_READ) == HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED));

            HBITMAP hbmp = nullptr;
            WTS_ALPHATYPE alpha = WTSAT_UNKNOWN;
            const HRESULT hr = provider->GetThumbnail(cx, &hbmp, &alpha);
            if (FAILED(hr)) return hr;
            CHECK(hbmp != nullptr);
            CHECK(alpha == WTSAT_ARGB || alpha == WTSAT_RGB);

            BITMAP bm{};
            CHECK(GetObjectW(hbmp, sizeof(bm), &bm) == sizeof(bm));
            outW = bm.bmWidth;
            outH = bm.bmHeight;
            CHECK(outW > 0 && outH > 0);
            CHECK(bm.bmBits != nullptr);
            const auto* px = static_cast<const uint8_t*>(bm.bmBits);
            const size_t midIdx = (static_cast<size_t>(outH / 2) * static_cast<size_t>(outW) + static_cast<size_t>(outW / 2)) * 4u;
            centerBgra = static_cast<uint32_t>(px[midIdx + 0]) |
                         (static_cast<uint32_t>(px[midIdx + 1]) << 8) |
                         (static_cast<uint32_t>(px[midIdx + 2]) << 16) |
                         (static_cast<uint32_t>(px[midIdx + 3]) << 24);
            DeleteObject(hbmp);
            return S_OK;
        };

        // Annotated 256px request: aspect 2:1 -> 256x128, center pixel has red tint from filled rect!
        int w = 0, h = 0;
        uint32_t center = 0;
        CHECK(SUCCEEDED(renderThumb(fsnipPath, 256, w, h, center)));
        CHECK(w == 256 && h == 128);
        const uint8_t centerR = static_cast<uint8_t>((center >> 16) & 0xFF);
        const uint8_t centerB = static_cast<uint8_t>(center & 0xFF);
        CHECK(centerR > 60 && centerB > 120); // Translucent red fill over blue base

        // Smaller icon request (96px): downscales cleanly to 96x48
        CHECK(SUCCEEDED(renderThumb(fsnipPath, 96, w, h, center)));
        CHECK(w == 96 && h == 48);

        // Plain green .fsnip at 256px: crisp green center pixel
        CHECK(SUCCEEDED(renderThumb(plainPath, 256, w, h, center)));
        CHECK(w == 256 && h == 128);
        CHECK(((center >> 8) & 0xFF) > 190);

        // Corrupted / non-fsnip file MUST fail gracefully without crashing
        const fs::path badPath = tmp.path / L"not_an_fsnip.fsnip";
        {
            std::ofstream ofs(badPath, std::ios::binary);
            ofs << "NOT_FSNIP_DATA";
        }
        CHECK(FAILED(renderThumb(badPath, 256, w, h, center)));
    }

    // All COM interfaces released -> DllCanUnloadNow MUST return S_OK (zero leaks!)
    CHECK(pCanUnloadNow() == S_OK);
    FreeLibrary(hDll);
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("Windows Explorer .fsnip COM IThumbnailProvider DLL", testShellExtensionThumbnailProvider);
    }
} gReg;

} // namespace
