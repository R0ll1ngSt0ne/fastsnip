#include "render/Exporter.h"

#include "render/CanvasRenderer.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <iomanip>
#include <sstream>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {

GUID containerFormatForPath(const std::wstring& path) {
    std::wstring ext = std::filesystem::path(path).extension().wstring();
    for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
    if (ext == L".jpg" || ext == L".jpeg" || ext == L".jfif") return GUID_ContainerFormatJpeg;
    if (ext == L".bmp") return GUID_ContainerFormatBmp;
    if (ext == L".tif" || ext == L".tiff") return GUID_ContainerFormatTiff;
    return GUID_ContainerFormatPng;
}

// Converts premultiplied BGRA8 to straight-alpha BGRA8 for clean PNG/GIF encoding.
std::vector<uint8_t> unpremultiplyBgra(const FrameBuffer& src) {
    std::vector<uint8_t> out(src.pixels.size());
    const size_t total = static_cast<size_t>(src.width) * static_cast<size_t>(src.height);
    for (size_t i = 0; i < total; ++i) {
        const uint8_t* sp = src.pixels.data() + i * 4;
        uint8_t* dp = out.data() + i * 4;
        const uint8_t a = sp[3];
        if (a == 0) {
            dp[0] = dp[1] = dp[2] = dp[3] = 0;
        } else if (a == 255) {
            dp[0] = sp[0];
            dp[1] = sp[1];
            dp[2] = sp[2];
            dp[3] = 255;
        } else {
            dp[0] = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(sp[0]) * 255u + a / 2u) / a));
            dp[1] = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(sp[1]) * 255u + a / 2u) / a));
            dp[2] = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(sp[2]) * 255u + a / 2u) / a));
            dp[3] = a;
        }
    }
    return out;
}

} // namespace

Exporter::Exporter(D2DContext& ctx) : ctx_(ctx) {}

FrameBuffer Exporter::renderFrame(const FrameDocument& doc) const {
    FrameBuffer out;
    if (!doc.image().isValid() || !ctx_.wicFactory() || !ctx_.d2dFactory()) return out;

    const int w = doc.displayWidth();
    const int h = doc.displayHeight();
    const int shadowPad = (doc.tearBorder().anyEnabled() && doc.tearBorder().dropShadow) ? 8 : 0;
    const int outW = w + shadowPad * 2;
    const int outH = h + shadowPad * 2;

    ComPtr<IWICBitmap> wicBmp;
    if (FAILED(ctx_.wicFactory()->CreateBitmap(
            static_cast<UINT>(outW),
            static_cast<UINT>(outH),
            GUID_WICPixelFormat32bppPBGRA,
            WICBitmapCacheOnDemand,
            &wicBmp))) {
        return out;
    }

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f);
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(ctx_.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), rtProps, &rt))) {
        return out;
    }

    CanvasRenderer renderer(ctx_);
    RenderOptions opts;
    opts.drawCheckerboard = false;
    opts.drawPixelGrid = false;
    opts.zoom = 1.0f;

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    if (shadowPad > 0) {
        rt->SetTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(shadowPad), static_cast<float>(shadowPad)));
    }
    renderer.renderDocument(rt.Get(), doc, nullptr, nullptr, opts);
    if (FAILED(rt->EndDraw())) {
        return out;
    }

    out.allocate(outW, outH);
    out.timestampUs = doc.image().timestampUs;
    WICRect rc{0, 0, outW, outH};
    if (FAILED(wicBmp->CopyPixels(&rc, static_cast<UINT>(out.stride), static_cast<UINT>(out.pixels.size()), out.pixels.data()))) {
        return {};
    }
    return out;
}

