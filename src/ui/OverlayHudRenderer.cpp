#include "ui/OverlayHudRenderer.h"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

OverlayHudRenderer::OverlayHudRenderer(D2DContext& d2d) : d2d_(d2d) {}

void OverlayHudRenderer::primaryMonitorAnchor(
    const CaptureSession& session,
    int rtW,
    float& anchorX,
    float& anchorW) {
    anchorX = 0.0f;
    anchorW = static_cast<float>(rtW);
    for (const auto& m : session.monitors) {
        if (m.isPrimary) {
            anchorX = static_cast<float>(m.bounds.x - session.virtualDesktop.x);
            anchorW = static_cast<float>(m.bounds.width);
            break;
        }
    }
}

void OverlayHudRenderer::drawMagnifier(
    ID2D1RenderTarget* rt,
    ID2D1Bitmap* frameBitmap,
    const FrameBuffer& fb,
    int rtW,
    int rtH,
    float cx,
    float cy) const {
    if (!rt || !frameBitmap || !fb.isValid()) return;

    constexpr float kLoupeSize = 128.0f;
    constexpr float kInfoH = 38.0f;
    constexpr int kZoom = 8;
    constexpr float kHalfSrc = (kLoupeSize / static_cast<float>(kZoom)) * 0.5f;

    float lx = cx + 22.0f;
    float ly = cy + 22.0f;
    if (lx + kLoupeSize + 8.0f > static_cast<float>(rtW)) lx = cx - kLoupeSize - 22.0f;
    if (ly + kLoupeSize + kInfoH + 8.0f > static_cast<float>(rtH)) ly = cy - kLoupeSize - kInfoH - 22.0f;
    lx = std::clamp(lx, 6.0f, static_cast<float>(rtW) - kLoupeSize - 6.0f);
    ly = std::clamp(ly, 6.0f, static_cast<float>(rtH) - kLoupeSize - kInfoH - 6.0f);

    const D2D1_RECT_F loupeRect = D2D1::RectF(lx, ly, lx + kLoupeSize, ly + kLoupeSize);
    const D2D1_RECT_F infoRect = D2D1::RectF(lx, ly + kLoupeSize, lx + kLoupeSize, ly + kLoupeSize + kInfoH);

    ComPtr<ID2D1SolidColorBrush> bgBrush, borderBrush, whiteBrush, gridBrush, accentBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.06f, 0.08f, 0.12f, 0.94f), &bgBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.22f, 0.78f, 1.0f, 0.95f), &borderBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.97f, 1.0f, 1.0f), &whiteBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f), &gridBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.30f, 0.30f, 0.95f), &accentBrush);

    rt->FillRectangle(loupeRect, bgBrush.Get());
    const D2D1_RECT_F srcRect = D2D1::RectF(
        std::clamp(cx - kHalfSrc, 0.0f, static_cast<float>(fb.width) - kHalfSrc * 2.0f),
        std::clamp(cy - kHalfSrc, 0.0f, static_cast<float>(fb.height) - kHalfSrc * 2.0f),
        std::clamp(cx + kHalfSrc, kHalfSrc * 2.0f, static_cast<float>(fb.width)),
        std::clamp(cy + kHalfSrc, kHalfSrc * 2.0f, static_cast<float>(fb.height)));
    rt->DrawBitmap(frameBitmap, loupeRect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, srcRect);

    for (float step = static_cast<float>(kZoom); step < kLoupeSize; step += static_cast<float>(kZoom)) {
        rt->DrawLine(D2D1::Point2F(lx + step, ly), D2D1::Point2F(lx + step, ly + kLoupeSize), gridBrush.Get(), 0.75f);
        rt->DrawLine(D2D1::Point2F(lx, ly + step), D2D1::Point2F(lx + kLoupeSize, ly + step), gridBrush.Get(), 0.75f);
    }

    const float midX = lx + kLoupeSize * 0.5f;
    const float midY = ly + kLoupeSize * 0.5f;
    rt->DrawRectangle(
        D2D1::RectF(midX - kZoom * 0.5f, midY - kZoom * 0.5f, midX + kZoom * 0.5f, midY + kZoom * 0.5f),
        accentBrush.Get(),
        1.5f);

    rt->FillRectangle(infoRect, bgBrush.Get());
    const int px = std::clamp(static_cast<int>(cx), 0, fb.width - 1);
    const int py = std::clamp(static_cast<int>(cy), 0, fb.height - 1);
    const uint32_t argb = fb.sampleArgb(px, py);
    const uint8_t r = static_cast<uint8_t>((argb >> 16) & 0xFF);
    const uint8_t g = static_cast<uint8_t>((argb >> 8) & 0xFF);
    const uint8_t b = static_cast<uint8_t>(argb & 0xFF);

    ComPtr<ID2D1SolidColorBrush> swatchBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, 1.0f), &swatchBrush);
    const D2D1_RECT_F swatchRect = D2D1::RectF(lx + 8.0f, ly + kLoupeSize + 10.0f, lx + 24.0f, ly + kLoupeSize + 26.0f);
    rt->FillRectangle(swatchRect, swatchBrush.Get());
    rt->DrawRectangle(swatchRect, whiteBrush.Get(), 1.0f);

    std::wostringstream oss;
    oss << L"(" << px << L", " << py << L")\n#"
        << std::uppercase << std::hex << std::setfill(L'0')
        << std::setw(2) << static_cast<int>(r)
        << std::setw(2) << static_cast<int>(g)
        << std::setw(2) << static_cast<int>(b);
    const std::wstring info = oss.str();
    auto fmt = d2d_.createTextFormat(11.0f, false, L"Consolas");
    if (fmt) {
        rt->DrawTextW(
            info.c_str(),
            static_cast<UINT32>(info.size()),
            fmt.Get(),
            D2D1::RectF(lx + 30.0f, ly + kLoupeSize + 5.0f, lx + kLoupeSize - 4.0f, ly + kLoupeSize + kInfoH - 2.0f),
            whiteBrush.Get());
    }

    rt->DrawRectangle(D2D1::RectF(lx, ly, lx + kLoupeSize, ly + kLoupeSize + kInfoH), borderBrush.Get(), 1.5f);
}

