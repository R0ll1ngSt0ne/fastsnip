#include "ui/OverlayHudRenderer.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

OverlayHudRenderer::OverlayHudRenderer(D2DContext& d2d) : d2d_(d2d) {}

void OverlayHudRenderer::primaryMonitorAnchor(
    const CaptureSession& session,
    int rtW,
    int rtH,
    float& anchorX,
    float& anchorY,
    float& anchorW,
    float& anchorH) noexcept {
    anchorX = 0.0f;
    anchorY = 0.0f;
    anchorW = static_cast<float>(std::max(1, rtW));
    anchorH = static_cast<float>(std::max(1, rtH > 0 ? rtH : session.virtualDesktop.height));
    for (const auto& m : session.monitors) {
        if (m.isPrimary) {
            anchorX = static_cast<float>(m.bounds.x - session.virtualDesktop.x);
            anchorY = static_cast<float>(m.bounds.y - session.virtualDesktop.y);
            anchorW = static_cast<float>(std::max(1, m.bounds.width));
            anchorH = static_cast<float>(std::max(1, m.bounds.height));
            break;
        }
    }
}

bool OverlayHudRenderer::pointInRect(D2D1_RECT_F r, float x, float y) noexcept {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

bool OverlayHudRenderer::rectsIntersect(D2D1_RECT_F a, D2D1_RECT_F b) noexcept {
    return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
}

HelpPillPlacement OverlayHudRenderer::computeHelpPillPlacement(
    const CaptureSession& session,
    int rtW,
    int rtH,
    float cursorX,
    float cursorY,
    bool hasSelection,
    const PixelRect& selection,
    bool currentlyAtBottom) noexcept {
    float anchorX = 0.0f, anchorY = 0.0f, anchorW = 0.0f, anchorH = 0.0f;
    primaryMonitorAnchor(session, rtW, rtH, anchorX, anchorY, anchorW, anchorH);

    const float barW = std::min(650.0f, std::max(260.0f, anchorW - 24.0f));
    const float barH = 30.0f;
    const float bx = anchorX + (anchorW - barW) * 0.5f;
    const float topY = anchorY + 14.0f;
    const float botY = std::max(topY + barH + 12.0f, anchorY + anchorH - barH - 20.0f);

    const D2D1_RECT_F topRect = D2D1::RectF(bx, topY, bx + barW, topY + barH);
    const D2D1_RECT_F botRect = D2D1::RectF(bx, botY, bx + barW, botY + barH);

    auto inflate = [](D2D1_RECT_F r, float pad) noexcept {
        return D2D1::RectF(r.left - pad, r.top - pad, r.right + pad, r.bottom + pad);
    };

    const bool selValid = hasSelection && !selection.isEmpty();
    const D2D1_RECT_F selRect = selValid
        ? D2D1::RectF(
              static_cast<float>(selection.x),
              static_cast<float>(selection.y),
              static_cast<float>(selection.right()),
              static_cast<float>(selection.bottom()))
        : D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);

    auto obstructed = [&](D2D1_RECT_F slot) noexcept {
        if (pointInRect(inflate(slot, 48.0f), cursorX, cursorY)) return true;
        if (selValid && rectsIntersect(inflate(slot, 18.0f), selRect)) return true;
        return false;
    };

    const bool topBlocked = obstructed(topRect);
    const bool botBlocked = obstructed(botRect);

    if (!currentlyAtBottom) {
        if (!topBlocked) return {true, false, topRect};
        if (!botBlocked) return {true, true, botRect};
        return {false, true, botRect};
    }
    if (!botBlocked) return {true, true, botRect};
    if (!topBlocked) return {true, false, topRect};
    return {false, false, topRect};
}

