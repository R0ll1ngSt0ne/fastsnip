#include "ui/FilmstripBar.h"

#include "render/CanvasRenderer.h"
#include "ui/EditorTheme.h"

#include <algorithm>
#include <string>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
constexpr float kThumbW = 104.0f;
constexpr float kThumbH = 70.0f;
constexpr float kThumbGap = 8.0f;
} // namespace

FilmstripBar::FilmstripBar(D2DContext& d2d) : d2d_(d2d) {}

void FilmstripBar::clearCache() {
    thumbs_.clear();
    scrollX_ = 0.0f;
}

void FilmstripBar::computeControlRects(
    D2D1_RECT_F bounds,
    D2D1_RECT_F& prevBtn,
    D2D1_RECT_F& playBtn,
    D2D1_RECT_F& nextBtn,
    D2D1_RECT_F& fpsBtn,
    D2D1_RECT_F& onionBtn,
    D2D1_RECT_F& copyAnnBtn,
    D2D1_RECT_F& delBtn,
    D2D1_RECT_F& stripArea) const {
    const float x0 = bounds.left + 10.0f;
    const float y1 = bounds.top + 10.0f;
    const float y2 = bounds.top + 48.0f;

    prevBtn = D2D1::RectF(x0, y1, x0 + 32.0f, y1 + 30.0f);
    playBtn = D2D1::RectF(x0 + 36.0f, y1, x0 + 74.0f, y1 + 30.0f);
    nextBtn = D2D1::RectF(x0 + 78.0f, y1, x0 + 110.0f, y1 + 30.0f);
    fpsBtn = D2D1::RectF(x0 + 116.0f, y1, x0 + 178.0f, y1 + 30.0f);

    onionBtn = D2D1::RectF(x0, y2, x0 + 62.0f, y2 + 30.0f);
    copyAnnBtn = D2D1::RectF(x0 + 66.0f, y2, x0 + 140.0f, y2 + 30.0f);
    delBtn = D2D1::RectF(x0 + 144.0f, y2, x0 + 178.0f, y2 + 30.0f);

    stripArea = D2D1::RectF(x0 + 190.0f, bounds.top + 8.0f, bounds.right - 10.0f, bounds.bottom - 8.0f);
}

void FilmstripBar::ensureThumbnails(ID2D1RenderTarget* rt, const CaptureDocument& doc) {
    if (thumbs_.size() != doc.frameCount()) {
        thumbs_.resize(doc.frameCount());
    }
    for (size_t i = 0; i < doc.frameCount(); ++i) {
        const auto& fd = doc.frameAt(i);
        auto& slot = thumbs_[i];
        if (!slot.bitmap || slot.revision != fd.revision() ||
            slot.srcW != fd.displayWidth() || slot.srcH != fd.displayHeight()) {
            const FrameBuffer eff = CanvasRenderer::buildEffectiveImage(fd);
            slot.bitmap = CanvasRenderer::createBitmapFromBuffer(rt, eff);
            slot.revision = fd.revision();
            slot.srcW = fd.displayWidth();
            slot.srcH = fd.displayHeight();
        }
    }
}

