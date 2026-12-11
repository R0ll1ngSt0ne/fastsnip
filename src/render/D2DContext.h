#pragma once

#include <d2d1_1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace fastsnip {

class D2DContext {
public:
    D2DContext() = default;
    ~D2DContext() = default;

    D2DContext(const D2DContext&) = delete;
    D2DContext& operator=(const D2DContext&) = delete;

    bool initialize();

    ID2D1Factory1* d2dFactory() const noexcept { return d2dFactory_.Get(); }
    IDWriteFactory* dwriteFactory() const noexcept { return dwriteFactory_.Get(); }
    IWICImagingFactory* wicFactory() const noexcept { return wicFactory_.Get(); }

    Microsoft::WRL::ComPtr<IDWriteTextFormat> createTextFormat(
        float fontSize,
        bool bold = false,
        const wchar_t* fontFamily = L"Segoe UI") const;

private:
    Microsoft::WRL::ComPtr<ID2D1Factory1> d2dFactory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<IWICImagingFactory> wicFactory_;
};

} // namespace fastsnip
