#include "shellext/FsnipThumbnailProvider.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>
#include <wincodec.h>

namespace fastsnip::shellext {

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t kFsnipMagic = 0x504E5346u; // 'FSNP'
constexpr uint32_t kMaxPngBytes = 64u * 1024u * 1024u;

bool readExact(IStream* stream, void* dst, size_t totalBytes) {
    if (!stream) return false;
    auto* out = static_cast<uint8_t*>(dst);
    size_t remaining = totalBytes;
    while (remaining > 0) {
        const ULONG chunk = static_cast<ULONG>(std::min<size_t>(remaining, 1024u * 1024u));
        ULONG got = 0;
        const HRESULT hr = stream->Read(out, chunk, &got);
        if (FAILED(hr) || got == 0) return false;
        out += got;
        remaining -= got;
    }
    return true;
}

template <typename T>
bool readPod(IStream* stream, T& v) {
    return readExact(stream, &v, sizeof(T));
}

bool createTopDownDibFromPbgra(
    int w,
    int h,
    const uint8_t* pbgra,
    HBITMAP* outBmp,
    WTS_ALPHATYPE* outAlpha) {
    if (w <= 0 || h <= 0 || !pbgra || !outBmp || !outAlpha) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // Top-down 32bpp DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hbmp = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hbmp || !bits) {
        if (hbmp) DeleteObject(hbmp);
        return false;
    }

    const size_t totalPx = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::memcpy(bits, pbgra, totalPx * 4u);

    bool hasTransparency = false;
    for (size_t i = 0; i < totalPx; ++i) {
        if (pbgra[i * 4u + 3u] < 255u) {
            hasTransparency = true;
            break;
        }
    }

    *outBmp = hbmp;
    *outAlpha = hasTransparency ? WTSAT_ARGB : WTSAT_RGB;
    return true;
}

bool scalePbgraToFit(
    IWICImagingFactory* wic,
    const uint8_t* srcPixels,
    int srcW,
    int srcH,
    UINT maxSide,
    std::vector<uint8_t>& outPixels,
    int& outW,
    int& outH) {
    if (!wic || !srcPixels || srcW <= 0 || srcH <= 0 || maxSide == 0) return false;

    const float scale = std::min(1.0f, static_cast<float>(maxSide) / static_cast<float>(std::max(srcW, srcH)));
    const UINT dstW = std::max(1u, static_cast<UINT>(static_cast<float>(srcW) * scale));
    const UINT dstH = std::max(1u, static_cast<UINT>(static_cast<float>(srcH) * scale));

    ComPtr<IWICBitmap> bmp;
    const UINT srcStride = static_cast<UINT>(srcW) * 4u;
    const UINT srcSize = srcStride * static_cast<UINT>(srcH);
    if (FAILED(wic->CreateBitmapFromMemory(
            static_cast<UINT>(srcW),
            static_cast<UINT>(srcH),
            GUID_WICPixelFormat32bppPBGRA,
            srcStride,
            srcSize,
            const_cast<BYTE*>(srcPixels),
            &bmp))) {
        return false;
    }

    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(wic->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(bmp.Get(), dstW, dstH, WICBitmapInterpolationModeFant))) {
        return false;
    }

    outW = static_cast<int>(dstW);
    outH = static_cast<int>(dstH);
    outPixels.resize(static_cast<size_t>(dstW) * static_cast<size_t>(dstH) * 4u);
    return SUCCEEDED(scaler->CopyPixels(
        nullptr,
        dstW * 4u,
        static_cast<UINT>(outPixels.size()),
        outPixels.data()));
}

