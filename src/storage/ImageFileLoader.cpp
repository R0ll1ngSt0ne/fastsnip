#include "storage/ImageFileLoader.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <iomanip>
#include <propvarutil.h>
#include <sstream>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

struct ScopedPropVariant {
    PROPVARIANT value{};
    ScopedPropVariant() { PropVariantInit(&value); }
    ~ScopedPropVariant() { PropVariantClear(&value); }
    ScopedPropVariant(const ScopedPropVariant&) = delete;
    ScopedPropVariant& operator=(const ScopedPropVariant&) = delete;
};

std::wstring toLowerExt(const std::wstring& path) {
    std::wstring ext = fs::path(path).extension().wstring();
    for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
    return ext;
}

std::wstring trimWide(const std::wstring& s) {
    size_t start = 0;
    while (start < s.size() && (std::iswspace(s[start]) || s[start] == L'\0')) ++start;
    size_t end = s.size();
    while (end > start && (std::iswspace(s[end - 1]) || s[end - 1] == L'\0')) --end;
    return s.substr(start, end - start);
}

bool queryMetaUInt(IWICMetadataQueryReader* reader, const wchar_t* query, uint32_t& out) {
    if (!reader) return false;
    ScopedPropVariant pv;
    if (FAILED(reader->GetMetadataByName(query, &pv.value))) return false;
    switch (pv.value.vt) {
        case VT_UI1: out = pv.value.bVal; return true;
        case VT_UI2: out = pv.value.uiVal; return true;
        case VT_UI4: out = pv.value.ulVal; return true;
        case VT_I2: if (pv.value.iVal >= 0) { out = static_cast<uint32_t>(pv.value.iVal); return true; } break;
        case VT_I4: if (pv.value.lVal >= 0) { out = static_cast<uint32_t>(pv.value.lVal); return true; } break;
        default: break;
    }
    return false;
}

bool queryMetaString(IWICMetadataQueryReader* reader, const wchar_t* query, std::wstring& out) {
    if (!reader) return false;
    ScopedPropVariant pv;
    if (FAILED(reader->GetMetadataByName(query, &pv.value))) return false;
    if (pv.value.vt == VT_LPWSTR && pv.value.pwszVal) {
        out = trimWide(pv.value.pwszVal);
        return !out.empty();
    }
    if (pv.value.vt == VT_LPSTR && pv.value.pszVal) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, pv.value.pszVal, -1, nullptr, 0);
        if (n > 1) {
            std::wstring w(static_cast<size_t>(n - 1), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, pv.value.pszVal, -1, w.data(), n - 1);
            out = trimWide(w);
            return !out.empty();
        }
    }
    if (pv.value.vt == VT_BSTR && pv.value.bstrVal) {
        out = trimWide(pv.value.bstrVal);
        return !out.empty();
    }
    return false;
}

// EXIF RATIONAL (VT_UI8) packs numerator in LowPart and denominator in HighPart.
bool queryMetaRational(IWICMetadataQueryReader* reader, const wchar_t* query, uint32_t& num, uint32_t& den) {
    if (!reader) return false;
    ScopedPropVariant pv;
    if (FAILED(reader->GetMetadataByName(query, &pv.value))) return false;
    if (pv.value.vt == VT_UI8) {
        num = pv.value.uhVal.LowPart;
        den = pv.value.uhVal.HighPart;
        return den != 0;
    }
    if (pv.value.vt == VT_I8) {
        if (pv.value.hVal.HighPart != 0 && pv.value.hVal.LowPart >= 0) {
            num = static_cast<uint32_t>(pv.value.hVal.LowPart);
            den = static_cast<uint32_t>(std::abs(pv.value.hVal.HighPart));
            return den != 0;
        }
    }
    return false;
}