FrameBuffer Exporter::renderFrameRegion(const FrameDocument& doc, const PixelRect& region) const {
    if (!doc.image().isValid()) return {};
    const PixelRect clamped = region.clampedTo(doc.displayWidth(), doc.displayHeight());
    if (clamped.isEmpty()) return {};

    const FrameBuffer full = renderFrame(doc);
    if (!full.isValid()) return {};

    const int shadowPad = (doc.tearBorder().anyEnabled() && doc.tearBorder().dropShadow) ? 8 : 0;
    const PixelRect srcRect{clamped.x + shadowPad, clamped.y + shadowPad, clamped.width, clamped.height};
    return full.crop(srcRect);
}

std::vector<uint8_t> Exporter::encodePngBytes(const FrameBuffer& premulBgra) const {
    std::vector<uint8_t> bytes;
    if (!premulBgra.isValid() || !ctx_.wicFactory()) return bytes;

    ComPtr<IStream> memStream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &memStream))) return bytes;

    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(ctx_.wicFactory()->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))) return bytes;
    if (FAILED(encoder->Initialize(memStream.Get(), WICBitmapEncoderNoCache))) return bytes;

    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(&frame, nullptr))) return bytes;
    if (FAILED(frame->Initialize(nullptr))) return bytes;
    if (FAILED(frame->SetSize(static_cast<UINT>(premulBgra.width), static_cast<UINT>(premulBgra.height)))) return bytes;

    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&fmt))) return bytes;

    auto straight = unpremultiplyBgra(premulBgra);
    if (FAILED(frame->WritePixels(
            static_cast<UINT>(premulBgra.height),
            static_cast<UINT>(premulBgra.stride),
            static_cast<UINT>(straight.size()),
            straight.data()))) {
        return bytes;
    }
    if (FAILED(frame->Commit())) return bytes;
    if (FAILED(encoder->Commit())) return bytes;

    HGLOBAL hMem = nullptr;
    if (SUCCEEDED(GetHGlobalFromStream(memStream.Get(), &hMem)) && hMem) {
        const SIZE_T sz = GlobalSize(hMem);
        const void* ptr = GlobalLock(hMem);
        if (ptr && sz > 0) {
            bytes.resize(sz);
            std::memcpy(bytes.data(), ptr, sz);
        }
        GlobalUnlock(hMem);
    }
    return bytes;
}

bool Exporter::copyFrameToClipboard(HWND owner, const FrameDocument& doc) const {
    const FrameBuffer rendered = renderFrame(doc);
    return copyBufferToClipboard(owner, rendered);
}

bool Exporter::copyFrameRegionToClipboard(HWND owner, const FrameDocument& doc, const PixelRect& region) const {
    const FrameBuffer cropped = renderFrameRegion(doc, region);
    return copyBufferToClipboard(owner, cropped);
}