bool decodeAndScalePngToPbgra(
    IWICImagingFactory* wic,
    const std::vector<uint8_t>& pngBytes,
    UINT maxSide,
    std::vector<uint8_t>& outPixels,
    int& outW,
    int& outH) {
    if (!wic || pngBytes.empty() || maxSide == 0) return false;

    ComPtr<IWICStream> memStream;
    if (FAILED(wic->CreateStream(&memStream))) return false;
    if (FAILED(memStream->InitializeFromMemory(
            const_cast<BYTE*>(pngBytes.data()),
            static_cast<DWORD>(pngBytes.size())))) {
        return false;
    }

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic->CreateDecoderFromStream(
            memStream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder))) {
        return false;
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return false;

    UINT srcW = 0, srcH = 0;
    if (FAILED(frame->GetSize(&srcW, &srcH)) || srcW == 0 || srcH == 0) return false;

    ComPtr<IWICBitmapSource> source = frame;
    UINT dstW = srcW;
    UINT dstH = srcH;
    if (srcW > maxSide || srcH > maxSide) {
        const float scale = static_cast<float>(maxSide) / static_cast<float>(std::max(srcW, srcH));
        dstW = std::max(1u, static_cast<UINT>(static_cast<float>(srcW) * scale));
        dstH = std::max(1u, static_cast<UINT>(static_cast<float>(srcH) * scale));

        ComPtr<IWICBitmapScaler> scaler;
        if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) &&
            SUCCEEDED(scaler->Initialize(frame.Get(), dstW, dstH, WICBitmapInterpolationModeFant))) {
            source = scaler;
        } else {
            dstW = srcW;
            dstH = srcH;
        }
    }

    ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(&conv))) return false;
    if (FAILED(conv->Initialize(
            source.Get(),
            GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeCustom))) {
        return false;
    }

    outW = static_cast<int>(dstW);
    outH = static_cast<int>(dstH);
    outPixels.resize(static_cast<size_t>(dstW) * static_cast<size_t>(dstH) * 4u);
    return SUCCEEDED(conv->CopyPixels(
        nullptr,
        dstW * 4u,
        static_cast<UINT>(outPixels.size()),
        outPixels.data()));
}

} // namespace

FsnipThumbnailProvider::FsnipThumbnailProvider() noexcept {
    g_dllRefCount.fetch_add(1, std::memory_order_relaxed);
}

FsnipThumbnailProvider::~FsnipThumbnailProvider() noexcept {
    g_dllRefCount.fetch_sub(1, std::memory_order_acq_rel);
}

IFACEMETHODIMP FsnipThumbnailProvider::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IThumbnailProvider)) {
        *ppv = static_cast<IThumbnailProvider*>(this);
    } else if (IsEqualIID(riid, IID_IInitializeWithStream)) {
        *ppv = static_cast<IInitializeWithStream*>(this);
    } else {
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

IFACEMETHODIMP_(ULONG) FsnipThumbnailProvider::AddRef() {
    return static_cast<ULONG>(refCount_.fetch_add(1, std::memory_order_relaxed) + 1);
}

IFACEMETHODIMP_(ULONG) FsnipThumbnailProvider::Release() {
    const long next = refCount_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) {
        delete this;
    }
    return static_cast<ULONG>(next);
}

IFACEMETHODIMP FsnipThumbnailProvider::Initialize(IStream* pstream, DWORD /*grfMode*/) {
    if (!pstream) return E_INVALIDARG;
    if (stream_) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
    stream_ = pstream;
    return S_OK;
}