OverlayHudLayout OverlayHudRenderer::computeMultiFrameBarLayout(
    const CaptureSession& session,
    int rtW,
    int rtH,
    bool dockBottom) {
    OverlayHudLayout l{};
    float anchorX = 0.0f, anchorY = 0.0f, anchorW = 0.0f, anchorH = 0.0f;
    primaryMonitorAnchor(session, rtW, rtH, anchorX, anchorY, anchorW, anchorH);

    const bool showHint = (anchorW >= 886.0f);
    const float desiredW = showHint ? 856.0f : 668.0f;
    const float barW = std::min(desiredW, std::max(572.0f, anchorW - 24.0f));
    const float barH = 44.0f;
    const float bx = anchorX + (anchorW - barW) * 0.5f;
    const float topY = anchorY + 14.0f;
    const float botY = std::max(topY, anchorY + anchorH - barH - 18.0f);
    const float by = dockBottom ? botY : topY;
    const float btnTop = by + 7.0f;
    const float btnBot = by + barH - 7.0f;

    l.barRect = D2D1::RectF(bx, by, bx + barW, by + barH);
    l.showHint = showHint && (barW >= 832.0f);
    l.dockedAtBottom = dockBottom;

    float x = bx + 12.0f;
    const float statusW = l.showHint ? 204.0f : std::max(145.0f, barW - 450.0f);
    l.statusRect = D2D1::RectF(x, by + 4.0f, x + statusW, by + barH - 4.0f);
    x += statusW + 14.0f;

    l.startEndBtn = D2D1::RectF(x, btnTop, x + 86.0f, btnBot);
    x += 90.0f;
    l.alternateBtn = D2D1::RectF(x, btnTop, x + 82.0f, btnBot);
    x += 86.0f;
    l.singleBtn = D2D1::RectF(x, btnTop, x + 62.0f, btnBot);
    x += 76.0f;

    l.prevBtn = D2D1::RectF(x, btnTop, x + 28.0f, btnBot);
    x += 32.0f;
    l.playBtn = D2D1::RectF(x, btnTop, x + 64.0f, btnBot);
    x += 68.0f;
    l.nextBtn = D2D1::RectF(x, btnTop, x + 28.0f, btnBot);
    x += 34.0f;

    l.dockBtn = D2D1::RectF(x, btnTop, x + 28.0f, btnBot);
    x += 38.0f;

    if (l.showHint) {
        l.hintRect = D2D1::RectF(x, by + 4.0f, bx + barW - 10.0f, by + barH - 4.0f);
    }
    return l;
}

OverlayHudAction OverlayHudRenderer::hitTestMultiFrameBar(const OverlayHudLayout& layout, float x, float y) noexcept {
    if (!pointInRect(layout.barRect, x, y)) return OverlayHudAction::None;
    if (pointInRect(layout.startEndBtn, x, y)) return OverlayHudAction::ModeStartEnd;
    if (pointInRect(layout.alternateBtn, x, y)) return OverlayHudAction::ModeAlternate;
    if (pointInRect(layout.singleBtn, x, y)) return OverlayHudAction::ModeSingle;
    if (pointInRect(layout.prevBtn, x, y)) return OverlayHudAction::PrevFrame;
    if (pointInRect(layout.playBtn, x, y)) return OverlayHudAction::TogglePlay;
    if (pointInRect(layout.nextBtn, x, y)) return OverlayHudAction::NextFrame;
    if (pointInRect(layout.dockBtn, x, y)) return OverlayHudAction::ToggleDockEdge;
    return OverlayHudAction::None;
}