void FilmstripBar::render(
    ID2D1RenderTarget* rt,
    const CaptureDocument& doc,
    D2D1_RECT_F bounds,
    bool isPlaying,
    bool onionSkin,
    const std::vector<int>* displaySheetIndices,
    const std::vector<bool>* sheetHasNote) {
    if (!rt || doc.frameCount() <= 1) return;

    ensureThumbnails(rt, doc);

    const auto& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> bg, border, btnBg, activeBg, primaryBr, accent, text, onAccent, muted, cardBg, badgeBg, badgeFg;
    rt->CreateSolidColorBrush(pal.barBg, &bg);
    rt->CreateSolidColorBrush(pal.border, &border);
    rt->CreateSolidColorBrush(pal.btnBg, &btnBg);
    rt->CreateSolidColorBrush(pal.btnActive, &activeBg);
    rt->CreateSolidColorBrush(pal.primaryBtn, &primaryBr);
    rt->CreateSolidColorBrush(pal.accent, &accent);
    rt->CreateSolidColorBrush(pal.text, &text);
    rt->CreateSolidColorBrush(pal.textOnAccent, &onAccent);
    rt->CreateSolidColorBrush(pal.mutedText, &muted);
    rt->CreateSolidColorBrush(pal.inputBg, &cardBg);
    rt->CreateSolidColorBrush(pal.badgeBg, &badgeBg);
    rt->CreateSolidColorBrush(pal.badgeText, &badgeFg);

    rt->FillRectangle(bounds, bg.Get());
    rt->DrawLine(D2D1::Point2F(bounds.left, bounds.top), D2D1::Point2F(bounds.right, bounds.top), border.Get(), 1.0f);

    D2D1_RECT_F prevBtn, playBtn, nextBtn, fpsBtn, onionBtn, copyAnnBtn, delBtn, stripArea;
    computeControlRects(bounds, prevBtn, playBtn, nextBtn, fpsBtn, onionBtn, copyAnnBtn, delBtn, stripArea);

    auto fmt = d2d_.createTextFormat(11.5f, true);
    if (fmt) {
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    auto smallFmt = d2d_.createTextFormat(10.0f, true);
    if (smallFmt) {
        smallFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        smallFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    auto drawBtn = [&](D2D1_RECT_F r, const std::wstring& lbl, bool active, std::optional<IconId> icon = std::nullopt) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(r, 5.0f, 5.0f), active ? activeBg.Get() : btnBg.Get());
        if (!active) {
            rt->DrawRoundedRectangle(D2D1::RoundedRect(r, 5.0f, 5.0f), border.Get(), 1.0f);
        }
        ID2D1SolidColorBrush* fg = active ? onAccent.Get() : text.Get();
        if (icon.has_value()) {
            const float cx = (r.left + r.right) * 0.5f;
            const float cy = (r.top + r.bottom) * 0.5f;
            drawVectorIcon(rt, d2d_.d2dFactory(), *icon, D2D1::RectF(cx - 7.5f, cy - 7.5f, cx + 7.5f, cy + 7.5f), fg);
        } else if (fmt) {
            rt->DrawTextW(lbl.c_str(), static_cast<UINT32>(lbl.size()), fmt.Get(), r, fg);
        }
    };

    drawBtn(prevBtn, L"<", false);
    drawBtn(playBtn, L"", isPlaying, isPlaying ? IconId::Pause : IconId::Play);
    drawBtn(nextBtn, L">", false);
    drawBtn(fpsBtn, std::to_wstring(doc.playbackFps()) + L" FPS", false);
    drawBtn(onionBtn, L"Onion", onionSkin);
    drawBtn(copyAnnBtn, L"Ann->All", false);
    drawBtn(delBtn, L"", false, IconId::Trash);

    // Clamp scroll and keep active frame visible
    const float totalW = static_cast<float>(doc.frameCount()) * (kThumbW + kThumbGap);
    const float viewW = std::max(1.0f, stripArea.right - stripArea.left);
    const float maxScroll = std::max(0.0f, totalW - viewW);
    scrollX_ = std::clamp(scrollX_, 0.0f, maxScroll);

    rt->PushAxisAlignedClip(stripArea, D2D1_ANTIALIAS_MODE_ALIASED);
    for (size_t i = 0; i < doc.frameCount(); ++i) {
        const float tx = stripArea.left + static_cast<float>(i) * (kThumbW + kThumbGap) - scrollX_;
        if (tx + kThumbW < stripArea.left || tx > stripArea.right) continue;

        const float ty = stripArea.top + ((stripArea.bottom - stripArea.top) - kThumbH) * 0.5f;
        const D2D1_RECT_F card = D2D1::RectF(tx, ty, tx + kThumbW, ty + kThumbH);
        const bool isActive = (i == doc.activeIndex());

        rt->FillRectangle(card, cardBg.Get());
        if (i < thumbs_.size() && thumbs_[i].bitmap) {
            const float bw = static_cast<float>(std::max(1, thumbs_[i].srcW));
            const float bh = static_cast<float>(std::max(1, thumbs_[i].srcH));
            const float scale = std::min(kThumbW / bw, kThumbH / bh);
            const float dw = bw * scale;
            const float dh = bh * scale;
            const float dx = tx + (kThumbW - dw) * 0.5f;
            const float dy = ty + (kThumbH - dh) * 0.5f;
            rt->DrawBitmap(thumbs_[i].bitmap.Get(), D2D1::RectF(dx, dy, dx + dw, dy + dh));
        }

        rt->DrawRectangle(card, isActive ? accent.Get() : border.Get(), isActive ? 2.5f : 1.0f);

        // Frame / original sheet number badge in top-left corner
        const int displayNum = (displaySheetIndices && i < displaySheetIndices->size())
            ? ((*displaySheetIndices)[i] + 1)
            : (static_cast<int>(i) + 1);
        const float badgeW = (displayNum >= 10) ? 34.0f : 28.0f;
        const D2D1_RECT_F tag = D2D1::RectF(tx + 3.0f, ty + 3.0f, tx + 3.0f + badgeW, ty + 20.0f);
        rt->FillRoundedRectangle(D2D1::RoundedRect(tag, 3.0f, 3.0f), isActive ? activeBg.Get() : badgeBg.Get());
        if (fmt) {
            const std::wstring num = L"#" + std::to_wstring(displayNum);
            rt->DrawTextW(num.c_str(), static_cast<UINT32>(num.size()), fmt.Get(), tag, isActive ? onAccent.Get() : badgeFg.Get());
        }

        // Subtle markup count pill and/or note dot in top-right corner
        const size_t annCount = doc.frameAt(i).annotations().size();
        const bool hasNote = (sheetHasNote != nullptr && i < sheetHasNote->size() && (*sheetHasNote)[i]);
        if (annCount > 0) {
            const std::wstring cntStr = std::to_wstring(annCount);
            const float pillW = std::max(18.0f, static_cast<float>(cntStr.size()) * 7.5f + 8.0f);
            const D2D1_RECT_F cntR = D2D1::RectF(tx + kThumbW - pillW - 3.0f, ty + 3.0f, tx + kThumbW - 3.0f, ty + 19.0f);
            rt->FillRoundedRectangle(D2D1::RoundedRect(cntR, 4.0f, 4.0f), primaryBr.Get());
            if (smallFmt) {
                rt->DrawTextW(cntStr.c_str(), static_cast<UINT32>(cntStr.size()), smallFmt.Get(), cntR, onAccent.Get());
            }
            if (hasNote) {
                const D2D1_ELLIPSE dot = D2D1::Ellipse(D2D1::Point2F(cntR.left - 6.5f, ty + 11.0f), 3.5f, 3.5f);
                rt->FillEllipse(dot, accent.Get());
                rt->DrawEllipse(dot, bg.Get(), 1.0f);
            }
        } else if (hasNote) {
            const D2D1_ELLIPSE dot = D2D1::Ellipse(D2D1::Point2F(tx + kThumbW - 9.0f, ty + 9.0f), 4.0f, 4.0f);
            rt->FillEllipse(dot, accent.Get());
            rt->DrawEllipse(dot, bg.Get(), 1.2f);
        }
    }
    rt->PopAxisAlignedClip();
}