int readExifOrientation(IWICMetadataQueryReader* reader) {
    if (!reader) return 1;
    uint32_t orient = 1;
    const wchar_t* queries[] = {
        L"/app1/ifd/{ushort=274}",
        L"/ifd/{ushort=274}",
        L"System.Photo.Orientation",
    };
    for (const wchar_t* q : queries) {
        if (queryMetaUInt(reader, q, orient) && orient >= 1 && orient <= 8) {
            return static_cast<int>(orient);
        }
    }
    return 1;
}

void extractExifMetadata(IWICMetadataQueryReader* reader, ImageMetadata& meta) {
    if (!reader) return;
    meta.exifOrientation = readExifOrientation(reader);

    if (!queryMetaString(reader, L"/app1/ifd/{ushort=271}", meta.cameraMake)) {
        queryMetaString(reader, L"/ifd/{ushort=271}", meta.cameraMake);
    }
    if (!queryMetaString(reader, L"/app1/ifd/{ushort=272}", meta.cameraModel)) {
        queryMetaString(reader, L"/ifd/{ushort=272}", meta.cameraModel);
    }
    if (!queryMetaString(reader, L"/app1/ifd/exif/{ushort=36867}", meta.dateTaken)) {
        if (!queryMetaString(reader, L"/ifd/exif/{ushort=36867}", meta.dateTaken)) {
            queryMetaString(reader, L"/app1/ifd/{ushort=306}", meta.dateTaken);
        }
    }

    uint32_t iso = 0;
    if (queryMetaUInt(reader, L"/app1/ifd/exif/{ushort=34855}", iso) ||
        queryMetaUInt(reader, L"/ifd/exif/{ushort=34855}", iso)) {
        if (iso > 0) meta.isoSpeed = L"ISO " + std::to_wstring(iso);
    }

    uint32_t num = 0, den = 0;
    if (queryMetaRational(reader, L"/app1/ifd/exif/{ushort=33434}", num, den) ||
        queryMetaRational(reader, L"/ifd/exif/{ushort=33434}", num, den)) {
        if (num > 0) {
            const double sec = static_cast<double>(num) / static_cast<double>(den);
            std::wostringstream oss;
            if (sec < 1.0) {
                const int inv = std::max(1, static_cast<int>(std::round(1.0 / sec)));
                oss << L"1/" << inv << L" s";
            } else {
                oss << std::fixed << std::setprecision(sec >= 10.0 ? 0 : 1) << sec << L" s";
            }
            meta.exposureTime = oss.str();
        }
    }

    if (queryMetaRational(reader, L"/app1/ifd/exif/{ushort=33437}", num, den) ||
        queryMetaRational(reader, L"/ifd/exif/{ushort=33437}", num, den)) {
        const double f = static_cast<double>(num) / static_cast<double>(den);
        if (f > 0.0) {
            std::wostringstream oss;
            oss << L"f/" << std::fixed << std::setprecision(1) << f;
            meta.fNumber = oss.str();
        }
    }

    if (queryMetaRational(reader, L"/app1/ifd/exif/{ushort=37386}", num, den) ||
        queryMetaRational(reader, L"/ifd/exif/{ushort=37386}", num, den)) {
        const double mm = static_cast<double>(num) / static_cast<double>(den);
        if (mm > 0.0) {
            std::wostringstream oss;
            oss << std::fixed << std::setprecision(mm == std::floor(mm) ? 0 : 1) << mm << L" mm";
            meta.focalLength = oss.str();
        }
    }
}