LoupeGeometry OverlayHudRenderer::computeLoupeGeometry(
    int fbWInt,
    int fbHInt,
    int rtW,
    int rtH,
    float cx,
    float cy,
    bool precisionActive) noexcept {
    const float kLoupeSize = precisionActive ? 256.0f : 128.0f;
    constexpr float kInfoH = 38.0f;
    const float kPrecisionH = precisionActive ? 20.0f : 0.0f;
    const int kZoom = precisionActive ? 16 : 8;
    const float kHalfSrc = (kLoupeSize / static_cast<float>(kZoom)) * 0.5f; // 8px radius -> 16x16 source pixels

    LoupeGeometry g{};
    g.totalH = kLoupeSize + kInfoH + kPrecisionH;

    float lx = cx + 22.0f;
    float ly = cy + 22.0f;
    if (lx + kLoupeSize + 8.0f > static_cast<float>(rtW)) lx = cx - kLoupeSize - 22.0f;
    if (ly + g.totalH + 8.0f > static_cast<float>(rtH)) ly = cy - g.totalH - 22.0f;
    lx = std::clamp(lx, 6.0f, std::max(6.0f, static_cast<float>(rtW) - kLoupeSize - 6.0f));
    ly = std::clamp(ly, 6.0f, std::max(6.0f, static_cast<float>(rtH) - g.totalH - 6.0f));

    g.loupeRect = D2D1::RectF(lx, ly, lx + kLoupeSize, ly + kLoupeSize);
    g.infoRect = D2D1::RectF(lx, ly + kLoupeSize, lx + kLoupeSize, ly + kLoupeSize + kInfoH);

    const float fbW = static_cast<float>(std::max(1, fbWInt));
    const float fbH = static_cast<float>(std::max(1, fbHInt));
    const float cornerX = std::clamp(std::floor(cx), 0.0f, fbW);
    const float cornerY = std::clamp(std::floor(cy), 0.0f, fbH);
    const float srcW = std::min(fbW, kHalfSrc * 2.0f);
    const float srcH = std::min(fbH, kHalfSrc * 2.0f);
    // Center strictly on pixel corner (cornerX, cornerY) — zero +0.5px pixel-center shift —
    // so grid lines and the target crosshair sit exactly on the pixel cut boundary.
    const float srcLeft = std::clamp(cornerX - kHalfSrc, 0.0f, std::max(0.0f, fbW - srcW));
    const float srcTop = std::clamp(cornerY - kHalfSrc, 0.0f, std::max(0.0f, fbH - srcH));
    g.srcRect = D2D1::RectF(srcLeft, srcTop, srcLeft + srcW, srcTop + srcH);
    g.scaleX = (srcW > 0.0f) ? (kLoupeSize / srcW) : static_cast<float>(kZoom);
    g.scaleY = (srcH > 0.0f) ? (kLoupeSize / srcH) : static_cast<float>(kZoom);
    g.cornerScreenX = lx + (cornerX - srcLeft) * g.scaleX;
    g.cornerScreenY = ly + (cornerY - srcTop) * g.scaleY;
    return g;
}

