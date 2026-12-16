#include "storage/LayeredDocumentIO.h"

#include "render/CanvasRenderer.h"
#include "render/Exporter.h"

#include <windows.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace fastsnip {

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kFsnipMagic = 0x504E5346u; // 'FSNP'
constexpr uint32_t kFsnipVersion = 4u;        // v2: eraser masks; v3: ImageTransform + CloneStamp; v4: TransformedRegion
constexpr int kMaxEmbeddedThumbW = 256;
constexpr int kMaxEmbeddedThumbH = 256;

template <typename T>
bool writePod(std::ofstream& ofs, const T& v) {
    ofs.write(reinterpret_cast<const char*>(&v), sizeof(T));
    return ofs.good();
}

template <typename T>
bool readPod(std::ifstream& ifs, T& v) {
    ifs.read(reinterpret_cast<char*>(&v), sizeof(T));
    return ifs.good();
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

FrameBuffer downscalePremulThumb(IWICImagingFactory* wic, const FrameBuffer& src) {
    FrameBuffer out;
    if (!wic || !src.isValid()) return out;

    const float scale = std::min(1.0f, std::min(static_cast<float>(kMaxEmbeddedThumbW) / static_cast<float>(src.width),
                                                static_cast<float>(kMaxEmbeddedThumbH) / static_cast<float>(src.height)));
    const UINT tw = std::max(1u, static_cast<UINT>(src.width * scale));
    const UINT th = std::max(1u, static_cast<UINT>(src.height * scale));

    ComPtr<IWICBitmap> bmp;
    if (FAILED(wic->CreateBitmapFromMemory(
            static_cast<UINT>(src.width),
            static_cast<UINT>(src.height),
            GUID_WICPixelFormat32bppPBGRA,
            static_cast<UINT>(src.stride),
            static_cast<UINT>(src.pixels.size()),
            const_cast<BYTE*>(src.pixels.data()),
            &bmp))) {
        return out;
    }

    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(wic->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(bmp.Get(), tw, th, WICBitmapInterpolationModeFant))) {
        return out;
    }

    out.allocate(static_cast<int>(tw), static_cast<int>(th));
    if (FAILED(scaler->CopyPixels(nullptr, static_cast<UINT>(out.stride), static_cast<UINT>(out.pixels.size()), out.pixels.data()))) {
        return {};
    }
    return out;
}

bool decodePngBytesToBgra(IWICImagingFactory* wic, const std::vector<uint8_t>& pngBytes, FrameBuffer& out) {
    if (!wic || pngBytes.empty()) return false;

    ComPtr<IWICStream> stream;
    if (FAILED(wic->CreateStream(&stream))) return false;
    if (FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(pngBytes.data()), static_cast<DWORD>(pngBytes.size())))) return false;

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder))) return false;

    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return false;

    UINT w = 0, h = 0;
    if (FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0) return false;

    ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(&conv))) return false;
    if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return false;
    }

    out.allocate(static_cast<int>(w), static_cast<int>(h));
    return SUCCEEDED(conv->CopyPixels(nullptr, static_cast<UINT>(out.stride), static_cast<UINT>(out.pixels.size()), out.pixels.data()));
}

// Converts straight BGRA FrameBuffer to premultiplied copy for Exporter::encodePngBytes
FrameBuffer toPremulForEncode(const FrameBuffer& straight) {
    FrameBuffer out = straight;
    const size_t n = static_cast<size_t>(out.width) * static_cast<size_t>(out.height);
    uint8_t* p = out.pixels.data();
    for (size_t i = 0; i < n; ++i) {
        const uint8_t a = p[3];
        if (a == 0) {
            p[0] = p[1] = p[2] = 0;
        } else if (a < 255) {
            p[0] = static_cast<uint8_t>((static_cast<uint32_t>(p[0]) * a + 127u) / 255u);
            p[1] = static_cast<uint8_t>((static_cast<uint32_t>(p[1]) * a + 127u) / 255u);
            p[2] = static_cast<uint8_t>((static_cast<uint32_t>(p[2]) * a + 127u) / 255u);
        }
        p += 4;
    }
    return out;
}

} // namespace

