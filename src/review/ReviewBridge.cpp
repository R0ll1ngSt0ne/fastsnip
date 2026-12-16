#include "review/ReviewBridge.h"

#include "render/CanvasRenderer.h"
#include "storage/LayeredDocumentIO.h"

#include <windows.h>
#include <winhttp.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fastsnip {

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

class WinHttpGuard {
public:
    explicit WinHttpGuard(HINTERNET h = nullptr) noexcept : h_(h) {}
    ~WinHttpGuard() { if (h_) WinHttpCloseHandle(h_); }
    WinHttpGuard(const WinHttpGuard&) = delete;
    WinHttpGuard& operator=(const WinHttpGuard&) = delete;
    HINTERNET get() const noexcept { return h_; }
    explicit operator bool() const noexcept { return h_ != nullptr; }
private:
    HINTERNET h_ = nullptr;
};

D2D1_COLOR_F flagColor(TileFlagStatus st) noexcept {
    switch (st) {
        case TileFlagStatus::Fix:    return D2D1::ColorF(0.96f, 0.24f, 0.22f, 1.0f); // Crisp Red
        case TileFlagStatus::AiFlag: return D2D1::ColorF(0.98f, 0.65f, 0.10f, 1.0f); // Amber AI Flag
        case TileFlagStatus::Minor:  return D2D1::ColorF(0.96f, 0.80f, 0.14f, 1.0f); // Yellow Minor
        case TileFlagStatus::Pass:   return D2D1::ColorF(0.18f, 0.80f, 0.45f, 1.0f); // Green Pass
        default:                     return D2D1::ColorF(0.20f, 0.72f, 1.00f, 1.0f);
    }
}

const wchar_t* flagBadgeText(TileFlagStatus st) noexcept {
    switch (st) {
        case TileFlagStatus::Fix:    return L"FIX";
        case TileFlagStatus::AiFlag: return L"AI";
        case TileFlagStatus::Minor:  return L"MINOR";
        case TileFlagStatus::Pass:   return L"OK";
        default:                     return L"";
    }
}

std::wstring lowerExt(const fs::path& p) {
    std::wstring ext = p.extension().wstring();
    for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
    return ext;
}

bool atomicWriteUtf8File(const std::wstring& path, const std::string& bytes) {
    if (path.empty()) return false;
    std::error_code ec;
    const fs::path p(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    const std::wstring tmpPath = path + L".tmp";
    {
        std::ofstream ofs(fs::path(tmpPath), std::ios::binary | std::ios::trunc);
        if (!ofs) return false;
        ofs.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        ofs.flush();
        if (!ofs.good()) return false;
    }
    return MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

} // namespace

ReviewBridge::ReviewBridge(D2DContext& d2d) : d2d_(d2d), exporter_(d2d) {}

bool ReviewBridge::signalNamedEvent(const std::wstring& eventName) noexcept {
    if (eventName.empty()) return false;
    HANDLE h = OpenEventW(EVENT_MODIFY_STATE, FALSE, eventName.c_str());
    if (!h) {
        h = CreateEventW(nullptr, TRUE, FALSE, eventName.c_str());
    }
    if (!h) return false;
    const BOOL ok = SetEvent(h);
    CloseHandle(h);
    return ok != FALSE;
}

bool ReviewBridge::downloadUrlToFile(const std::wstring& url, std::wstring& outLocalPath) const {
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {};
    wchar_t path[2048] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) {
        return false;
    }

    WinHttpGuard session(WinHttpOpen(
        L"FastSnip-Review/1.0 (Windows)",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0));
    if (!session) return false;
    WinHttpSetTimeouts(session.get(), 5000, 6000, 6000, 12000);

    WinHttpGuard conn(WinHttpConnect(session.get(), host, uc.nPort, 0));
    if (!conn) return false;

    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    WinHttpGuard req(WinHttpOpenRequest(
        conn.get(), L"GET", path[0] ? path : L"/", nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!req) return false;

    if (!WinHttpSendRequest(req.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(req.get(), nullptr)) {
        return false;
    }

    DWORD status = 0;
    DWORD statusSz = sizeof(status);
    if (!WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSz, WINHTTP_NO_HEADER_INDEX) ||
        status < 200 || status >= 300) {
        return false;
    }

    // Derive file extension from URL path (default .png)
    std::wstring ext = L".png";
    std::wstring cleanPath(path);
    const size_t q = cleanPath.find(L'?');
    if (q != std::wstring::npos) cleanPath.resize(q);
    const std::wstring urlExt = lowerExt(fs::path(cleanPath));
    if (urlExt == L".png" || urlExt == L".jpg" || urlExt == L".jpeg" || urlExt == L".bmp" || urlExt == L".gif" || urlExt == L".webp") {
        ext = urlExt;
    }

    wchar_t tempDir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tempDir);
    const fs::path cacheDir = fs::path(tempDir) / L"FastSnipUrlCache";
    std::error_code ec;
    fs::create_directories(cacheDir, ec);
    const size_t hVal = std::hash<std::wstring>{}(url) ^ static_cast<size_t>(GetTickCount64());
    const fs::path dst = cacheDir / (L"img_" + std::to_wstring(hVal) + ext);

    std::ofstream ofs(dst, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;

    constexpr size_t kMaxBytes = 64u * 1024u * 1024u; // 64 MB safety cap
    size_t total = 0;
    std::vector<char> chunk(16384);
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.get(), &avail) || avail == 0) break;
        while (avail > 0) {
            const DWORD want = std::min<DWORD>(avail, static_cast<DWORD>(chunk.size()));
            DWORD got = 0;
            if (!WinHttpReadData(req.get(), chunk.data(), want, &got) || got == 0) break;
            total += got;
            if (total > kMaxBytes) return false;
            ofs.write(chunk.data(), static_cast<std::streamsize>(got));
            avail -= got;
        }
    }
    ofs.flush();
    if (!ofs.good() || total == 0) return false;
    outLocalPath = dst.wstring();
    return true;
}