void OverlayHudRenderer::drawMagnifier(
    ID2D1RenderTarget* rt,
    ID2D1Bitmap* primaryBitmap,
    const FrameBuffer& fb,
    int rtW,
    int rtH,
    float cx,
    float cy,
    ID2D1Bitmap* secondaryBitmap,
    float secondaryOpacity,
    ID2D1Bitmap* outlineBitmap,
    int outlineScale,
    bool precisionActive,
    const PixelRect* activeSelection) const {
    if (!rt || !primaryBitmap || !fb.isValid()) return;

    const LoupeGeometry g = computeLoupeGeometry(fb.width, fb.height, rtW, rtH, cx, cy, precisionActive);
    const float lx = g.loupeRect.left;
    const float ly = g.loupeRect.top;
    const float kLoupeSize = g.loupeRect.right - g.loupeRect.left;
    const float kInfoH = g.infoRect.bottom - g.infoRect.top;

    ComPtr<ID2D1SolidColorBrush> bgBrush, borderBrush, whiteBrush, gridBrush, accentBrush, shadowBrush, selBrush;
    ComPtr<ID2D1SolidColorBrush> precBgBrush, precFgBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.06f, 0.08f, 0.12f, 0.94f), &bgBrush);
    rt->CreateSolidColorBrush(
        precisionActive ? D2D1::ColorF(0.98f, 0.75f, 0.14f, 0.98f) : D2D1::ColorF(0.22f, 0.78f, 1.0f, 0.95f),
        &borderBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.97f, 1.0f, 1.0f), &whiteBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f), &gridBrush);
    rt->CreateSolidColorBrush(
        precisionActive ? D2D1::ColorF(0.98f, 0.75f, 0.14f, 0.98f) : D2D1::ColorF(1.0f, 0.30f, 0.30f, 0.95f),
        &accentBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.80f), &shadowBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.18f, 0.78f, 1.0f, 0.95f), &selBrush);

    rt->FillRectangle(g.loupeRect, bgBrush.Get());
    rt->DrawBitmap(primaryBitmap, g.loupeRect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, g.srcRect);
    if (secondaryBitmap && secondaryOpacity > 0.0f) {
        rt->DrawBitmap(secondaryBitmap, g.loupeRect, secondaryOpacity, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, g.srcRect);
    }
    if (outlineBitmap) {
        const float invScale = 1.0f / static_cast<float>(std::max(1, outlineScale));
        const auto bmpSz = outlineBitmap->GetPixelSize();
        const D2D1_RECT_F oSrc = D2D1::RectF(
            std::clamp(g.srcRect.left * invScale, 0.0f, static_cast<float>(bmpSz.width)),
            std::clamp(g.srcRect.top * invScale, 0.0f, static_cast<float>(bmpSz.height)),
            std::clamp(g.srcRect.right * invScale, 0.0f, static_cast<float>(bmpSz.width)),
            std::clamp(g.srcRect.bottom * invScale, 0.0f, static_cast<float>(bmpSz.height)));
        if (oSrc.right > oSrc.left && oSrc.bottom > oSrc.top) {
            rt->DrawBitmap(outlineBitmap, g.loupeRect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, oSrc);
        }
    }

    const float firstGx = (std::ceil(g.srcRect.left) - g.srcRect.left) * g.scaleX;
    for (float step = firstGx; step < kLoupeSize; step += g.scaleX) {
        if (step > 0.5f) {
            rt->DrawLine(D2D1::Point2F(lx + step, ly), D2D1::Point2F(lx + step, ly + kLoupeSize), gridBrush.Get(), 0.75f);
        }
    }
    const float firstGy = (std::ceil(g.srcRect.top) - g.srcRect.top) * g.scaleY;
    for (float step = firstGy; step < kLoupeSize; step += g.scaleY) {
        if (step > 0.5f) {
            rt->DrawLine(D2D1::Point2F(lx, ly + step), D2D1::Point2F(lx + kLoupeSize, ly + step), gridBrush.Get(), 0.75f);
        }
    }

    rt->PushAxisAlignedClip(g.loupeRect, D2D1_ANTIALIAS_MODE_ALIASED);
    if (activeSelection && !activeSelection->isEmpty()) {
        const float sl = lx + (static_cast<float>(activeSelection->x) - g.srcRect.left) * g.scaleX;
        const float st = ly + (static_cast<float>(activeSelection->y) - g.srcRect.top) * g.scaleY;
        const float sr = lx + (static_cast<float>(activeSelection->right()) - g.srcRect.left) * g.scaleX;
        const float sb = ly + (static_cast<float>(activeSelection->bottom()) - g.srcRect.top) * g.scaleY;
        rt->DrawRectangle(D2D1::RectF(sl, st, sr, sb), selBrush.Get(), precisionActive ? 2.0f : 1.5f);
    }

    // Pixel-corner crosshair strictly on the grid boundary intersection (never overlays pixel interiors!)
    const float kCrossArm = precisionActive ? 32.0f : 20.0f;
    rt->DrawLine(
        D2D1::Point2F(g.cornerScreenX - kCrossArm, g.cornerScreenY),
        D2D1::Point2F(g.cornerScreenX + kCrossArm, g.cornerScreenY),
        shadowBrush.Get(),
        3.0f);
    rt->DrawLine(
        D2D1::Point2F(g.cornerScreenX, g.cornerScreenY - kCrossArm),
        D2D1::Point2F(g.cornerScreenX, g.cornerScreenY + kCrossArm),
        shadowBrush.Get(),
        3.0f);
    rt->DrawLine(
        D2D1::Point2F(g.cornerScreenX - kCrossArm, g.cornerScreenY),
        D2D1::Point2F(g.cornerScreenX + kCrossArm, g.cornerScreenY),
        accentBrush.Get(),
        1.5f);
    rt->DrawLine(
        D2D1::Point2F(g.cornerScreenX, g.cornerScreenY - kCrossArm),
        D2D1::Point2F(g.cornerScreenX, g.cornerScreenY + kCrossArm),
        accentBrush.Get(),
        1.5f);
    rt->PopAxisAlignedClip();

    rt->FillRectangle(g.infoRect, bgBrush.Get());
    const int px = std::clamp(static_cast<int>(cx), 0, fb.width - 1);
    const int py = std::clamp(static_cast<int>(cy), 0, fb.height - 1);
    const uint32_t argb = fb.sampleArgb(px, py);
    const uint8_t r = static_cast<uint8_t>((argb >> 16) & 0xFF);
    const uint8_t gChan = static_cast<uint8_t>((argb >> 8) & 0xFF);
    const uint8_t b = static_cast<uint8_t>(argb & 0xFF);

    ComPtr<ID2D1SolidColorBrush> swatchBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(r / 255.0f, gChan / 255.0f, b / 255.0f, 1.0f), &swatchBrush);
    const D2D1_RECT_F swatchRect = D2D1::RectF(lx + 8.0f, ly + kLoupeSize + 10.0f, lx + 24.0f, ly + kLoupeSize + 26.0f);
    rt->FillRectangle(swatchRect, swatchBrush.Get());
    rt->DrawRectangle(swatchRect, whiteBrush.Get(), 1.0f);

    std::wostringstream oss;
    oss << L"(" << px << L", " << py << L")\n#"
        << std::uppercase << std::hex << std::setfill(L'0')
        << std::setw(2) << static_cast<int>(r)
        << std::setw(2) << static_cast<int>(gChan)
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

    if (precisionActive) {
        const D2D1_RECT_F precRect = D2D1::RectF(lx, ly + kLoupeSize + kInfoH, lx + kLoupeSize, ly + g.totalH);
        rt->CreateSolidColorBrush(D2D1::ColorF(0.27f, 0.14f, 0.02f, 0.96f), &precBgBrush);
        rt->CreateSolidColorBrush(D2D1::ColorF(0.99f, 0.84f, 0.32f, 1.0f), &precFgBrush);
        rt->FillRectangle(precRect, precBgBrush.Get());
        if (auto pFmt = d2d_.createTextFormat(10.5f, true)) {
            pFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            pFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            const std::wstring pTxt = L"ALT  •  PRECISION 0.2×  •  16× ZOOM";
            rt->DrawTextW(pTxt.c_str(), static_cast<UINT32>(pTxt.size()), pFmt.Get(), precRect, precFgBrush.Get());
        }
    }

    rt->DrawRectangle(
        D2D1::RectF(lx, ly, lx + kLoupeSize, ly + g.totalH),
        borderBrush.Get(),
        precisionActive ? 2.0f : 1.5f);
}