void alphaCompositeStraightBgra(FrameBuffer& canvas, const FrameBuffer& patch, int dstX, int dstY) {
    if (!canvas.isValid() || !patch.isValid()) return;
    const int x0 = std::max(0, dstX);
    const int y0 = std::max(0, dstY);
    const int x1 = std::min(canvas.width, dstX + patch.width);
    const int y1 = std::min(canvas.height, dstY + patch.height);
    if (x1 <= x0 || y1 <= y0) return;

    for (int y = y0; y < y1; ++y) {
        const uint8_t* sRow = patch.pixels.data() + static_cast<size_t>(y - dstY) * patch.stride;
        uint8_t* dRow = canvas.pixels.data() + static_cast<size_t>(y) * canvas.stride;
        for (int x = x0; x < x1; ++x) {
            const uint8_t* sp = sRow + static_cast<size_t>(x - dstX) * 4u;
            uint8_t* dp = dRow + static_cast<size_t>(x) * 4u;
            const uint32_t sa = sp[3];
            if (sa == 0) continue;
            if (sa == 255) {
                dp[0] = sp[0];
                dp[1] = sp[1];
                dp[2] = sp[2];
                dp[3] = 255;
            } else {
                const uint32_t invSa = 255u - sa;
                const uint32_t da = dp[3];
                const uint32_t outA = sa + (da * invSa + 127u) / 255u;
                if (outA == 0) {
                    dp[0] = dp[1] = dp[2] = dp[3] = 0;
                } else {
                    for (int c = 0; c < 3; ++c) {
                        const uint32_t num = sp[c] * sa + (dp[c] * da * invSa + 127u) / 255u;
                        dp[c] = static_cast<uint8_t>(std::min<uint32_t>(255u, (num + outA / 2u) / outA));
                    }
                    dp[3] = static_cast<uint8_t>(std::min<uint32_t>(255u, outA));
                }
            }
        }
    }
}

void clearRectTransparent(FrameBuffer& canvas, int rx, int ry, int rw, int rh) {
    if (!canvas.isValid()) return;
    const int x0 = std::max(0, rx);
    const int y0 = std::max(0, ry);
    const int x1 = std::min(canvas.width, rx + rw);
    const int y1 = std::min(canvas.height, ry + rh);
    for (int y = y0; y < y1; ++y) {
        uint8_t* row = canvas.pixels.data() + static_cast<size_t>(y) * canvas.stride;
        for (int x = x0; x < x1; ++x) {
            row[x * 4 + 0] = 0;
            row[x * 4 + 1] = 0;
            row[x * 4 + 2] = 0;
            row[x * 4 + 3] = 0;
        }
    }
}