bool LayeredDocumentIO::save(D2DContext& d2d, const CaptureDocument& doc, const std::wstring& filePath) {
    if (doc.empty() || !d2d.wicFactory()) return false;

    Exporter exporter(d2d);

    // Pre-render Frame 0 (with annotations & torn edges!) into a tiny embedded preview thumbnail
    const FrameBuffer rendered0 = exporter.renderFrame(doc.frameAt(0));
    const FrameBuffer thumb = downscalePremulThumb(d2d.wicFactory(), rendered0);

    std::error_code ec;
    const fs::path dstPath(filePath);
    if (dstPath.has_parent_path()) {
        fs::create_directories(dstPath.parent_path(), ec);
    }

    const std::wstring tmpPath = filePath + L".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs) return false;

        // 1. Header
        const uint32_t frameCount = static_cast<uint32_t>(doc.frameCount());
        const int32_t fps = static_cast<int32_t>(doc.playbackFps());
        if (!writePod(ofs, kFsnipMagic) || !writePod(ofs, kFsnipVersion) ||
            !writePod(ofs, frameCount) || !writePod(ofs, fps)) {
            return false;
        }

        // 2. Embedded premultiplied BGRA preview thumbnail
        const int32_t tw = thumb.isValid() ? thumb.width : 0;
        const int32_t th = thumb.isValid() ? thumb.height : 0;
        const uint32_t tBytes = thumb.isValid() ? static_cast<uint32_t>(thumb.pixels.size()) : 0u;
        if (!writePod(ofs, tw) || !writePod(ofs, th) || !writePod(ofs, tBytes)) return false;
        if (tBytes > 0) {
            ofs.write(reinterpret_cast<const char*>(thumb.pixels.data()), static_cast<std::streamsize>(tBytes));
        }

        // 3. Per-frame base image (lossless PNG) + TearBorderConfig + vector annotations
        for (size_t i = 0; i < doc.frameCount(); ++i) {
            const auto& fd = doc.frameAt(i);
            const auto& img = fd.image();

            const auto pngBytes = exporter.encodePngBytes(toPremulForEncode(img));
            const uint32_t pngSize = static_cast<uint32_t>(pngBytes.size());
            if (!writePod(ofs, img.timestampUs) ||
                !writePod(ofs, img.virtualOrigin.x) || !writePod(ofs, img.virtualOrigin.y) ||
                !writePod(ofs, img.virtualOrigin.width) || !writePod(ofs, img.virtualOrigin.height) ||
                !writePod(ofs, pngSize)) {
                return false;
            }
            if (pngSize > 0) {
                ofs.write(reinterpret_cast<const char*>(pngBytes.data()), static_cast<std::streamsize>(pngSize));
            }

            // Tear border settings
            const auto& tb = fd.tearBorder();
            const uint8_t tbFlags = static_cast<uint8_t>(
                (tb.top ? 1 : 0) | (tb.bottom ? 2 : 0) | (tb.left ? 4 : 0) |
                (tb.right ? 8 : 0) | (tb.dropShadow ? 16 : 0));
            const int32_t nextStep = fd.nextStepNumber();
            if (!writePod(ofs, tbFlags) || !writePod(ofs, tb.toothSize) ||
                !writePod(ofs, tb.toothDepth) || !writePod(ofs, tb.seed) ||
                !writePod(ofs, nextStep)) {
                return false;
            }

            // v3: non-destructive ImageTransform (preserves untouched raw base image underneath)
            const auto& xf = fd.transform();
            const int32_t xfRot = static_cast<int32_t>(xf.rotationQuarterTurns);
            const uint8_t xfFlags = static_cast<uint8_t>(
                (xf.flipH ? 1 : 0) | (xf.flipV ? 2 : 0) | (xf.lockAspect ? 4 : 0));
            const int32_t xfW = static_cast<int32_t>(xf.targetWidth);
            const int32_t xfH = static_cast<int32_t>(xf.targetHeight);
            if (!writePod(ofs, xfRot) || !writePod(ofs, xfFlags) ||
                !writePod(ofs, xfW) || !writePod(ofs, xfH)) {
                return false;
            }

            // Annotations
            const auto& anns = fd.annotations();
            const uint32_t annCount = static_cast<uint32_t>(anns.size());
            if (!writePod(ofs, annCount)) return false;

            for (const auto& a : anns) {
                const uint32_t kind = static_cast<uint32_t>(a.kind);
                const uint8_t flags = static_cast<uint8_t>(
                    (a.filled ? 1 : 0) | (a.bold ? 2 : 0) | (a.textBackdrop ? 4 : 0) | (a.visible ? 0 : 8));
                if (!writePod(ofs, a.id) || !writePod(ofs, kind) ||
                    !writePod(ofs, a.color.r) || !writePod(ofs, a.color.g) ||
                    !writePod(ofs, a.color.b) || !writePod(ofs, a.color.a) ||
                    !writePod(ofs, a.strokeWidth) || !writePod(ofs, flags) ||
                    !writePod(ofs, a.start.x) || !writePod(ofs, a.start.y) ||
                    !writePod(ofs, a.end.x) || !writePod(ofs, a.end.y) ||
                    !writePod(ofs, a.fontSize) || !writePod(ofs, a.stepNumber) ||
                    !writePod(ofs, a.pixelateBlockSize)) {
                    return false;
                }

                const uint32_t ptCount = static_cast<uint32_t>(a.points.size());
                if (!writePod(ofs, ptCount)) return false;
                for (const auto& pt : a.points) {
                    if (!writePod(ofs, pt.x) || !writePod(ofs, pt.y)) return false;
                }

                const std::string utf8 = wideToUtf8(a.text);
                const uint32_t textLen = static_cast<uint32_t>(utf8.size());
                if (!writePod(ofs, textLen)) return false;
                if (textLen > 0) {
                    ofs.write(utf8.data(), static_cast<std::streamsize>(textLen));
                }

                // v2: per-annotation dynamic eraser mask strokes
                const uint32_t maskCount = static_cast<uint32_t>(a.maskStrokes.size());
                if (!writePod(ofs, maskCount)) return false;
                for (const auto& ms : a.maskStrokes) {
                    const uint32_t mptCount = static_cast<uint32_t>(ms.points.size());
                    if (!writePod(ofs, ms.radius) || !writePod(ofs, mptCount)) return false;
                    for (const auto& pt : ms.points) {
                        if (!writePod(ofs, pt.x) || !writePod(ofs, pt.y)) return false;
                    }
                }

                // v3: CloneStamp source offset & feather softness
                if (!writePod(ofs, a.cloneSourceOffset.x) || !writePod(ofs, a.cloneSourceOffset.y) ||
                    !writePod(ofs, a.cloneSoftness)) {
                    return false;
                }

                // v4: Visual Free Transform region geometry + lossless sourcePatch PNG
                const uint8_t trFlags = static_cast<uint8_t>(a.eraseSourceCutout ? 1 : 0);
                std::vector<uint8_t> patchPng;
                if (a.kind == AnnotationKind::TransformedRegion && a.sourcePatch.isValid()) {
                    patchPng = exporter.encodePngBytes(toPremulForEncode(a.sourcePatch));
                }
                const uint32_t patchPngSize = static_cast<uint32_t>(patchPng.size());
                if (!writePod(ofs, a.transformCenter.x) || !writePod(ofs, a.transformCenter.y) ||
                    !writePod(ofs, a.transformWidth) || !writePod(ofs, a.transformHeight) ||
                    !writePod(ofs, a.transformAngleDeg) ||
                    !writePod(ofs, a.sourceCutoutRect.x) || !writePod(ofs, a.sourceCutoutRect.y) ||
                    !writePod(ofs, a.sourceCutoutRect.width) || !writePod(ofs, a.sourceCutoutRect.height) ||
                    !writePod(ofs, trFlags) || !writePod(ofs, patchPngSize)) {
                    return false;
                }
                if (patchPngSize > 0) {
                    ofs.write(reinterpret_cast<const char*>(patchPng.data()), static_cast<std::streamsize>(patchPngSize));
                }
            }
        }
        ofs.flush();
        if (!ofs.good()) return false;
    }

    // Atomic replacement (works cleanly across local NTFS and SMB shares)
    if (!MoveFileExW(tmpPath.c_str(), filePath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        fs::remove(tmpPath, ec);
        return false;
    }
    // Notify Windows Explorer immediately (non-blocking) so fresh & edited .fsnip thumbnails render right away
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, filePath.c_str(), nullptr);
    return true;
}