IFACEMETHODIMP FsnipThumbnailProvider::GetThumbnail(UINT cx, HBITMAP* phbmp, WTS_ALPHATYPE* pdwAlpha) {
    if (!phbmp || !pdwAlpha) return E_POINTER;
    *phbmp = nullptr;
    *pdwAlpha = WTSAT_UNKNOWN;
    if (!stream_) return E_UNEXPECTED;
    if (cx == 0) return E_INVALIDARG;

    LARGE_INTEGER zero{};
    if (FAILED(stream_->Seek(zero, STREAM_SEEK_SET, nullptr))) {
        return E_FAIL;
    }

    // 1. Parse .fsnip v1/v2/v3/v4 header
    uint32_t magic = 0, ver = 0, frameCount = 0;
    int32_t fps = 30;
    if (!readPod(stream_.Get(), magic) || !readPod(stream_.Get(), ver) ||
        !readPod(stream_.Get(), frameCount) || !readPod(stream_.Get(), fps)) {
        return E_FAIL;
    }
    if (magic != kFsnipMagic || ver < 1u || ver > 4u || frameCount == 0 || frameCount > 512u) {
        return E_FAIL;
    }

    // 2. Read embedded premultiplied BGRA preview thumbnail (already includes all annotations & torn edges!)
    int32_t tw = 0, th = 0;
    uint32_t tBytes = 0;
    if (!readPod(stream_.Get(), tw) || !readPod(stream_.Get(), th) || !readPod(stream_.Get(), tBytes)) {
        return E_FAIL;
    }

    std::vector<uint8_t> thumbPixels;
    bool hasValidEmbedded = false;
    if (tw > 0 && th > 0 && tw <= 512 && th <= 512 &&
        tBytes == static_cast<uint32_t>(tw) * static_cast<uint32_t>(th) * 4u) {
        thumbPixels.resize(tBytes);
        if (!readExact(stream_.Get(), thumbPixels.data(), tBytes)) {
            return E_FAIL;
        }
        hasValidEmbedded = true;
    } else if (tBytes > 0) {
        if (tBytes > 16u * 1024u * 1024u) return E_FAIL;
        LARGE_INTEGER skip{};
        skip.QuadPart = static_cast<LONGLONG>(tBytes);
        if (FAILED(stream_->Seek(skip, STREAM_SEEK_CUR, nullptr))) return E_FAIL;
    }

    ComPtr<IWICImagingFactory> wic;
    auto ensureWic = [&]() -> IWICImagingFactory* {
        if (!wic) {
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
        }
        return wic.Get();
    };

    // 3. If the embedded thumbnail is smaller than requested `cx` (e.g. legacy 144x90 .fsnip file when
    // Explorer requests 256px Extra Large Icons), inspect Frame 0: if it has no tear borders and no
    // annotations, decode full-resolution Frame 0 PNG directly for razor-sharp 256px Explorer previews!
    const bool wantsHigherRes = !hasValidEmbedded || (static_cast<UINT>(std::max(tw, th)) < cx);
    if (wantsHigherRes) {
        uint64_t tsUs = 0;
        int32_t vx = 0, vy = 0, vw = 0, vh = 0;
        uint32_t pngSize = 0;
        if (readPod(stream_.Get(), tsUs) &&
            readPod(stream_.Get(), vx) && readPod(stream_.Get(), vy) &&
            readPod(stream_.Get(), vw) && readPod(stream_.Get(), vh) &&
            readPod(stream_.Get(), pngSize) && pngSize > 0 && pngSize <= kMaxPngBytes) {
            std::vector<uint8_t> pngBytes(pngSize);
            uint8_t tbFlags = 0;
            float toothSize = 0.0f, toothDepth = 0.0f;
            uint32_t seed = 0;
            int32_t nextStep = 1;
            int32_t xfRot = 0, xfW = 0, xfH = 0;
            uint8_t xfFlags = 0;
            uint32_t annCount = 0;
            bool metaOk = readExact(stream_.Get(), pngBytes.data(), pngSize) &&
                          readPod(stream_.Get(), tbFlags) && readPod(stream_.Get(), toothSize) &&
                          readPod(stream_.Get(), toothDepth) && readPod(stream_.Get(), seed) &&
                          readPod(stream_.Get(), nextStep);
            if (metaOk && ver >= 3u) {
                metaOk = readPod(stream_.Get(), xfRot) && readPod(stream_.Get(), xfFlags) &&
                         readPod(stream_.Get(), xfW) && readPod(stream_.Get(), xfH);
            }
            const bool transformIdentity = (ver < 3u) ||
                (((xfRot % 4) == 0) && ((xfFlags & 3u) == 0u) && xfW <= 0 && xfH <= 0);
            if (metaOk && readPod(stream_.Get(), annCount)) {
                if (!hasValidEmbedded || (tbFlags == 0 && annCount == 0 && transformIdentity)) {
                    std::vector<uint8_t> decoded;
                    int dw = 0, dh = 0;
                    if (decodeAndScalePngToPbgra(ensureWic(), pngBytes, cx, decoded, dw, dh)) {
                        if (createTopDownDibFromPbgra(dw, dh, decoded.data(), phbmp, pdwAlpha)) {
                            return S_OK;
                        }
                    }
                }
            }
        }
    }

    if (!hasValidEmbedded) {
        return E_FAIL;
    }

    // 4. Return embedded rendered thumbnail (scaled down cleanly if Explorer asked for a smaller icon size;
    // never stretched up if smaller than cx, per Windows IThumbnailProvider contract).
    if (static_cast<UINT>(std::max(tw, th)) > cx) {
        std::vector<uint8_t> scaled;
        int sw = 0, sh = 0;
        if (scalePbgraToFit(ensureWic(), thumbPixels.data(), tw, th, cx, scaled, sw, sh)) {
            if (createTopDownDibFromPbgra(sw, sh, scaled.data(), phbmp, pdwAlpha)) {
                return S_OK;
            }
        }
    }

    return createTopDownDibFromPbgra(tw, th, thumbPixels.data(), phbmp, pdwAlpha) ? S_OK : E_FAIL;
}

} // namespace fastsnip::shellext