bool decodeAnimatedGif(
    IWICImagingFactory* wic,
    IWICBitmapDecoder* decoder,
    UINT frameCount,
    std::vector<FrameBuffer>& outFrames,
    int& outFps) {
    UINT canvasW = 0, canvasH = 0;
    ComPtr<IWICMetadataQueryReader> decMeta;
    if (SUCCEEDED(decoder->GetMetadataQueryReader(&decMeta)) && decMeta) {
        uint32_t w = 0, h = 0;
        if (queryMetaUInt(decMeta.Get(), L"/logscrdesc/Width", w)) canvasW = w;
        if (queryMetaUInt(decMeta.Get(), L"/logscrdesc/Height", h)) canvasH = h;
    }

    ComPtr<IWICBitmapFrameDecode> firstFrame;
    if (FAILED(decoder->GetFrame(0, &firstFrame))) return false;
    UINT f0w = 0, f0h = 0;
    if (FAILED(firstFrame->GetSize(&f0w, &f0h)) || f0w == 0 || f0h == 0) return false;
    if (canvasW == 0) canvasW = f0w;
    if (canvasH == 0) canvasH = f0h;
    if (canvasW > 16384u || canvasH > 16384u) return false;

    FrameBuffer canvas;
    canvas.allocate(static_cast<int>(canvasW), static_cast<int>(canvasH));
    canvas.clear(0, 0, 0, 0);

    const UINT limit = std::min<UINT>(frameCount, 240u);
    uint64_t delaySumCs = 0;
    uint32_t delaySamples = 0;

    for (UINT i = 0; i < limit; ++i) {
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(i, &frame))) continue;

        UINT fw = 0, fh = 0;
        if (FAILED(frame->GetSize(&fw, &fh)) || fw == 0 || fh == 0) continue;

        uint32_t left = 0, top = 0, delayCs = 10, disposal = 0;
        ComPtr<IWICMetadataQueryReader> fMeta;
        if (SUCCEEDED(frame->GetMetadataQueryReader(&fMeta)) && fMeta) {
            queryMetaUInt(fMeta.Get(), L"/imgdesc/Left", left);
            queryMetaUInt(fMeta.Get(), L"/imgdesc/Top", top);
            if (queryMetaUInt(fMeta.Get(), L"/grctlext/Delay", delayCs) && delayCs > 0) {
                delaySumCs += delayCs;
                ++delaySamples;
            }
            queryMetaUInt(fMeta.Get(), L"/grctlext/Disposal", disposal);
        }

        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic->CreateFormatConverter(&conv))) continue;
        if (FAILED(conv->Initialize(
                frame.Get(),
                GUID_WICPixelFormat32bppBGRA,
                WICBitmapDitherTypeNone,
                nullptr,
                0.0,
                WICBitmapPaletteTypeCustom))) {
            continue;
        }

        FrameBuffer patch;
        patch.allocate(static_cast<int>(fw), static_cast<int>(fh));
        if (FAILED(conv->CopyPixels(nullptr, static_cast<UINT>(patch.stride), static_cast<UINT>(patch.pixels.size()), patch.pixels.data()))) {
            continue;
        }

        FrameBuffer prevCanvas;
        if (disposal == 3u) prevCanvas = canvas;

        alphaCompositeStraightBgra(canvas, patch, static_cast<int>(left), static_cast<int>(top));
        outFrames.push_back(canvas);

        if (disposal == 2u) {
            clearRectTransparent(canvas, static_cast<int>(left), static_cast<int>(top), static_cast<int>(fw), static_cast<int>(fh));
        } else if (disposal == 3u && prevCanvas.isValid()) {
            canvas = std::move(prevCanvas);
        }
    }

    if (delaySamples > 0 && delaySumCs > 0) {
        const double avgCs = static_cast<double>(delaySumCs) / static_cast<double>(delaySamples);
        outFps = std::clamp(static_cast<int>(std::round(100.0 / std::max(1.5, avgCs))), 1, 60);
    } else {
        outFps = 12;
    }
    return !outFrames.empty();
}

} // namespace

bool ImageFileLoader::isSupportedImageExtension(const std::wstring& lowerExt) noexcept {
    return lowerExt == L".png" || lowerExt == L".jpg" || lowerExt == L".jpeg" ||
           lowerExt == L".jfif" || lowerExt == L".bmp" || lowerExt == L".gif" ||
           lowerExt == L".webp" || lowerExt == L".tif" || lowerExt == L".tiff" ||
           lowerExt == L".ico" || lowerExt == L".wdp" || lowerExt == L".hdp" ||
           lowerExt == L".avif" || lowerExt == L".heic";
}

bool ImageFileLoader::isSupportedViewerExtension(const std::wstring& lowerExt) noexcept {
    return lowerExt == L".fsnip" || isSupportedImageExtension(lowerExt);
}

WICBitmapTransformOptions ImageFileLoader::wicTransformForExifOrientation(int exifOrientation) noexcept {
    // In Windows WIC IWICBitmapFlipRotator, horizontal/vertical flip is applied BEFORE rotation.
    switch (exifOrientation) {
        case 2: return WICBitmapTransformFlipHorizontal;
        case 3: return WICBitmapTransformRotate180;
        case 4: return WICBitmapTransformFlipVertical;
        case 5: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal);
        case 6: return WICBitmapTransformRotate90;
        case 7: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal);
        case 8: return WICBitmapTransformRotate270;
        default: return WICBitmapTransformRotate0;
    }
}