bool Exporter::copyBufferToClipboard(HWND owner, const FrameBuffer& premulBgra) const {
    if (!premulBgra.isValid()) return false;

    const auto pngBytes = encodePngBytes(premulBgra);

    // Prepare opaque bottom-up CF_DIB (composited over white for legacy apps) + PNG for alpha-aware apps
    const int w = premulBgra.width;
    const int h = premulBgra.height;
    const size_t dibPixelsSize = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
    const size_t dibTotalSize = sizeof(BITMAPINFOHEADER) + dibPixelsSize;

    HGLOBAL hDib = GlobalAlloc(GMEM_MOVEABLE, dibTotalSize);
    if (!hDib) return false;
    auto* dibPtr = static_cast<uint8_t*>(GlobalLock(hDib));
    if (!dibPtr) {
        GlobalFree(hDib);
        return false;
    }

    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = w;
    bih.biHeight = h; // positive = bottom-up standard CF_DIB
    bih.biPlanes = 1;
    bih.biBitCount = 32;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = static_cast<DWORD>(dibPixelsSize);
    std::memcpy(dibPtr, &bih, sizeof(bih));

    uint8_t* dstPixels = dibPtr + sizeof(BITMAPINFOHEADER);
    for (int y = 0; y < h; ++y) {
        const uint8_t* srcRow = premulBgra.pixels.data() + static_cast<size_t>(h - 1 - y) * premulBgra.stride;
        uint8_t* dstRow = dstPixels + static_cast<size_t>(y) * static_cast<size_t>(w) * 4;
        for (int x = 0; x < w; ++x) {
            const uint8_t a = srcRow[x * 4 + 3];
            const uint8_t invA = static_cast<uint8_t>(255 - a);
            // Premultiplied OVER white background (255, 255, 255)
            dstRow[x * 4 + 0] = static_cast<uint8_t>(std::min<int>(255, srcRow[x * 4 + 0] + invA));
            dstRow[x * 4 + 1] = static_cast<uint8_t>(std::min<int>(255, srcRow[x * 4 + 1] + invA));
            dstRow[x * 4 + 2] = static_cast<uint8_t>(std::min<int>(255, srcRow[x * 4 + 2] + invA));
            dstRow[x * 4 + 3] = 255;
        }
    }
    GlobalUnlock(hDib);

    HGLOBAL hPng = nullptr;
    if (!pngBytes.empty()) {
        hPng = GlobalAlloc(GMEM_MOVEABLE, pngBytes.size());
        if (hPng) {
            void* p = GlobalLock(hPng);
            if (p) {
                std::memcpy(p, pngBytes.data(), pngBytes.size());
                GlobalUnlock(hPng);
            }
        }
    }

    if (!OpenClipboard(owner)) {
        GlobalFree(hDib);
        if (hPng) GlobalFree(hPng);
        return false;
    }

    EmptyClipboard();
    bool ok = false;
    if (hPng) {
        const UINT pngFmt = RegisterClipboardFormatW(L"PNG");
        if (pngFmt != 0 && SetClipboardData(pngFmt, hPng)) {
            ok = true;
            hPng = nullptr; // owned by OS now
        }
    }
    if (SetClipboardData(CF_DIB, hDib)) {
        ok = true;
        hDib = nullptr;
    }
    CloseClipboard();

    if (hDib) GlobalFree(hDib);
    if (hPng) GlobalFree(hPng);
    return ok;
}

bool Exporter::clipboardHasImage() noexcept {
    const UINT pngFmt = RegisterClipboardFormatW(L"PNG");
    return (pngFmt != 0 && IsClipboardFormatAvailable(pngFmt)) ||
           IsClipboardFormatAvailable(CF_DIBV5) ||
           IsClipboardFormatAvailable(CF_DIB);
}