bool LayeredDocumentIO::readEmbeddedThumbnail(const std::wstring& filePath, FrameBuffer& outThumb, int* outFrameCount) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs) return false;

    uint32_t magic = 0, ver = 0, frameCount = 0;
    int32_t fps = 30;
    if (!readPod(ifs, magic) || !readPod(ifs, ver) || !readPod(ifs, frameCount) || !readPod(ifs, fps)) {
        return false;
    }
    if (magic != kFsnipMagic || ver < 1u || ver > kFsnipVersion) return false;
    if (outFrameCount) *outFrameCount = static_cast<int>(frameCount);

    int32_t tw = 0, th = 0;
    uint32_t tBytes = 0;
    if (!readPod(ifs, tw) || !readPod(ifs, th) || !readPod(ifs, tBytes)) return false;
    if (tw <= 0 || th <= 0 || tw > 512 || th > 512 || tBytes != static_cast<uint32_t>(tw * th * 4)) {
        return false;
    }

    outThumb.allocate(tw, th);
    ifs.read(reinterpret_cast<char*>(outThumb.pixels.data()), static_cast<std::streamsize>(tBytes));
    return ifs.good() || (ifs.gcount() == static_cast<std::streamsize>(tBytes));
}

bool LayeredDocumentIO::load(D2DContext& d2d, const std::wstring& filePath, CaptureDocument& outDoc) {
    if (!d2d.wicFactory()) return false;
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs) return false;

    uint32_t magic = 0, ver = 0, frameCount = 0;
    int32_t fps = 30;
    if (!readPod(ifs, magic) || !readPod(ifs, ver) || !readPod(ifs, frameCount) || !readPod(ifs, fps)) {
        return false;
    }
    if (magic != kFsnipMagic || ver < 1u || ver > kFsnipVersion || frameCount == 0 || frameCount > 512) {
        return false;
    }

    // Skip embedded thumbnail
    int32_t tw = 0, th = 0;
    uint32_t tBytes = 0;
    if (!readPod(ifs, tw) || !readPod(ifs, th) || !readPod(ifs, tBytes)) return false;
    if (tBytes > 16u * 1024u * 1024u) return false;
    if (tBytes > 0) {
        ifs.seekg(static_cast<std::streamoff>(tBytes), std::ios::cur);
        if (!ifs.good()) return false;
    }

    std::vector<FrameState> states;
    states.reserve(frameCount);

    for (uint32_t f = 0; f < frameCount; ++f) {
        FrameState st;
        uint32_t pngSize = 0;
        if (!readPod(ifs, st.image.timestampUs) ||
            !readPod(ifs, st.image.virtualOrigin.x) || !readPod(ifs, st.image.virtualOrigin.y) ||
            !readPod(ifs, st.image.virtualOrigin.width) || !readPod(ifs, st.image.virtualOrigin.height) ||
            !readPod(ifs, pngSize) || pngSize == 0 || pngSize > 64u * 1024u * 1024u) {
            return false;
        }

        std::vector<uint8_t> pngBytes(pngSize);
        ifs.read(reinterpret_cast<char*>(pngBytes.data()), static_cast<std::streamsize>(pngSize));
        if (!ifs.good()) return false;

        const uint64_t ts = st.image.timestampUs;
        const PixelRect vo = st.image.virtualOrigin;
        if (!decodePngBytesToBgra(d2d.wicFactory(), pngBytes, st.image)) return false;
        st.image.timestampUs = ts;
        st.image.virtualOrigin = vo;

        uint8_t tbFlags = 0;
        int32_t nextStep = 1;
        if (!readPod(ifs, tbFlags) || !readPod(ifs, st.tearBorder.toothSize) ||
            !readPod(ifs, st.tearBorder.toothDepth) || !readPod(ifs, st.tearBorder.seed) ||
            !readPod(ifs, nextStep)) {
            return false;
        }
        st.tearBorder.top = (tbFlags & 1) != 0;
        st.tearBorder.bottom = (tbFlags & 2) != 0;
        st.tearBorder.left = (tbFlags & 4) != 0;
        st.tearBorder.right = (tbFlags & 8) != 0;
        st.tearBorder.dropShadow = (tbFlags & 16) != 0;
        st.nextStepNumber = std::max(1, nextStep);

        if (ver >= 3u) {
            int32_t xfRot = 0, xfW = 0, xfH = 0;
            uint8_t xfFlags = 0;
            if (!readPod(ifs, xfRot) || !readPod(ifs, xfFlags) ||
                !readPod(ifs, xfW) || !readPod(ifs, xfH)) {
                return false;
            }
            st.transform.rotationQuarterTurns = xfRot;
            st.transform.flipH = (xfFlags & 1) != 0;
            st.transform.flipV = (xfFlags & 2) != 0;
            st.transform.lockAspect = (xfFlags & 4) != 0;
            st.transform.targetWidth = xfW;
            st.transform.targetHeight = xfH;
            st.transform.canonicalize(st.image.width, st.image.height);
        }

        uint32_t annCount = 0;
        if (!readPod(ifs, annCount) || annCount > 10000u) return false;
        st.annotations.reserve(annCount);

        for (uint32_t aIdx = 0; aIdx < annCount; ++aIdx) {
            Annotation a;
            uint32_t kind = 0;
            uint8_t flags = 0;
            if (!readPod(ifs, a.id) || !readPod(ifs, kind) ||
                !readPod(ifs, a.color.r) || !readPod(ifs, a.color.g) ||
                !readPod(ifs, a.color.b) || !readPod(ifs, a.color.a) ||
                !readPod(ifs, a.strokeWidth) || !readPod(ifs, flags) ||
                !readPod(ifs, a.start.x) || !readPod(ifs, a.start.y) ||
                !readPod(ifs, a.end.x) || !readPod(ifs, a.end.y) ||
                !readPod(ifs, a.fontSize) || !readPod(ifs, a.stepNumber) ||
                !readPod(ifs, a.pixelateBlockSize)) {
                return false;
            }
            a.kind = static_cast<AnnotationKind>(kind);
            a.filled = (flags & 1) != 0;
            a.bold = (flags & 2) != 0;
            a.textBackdrop = (flags & 4) != 0;
            a.visible = (flags & 8) == 0;

            uint32_t ptCount = 0;
            if (!readPod(ifs, ptCount) || ptCount > 200000u) return false;
            a.points.resize(ptCount);
            for (uint32_t p = 0; p < ptCount; ++p) {
                if (!readPod(ifs, a.points[p].x) || !readPod(ifs, a.points[p].y)) return false;
            }

            uint32_t textLen = 0;
            if (!readPod(ifs, textLen) || textLen > 100000u) return false;
            if (textLen > 0) {
                std::string utf8(textLen, '\0');
                ifs.read(utf8.data(), static_cast<std::streamsize>(textLen));
                if (!ifs.good()) return false;
                a.text = utf8ToWide(utf8);
            }

            if (ver >= 2u) {
                uint32_t maskCount = 0;
                if (!readPod(ifs, maskCount) || maskCount > 10000u) return false;
                a.maskStrokes.resize(maskCount);
                for (uint32_t m = 0; m < maskCount; ++m) {
                    uint32_t mptCount = 0;
                    if (!readPod(ifs, a.maskStrokes[m].radius) || !readPod(ifs, mptCount) || mptCount > 200000u) {
                        return false;
                    }
                    a.maskStrokes[m].points.resize(mptCount);
                    for (uint32_t mp = 0; mp < mptCount; ++mp) {
                        if (!readPod(ifs, a.maskStrokes[m].points[mp].x) || !readPod(ifs, a.maskStrokes[m].points[mp].y)) {
                            return false;
                        }
                    }
                }
            }
            if (ver >= 3u) {
                if (!readPod(ifs, a.cloneSourceOffset.x) || !readPod(ifs, a.cloneSourceOffset.y) ||
                    !readPod(ifs, a.cloneSoftness)) {
                    return false;
                }
            }
            if (ver >= 4u) {
                uint8_t trFlags = 1;
                uint32_t patchPngSize = 0;
                if (!readPod(ifs, a.transformCenter.x) || !readPod(ifs, a.transformCenter.y) ||
                    !readPod(ifs, a.transformWidth) || !readPod(ifs, a.transformHeight) ||
                    !readPod(ifs, a.transformAngleDeg) ||
                    !readPod(ifs, a.sourceCutoutRect.x) || !readPod(ifs, a.sourceCutoutRect.y) ||
                    !readPod(ifs, a.sourceCutoutRect.width) || !readPod(ifs, a.sourceCutoutRect.height) ||
                    !readPod(ifs, trFlags) || !readPod(ifs, patchPngSize) || patchPngSize > 64u * 1024u * 1024u) {
                    return false;
                }
                a.eraseSourceCutout = (trFlags & 1) != 0;
                if (patchPngSize > 0) {
                    std::vector<uint8_t> patchBytes(patchPngSize);
                    ifs.read(reinterpret_cast<char*>(patchBytes.data()), static_cast<std::streamsize>(patchPngSize));
                    if (!ifs.good()) return false;
                    if (!decodePngBytesToBgra(d2d.wicFactory(), patchBytes, a.sourcePatch)) return false;
                }
            }
            st.annotations.push_back(std::move(a));
        }
        states.push_back(std::move(st));
    }

    // Reconstruct CaptureDocument preserving all layers cleanly
    std::vector<FrameBuffer> baseImages;
    baseImages.reserve(states.size());
    for (const auto& s : states) baseImages.push_back(s.image);
    outDoc.loadFrames(std::move(baseImages), fps);
    for (size_t i = 0; i < states.size(); ++i) {
        outDoc.frameAt(i).restoreState(states[i]);
    }
    ImageMetadata meta;
    meta.filePath = filePath;
    meta.formatName = L"FastSnip Layered (.fsnip)";
    std::error_code ec;
    const auto sz = fs::file_size(filePath, ec);
    if (!ec) meta.fileSizeBytes = static_cast<uint64_t>(sz);
    outDoc.setMetadata(std::move(meta));
    return !outDoc.empty();
}

} // namespace fastsnip