FrameBuffer ImageFileLoader::applyExifOrientation(const FrameBuffer& src, int exifOrientation) {
    if (!src.isValid() || exifOrientation <= 1 || exifOrientation > 8) {
        return src;
    }

    const int sw = src.width;
    const int sh = src.height;
    const bool swapDims = (exifOrientation >= 5 && exifOrientation <= 8);
    const int dw = swapDims ? sh : sw;
    const int dh = swapDims ? sw : sh;

    FrameBuffer dst;
    dst.allocate(dw, dh);
    dst.timestampUs = src.timestampUs;
    dst.virtualOrigin = {src.virtualOrigin.x, src.virtualOrigin.y, dw, dh};

    const uint32_t* sPixels = reinterpret_cast<const uint32_t*>(src.pixels.data());
    uint32_t* dPixels = reinterpret_cast<uint32_t*>(dst.pixels.data());
    const size_t sStride = static_cast<size_t>(src.stride) / 4u;
    const size_t dStride = static_cast<size_t>(dst.stride) / 4u;

    if (exifOrientation == 2) {
        for (int y = 0; y < sh; ++y) {
            const uint32_t* sRow = sPixels + static_cast<size_t>(y) * sStride;
            uint32_t* dRow = dPixels + static_cast<size_t>(y) * dStride;
            for (int x = 0; x < sw; ++x) {
                dRow[sw - 1 - x] = sRow[x];
            }
        }
        return dst;
    }
    if (exifOrientation == 3) {
        for (int y = 0; y < sh; ++y) {
            const uint32_t* sRow = sPixels + static_cast<size_t>(y) * sStride;
            uint32_t* dRow = dPixels + static_cast<size_t>(sh - 1 - y) * dStride;
            for (int x = 0; x < sw; ++x) {
                dRow[sw - 1 - x] = sRow[x];
            }
        }
        return dst;
    }
    if (exifOrientation == 4) {
        const size_t rowBytes = static_cast<size_t>(sw) * 4u;
        for (int y = 0; y < sh; ++y) {
            std::memcpy(
                dPixels + static_cast<size_t>(sh - 1 - y) * dStride,
                sPixels + static_cast<size_t>(y) * sStride,
                rowBytes);
        }
        return dst;
    }

    // Orientations 5, 6, 7, 8 swap axes: use 32x32 L1-cache-blocked tiles for ~5 ms 6MP rotation!
    constexpr int kTile = 32;
    for (int ty = 0; ty < sh; ty += kTile) {
        const int yEnd = std::min(ty + kTile, sh);
        for (int tx = 0; tx < sw; tx += kTile) {
            const int xEnd = std::min(tx + kTile, sw);
            if (exifOrientation == 5) {
                for (int y = ty; y < yEnd; ++y) {
                    const uint32_t* sRow = sPixels + static_cast<size_t>(y) * sStride;
                    for (int x = tx; x < xEnd; ++x) {
                        dPixels[static_cast<size_t>(x) * dStride + static_cast<size_t>(y)] = sRow[x];
                    }
                }
            } else if (exifOrientation == 6) {
                for (int y = ty; y < yEnd; ++y) {
                    const uint32_t* sRow = sPixels + static_cast<size_t>(y) * sStride;
                    const size_t dx = static_cast<size_t>(sh - 1 - y);
                    for (int x = tx; x < xEnd; ++x) {
                        dPixels[static_cast<size_t>(x) * dStride + dx] = sRow[x];
                    }
                }
            } else if (exifOrientation == 7) {
                for (int y = ty; y < yEnd; ++y) {
                    const uint32_t* sRow = sPixels + static_cast<size_t>(y) * sStride;
                    const size_t dx = static_cast<size_t>(sh - 1 - y);
                    for (int x = tx; x < xEnd; ++x) {
                        dPixels[static_cast<size_t>(sw - 1 - x) * dStride + dx] = sRow[x];
                    }
                }
            } else { // exifOrientation == 8 (Rotate 270 CW / 90 CCW)
                for (int y = ty; y < yEnd; ++y) {
                    const uint32_t* sRow = sPixels + static_cast<size_t>(y) * sStride;
                    const size_t dx = static_cast<size_t>(y);
                    for (int x = tx; x < xEnd; ++x) {
                        dPixels[static_cast<size_t>(sw - 1 - x) * dStride + dx] = sRow[x];
                    }
                }
            }
        }
    }
    return dst;
}