FrameBuffer Exporter::readImageFromClipboard(HWND owner) const {
    FrameBuffer out;
    if (!OpenClipboard(owner)) return out;

    const UINT pngFmt = RegisterClipboardFormatW(L"PNG");
    if (pngFmt != 0 && IsClipboardFormatAvailable(pngFmt) && ctx_.wicFactory()) {
        if (HANDLE hData = GetClipboardData(pngFmt)) {
            const SIZE_T sz = GlobalSize(hData);
            if (const void* ptr = GlobalLock(hData)) {
                if (sz > 0) {
                    ComPtr<IWICStream> stream;
                    ComPtr<IWICBitmapDecoder> decoder;
                    ComPtr<IWICBitmapFrameDecode> frame;
                    ComPtr<IWICFormatConverter> conv;
                    UINT w = 0, h = 0;
                    if (SUCCEEDED(ctx_.wicFactory()->CreateStream(&stream)) &&
                        SUCCEEDED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<void*>(ptr)), static_cast<DWORD>(sz))) &&
                        SUCCEEDED(ctx_.wicFactory()->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) &&
                        SUCCEEDED(decoder->GetFrame(0, &frame)) &&
                        SUCCEEDED(frame->GetSize(&w, &h)) && w > 0 && h > 0 &&
                        SUCCEEDED(ctx_.wicFactory()->CreateFormatConverter(&conv)) &&
                        SUCCEEDED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                        out.allocate(static_cast<int>(w), static_cast<int>(h));
                        if (FAILED(conv->CopyPixels(nullptr, static_cast<UINT>(out.stride), static_cast<UINT>(out.pixels.size()), out.pixels.data()))) {
                            out = {};
                        }
                    }
                }
                GlobalUnlock(hData);
            }
        }
    }

    if (!out.isValid()) {
        const UINT dibFmt = IsClipboardFormatAvailable(CF_DIBV5) ? CF_DIBV5 : (IsClipboardFormatAvailable(CF_DIB) ? CF_DIB : 0);
        if (dibFmt != 0) {
            if (HANDLE hData = GetClipboardData(dibFmt)) {
                const SIZE_T sz = GlobalSize(hData);
                if (const auto* bytes = static_cast<const uint8_t*>(GlobalLock(hData))) {
                    if (sz >= sizeof(BITMAPINFOHEADER)) {
                        const auto* bih = reinterpret_cast<const BITMAPINFOHEADER*>(bytes);
                        const int w = bih->biWidth;
                        const bool topDown = bih->biHeight < 0;
                        const int h = std::abs(bih->biHeight);
                        if (w > 0 && h > 0 && w <= 16384 && h <= 16384 &&
                            (bih->biBitCount == 32 || bih->biBitCount == 24) &&
                            (bih->biCompression == BI_RGB || bih->biCompression == BI_BITFIELDS)) {
                            size_t pixelOffset = bih->biSize;
                            if (bih->biCompression == BI_BITFIELDS && bih->biSize == sizeof(BITMAPINFOHEADER)) {
                                pixelOffset += 12u;
                            }
                            if (bih->biClrUsed > 0) {
                                pixelOffset += static_cast<size_t>(bih->biClrUsed) * 4u;
                            }
                            const size_t srcStride = ((static_cast<size_t>(w) * bih->biBitCount + 31u) / 32u) * 4u;
                            if (pixelOffset + srcStride * static_cast<size_t>(h) <= sz) {
                                out.allocate(w, h);
                                bool anyNonZeroAlpha = false;
                                const uint8_t* srcBase = bytes + pixelOffset;
                                for (int y = 0; y < h; ++y) {
                                    const int srcY = topDown ? y : (h - 1 - y);
                                    const uint8_t* sRow = srcBase + static_cast<size_t>(srcY) * srcStride;
                                    uint8_t* dRow = out.pixels.data() + static_cast<size_t>(y) * out.stride;
                                    if (bih->biBitCount == 32) {
                                        for (int x = 0; x < w; ++x) {
                                            dRow[x * 4 + 0] = sRow[x * 4 + 0];
                                            dRow[x * 4 + 1] = sRow[x * 4 + 1];
                                            dRow[x * 4 + 2] = sRow[x * 4 + 2];
                                            dRow[x * 4 + 3] = sRow[x * 4 + 3];
                                            if (sRow[x * 4 + 3] != 0) anyNonZeroAlpha = true;
                                        }
                                    } else {
                                        for (int x = 0; x < w; ++x) {
                                            dRow[x * 4 + 0] = sRow[x * 3 + 0];
                                            dRow[x * 4 + 1] = sRow[x * 3 + 1];
                                            dRow[x * 4 + 2] = sRow[x * 3 + 2];
                                            dRow[x * 4 + 3] = 255;
                                        }
                                        anyNonZeroAlpha = true;
                                    }
                                }
                                // Legacy 32bpp CF_DIBs often leave the alpha byte 0 even for opaque images
                                if (!anyNonZeroAlpha) {
                                    for (size_t i = 0; i < static_cast<size_t>(w) * static_cast<size_t>(h); ++i) {
                                        out.pixels[i * 4 + 3] = 255;
                                    }
                                }
                            }
                        }
                    }
                    GlobalUnlock(hData);
                }
            }
        }
    }

    CloseClipboard();
    return out;
}

bool Exporter::saveFrameToFile(const FrameDocument& doc, const std::wstring& filePath) const {
    return saveBufferToFile(renderFrame(doc), filePath);
}