bool ReviewBridge::decodeLocalImageFrames(const std::wstring& path, std::vector<FrameBuffer>& outFrames) const {
    if (path.empty()) return false;
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic) {
        return false;
    }
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic->CreateDecoderFromFilename(
            path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder))) {
        return false;
    }
    UINT count = 0;
    if (FAILED(decoder->GetFrameCount(&count)) || count == 0) return false;
    const UINT limit = std::min<UINT>(count, 180u);
    for (UINT i = 0; i < limit; ++i) {
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(i, &frame))) continue;
        UINT w = 0, h = 0;
        if (FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0) continue;
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic->CreateFormatConverter(&conv))) continue;
        if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
            continue;
        }
        FrameBuffer fb;
        fb.allocate(static_cast<int>(w), static_cast<int>(h));
        if (SUCCEEDED(conv->CopyPixels(nullptr, static_cast<UINT>(fb.stride), static_cast<UINT>(fb.pixels.size()), fb.pixels.data()))) {
            outFrames.push_back(std::move(fb));
        }
    }
    return !outFrames.empty();
}

ReviewLoadResult ReviewBridge::loadSingleTargetSync(const std::wstring& target) const {
    ReviewLoadResult res;
    std::wstring localPath = target;
    if (isHttpUrl(target)) {
        if (!downloadUrlToFile(target, localPath)) {
            res.error = L"Could not download image URL";
            return res;
        }
        res.displayName = target;
    } else if (isFileUrl(target)) {
        localPath = decodeFileUrlToPath(target);
        res.displayName = fs::path(localPath).filename().wstring();
    } else {
        res.displayName = fs::path(localPath).filename().wstring();
    }

    if (lowerExt(fs::path(localPath)) == L".fsnip") {
        if (LayeredDocumentIO::load(d2d_, localPath, res.doc) && !res.doc.empty()) {
            res.ok = true;
            return res;
        }
        res.error = L"Failed to open .fsnip project";
        return res;
    }

    std::vector<FrameBuffer> frames;
    if (!decodeLocalImageFrames(localPath, frames)) {
        res.error = L"Failed to decode image: " + res.displayName;
        return res;
    }
    res.doc.loadFrames(std::move(frames), 12);
    res.ok = !res.doc.empty();
    return res;
}

