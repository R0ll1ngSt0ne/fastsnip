#pragma once

#include <atomic>
#include <objidl.h>
#include <propsys.h>
#include <thumbcache.h>
#include <windows.h>
#include <wrl/client.h>

namespace fastsnip::shellext {

extern std::atomic<long> g_dllRefCount;

// Native COM IThumbnailProvider + IInitializeWithStream handler for .fsnip layered capture files.
// Runs safely inside Windows Explorer's isolated dllhost.exe surrogate with zero admin privileges
// and zero external runtime DLL dependencies.
class FsnipThumbnailProvider final : public IInitializeWithStream, public IThumbnailProvider {
public:
    FsnipThumbnailProvider() noexcept;
    ~FsnipThumbnailProvider() noexcept;

    FsnipThumbnailProvider(const FsnipThumbnailProvider&) = delete;
    FsnipThumbnailProvider& operator=(const FsnipThumbnailProvider&) = delete;

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    IFACEMETHODIMP_(ULONG) AddRef() override;
    IFACEMETHODIMP_(ULONG) Release() override;

    // IInitializeWithStream
    IFACEMETHODIMP Initialize(IStream* pstream, DWORD grfMode) override;

    // IThumbnailProvider
    IFACEMETHODIMP GetThumbnail(UINT cx, HBITMAP* phbmp, WTS_ALPHATYPE* pdwAlpha) override;

private:
    std::atomic<long> refCount_{1};
    Microsoft::WRL::ComPtr<IStream> stream_;
};

} // namespace fastsnip::shellext
