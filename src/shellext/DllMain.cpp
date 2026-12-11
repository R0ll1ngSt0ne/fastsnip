#include "shellext/FsnipShellExtGuids.h"
#include "shellext/FsnipThumbnailProvider.h"

#include <atomic>
#include <new>
#include <shlobj.h>
#include <string>
#include <windows.h>

namespace fastsnip::shellext {

std::atomic<long> g_dllRefCount{0};

namespace {

HMODULE g_hModule = nullptr;

class FsnipClassFactory final : public IClassFactory {
public:
    FsnipClassFactory() noexcept {
        g_dllRefCount.fetch_add(1, std::memory_order_relaxed);
    }

    ~FsnipClassFactory() noexcept {
        g_dllRefCount.fetch_sub(1, std::memory_order_acq_rel);
    }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    IFACEMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(refCount_.fetch_add(1, std::memory_order_relaxed) + 1);
    }

    IFACEMETHODIMP_(ULONG) Release() override {
        const long next = refCount_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (next == 0) delete this;
        return static_cast<ULONG>(next);
    }

    IFACEMETHODIMP CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (pUnkOuter != nullptr) return CLASS_E_NOAGGREGATION;

        auto* provider = new (std::nothrow) FsnipThumbnailProvider();
        if (!provider) return E_OUTOFMEMORY;

        const HRESULT hr = provider->QueryInterface(riid, ppv);
        provider->Release();
        return hr;
    }

    IFACEMETHODIMP LockServer(BOOL fLock) override {
        if (fLock) {
            g_dllRefCount.fetch_add(1, std::memory_order_relaxed);
        } else {
            g_dllRefCount.fetch_sub(1, std::memory_order_acq_rel);
        }
        return S_OK;
    }

private:
    std::atomic<long> refCount_{1};
};

bool writeHkcuString(const std::wstring& subkey, const wchar_t* valueName, const std::wstring& data) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    const LONG rc = RegSetValueExW(
        hKey,
        valueName,
        0,
        REG_SZ,
        reinterpret_cast<const BYTE*>(data.c_str()),
        static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}

bool writeHkcuDword(const std::wstring& subkey, const wchar_t* valueName, DWORD data) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    const LONG rc = RegSetValueExW(
        hKey,
        valueName,
        0,
        REG_DWORD,
        reinterpret_cast<const BYTE*>(&data),
        sizeof(DWORD));
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}

} // namespace

} // namespace fastsnip::shellext

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID /*reserved*/) {
    if (reason == DLL_PROCESS_ATTACH) {
        fastsnip::shellext::g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}

STDAPI DllCanUnloadNow() {
    return fastsnip::shellext::g_dllRefCount.load(std::memory_order_acquire) == 0 ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (!IsEqualCLSID(rclsid, fastsnip::shellext::kThumbnailProviderClsid)) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }

    auto* factory = new (std::nothrow) fastsnip::shellext::FsnipClassFactory();
    if (!factory) return E_OUTOFMEMORY;

    const HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

// Per-user (HKCU\Software\Classes) COM registration — zero administrator privileges required!
STDAPI DllRegisterServer() {
    wchar_t dllPath[MAX_PATH] = {};
    if (GetModuleFileNameW(fastsnip::shellext::g_hModule, dllPath, MAX_PATH) == 0) {
        return E_FAIL;
    }

    using namespace fastsnip::shellext;
    const std::wstring clsidKey = std::wstring(L"Software\\Classes\\CLSID\\") + kThumbnailProviderClsidStr;
    const std::wstring inprocKey = clsidKey + L"\\InprocServer32";
    const std::wstring extShellEx = std::wstring(L"Software\\Classes\\.fsnip\\ShellEx\\") + kThumbnailShellExGuidStr;
    const std::wstring progShellEx = std::wstring(L"Software\\Classes\\FastSnip.Document\\ShellEx\\") + kThumbnailShellExGuidStr;

    bool ok = true;
    ok = ok && writeHkcuString(L"Software\\Classes\\.fsnip", L"PerceivedType", L"image");
    ok = ok && writeHkcuString(L"Software\\Classes\\.fsnip", L"Content Type", L"image/x-fastsnip");
    ok = ok && writeHkcuString(clsidKey, nullptr, L"FastSnip Thumbnail Provider");
    ok = ok && writeHkcuDword(clsidKey, L"DisableProcessIsolation", 1u);
    ok = ok && writeHkcuString(inprocKey, nullptr, dllPath);
    ok = ok && writeHkcuString(inprocKey, L"ThreadingModel", L"Apartment");
    ok = ok && writeHkcuString(extShellEx, nullptr, kThumbnailProviderClsidStr);
    ok = ok && writeHkcuString(progShellEx, nullptr, kThumbnailProviderClsidStr);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return ok ? S_OK : E_FAIL;
}

STDAPI DllUnregisterServer() {
    using namespace fastsnip::shellext;
    const std::wstring clsidKey = std::wstring(L"Software\\Classes\\CLSID\\") + kThumbnailProviderClsidStr;
    const std::wstring extShellEx = std::wstring(L"Software\\Classes\\.fsnip\\ShellEx\\") + kThumbnailShellExGuidStr;
    const std::wstring progShellEx = std::wstring(L"Software\\Classes\\FastSnip.Document\\ShellEx\\") + kThumbnailShellExGuidStr;

    RegDeleteTreeW(HKEY_CURRENT_USER, clsidKey.c_str());
    RegDeleteTreeW(HKEY_CURRENT_USER, extShellEx.c_str());
    RegDeleteTreeW(HKEY_CURRENT_USER, progShellEx.c_str());
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}