ReviewLoadResult ReviewBridge::loadReviewManifestSync(const std::wstring& manifestPath) const {
    ReviewLoadResult res;
    std::ifstream ifs(fs::path(manifestPath), std::ios::binary);
    if (!ifs) {
        res.error = L"Could not read review manifest";
        return res;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    auto cfgOpt = parseReviewSessionJson(ss.str());
    if (!cfgOpt) {
        res.error = L"Invalid review manifest JSON";
        return res;
    }
    ReviewSessionConfig cfg = std::move(*cfgOpt);
    std::vector<FrameBuffer> allFrames;
    for (const auto& imgTarget : cfg.images) {
        std::wstring localPath = imgTarget;
        if (isHttpUrl(imgTarget)) {
            if (!downloadUrlToFile(imgTarget, localPath)) {
                res.error = L"Failed to fetch review image URL";
                res.reviewConfig = std::move(cfg);
                return res;
            }
        } else if (isFileUrl(imgTarget)) {
            localPath = decodeFileUrlToPath(imgTarget);
        }
        std::vector<FrameBuffer> decoded;
        if (!decodeLocalImageFrames(localPath, decoded)) {
            res.error = L"Failed to decode review image: " + fs::path(localPath).filename().wstring();
            res.reviewConfig = std::move(cfg);
            return res;
        }
        for (auto& fb : decoded) allFrames.push_back(std::move(fb));
    }
    if (allFrames.empty()) {
        res.error = L"Review manifest contained zero decodable frames";
        res.reviewConfig = std::move(cfg);
        return res;
    }
    res.doc.loadFrames(std::move(allFrames), 12);
    res.displayName = cfg.title;
    res.reviewConfig = std::move(cfg);
    res.ok = true;
    return res;
}

void ReviewBridge::renderTileFlags(
    D2DContext& d2d,
    ID2D1RenderTarget* rt,
    const ReviewGridSpec& grid,
    const std::vector<TileFlag>& flags,
    std::optional<int> hoveredTile) {
    if (!rt || !grid.valid()) return;

    auto badgeFmt = d2d.createTextFormat(11.0f, true);
    auto noteFmt = d2d.createTextFormat(10.5f, false);

    // Subtle hover outline for Tile-Flag snap mode
    if (hoveredTile && *hoveredTile >= 0 && *hoveredTile < grid.totalTiles()) {
        const RectF r = grid.tileRect(*hoveredTile);
        ComPtr<ID2D1SolidColorBrush> hovBrush;
        rt->CreateSolidColorBrush(D2D1::ColorF(0.25f, 0.78f, 1.0f, 0.90f), &hovBrush);
        if (hovBrush) {
            rt->DrawRectangle(D2D1::RectF(r.left + 1.0f, r.top + 1.0f, r.right - 1.0f, r.bottom - 1.0f), hovBrush.Get(), 2.5f);
        }
    }

    for (const auto& f : flags) {
        if (f.status == TileFlagStatus::None || f.tileIndex < 0 || f.tileIndex >= grid.totalTiles()) continue;
        const RectF r = grid.tileRect(f.tileIndex);
        const D2D1_COLOR_F col = flagColor(f.status);

        ComPtr<ID2D1SolidColorBrush> borderBr, tintBr, darkBr, whiteBr;
        rt->CreateSolidColorBrush(col, &borderBr);
        rt->CreateSolidColorBrush(D2D1::ColorF(col.r, col.g, col.b, 0.14f), &tintBr);
        rt->CreateSolidColorBrush(D2D1::ColorF(0.06f, 0.08f, 0.12f, 0.86f), &darkBr);
        rt->CreateSolidColorBrush(D2D1::ColorF(0.98f, 0.99f, 1.0f, 1.0f), &whiteBr);

        const D2D1_RECT_F dr = D2D1::RectF(r.left + 1.5f, r.top + 1.5f, r.right - 1.5f, r.bottom - 1.5f);
        if (tintBr) rt->FillRectangle(dr, tintBr.Get());
        if (borderBr) rt->DrawRectangle(dr, borderBr.Get(), 3.0f);

        // Top-right crisp status pill (FIX / AI / MINOR / OK)
        const std::wstring badge = flagBadgeText(f.status);
        const float pillW = std::max(34.0f, static_cast<float>(badge.size()) * 8.5f + 12.0f);
        const D2D1_RECT_F pill = D2D1::RectF(r.right - pillW - 4.0f, r.top + 3.0f, r.right - 4.0f, r.top + 20.0f);
        if (borderBr) rt->FillRoundedRectangle(D2D1::RoundedRect(pill, 4.0f, 4.0f), borderBr.Get());
        if (badgeFmt && whiteBr) {
            badgeFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            badgeFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rt->DrawTextW(badge.c_str(), static_cast<UINT32>(badge.size()), badgeFmt.Get(), pill, whiteBr.Get());
        }

        // Bottom readable note strip when a note is attached
        if (!f.note.empty() && noteFmt && darkBr && whiteBr) {
            const D2D1_RECT_F strip = D2D1::RectF(r.left + 3.0f, r.bottom - 20.0f, r.right - 3.0f, r.bottom - 3.0f);
            rt->FillRoundedRectangle(D2D1::RoundedRect(strip, 3.0f, 3.0f), darkBr.Get());
            noteFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            noteFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            const D2D1_RECT_F txtR = D2D1::RectF(strip.left + 5.0f, strip.top, strip.right - 4.0f, strip.bottom);
            rt->DrawTextW(f.note.c_str(), static_cast<UINT32>(f.note.size()), noteFmt.Get(), txtR, whiteBr.Get());
        }
    }
}

FrameBuffer ReviewBridge::renderAnnotatedFrameWithFlags(
    const FrameDocument& frame,
    const std::optional<ReviewGridSpec>& grid,
    const std::vector<TileFlag>& flags) const {
    FrameBuffer base = exporter_.renderFrame(frame);
    if (!base.isValid() || !grid.has_value() || !grid->valid()) return base;

    bool hasAnyFlag = false;
    for (const auto& f : flags) {
        if (f.status != TileFlagStatus::None) { hasAnyFlag = true; break; }
    }
    if (!hasAnyFlag || !d2d_.wicFactory() || !d2d_.d2dFactory()) return base;

    ComPtr<IWICBitmap> wicBmp;
    if (FAILED(d2d_.wicFactory()->CreateBitmapFromMemory(
            static_cast<UINT>(base.width), static_cast<UINT>(base.height),
            GUID_WICPixelFormat32bppPBGRA, static_cast<UINT>(base.stride),
            static_cast<UINT>(base.pixels.size()), base.pixels.data(), &wicBmp))) {
        return base;
    }

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(d2d_.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &rt))) return base;

    rt->BeginDraw();
    renderTileFlags(d2d_, rt.Get(), *grid, flags, std::nullopt);
    if (FAILED(rt->EndDraw())) return base;

    FrameBuffer out;
    out.allocate(base.width, base.height);
    WICRect lockRect{0, 0, base.width, base.height};
    ComPtr<IWICBitmapLock> lock;
    if (SUCCEEDED(wicBmp->Lock(&lockRect, WICBitmapLockRead, &lock))) {
        UINT stride = 0, bufSz = 0;
        BYTE* ptr = nullptr;
        lock->GetStride(&stride);
        lock->GetDataPointer(&bufSz, &ptr);
        for (int y = 0; y < base.height; ++y) {
            std::memcpy(out.pixels.data() + static_cast<size_t>(y) * out.stride,
                        ptr + static_cast<size_t>(y) * stride,
                        static_cast<size_t>(base.width) * 4);
        }
        return out;
    }
    return base;
}