void OverlayHudRenderer::drawPrecisionCrosshair(ID2D1RenderTarget* rt, float cx, float cy) const {
    if (!rt) return;
    // Align strictly to the pixel corner (floor(cx), floor(cy)) so the 4 adjacent pixels stay unobscured.
    const float x = std::floor(cx);
    const float y = std::floor(cy);
    constexpr float kGap = 4.0f;
    constexpr float kArm = 14.0f;

    ComPtr<ID2D1SolidColorBrush> shadowBrush, amberBrush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.85f), &shadowBrush);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.98f, 0.78f, 0.18f, 1.0f), &amberBrush);

    auto drawArms = [&](ID2D1SolidColorBrush* brush, float width) {
        rt->DrawLine(D2D1::Point2F(x - kArm, y), D2D1::Point2F(x - kGap, y), brush, width);
        rt->DrawLine(D2D1::Point2F(x + kGap, y), D2D1::Point2F(x + kArm, y), brush, width);
        rt->DrawLine(D2D1::Point2F(x, y - kArm), D2D1::Point2F(x, y - kGap), brush, width);
        rt->DrawLine(D2D1::Point2F(x, y + kGap), D2D1::Point2F(x, y + kArm), brush, width);
    };
    drawArms(shadowBrush.Get(), 3.0f);
    drawArms(amberBrush.Get(), 1.25f);
}