std::wstring ImageFileLoader::formatNameForContainer(const GUID& containerGuid, const std::wstring& filePath) {
    if (containerGuid == GUID_ContainerFormatPng) return L"PNG";
    if (containerGuid == GUID_ContainerFormatJpeg) return L"JPEG";
    if (containerGuid == GUID_ContainerFormatBmp) return L"BMP";
    if (containerGuid == GUID_ContainerFormatGif) return L"GIF";
    if (containerGuid == GUID_ContainerFormatTiff) return L"TIFF";
    if (containerGuid == GUID_ContainerFormatIco) return L"ICO";
    if (containerGuid == GUID_ContainerFormatWmp) return L"JPEG XR";
    if (containerGuid == GUID_ContainerFormatWebp) return L"WebP";
    if (containerGuid == GUID_ContainerFormatHeif) return L"HEIF";

    std::wstring ext = toLowerExt(filePath);
    if (!ext.empty() && ext[0] == L'.') ext.erase(ext.begin());
    for (auto& ch : ext) ch = static_cast<wchar_t>(std::towupper(ch));
    return ext.empty() ? L"Image" : ext;
}

bool ImageFileLoader::loadImageFile(
    IWICImagingFactory* wic,
    const std::wstring& filePath,
    CaptureDocument& outDoc,
    bool markAsExternalViewer) {
    if (!wic || filePath.empty()) return false;

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic->CreateDecoderFromFilename(
            filePath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder))) {
        return false;
    }

    UINT frameCount = 0;
    if (FAILED(decoder->GetFrameCount(&frameCount)) || frameCount == 0) return false;

    GUID containerGuid{};
    decoder->GetContainerFormat(&containerGuid);

    ImageMetadata meta;
    meta.filePath = filePath;
    meta.formatName = formatNameForContainer(containerGuid, filePath);
    meta.isExternalViewerFile = markAsExternalViewer;
    std::error_code ec;
    const auto sz = fs::file_size(filePath, ec);
    if (!ec) meta.fileSizeBytes = static_cast<uint64_t>(sz);

    ComPtr<IWICBitmapFrameDecode> frame0;
    if (SUCCEEDED(decoder->GetFrame(0, &frame0)) && frame0) {
        double dx = 96.0, dy = 96.0;
        if (SUCCEEDED(frame0->GetResolution(&dx, &dy)) && dx > 0.0 && dy > 0.0) {
            meta.dpiX = dx;
            meta.dpiY = dy;
        }
        ComPtr<IWICMetadataQueryReader> metaReader;
        if (SUCCEEDED(frame0->GetMetadataQueryReader(&metaReader)) && metaReader) {
            extractExifMetadata(metaReader.Get(), meta);
        }
    }

    std::vector<FrameBuffer> frames;
    int playbackFps = 30;

    if (containerGuid == GUID_ContainerFormatGif && frameCount > 1) {
        if (!decodeAnimatedGif(wic, decoder.Get(), frameCount, frames, playbackFps)) {
            return false;
        }
    } else {
        const UINT limit = (containerGuid == GUID_ContainerFormatIco) ? 1u : std::min<UINT>(frameCount, 180u);
        for (UINT i = 0; i < limit; ++i) {
            ComPtr<IWICBitmapFrameDecode> frame;
            if (FAILED(decoder->GetFrame(i, &frame))) continue;

            int orient = 1;
            if (i == 0) {
                orient = meta.exifOrientation;
            } else {
                ComPtr<IWICMetadataQueryReader> fm;
                if (SUCCEEDED(frame->GetMetadataQueryReader(&fm)) && fm) {
                    orient = readExifOrientation(fm.Get());
                }
            }

            // Decode sequentially ONCE directly from the WIC frame decoder (never wrap a streaming
            // JPEG decoder directly in IWICBitmapFlipRotator, which re-decodes the entire image
            // from scanline 0 thousands of times for 90°/270° EXIF rotations!), then apply EXIF
            // orientation in L1-cache-tiled RAM in a few milliseconds.
            UINT w = 0, h = 0;
            if (FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0 || w > 16384u || h > 16384u) continue;

            ComPtr<IWICFormatConverter> conv;
            if (FAILED(wic->CreateFormatConverter(&conv))) continue;
            if (FAILED(conv->Initialize(
                    frame.Get(),
                    GUID_WICPixelFormat32bppBGRA, // straight alpha for FrameDocument::state_.image
                    WICBitmapDitherTypeNone,
                    nullptr,
                    0.0,
                    WICBitmapPaletteTypeCustom))) {
                continue;
            }

            FrameBuffer fb;
            fb.allocate(static_cast<int>(w), static_cast<int>(h));
            if (SUCCEEDED(conv->CopyPixels(nullptr, static_cast<UINT>(fb.stride), static_cast<UINT>(fb.pixels.size()), fb.pixels.data()))) {
                if (orient >= 2 && orient <= 8) {
                    fb = applyExifOrientation(fb, orient);
                }
                frames.push_back(std::move(fb));
            }
        }
        playbackFps = frames.size() > 1 ? 15 : 30;
    }

    if (frames.empty()) return false;
    outDoc.loadFrames(std::move(frames), playbackFps);
    outDoc.setMetadata(std::move(meta));
    return !outDoc.empty();
}