ReviewSubmitResult ReviewBridge::submitReviewResult(
    const ReviewSessionConfig& cfg,
    ReviewVerdict verdict,
    const std::wstring& summaryComment,
    const CaptureDocument& doc,
    const std::vector<TileFlag>& flags) const {
    ReviewSubmitResult res;
    res.resultPath = cfg.resultPath;
    std::vector<std::wstring> framePaths;

    if (verdict != ReviewVerdict::Cancel && !doc.empty() && !cfg.annotatedImagePath.empty()) {
        std::error_code ec;
        const fs::path annPath(cfg.annotatedImagePath);
        if (annPath.has_parent_path()) fs::create_directories(annPath.parent_path(), ec);

        if (doc.frameCount() == 1) {
            const FrameBuffer fb = renderAnnotatedFrameWithFlags(doc.frameAt(0), cfg.grid, flags);
            if (exporter_.saveBufferToFile(fb, cfg.annotatedImagePath)) {
                res.annotatedImagePath = cfg.annotatedImagePath;
                framePaths.push_back(cfg.annotatedImagePath);
            }
        } else {
            // Save active frame to annotatedImagePath + all frames as numbered PNGs if multi-frame!
            const FrameBuffer activeFb = renderAnnotatedFrameWithFlags(
                doc.activeFrame(), doc.activeIndex() == 0 ? cfg.grid : std::nullopt, flags);
            if (exporter_.saveBufferToFile(activeFb, cfg.annotatedImagePath)) {
                res.annotatedImagePath = cfg.annotatedImagePath;
            }
            const fs::path stem = annPath.parent_path() / annPath.stem();
            for (size_t i = 0; i < doc.frameCount(); ++i) {
                const std::wstring fp = stem.wstring() + L"_f" + std::to_wstring(i) + L".png";
                const FrameBuffer fb = renderAnnotatedFrameWithFlags(
                    doc.frameAt(i), i == 0 ? cfg.grid : std::nullopt, flags);
                if (exporter_.saveBufferToFile(fb, fp)) {
                    framePaths.push_back(fp);
                }
            }
        }
    }

    const std::string jsonUtf8 = serializeReviewResultJson(
        cfg, verdict, summaryComment, doc, flags, res.annotatedImagePath, framePaths);
    res.ok = atomicWriteUtf8File(cfg.resultPath, jsonUtf8);

    // Always signal done event (even on cancel) so callers wake up instantaneously with zero hang!
    signalNamedEvent(cfg.doneEventName);
    return res;
}