bool Exporter::saveBufferToFile(const FrameBuffer& premulBgra, const std::wstring& filePath) const {
    if (!premulBgra.isValid() || !ctx_.wicFactory()) return false;

    const GUID containerFmt = containerFormatForPath(filePath);
    ComPtr<IWICStream> stream;
    if (FAILED(ctx_.wicFactory()->CreateStream(&stream))) return false;
    if (FAILED(stream->InitializeFromFilename(filePath.c_str(), GENERIC_WRITE))) return false;

    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(ctx_.wicFactory()->CreateEncoder(containerFmt, nullptr, &encoder))) return false;
    if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;

    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(&frame, nullptr))) return false;
    if (FAILED(frame->Initialize(nullptr))) return false;
    if (FAILED(frame->SetSize(static_cast<UINT>(premulBgra.width), static_cast<UINT>(premulBgra.height)))) return false;

    if (containerFmt == GUID_ContainerFormatPng || containerFmt == GUID_ContainerFormatTiff) {
        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
        if (FAILED(frame->SetPixelFormat(&fmt))) return false;
        auto straight = unpremultiplyBgra(premulBgra);
        if (FAILED(frame->WritePixels(
                static_cast<UINT>(premulBgra.height),
                static_cast<UINT>(premulBgra.stride),
                static_cast<UINT>(straight.size()),
                straight.data()))) {
            return false;
        }
    } else {
        // Composite over white for JPEG / BMP
        WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
        if (FAILED(frame->SetPixelFormat(&fmt))) return false;
        const size_t rowStride = static_cast<size_t>(premulBgra.width) * 3;
        std::vector<uint8_t> bgr(rowStride * static_cast<size_t>(premulBgra.height));
        for (int y = 0; y < premulBgra.height; ++y) {
            const uint8_t* srcRow = premulBgra.pixels.data() + static_cast<size_t>(y) * premulBgra.stride;
            uint8_t* dstRow = bgr.data() + static_cast<size_t>(y) * rowStride;
            for (int x = 0; x < premulBgra.width; ++x) {
                const uint8_t invA = static_cast<uint8_t>(255 - srcRow[x * 4 + 3]);
                dstRow[x * 3 + 0] = static_cast<uint8_t>(std::min<int>(255, srcRow[x * 4 + 0] + invA));
                dstRow[x * 3 + 1] = static_cast<uint8_t>(std::min<int>(255, srcRow[x * 4 + 1] + invA));
                dstRow[x * 3 + 2] = static_cast<uint8_t>(std::min<int>(255, srcRow[x * 4 + 2] + invA));
            }
        }
        if (FAILED(frame->WritePixels(
                static_cast<UINT>(premulBgra.height),
                static_cast<UINT>(rowStride),
                static_cast<UINT>(bgr.size()),
                bgr.data()))) {
            return false;
        }
    }

    if (FAILED(frame->Commit())) return false;
    return SUCCEEDED(encoder->Commit());
}

int Exporter::saveAllFramesPng(
    const CaptureDocument& doc,
    const std::wstring& folderPath,
    const std::wstring& prefix) const {
    if (doc.empty()) return 0;
    std::error_code ec;
    std::filesystem::create_directories(folderPath, ec);

    int saved = 0;
    for (size_t i = 0; i < doc.frameCount(); ++i) {
        std::wostringstream oss;
        oss << prefix << L"_" << std::setw(3) << std::setfill(L'0') << (i + 1) << L".png";
        const auto fullPath = (std::filesystem::path(folderPath) / oss.str()).wstring();
        if (saveFrameToFile(doc.frameAt(i), fullPath)) {
            ++saved;
        }
    }
    return saved;
}