bool FilmstripBar::onMouseWheel(int delta, float x, float y, D2D1_RECT_F bounds) {
    if (x < bounds.left || x > bounds.right || y < bounds.top || y > bounds.bottom) return false;
    scrollX_ = std::max(0.0f, scrollX_ - static_cast<float>(delta) * 0.55f);
    return true;
}

std::optional<FilmstripAction> FilmstripBar::onClick(
    float x,
    float y,
    const CaptureDocument& doc,
    D2D1_RECT_F bounds) const {
    if (doc.frameCount() <= 1) return std::nullopt;
    if (x < bounds.left || x > bounds.right || y < bounds.top || y > bounds.bottom) return std::nullopt;

    D2D1_RECT_F prevBtn, playBtn, nextBtn, fpsBtn, onionBtn, copyAnnBtn, delBtn, stripArea;
    computeControlRects(bounds, prevBtn, playBtn, nextBtn, fpsBtn, onionBtn, copyAnnBtn, delBtn, stripArea);

    auto hit = [&](D2D1_RECT_F r) { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; };
    if (hit(prevBtn)) return FilmstripAction{FilmstripActionKind::PrevFrame};
    if (hit(playBtn)) return FilmstripAction{FilmstripActionKind::TogglePlay};
    if (hit(nextBtn)) return FilmstripAction{FilmstripActionKind::NextFrame};
    if (hit(fpsBtn)) return FilmstripAction{FilmstripActionKind::CycleFps};
    if (hit(onionBtn)) return FilmstripAction{FilmstripActionKind::ToggleOnionSkin};
    if (hit(copyAnnBtn)) return FilmstripAction{FilmstripActionKind::CopyAnnToAll};
    if (hit(delBtn)) return FilmstripAction{FilmstripActionKind::DeleteActiveFrame};

    if (hit(stripArea)) {
        const float relX = (x - stripArea.left) + scrollX_;
        const int idx = static_cast<int>(relX / (kThumbW + kThumbGap));
        if (idx >= 0 && static_cast<size_t>(idx) < doc.frameCount()) {
            return FilmstripAction{FilmstripActionKind::SelectFrame, static_cast<size_t>(idx)};
        }
    }
    return std::nullopt;
}

} // namespace fastsnip