std::wstring ReviewBridge::saveSingleReviewSheetPng(
    const ReviewSessionConfig& cfg,
    int origFrameIndex,
    const FrameDocument& frame,
    const std::vector<TileFlag>& flags) const {
    if (cfg.annotatedImagePath.empty()) return L"";
    std::error_code ec;
    const fs::path annPath(cfg.annotatedImagePath);
    if (annPath.has_parent_path()) fs::create_directories(annPath.parent_path(), ec);
    const fs::path stem = annPath.parent_path() / annPath.stem();
    const std::wstring fp = stem.wstring() + L"_f" + std::to_wstring(origFrameIndex) + L".png";
    const bool applyGrid = (origFrameIndex == 0 && cfg.hasGrid());
    const FrameBuffer fb = renderAnnotatedFrameWithFlags(
        frame,
        applyGrid ? cfg.grid : std::nullopt,
        applyGrid ? flags : std::vector<TileFlag>{});
    return exporter_.saveBufferToFile(fb, fp) ? fp : L"";
}

ReviewSubmitResult ReviewBridge::submitMultiSheetReviewResult(
    const ReviewSessionConfig& cfg,
    ReviewVerdict overallVerdict,
    std::vector<ReviewSheetResult> completedSheets) const {
    ReviewSubmitResult res;
    res.resultPath = cfg.resultPath;

    std::stable_sort(completedSheets.begin(), completedSheets.end(),
                     [](const ReviewSheetResult& a, const ReviewSheetResult& b) {
                         return a.frameIndex < b.frameIndex;
                     });

    std::wstring primaryAnnotatedImagePath;
    if (overallVerdict != ReviewVerdict::Cancel) {
        for (const auto& s : completedSheets) {
            if (s.verdict == ReviewVerdict::NeedsFix && !s.annotatedImagePath.empty()) {
                primaryAnnotatedImagePath = s.annotatedImagePath;
                break;
            }
        }
        if (primaryAnnotatedImagePath.empty()) {
            for (const auto& s : completedSheets) {
                if (!s.annotatedImagePath.empty()) {
                    primaryAnnotatedImagePath = s.annotatedImagePath;
                    break;
                }
            }
        }
        if (!primaryAnnotatedImagePath.empty() && !cfg.annotatedImagePath.empty() &&
            _wcsicmp(primaryAnnotatedImagePath.c_str(), cfg.annotatedImagePath.c_str()) != 0) {
            std::error_code ec;
            const fs::path annPath(cfg.annotatedImagePath);
            if (annPath.has_parent_path()) fs::create_directories(annPath.parent_path(), ec);
            fs::copy_file(fs::path(primaryAnnotatedImagePath), annPath, fs::copy_options::overwrite_existing, ec);
        }
        res.annotatedImagePath = primaryAnnotatedImagePath;
    }

    const std::string jsonUtf8 = serializeMultiSheetReviewResultJson(
        cfg, overallVerdict, std::move(completedSheets), primaryAnnotatedImagePath);
    res.ok = atomicWriteUtf8File(cfg.resultPath, jsonUtf8);

    // Always signal done event (even on cancel) so callers wake up instantaneously with zero hang!
    signalNamedEvent(cfg.doneEventName);
    return res;
}

} // namespace fastsnip