FrameBuffer Exporter::buildContactSheet(const CaptureDocument& doc, int maxCols, int paddingPx) const {
    FrameBuffer out;
    if (doc.empty() || !ctx_.wicFactory() || !ctx_.d2dFactory()) return out;

    std::vector<FrameBuffer> rendered;
    rendered.reserve(doc.frameCount());
    int cellW = 0;
    int cellH = 0;
    for (size_t i = 0; i < doc.frameCount(); ++i) {
        FrameBuffer f = renderFrame(doc.frameAt(i));
        if (f.isValid()) {
            cellW = std::max(cellW, f.width);
            cellH = std::max(cellH, f.height);
            rendered.push_back(std::move(f));
        }
    }
    if (rendered.empty() || cellW <= 0 || cellH <= 0) return out;

    const int n = static_cast<int>(rendered.size());
    const int cols = std::clamp(n, 1, std::max(1, maxCols));
    const int rows = (n + cols - 1) / cols;
    const int pad = std::max(4, paddingPx);

    const int sheetW = cols * cellW + (cols + 1) * pad;
    const int sheetH = rows * cellH + (rows + 1) * pad;

    ComPtr<IWICBitmap> wicBmp;
    if (FAILED(ctx_.wicFactory()->CreateBitmap(
            static_cast<UINT>(sheetW),
            static_cast<UINT>(sheetH),
            GUID_WICPixelFormat32bppPBGRA,
            WICBitmapCacheOnDemand,
            &wicBmp))) {
        return out;
    }

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(ctx_.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), rtProps, &rt))) {
        return out;
    }

    auto fmt = ctx_.createTextFormat(13.0f, true);
    ComPtr<ID2D1SolidColorBrush> borderBrush, badgeBg, badgeFg;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.28f, 0.32f, 0.40f, 1.0f), &borderBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.07f, 0.11f, 0.85f), &badgeBg);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.97f, 1.0f, 1.0f), &badgeFg);

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0.10f, 0.11f, 0.14f, 1.0f));

    for (int i = 0; i < n; ++i) {
        const int r = i / cols;
        const int c = i % cols;
        const float x = static_cast<float>(pad + c * (cellW + pad));
        const float y = static_cast<float>(pad + r * (cellH + pad));
        const auto& f = rendered[static_cast<size_t>(i)];

        auto bmp = CanvasRenderer::createBitmapFromBuffer(rt.Get(), f);
        if (bmp) {
            rt->DrawBitmap(bmp.Get(), D2D1::RectF(x, y, x + static_cast<float>(f.width), y + static_cast<float>(f.height)));
        }
        rt->DrawRectangle(D2D1::RectF(x, y, x + static_cast<float>(cellW), y + static_cast<float>(cellH)), borderBrush.Get(), 1.0f);

        // Crisp frame index tag in top-left corner of cell
        const std::wstring tag = L"#" + std::to_wstring(i + 1);
        const D2D1_ROUNDED_RECT tagPill = D2D1::RoundedRect(D2D1::RectF(x + 6.0f, y + 6.0f, x + 42.0f, y + 26.0f), 4.0f, 4.0f);
        rt->FillRoundedRectangle(tagPill, badgeBg.Get());
        if (fmt) {
            fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rt->DrawTextW(tag.c_str(), static_cast<UINT32>(tag.size()), fmt.Get(), tagPill.rect, badgeFg.Get());
        }
    }

    if (FAILED(rt->EndDraw())) return out;

    out.allocate(sheetW, sheetH);
    WICRect rc{0, 0, sheetW, sheetH};
    if (FAILED(wicBmp->CopyPixels(&rc, static_cast<UINT>(out.stride), static_cast<UINT>(out.pixels.size()), out.pixels.data()))) {
        return {};
    }
    return out;
}