bool ImageFileLoader::loadThumbnailPremul(
    IWICImagingFactory* wic,
    const std::wstring& filePath,
    int maxW,
    int maxH,
    FrameBuffer& outThumb) {
    if (!wic || filePath.empty() || maxW <= 0 || maxH <= 0) return false;

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic->CreateDecoderFromFilename(
            filePath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder))) {
        return false;
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return false;

    ComPtr<IWICBitmapSource> source = frame;
    int orient = 1;
    ComPtr<IWICMetadataQueryReader> metaReader;
    if (SUCCEEDED(frame->GetMetadataQueryReader(&metaReader)) && metaReader) {
        orient = readExifOrientation(metaReader.Get());
    }

    UINT w = 0, h = 0;
    if (FAILED(source->GetSize(&w, &h)) || w == 0 || h == 0) return false;

    // Scale sequentially FIRST (single JPEG decode pass!), swapping max bounds when 90°/270° rotated,
    // then apply EXIF orientation in RAM on the tiny thumbnail buffer (<0.05 ms).
    const bool swapDims = (orient >= 5 && orient <= 8);
    const int preMaxW = swapDims ? maxH : maxW;
    const int preMaxH = swapDims ? maxW : maxH;
    if (static_cast<int>(w) > preMaxW || static_cast<int>(h) > preMaxH) {
        const float scale = std::min(static_cast<float>(preMaxW) / static_cast<float>(w),
                                     static_cast<float>(preMaxH) / static_cast<float>(h));
        const UINT tw = std::max(1u, static_cast<UINT>(w * scale));
        const UINT th = std::max(1u, static_cast<UINT>(h * scale));
        ComPtr<IWICBitmapScaler> scaler;
        if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) &&
            SUCCEEDED(scaler->Initialize(source.Get(), tw, th, WICBitmapInterpolationModeFant))) {
            source = scaler;
            w = tw;
            h = th;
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

    outThumb.allocate(static_cast<int>(w), static_cast<int>(h));
    if (FAILED(conv->CopyPixels(
            nullptr,
            static_cast<UINT>(outThumb.stride),
            static_cast<UINT>(outThumb.pixels.size()),
            outThumb.pixels.data()))) {
        return false;
    }
    if (orient >= 2 && orient <= 8) {
        outThumb = applyExifOrientation(outThumb, orient);
    }
    return true;
}

} // namespace fastsnip