void OverlayHudRenderer::drawMultiFrameBar(
    ID2D1RenderTarget* rt,
    const CaptureSession& session,
    int rtW,
    size_t currentFrameIdx,
    bool playing,
    bool onionSkin) const {
    if (!rt) return;
    float anchorX = 0.0f, anchorW = 0.0f;
    primaryMonitorAnchor(session, rtW, anchorX, anchorW);

    const float barW = 680.0f;
    const float barH = 38.0f;
    const float bx = anchorX + (anchorW - barW) * 0.5f;
    const float by = 16.0f;
    const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + barW, by + barH), 9.0f, 9.0f);

    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.07f, 0.09f, 0.14f, 0.92f), &bg);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.20f, 0.78f, 1.0f, 0.95f), &border);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.96f, 0.97f, 1.0f, 1.0f), &fg);
    rt->FillRoundedRectangle(pill, bg.Get());
    rt->DrawRoundedRectangle(pill, border.Get(), 1.5f);

    std::wostringstream oss;
    oss << L"MULTI-FRAME CROP  •  Frame " << (currentFrameIdx + 1) << L" / " << session.frames.size()
        << L"  |  Wheel / ←→: Scrub  •  Space: " << (playing ? L"Pause" : L"Play")
        << L"  •  O: Onion " << (onionSkin ? L"ON" : L"OFF")
        << L"  •  Drag to Crop ALL";
    const std::wstring txt = oss.str();
    auto fmt = d2d_.createTextFormat(12.5f, true);
    if (fmt) {
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt->DrawTextW(txt.c_str(), static_cast<UINT32>(txt.size()), fmt.Get(), pill.rect, fg.Get());
    }
}

void OverlayHudRenderer::drawHelpPill(ID2D1RenderTarget* rt, const CaptureSession& session, int rtW) const {
    if (!rt) return;
    float anchorX = 0.0f, anchorW = 0.0f;
    primaryMonitorAnchor(session, rtW, anchorX, anchorW);

    const float barW = 580.0f;
    const float barH = 30.0f;
    const float bx = anchorX + (anchorW - barW) * 0.5f;
    const float by = 14.0f;
    const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + barW, by + barH), 8.0f, 8.0f);

    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.07f, 0.09f, 0.14f, 0.86f), &bg);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.28f, 0.34f, 0.44f, 0.90f), &border);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.90f, 0.93f, 0.98f, 1.0f), &fg);
    rt->FillRoundedRectangle(pill, bg.Get());
    rt->DrawRoundedRectangle(pill, border.Get(), 1.0f);

    const std::wstring txt =
        L"Drag to Snip & Edit  •  Ctrl+Release: Copy Only  •  Shift+Release: Fine-Tune  •  Dbl-Click: Monitor  •  Esc: Cancel";
    auto fmt = d2d_.createTextFormat(11.5f, false);
    if (fmt) {
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt->DrawTextW(txt.c_str(), static_cast<UINT32>(txt.size()), fmt.Get(), pill.rect, fg.Get());
    }
}

} // namespace fastsnip