bool Exporter::saveAnimatedGif(const CaptureDocument& doc, const std::wstring& filePath) const {
    if (doc.empty() || !ctx_.wicFactory()) return false;

    ComPtr<IWICStream> stream;
    if (FAILED(ctx_.wicFactory()->CreateStream(&stream))) return false;
    if (FAILED(stream->InitializeFromFilename(filePath.c_str(), GENERIC_WRITE))) return false;

    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(ctx_.wicFactory()->CreateEncoder(GUID_ContainerFormatGif, nullptr, &encoder))) return false;
    if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;

    // Write NETSCAPE2.0 infinite loop application extension
    ComPtr<IWICMetadataQueryWriter> encMeta;
    if (SUCCEEDED(encoder->GetMetadataQueryWriter(&encMeta))) {
        PROPVARIANT appVal{};
        PropVariantInit(&appVal);
        static BYTE kAppName[11] = {'N','E','T','S','C','A','P','E','2','.','0'};
        appVal.vt = VT_UI1 | VT_VECTOR;
        appVal.caub.cElems = 11;
        appVal.caub.pElems = kAppName;
        encMeta->SetMetadataByName(L"/appext/Application", &appVal);

        PROPVARIANT dataVal{};
        PropVariantInit(&dataVal);
        static BYTE kLoopData[5] = {0x03, 0x01, 0x00, 0x00, 0x00}; // infinite loop
        dataVal.vt = VT_UI1 | VT_VECTOR;
        dataVal.caub.cElems = 5;
        dataVal.caub.pElems = kLoopData;
        encMeta->SetMetadataByName(L"/appext/Data", &dataVal);
    }

    const UINT16 delayCs = static_cast<UINT16>(std::clamp(100 / std::max(1, doc.playbackFps()), 2, 200));

    for (size_t i = 0; i < doc.frameCount(); ++i) {
        const FrameBuffer fb = renderFrame(doc.frameAt(i));
        if (!fb.isValid()) continue;

        auto straight = unpremultiplyBgra(fb);
        ComPtr<IWICBitmap> srcBmp;
        if (FAILED(ctx_.wicFactory()->CreateBitmapFromMemory(
                static_cast<UINT>(fb.width),
                static_cast<UINT>(fb.height),
                GUID_WICPixelFormat32bppBGRA,
                static_cast<UINT>(fb.stride),
                static_cast<UINT>(straight.size()),
                straight.data(),
                &srcBmp))) {
            return false;
        }

        // Quantize frame to optimal 256-color palette for clean GIF encoding
        ComPtr<IWICPalette> palette;
        if (FAILED(ctx_.wicFactory()->CreatePalette(&palette))) return false;
        if (FAILED(palette->InitializeFromBitmap(srcBmp.Get(), 256, TRUE))) return false;

        ComPtr<IWICFormatConverter> conv;
        if (FAILED(ctx_.wicFactory()->CreateFormatConverter(&conv))) return false;
        if (FAILED(conv->Initialize(
                srcBmp.Get(),
                GUID_WICPixelFormat8bppIndexed,
                WICBitmapDitherTypeErrorDiffusion,
                palette.Get(),
                50.0,
                WICBitmapPaletteTypeCustom))) {
            return false;
        }

        ComPtr<IWICBitmapFrameEncode> frame;
        if (FAILED(encoder->CreateNewFrame(&frame, nullptr))) return false;
        if (FAILED(frame->Initialize(nullptr))) return false;
        if (FAILED(frame->SetSize(static_cast<UINT>(fb.width), static_cast<UINT>(fb.height)))) return false;

        ComPtr<IWICMetadataQueryWriter> frameMeta;
        if (SUCCEEDED(frame->GetMetadataQueryWriter(&frameMeta))) {
            PROPVARIANT delay{};
            delay.vt = VT_UI2;
            delay.uiVal = delayCs;
            frameMeta->SetMetadataByName(L"/grctlext/Delay", &delay);

            PROPVARIANT disposal{};
            disposal.vt = VT_UI1;
            disposal.bVal = 2; // Restore to background
            frameMeta->SetMetadataByName(L"/grctlext/Disposal", &disposal);
        }

        if (FAILED(frame->WriteSource(conv.Get(), nullptr))) return false;
        if (FAILED(frame->Commit())) return false;
    }

    return SUCCEEDED(encoder->Commit());
}

} // namespace fastsnip