void OverlayHudRenderer::drawMultiFrameBar(
    ID2D1RenderTarget* rt,
    const CaptureSession& session,
    int rtW,
    int rtH,
    size_t currentFrameIdx,
    BurstPreviewMode previewMode,
    bool playing,
    bool alternateShowEnd,
    OverlayHudAction hoverAction,
    bool dockBottom) const {
    if (!rt) return;

    const OverlayHudLayout l = computeMultiFrameBarLayout(session, rtW, rtH, dockBottom);
    const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(l.barRect, 10.0f, 10.0f);

    ComPtr<ID2D1SolidColorBrush> bg, border, sep, fg, muted, btnBg, btnHover;
    ComPtr<ID2D1SolidColorBrush> cyan, amber, cyanFill, amberFill, blueFill;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.07f, 0.09f, 0.14f, 0.94f), &bg);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.20f, 0.78f, 1.0f, 0.90f), &border);
    rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f), &sep);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.96f, 0.97f, 1.0f, 1.0f), &fg);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.68f, 0.75f, 0.85f, 1.0f), &muted);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.14f, 0.17f, 0.24f, 1.0f), &btnBg);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.22f, 0.27f, 0.36f, 1.0f), &btnHover);
    rt->CreateSolidColorBrush(D2D1::ColorF(34.0f / 255.0f, 211.0f / 255.0f, 238.0f / 255.0f, 1.0f), &cyan);
    rt->CreateSolidColorBrush(D2D1::ColorF(251.0f / 255.0f, 146.0f / 255.0f, 60.0f / 255.0f, 1.0f), &amber);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.34f, 0.44f, 0.95f), &cyanFill);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.42f, 0.22f, 0.08f, 0.95f), &amberFill);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.14f, 0.44f, 0.84f, 0.95f), &blueFill);

    rt->FillRoundedRectangle(pill, bg.Get());
    rt->DrawRoundedRectangle(pill, border.Get(), 1.5f);

    auto boldFmt = d2d_.createTextFormat(12.0f, true);
    auto leftFmt = d2d_.createTextFormat(12.0f, true);
    auto hintFmt = d2d_.createTextFormat(11.0f, false);
    if (boldFmt) {
        boldFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        boldFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (leftFmt) {
        leftFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        leftFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (hintFmt) {
        hintFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        hintFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    const size_t total = session.frames.size();
    const float midY = (l.barRect.top + l.barRect.bottom) * 0.5f;

    // Left live status / Start+End color legend
    if (previewMode == BurstPreviewMode::StartEndMerge) {
        float sx = l.statusRect.left + 4.0f;
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sx + 5.0f, midY), 4.5f, 4.5f), cyan.Get());
        if (leftFmt) {
            const std::wstring sTxt = L"Start #1";
            rt->DrawTextW(
                sTxt.c_str(),
                static_cast<UINT32>(sTxt.size()),
                leftFmt.Get(),
                D2D1::RectF(sx + 14.0f, l.statusRect.top, sx + 82.0f, l.statusRect.bottom),
                fg.Get());
        }
        const float ex = sx + 86.0f;
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(ex + 5.0f, midY), 4.5f, 4.5f), amber.Get());
        if (leftFmt) {
            const std::wstring eTxt = L"End #" + std::to_wstring(total);
            rt->DrawTextW(
                eTxt.c_str(),
                static_cast<UINT32>(eTxt.size()),
                leftFmt.Get(),
                D2D1::RectF(ex + 14.0f, l.statusRect.top, l.statusRect.right, l.statusRect.bottom),
                fg.Get());
        }
    } else if (previewMode == BurstPreviewMode::Alternate) {
        const D2D1_RECT_F badgeRect = D2D1::RectF(
            l.statusRect.left + 2.0f,
            l.barRect.top + 8.0f,
            l.statusRect.right - 2.0f,
            l.barRect.bottom - 8.0f);
        const D2D1_ROUNDED_RECT badge = D2D1::RoundedRect(badgeRect, 6.0f, 6.0f);
        rt->FillRoundedRectangle(badge, alternateShowEnd ? amberFill.Get() : cyanFill.Get());
        rt->DrawRoundedRectangle(badge, alternateShowEnd ? amber.Get() : cyan.Get(), 1.25f);
        rt->FillEllipse(
            D2D1::Ellipse(D2D1::Point2F(badgeRect.left + 14.0f, midY), 4.5f, 4.5f),
            alternateShowEnd ? amber.Get() : cyan.Get());
        if (leftFmt) {
            std::wostringstream oss;
            if (alternateShowEnd) {
                oss << L"END   " << total << L" / " << total;
            } else {
                oss << L"START   1 / " << total;
            }
            const std::wstring txt = oss.str();
            rt->DrawTextW(
                txt.c_str(),
                static_cast<UINT32>(txt.size()),
                leftFmt.Get(),
                D2D1::RectF(badgeRect.left + 26.0f, badgeRect.top, badgeRect.right - 6.0f, badgeRect.bottom),
                fg.Get());
        }
    } else {
        if (boldFmt) {
            std::wostringstream oss;
            oss << (playing ? L"PLAYING  " : L"FRAME  ") << (currentFrameIdx + 1) << L" / " << total;
            const std::wstring txt = oss.str();
            rt->DrawTextW(txt.c_str(), static_cast<UINT32>(txt.size()), boldFmt.Get(), l.statusRect, fg.Get());
        }
    }

    auto drawSep = [&](float xPos) {
        rt->DrawLine(
            D2D1::Point2F(xPos, l.barRect.top + 9.0f),
            D2D1::Point2F(xPos, l.barRect.bottom - 9.0f),
            sep.Get(),
            1.0f);
    };
    drawSep(l.startEndBtn.left - 7.0f);
    drawSep(l.prevBtn.left - 7.0f);
    if (l.showHint) drawSep(l.hintRect.left - 6.0f);

    auto drawButton = [&](D2D1_RECT_F rect,
                          const std::wstring& label,
                          bool active,
                          bool hovered,
                          ID2D1SolidColorBrush* activeFill,
                          ID2D1SolidColorBrush* activeBorder) {
        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 6.0f, 6.0f);
        ID2D1SolidColorBrush* fill = active ? activeFill : (hovered ? btnHover.Get() : btnBg.Get());
        rt->FillRoundedRectangle(rr, fill);
        if (active && activeBorder) {
            rt->DrawRoundedRectangle(rr, activeBorder, 1.25f);
        } else if (hovered) {
            rt->DrawRoundedRectangle(rr, border.Get(), 1.0f);
        }
        if (boldFmt) {
            rt->DrawTextW(label.c_str(), static_cast<UINT32>(label.size()), boldFmt.Get(), rect, fg.Get());
        }
    };

    drawButton(
        l.startEndBtn,
        L"Start+End",
        previewMode == BurstPreviewMode::StartEndMerge,
        hoverAction == OverlayHudAction::ModeStartEnd,
        cyanFill.Get(),
        cyan.Get());
    drawButton(
        l.alternateBtn,
        L"Alternate",
        previewMode == BurstPreviewMode::Alternate,
        hoverAction == OverlayHudAction::ModeAlternate,
        amberFill.Get(),
        amber.Get());
    drawButton(
        l.singleBtn,
        L"Single",
        previewMode == BurstPreviewMode::Single && !playing,
        hoverAction == OverlayHudAction::ModeSingle,
        blueFill.Get(),
        border.Get());

    drawButton(l.prevBtn, L"<", false, hoverAction == OverlayHudAction::PrevFrame, blueFill.Get(), border.Get());
    drawButton(
        l.playBtn,
        playing ? L"Pause" : L"Play",
        playing,
        hoverAction == OverlayHudAction::TogglePlay,
        blueFill.Get(),
        border.Get());
    drawButton(l.nextBtn, L">", false, hoverAction == OverlayHudAction::NextFrame, blueFill.Get(), border.Get());
    drawButton(
        l.dockBtn,
        dockBottom ? L"↑" : L"↓",
        false,
        hoverAction == OverlayHudAction::ToggleDockEdge,
        blueFill.Get(),
        border.Get());

    if (l.showHint && hintFmt) {
        const std::wstring hint = L"O: Mode  •  Tab: Move Bar";
        rt->DrawTextW(hint.c_str(), static_cast<UINT32>(hint.size()), hintFmt.Get(), l.hintRect, muted.Get());
    }
}

