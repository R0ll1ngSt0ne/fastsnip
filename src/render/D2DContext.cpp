#include "render/D2DContext.h"

namespace fastsnip {

bool D2DContext::initialize() {
    if (d2dFactory_ && dwriteFactory_ && wicFactory_) return true;

    D2D1_FACTORY_OPTIONS opts{};
#ifdef _DEBUG
    opts.debugLevel = D2D1_DEBUG_LEVEL_NONE;
#endif
    HRESULT hr = D2D1CreateFactory(
        D2D1_FACTORY_TYPE_MULTI_THREADED,
        __uuidof(ID2D1Factory1),
        &opts,
        reinterpret_cast<void**>(d2dFactory_.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) return false;

    hr = DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED,
        __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(dwriteFactory_.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) return false;

    hr = CoCreateInstance(
        CLSID_WICImagingFactory2,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(wicFactory_.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) {
        hr = CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(wicFactory_.ReleaseAndGetAddressOf()));
        if (FAILED(hr)) return false;
    }

    return true;
}

Microsoft::WRL::ComPtr<IDWriteTextFormat> D2DContext::createTextFormat(
    float fontSize,
    bool bold,
    const wchar_t* fontFamily) const {
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt;
    if (!dwriteFactory_) return fmt;
    dwriteFactory_->CreateTextFormat(
        fontFamily,
        nullptr,
        bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        fontSize,
        L"en-us",
        &fmt);
    return fmt;
}

} // namespace fastsnip