void OverlayHudRenderer::drawHelpPill(
    ID2D1RenderTarget* rt,
    const HelpPillPlacement& placement,
    bool shiftHeld,
    bool ctrlHeld,
    bool altHeld) const {
    if (!rt || !placement.visible) return;
    const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(placement.rect, 8.0f, 8.0f);

    D2D1_COLOR_F bgCol = D2D1::ColorF(0.07f, 0.09f, 0.14f, 0.86f);
    D2D1_COLOR_F borderCol = D2D1::ColorF(0.28f, 0.34f, 0.44f, 0.90f);
    D2D1_COLOR_F fgCol = D2D1::ColorF(0.90f, 0.93f, 0.98f, 1.0f);
    std::wstring txt =
        L"Drag to Snip  •  Alt: Slow Precision  •  Shift+Release: Fine-Tune  •  Ctrl+Release: Copy Only  •  Esc: Cancel";
    bool bold = false;

    if (altHeld) {
        bgCol = D2D1::ColorF(0.18f, 0.13f, 0.04f, 0.94f);
        borderCol = D2D1::ColorF(0.98f, 0.75f, 0.14f, 0.98f);
        fgCol = D2D1::ColorF(1.0f, 0.86f, 0.42f, 1.0f);
        txt = L"ALT HELD  •  PRECISION 0.2× SLOW MOUSE + 16× MAGNIFIER LOUPE ACTIVE";
        bold = true;
    } else if (shiftHeld) {
        bgCol = D2D1::ColorF(0.18f, 0.13f, 0.04f, 0.94f);
        borderCol = D2D1::ColorF(0.98f, 0.75f, 0.14f, 0.98f);
        fgCol = D2D1::ColorF(1.0f, 0.86f, 0.42f, 1.0f);
        txt = L"SHIFT HELD  •  RELEASE MOUSE TO ENTER FINE-TUNE HANDLES (ARROWS RESIZE 1px)";
        bold = true;
    } else if (ctrlHeld) {
        bgCol = D2D1::ColorF(0.06f, 0.14f, 0.24f, 0.94f);
        borderCol = D2D1::ColorF(0.22f, 0.78f, 1.0f, 0.98f);
        fgCol = D2D1::ColorF(0.76f, 0.93f, 1.0f, 1.0f);
        txt = L"CTRL HELD  •  RELEASE MOUSE TO COPY DIRECTLY TO CLIPBOARD (SKIP EDITOR)";
        bold = true;
    }

    ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(bgCol, &bg);
    rt->CreateSolidColorBrush(borderCol, &border);
    rt->CreateSolidColorBrush(fgCol, &fg);
    rt->FillRoundedRectangle(pill, bg.Get());
    rt->DrawRoundedRectangle(pill, border.Get(), bold ? 1.6f : 1.0f);

    auto fmt = d2d_.createTextFormat(11.5f, bold);
    if (fmt) {
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt->DrawTextW(txt.c_str(), static_cast<UINT32>(txt.size()), fmt.Get(), pill.rect, fg.Get());
    }
}

} // namespace fastsnip
