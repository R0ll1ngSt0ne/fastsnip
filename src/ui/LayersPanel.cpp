#include "ui/LayersPanel.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

LayersPanel::LayersPanel(D2DContext& d2d) : d2d_(d2d) {}

bool LayersPanel::containsPt(D2D1_RECT_F r, float x, float y) noexcept {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

size_t LayersPanel::docIndexFromVisual(size_t visIdx, size_t count) noexcept {
    if (count == 0 || visIdx >= count) return 0;
    return count - 1 - visIdx;
}

IconId LayersPanel::layerIcon(AnnotationKind kind) noexcept {
    switch (kind) {
        case AnnotationKind::Pen: return IconId::Pen;
        case AnnotationKind::Highlighter: return IconId::Highlighter;
        case AnnotationKind::Arrow: return IconId::Arrow;
        case AnnotationKind::Line: return IconId::Line;
        case AnnotationKind::Rect: return IconId::Rect;
        case AnnotationKind::Ellipse: return IconId::Ellipse;
        case AnnotationKind::Text: return IconId::Text;
        case AnnotationKind::StepBadge: return IconId::StepBadge;
        case AnnotationKind::Pixelate: return IconId::Pixelate;
        case AnnotationKind::PixelErase: return IconId::Eraser;
        case AnnotationKind::CloneStamp: return IconId::CloneStamp;
        case AnnotationKind::TransformedRegion: return IconId::TransformRegion;
    }
    return IconId::Layers;
}

std::wstring LayersPanel::layerTitle(const Annotation& ann) {
    switch (ann.kind) {
        case AnnotationKind::Pen: return L"Freehand Pen";
        case AnnotationKind::Highlighter: return L"Highlighter";
        case AnnotationKind::Arrow: return L"Arrow";
        case AnnotationKind::Line: return L"Line";
        case AnnotationKind::Rect: return ann.filled ? L"Filled Rectangle" : L"Rectangle";
        case AnnotationKind::Ellipse: return ann.filled ? L"Filled Ellipse" : L"Ellipse";
        case AnnotationKind::Text: {
            if (ann.text.empty()) return L"Text Label";
            std::wstring snippet;
            for (wchar_t ch : ann.text) {
                if (ch == L'\r' || ch == L'\n') {
                    snippet += L' ';
                } else {
                    snippet += ch;
                }
                if (snippet.size() >= 18) {
                    snippet += L"…";
                    break;
                }
            }
            return L"\"" + snippet + L"\"";
        }
        case AnnotationKind::StepBadge: return L"Step #" + std::to_wstring(ann.stepNumber);
        case AnnotationKind::Pixelate: return L"Pixelate Redact";
        case AnnotationKind::PixelErase: return L"Pixel Eraser";
        case AnnotationKind::CloneStamp: return L"Clone Stamp";
        case AnnotationKind::TransformedRegion: return L"Transformed Region";
    }
    return L"Layer";
}

std::wstring LayersPanel::layerSubtitle(const Annotation& ann) {
    std::wostringstream oss;
    switch (ann.kind) {
        case AnnotationKind::TransformedRegion: {
            oss << static_cast<int>(std::round(ann.transformWidth)) << L"×"
                << static_cast<int>(std::round(ann.transformHeight));
            if (std::abs(ann.transformAngleDeg) >= 0.05f) {
                oss << L" • " << std::fixed << std::setprecision(1) << ann.transformAngleDeg << L"°";
            }
            break;
        }
        case AnnotationKind::Text: {
            oss << static_cast<int>(std::round(ann.fontSize)) << L" pt";
            if (std::abs(ann.transformAngleDeg) >= 0.05f) {
                oss << L" • " << static_cast<int>(std::round(ann.transformAngleDeg)) << L"°";
            }
            break;
        }
        case AnnotationKind::Pixelate:
            oss << ann.pixelateBlockSize << L" px mosaic";
            break;
        case AnnotationKind::CloneStamp:
            oss << static_cast<int>(std::round(ann.strokeWidth)) << L" px brush";
            break;
        case AnnotationKind::PixelErase:
            oss << static_cast<int>(std::round(ann.strokeWidth)) << L" px cutout";
            break;
        case AnnotationKind::StepBadge:
            oss << L"Number badge";
            break;
        default: {
            oss << static_cast<int>(std::round(ann.strokeWidth)) << L" px";
            if (std::abs(ann.transformAngleDeg) >= 0.05f) {
                oss << L" • " << static_cast<int>(std::round(ann.transformAngleDeg)) << L"°";
            }
            break;
        }
    }
    if (!ann.maskStrokes.empty()) {
        oss << L" • masked";
    }
    if (!ann.visible) {
        oss << L" • hidden";
    }
    return oss.str();
}

D2D1_RECT_F LayersPanel::closeButtonRect(D2D1_RECT_F bounds) noexcept {
    const float cy = bounds.top + kHeaderH * 0.5f;
    return D2D1::RectF(bounds.right - 30.0f, cy - 12.0f, bounds.right - 6.0f, cy + 12.0f);
}

D2D1_RECT_F LayersPanel::actionButtonRect(D2D1_RECT_F bounds, int index) noexcept {
    const float barTop = bounds.top + kHeaderH + 4.0f;
    const float barBottom = bounds.top + kHeaderH + kActionBarH - 4.0f;
    const float usableW = std::max(80.0f, (bounds.right - bounds.left) - kPadX * 2.0f);
    constexpr float kGap = 5.0f;
    const float btnW = (usableW - kGap * 3.0f) * 0.25f;
    const float x = bounds.left + kPadX + static_cast<float>(index) * (btnW + kGap);
    return D2D1::RectF(x, barTop, x + btnW, barBottom);
}

D2D1_RECT_F LayersPanel::listViewportRect(D2D1_RECT_F bounds) noexcept {
    const float top = bounds.top + kHeaderH + kActionBarH + 2.0f;
    const float bottom = std::max(top + 20.0f, bounds.bottom - kBaseFooterH);
    return D2D1::RectF(bounds.left, top, bounds.right, bottom);
}

D2D1_RECT_F LayersPanel::baseFooterRect(D2D1_RECT_F bounds) noexcept {
    const float top = std::max(bounds.top + kHeaderH + kActionBarH + 20.0f, bounds.bottom - kBaseFooterH);
    return D2D1::RectF(bounds.left, top, bounds.right, bounds.bottom);
}

D2D1_RECT_F LayersPanel::rowRectForVisualIndex(size_t visIdx, D2D1_RECT_F bounds) const noexcept {
    const D2D1_RECT_F lv = listViewportRect(bounds);
    const float y = lv.top + 6.0f + static_cast<float>(visIdx) * (kRowH + kRowGap) - scrollY_;
    return D2D1::RectF(bounds.left + kPadX, y, bounds.right - kPadX, y + kRowH);
}

D2D1_RECT_F LayersPanel::eyeButtonRect(D2D1_RECT_F row) noexcept {
    const float cy = (row.top + row.bottom) * 0.5f;
    return D2D1::RectF(row.left + 14.0f, cy - 11.0f, row.left + 36.0f, cy + 11.0f);
}

D2D1_RECT_F LayersPanel::rowDeleteButtonRect(D2D1_RECT_F row) noexcept {
    const float cy = (row.top + row.bottom) * 0.5f;
    return D2D1::RectF(row.right - 24.0f, cy - 10.0f, row.right - 4.0f, cy + 10.0f);
}

void LayersPanel::clampScroll(D2D1_RECT_F bounds, size_t count) noexcept {
    const D2D1_RECT_F lv = listViewportRect(bounds);
    const float viewH = std::max(1.0f, lv.bottom - lv.top);
    const float contentH = 12.0f + static_cast<float>(count) * (kRowH + kRowGap);
    const float maxScroll = std::max(0.0f, contentH - viewH);
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScroll);
}

void LayersPanel::render(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F bounds,
    const FrameDocument* doc,
    std::optional<uint64_t> selectedLayerId) {
    if (!rt) return;
    const auto& pal = EditorPalette::current();
    const size_t count = doc ? doc->annotations().size() : 0;
    clampScroll(bounds, count);

    ComPtr<ID2D1SolidColorBrush> bg, headerBg, border, subtleLine, text, muted, disabledBr, accent, cardBg, hoverBg, activeBg, onAccent, dangerBr, chipBg;
    rt->CreateSolidColorBrush(pal.subBarBg, &bg);
    rt->CreateSolidColorBrush(pal.barBg, &headerBg);
    rt->CreateSolidColorBrush(pal.border, &border);
    rt->CreateSolidColorBrush(pal.subtleLine, &subtleLine);
    rt->CreateSolidColorBrush(pal.text, &text);
    rt->CreateSolidColorBrush(pal.mutedText, &muted);
    rt->CreateSolidColorBrush(D2D1::ColorF(pal.mutedText.r, pal.mutedText.g, pal.mutedText.b, pal.isDark ? 0.44f : 0.48f), &disabledBr);
    rt->CreateSolidColorBrush(pal.accent, &accent);
    rt->CreateSolidColorBrush(pal.cardBg, &cardBg);
    rt->CreateSolidColorBrush(pal.btnHover, &hoverBg);
    rt->CreateSolidColorBrush(pal.sidebarActiveBg, &activeBg);
    rt->CreateSolidColorBrush(pal.textOnAccent, &onAccent);
    rt->CreateSolidColorBrush(pal.dangerBg, &dangerBr);
    rt->CreateSolidColorBrush(pal.pillBg, &chipBg);

    rt->FillRectangle(bounds, bg.Get());
    rt->DrawLine(D2D1::Point2F(bounds.left, bounds.top), D2D1::Point2F(bounds.left, bounds.bottom), border.Get(), 1.0f);

    // 1. Header bar
    const D2D1_RECT_F headerRect = D2D1::RectF(bounds.left + 1.0f, bounds.top, bounds.right, bounds.top + kHeaderH);
    rt->FillRectangle(headerRect, headerBg.Get());
    rt->DrawLine(D2D1::Point2F(bounds.left, bounds.top + kHeaderH), D2D1::Point2F(bounds.right, bounds.top + kHeaderH), border.Get(), 1.0f);

    const float headerCy = bounds.top + kHeaderH * 0.5f;
    if (d2d_.d2dFactory()) {
        drawVectorIcon(
            rt, d2d_.d2dFactory(), IconId::Layers,
            centeredIconBox(bounds.left + 18.0f, headerCy, IconSize::kMenu),
            accent.Get());
    }
    if (auto hdrFmt = d2d_.createTextFormat(11.0f, true)) {
        hdrFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const std::wstring hdr = L"LAYERS (" + std::to_wstring(count) + L")";
        rt->DrawTextW(
            hdr.c_str(), static_cast<UINT32>(hdr.size()), hdrFmt.Get(),
            D2D1::RectF(bounds.left + 30.0f, bounds.top, bounds.right - 34.0f, bounds.top + kHeaderH),
            text.Get());
    }
    {
        const D2D1_RECT_F cr = closeButtonRect(bounds);
        if (hoverHeaderBtn_ == HeaderBtn::Close) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(cr, 4.0f, 4.0f), hoverBg.Get());
        }
        if (d2d_.d2dFactory()) {
            drawVectorIcon(rt, d2d_.d2dFactory(), IconId::CloseIcon,
                           centeredIconBox(cr, IconSize::kSmall),
                           hoverHeaderBtn_ == HeaderBtn::Close ? text.Get() : muted.Get());
        }
    }

    // 2. Quick action toolbar (Move Up, Move Down, Duplicate, Delete)
    const D2D1_RECT_F actionBar = D2D1::RectF(bounds.left + 1.0f, bounds.top + kHeaderH, bounds.right, bounds.top + kHeaderH + kActionBarH);
    rt->FillRectangle(actionBar, headerBg.Get());
    rt->DrawLine(D2D1::Point2F(bounds.left, actionBar.bottom), D2D1::Point2F(bounds.right, actionBar.bottom), border.Get(), 1.0f);

    int selDocIdx = -1;
    if (doc && selectedLayerId.has_value()) {
        for (size_t i = 0; i < count; ++i) {
            if (doc->annotations()[i].id == *selectedLayerId) {
                selDocIdx = static_cast<int>(i);
                break;
            }
        }
    }
    const bool hasSel = (selDocIdx >= 0);
    const bool canMoveUp = hasSel && (selDocIdx + 1 < static_cast<int>(count));
    const bool canMoveDown = hasSel && (selDocIdx > 0);

    struct ActionDef {
        HeaderBtn id;
        IconId icon;
        bool enabled;
    };
    const ActionDef actions[4] = {
        {HeaderBtn::MoveUp, IconId::MoveUp, canMoveUp},
        {HeaderBtn::MoveDown, IconId::MoveDown, canMoveDown},
        {HeaderBtn::Duplicate, IconId::Copy, hasSel},
        {HeaderBtn::Delete, IconId::Trash, hasSel},
    };
    for (int i = 0; i < 4; ++i) {
        const D2D1_RECT_F br = actionButtonRect(bounds, i);
        const bool hov = actions[i].enabled && (hoverHeaderBtn_ == actions[i].id);
        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(br, 5.0f, 5.0f);
        rt->FillRoundedRectangle(rr, hov ? (actions[i].id == HeaderBtn::Delete ? dangerBr.Get() : hoverBg.Get()) : cardBg.Get());
        rt->DrawRoundedRectangle(rr, border.Get(), 1.0f);
        if (d2d_.d2dFactory()) {
            ID2D1SolidColorBrush* fg = !actions[i].enabled
                                           ? disabledBr.Get()
                                           : (hov && actions[i].id == HeaderBtn::Delete ? onAccent.Get() : text.Get());
            drawVectorIcon(rt, d2d_.d2dFactory(), actions[i].icon,
                           centeredIconBox(br, IconSize::kMenu), fg);
        }
    }

    // 3. Scrollable layer list (topmost visual row 0 -> doc index count - 1)
    const D2D1_RECT_F lv = listViewportRect(bounds);
    rt->PushAxisAlignedClip(lv, D2D1_ANTIALIAS_MODE_ALIASED);

    auto titleFmt = d2d_.createTextFormat(12.0f, true);
    auto subFmt = d2d_.createTextFormat(10.5f, false);
    if (titleFmt) {
        titleFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        titleFmt->SetTrimming(&trim, nullptr);
    }
    if (subFmt) {
        subFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        subFmt->SetTrimming(&trim, nullptr);
    }

    if (count == 0) {
        if (auto emptyFmt = d2d_.createTextFormat(11.5f, false)) {
            emptyFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            emptyFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            const std::wstring msg = doc
                                         ? L"No annotation layers yet.\nDraw or Free Transform to add layers."
                                         : L"Open or capture an image\nto manage layers.";
            rt->DrawTextW(msg.c_str(), static_cast<UINT32>(msg.size()), emptyFmt.Get(),
                          D2D1::RectF(lv.left + 12.0f, lv.top + 16.0f, lv.right - 12.0f, lv.top + 96.0f),
                          muted.Get());
        }
    } else if (doc) {
        const auto& anns = doc->annotations();
        for (size_t vis = 0; vis < count; ++vis) {
            const size_t docIdx = docIndexFromVisual(vis, count);
            const Annotation& ann = anns[docIdx];
            const D2D1_RECT_F row = rowRectForVisualIndex(vis, bounds);
            if (row.bottom < lv.top - 8.0f || row.top > lv.bottom + 8.0f) continue;

            const bool isSel = selectedLayerId.has_value() && *selectedLayerId == ann.id;
            const bool isHov = (hoverVisualIdx_ == static_cast<int>(vis));
            const bool isBeingDragged = draggingReorder_ && (dragLayerId_ == ann.id);

            const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(row, 6.0f, 6.0f);
            rt->FillRoundedRectangle(rr, isSel ? activeBg.Get() : (isHov ? hoverBg.Get() : cardBg.Get()));
            rt->DrawRoundedRectangle(rr, isSel ? accent.Get() : border.Get(), isSel ? 1.5f : 1.0f);

            // Subtle 6-dot vertical drag grip on the left edge
            const float gripX = row.left + 6.0f;
            const float gripMidY = (row.top + row.bottom) * 0.5f;
            for (int r = -1; r <= 1; ++r) {
                for (int c = 0; c < 2; ++c) {
                    rt->FillEllipse(
                        D2D1::Ellipse(D2D1::Point2F(gripX + c * 3.2f, gripMidY + r * 4.2f), 1.0f, 1.0f),
                        isBeingDragged ? accent.Get() : muted.Get());
                }
            }

            // Eye visibility button
            const D2D1_RECT_F er = eyeButtonRect(row);
            if (hoverEyeVisualIdx_ == static_cast<int>(vis)) {
                rt->FillRoundedRectangle(D2D1::RoundedRect(er, 4.0f, 4.0f), hoverBg.Get());
            }
            if (d2d_.d2dFactory()) {
                drawVectorIcon(
                    rt, d2d_.d2dFactory(),
                    ann.visible ? IconId::Eye : IconId::EyeOff,
                    centeredIconBox(er, IconSize::kMenu),
                    ann.visible ? (isSel ? accent.Get() : text.Get()) : disabledBr.Get());
            }

            // Mini vector icon chip (+ color dot for colored drawing tools)
            const float chipL = row.left + 40.0f;
            const float chipT = (row.top + row.bottom) * 0.5f - 13.0f;
            const D2D1_RECT_F chipR = D2D1::RectF(chipL, chipT, chipL + 26.0f, chipT + 26.0f);
            rt->FillRoundedRectangle(D2D1::RoundedRect(chipR, 5.0f, 5.0f), chipBg.Get());
            rt->DrawRoundedRectangle(D2D1::RoundedRect(chipR, 5.0f, 5.0f), border.Get(), 1.0f);
            if (d2d_.d2dFactory()) {
                drawVectorIcon(
                    rt, d2d_.d2dFactory(), layerIcon(ann.kind),
                    centeredIconBox(chipR, IconSize::kMenu),
                    ann.visible ? text.Get() : disabledBr.Get());
            }
            const bool hasUserColor =
                ann.kind != AnnotationKind::TransformedRegion &&
                ann.kind != AnnotationKind::Pixelate &&
                ann.kind != AnnotationKind::CloneStamp &&
                ann.kind != AnnotationKind::PixelErase;
            if (hasUserColor) {
                ComPtr<ID2D1SolidColorBrush> dotBr;
                rt->CreateSolidColorBrush(
                    D2D1::ColorF(ann.color.rf(), ann.color.gf(), ann.color.bf(), ann.visible ? 1.0f : 0.40f),
                    &dotBr);
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(chipR.right - 2.0f, chipR.bottom - 2.0f), 3.6f, 3.6f), dotBr.Get());
                rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(chipR.right - 2.0f, chipR.bottom - 2.0f), 3.6f, 3.6f), cardBg.Get(), 1.0f);
            }

            // Title + subtitle
            const float textL = chipR.right + 8.0f;
            const float textR = (isHov || isSel) ? (row.right - 26.0f) : (row.right - 8.0f);
            const std::wstring title = layerTitle(ann);
            const std::wstring sub = layerSubtitle(ann);
            if (titleFmt) {
                rt->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()), titleFmt.Get(),
                              D2D1::RectF(textL, row.top + 6.0f, textR, row.top + 23.0f),
                              ann.visible ? text.Get() : disabledBr.Get());
            }
            if (subFmt) {
                rt->DrawTextW(sub.c_str(), static_cast<UINT32>(sub.size()), subFmt.Get(),
                              D2D1::RectF(textL, row.top + 23.0f, textR, row.bottom - 4.0f),
                              ann.visible ? muted.Get() : disabledBr.Get());
            }

            // Row quick-delete X button (visible on hover or selection)
            if (isHov || isSel) {
                const D2D1_RECT_F dr = rowDeleteButtonRect(row);
                const bool delHov = (hoverDeleteVisualIdx_ == static_cast<int>(vis));
                if (delHov) {
                    rt->FillRoundedRectangle(D2D1::RoundedRect(dr, 4.0f, 4.0f), dangerBr.Get());
                }
                if (d2d_.d2dFactory()) {
                    drawVectorIcon(
                        rt, d2d_.d2dFactory(), IconId::CloseIcon,
                        centeredIconBox(dr, IconSize::kSmall),
                        delHov ? onAccent.Get() : muted.Get());
                }
            }
        }

        // Live drag-and-drop glowing horizontal insertion indicator
        if (draggingReorder_ && dropInsertVisualIdx_ >= 0 && dropInsertVisualIdx_ <= static_cast<int>(count)) {
            const float insY = lv.top + 4.0f + static_cast<float>(dropInsertVisualIdx_) * (kRowH + kRowGap) - scrollY_;
            rt->DrawLine(
                D2D1::Point2F(bounds.left + kPadX, insY),
                D2D1::Point2F(bounds.right - kPadX, insY),
                accent.Get(), 2.6f);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bounds.left + kPadX + 2.0f, insY), 3.5f, 3.5f), accent.Get());
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bounds.right - kPadX - 2.0f, insY), 3.5f, 3.5f), accent.Get());
        }
    }
    rt->PopAxisAlignedClip();

    // 4. Pinned bottom Background Image base row
    const D2D1_RECT_F bf = baseFooterRect(bounds);
    rt->FillRectangle(bf, headerBg.Get());
    rt->DrawLine(D2D1::Point2F(bounds.left, bf.top), D2D1::Point2F(bounds.right, bf.top), border.Get(), 1.0f);

    const D2D1_RECT_F baseCard = D2D1::RectF(bf.left + kPadX, bf.top + 6.0f, bf.right - kPadX, bf.bottom - 6.0f);
    rt->FillRoundedRectangle(D2D1::RoundedRect(baseCard, 6.0f, 6.0f), cardBg.Get());
    rt->DrawRoundedRectangle(D2D1::RoundedRect(baseCard, 6.0f, 6.0f), subtleLine.Get(), 1.0f);

    if (d2d_.d2dFactory()) {
        const float lcy = (baseCard.top + baseCard.bottom) * 0.5f;
        drawVectorIcon(rt, d2d_.d2dFactory(), IconId::Lock,
                       centeredIconBox(baseCard.left + 15.0f, lcy, IconSize::kSmall),
                       muted.Get());
    }
    if (titleFmt) {
        const std::wstring baseTitle = L"Background Image";
        rt->DrawTextW(baseTitle.c_str(), static_cast<UINT32>(baseTitle.size()), titleFmt.Get(),
                      D2D1::RectF(baseCard.left + 28.0f, baseCard.top + 4.0f, baseCard.right - 8.0f, baseCard.top + 20.0f),
                      text.Get());
    }
    if (subFmt) {
        std::wstring baseSub = L"No image open";
        if (doc && doc->image().isValid()) {
            std::wostringstream oss;
            oss << doc->displayWidth() << L"×" << doc->displayHeight() << L" px";
            if (!doc->transform().isIdentity()) {
                oss << L" • transformed";
            } else {
                oss << L" • lossless base";
            }
            baseSub = oss.str();
        }
        rt->DrawTextW(baseSub.c_str(), static_cast<UINT32>(baseSub.size()), subFmt.Get(),
                      D2D1::RectF(baseCard.left + 28.0f, baseCard.top + 20.0f, baseCard.right - 8.0f, baseCard.bottom - 2.0f),
                      muted.Get());
    }
}

bool LayersPanel::onMouseDown(
    float x,
    float y,
    D2D1_RECT_F bounds,
    const FrameDocument* doc,
    std::optional<uint64_t> selectedLayerId,
    LayerPanelAction& outImmediateAction) {
    outImmediateAction = {};
    if (!containsPt(bounds, x, y)) return false;

    if (containsPt(closeButtonRect(bounds), x, y)) {
        outImmediateAction.kind = LayerPanelActionKind::ClosePanel;
        return true;
    }

    const size_t count = doc ? doc->annotations().size() : 0;
    int selDocIdx = -1;
    if (doc && selectedLayerId.has_value()) {
        for (size_t i = 0; i < count; ++i) {
            if (doc->annotations()[i].id == *selectedLayerId) {
                selDocIdx = static_cast<int>(i);
                break;
            }
        }
    }

    // Header action bar buttons
    for (int i = 0; i < 4; ++i) {
        if (containsPt(actionButtonRect(bounds, i), x, y)) {
            if (selDocIdx < 0) return true;
            const uint64_t sid = *selectedLayerId;
            if (i == 0 && selDocIdx + 1 < static_cast<int>(count)) {
                outImmediateAction = {LayerPanelActionKind::MoveUp, sid, 0};
            } else if (i == 1 && selDocIdx > 0) {
                outImmediateAction = {LayerPanelActionKind::MoveDown, sid, 0};
            } else if (i == 2) {
                outImmediateAction = {LayerPanelActionKind::DuplicateLayer, sid, 0};
            } else if (i == 3) {
                outImmediateAction = {LayerPanelActionKind::DeleteLayer, sid, 0};
            }
            return true;
        }
    }

    // Layer rows inside scrollable viewport
    const D2D1_RECT_F lv = listViewportRect(bounds);
    if (doc && containsPt(lv, x, y)) {
        const auto& anns = doc->annotations();
        for (size_t vis = 0; vis < count; ++vis) {
            const D2D1_RECT_F row = rowRectForVisualIndex(vis, bounds);
            if (!containsPt(row, x, y)) continue;
            const uint64_t id = anns[docIndexFromVisual(vis, count)].id;

            if (containsPt(eyeButtonRect(row), x, y)) {
                outImmediateAction = {LayerPanelActionKind::ToggleVisibility, id, 0};
                return true;
            }
            if (containsPt(rowDeleteButtonRect(row), x, y)) {
                outImmediateAction = {LayerPanelActionKind::DeleteLayer, id, 0};
                return true;
            }

            // Select layer immediately and arm drag-to-reorder if there are >= 2 layers
            outImmediateAction = {LayerPanelActionKind::SelectLayer, id, 0};
            if (count >= 2) {
                dragCandidate_ = true;
                draggingReorder_ = false;
                dragLayerId_ = id;
                dragStartY_ = y;
                dragCurrY_ = y;
                dropInsertVisualIdx_ = static_cast<int>(vis);
            }
            return true;
        }
    }
    return true;
}

bool LayersPanel::onDoubleClick(
    float x,
    float y,
    D2D1_RECT_F bounds,
    const FrameDocument* doc,
    LayerPanelAction& outAction) {
    outAction = {};
    if (!doc || !containsPt(listViewportRect(bounds), x, y)) return false;
    const auto& anns = doc->annotations();
    const size_t count = anns.size();
    for (size_t vis = 0; vis < count; ++vis) {
        const D2D1_RECT_F row = rowRectForVisualIndex(vis, bounds);
        if (!containsPt(row, x, y)) continue;
        if (containsPt(eyeButtonRect(row), x, y) || containsPt(rowDeleteButtonRect(row), x, y)) {
            return true;
        }
        const Annotation& ann = anns[docIndexFromVisual(vis, count)];
        if (ann.kind == AnnotationKind::TransformedRegion) {
            outAction = {LayerPanelActionKind::EditTransformLayer, ann.id, 0};
            return true;
        }
        outAction = {LayerPanelActionKind::SelectLayer, ann.id, 0};
        return true;
    }
    return false;
}

bool LayersPanel::onMouseMove(float x, float y, D2D1_RECT_F bounds, const FrameDocument* doc) {
    const size_t count = doc ? doc->annotations().size() : 0;

    if (dragCandidate_ || draggingReorder_) {
        dragCurrY_ = y;
        if (!draggingReorder_ && std::abs(y - dragStartY_) >= 5.0f) {
            draggingReorder_ = true;
        }
        if (draggingReorder_ && count >= 2) {
            const D2D1_RECT_F lv = listViewportRect(bounds);
            const float relY = (y - (lv.top + 6.0f)) + scrollY_;
            const int gapIdx = std::clamp(
                static_cast<int>(std::round(relY / (kRowH + kRowGap))),
                0,
                static_cast<int>(count));
            const bool changed = (gapIdx != dropInsertVisualIdx_);
            dropInsertVisualIdx_ = gapIdx;
            return changed || true;
        }
        return false;
    }

    int nextVis = -1;
    int nextEye = -1;
    int nextDel = -1;
    HeaderBtn nextBtn = HeaderBtn::None;

    if (containsPt(bounds, x, y)) {
        if (containsPt(closeButtonRect(bounds), x, y)) {
            nextBtn = HeaderBtn::Close;
        } else {
            for (int i = 0; i < 4; ++i) {
                if (containsPt(actionButtonRect(bounds, i), x, y)) {
                    nextBtn = static_cast<HeaderBtn>(i);
                    break;
                }
            }
        }

        if (nextBtn == HeaderBtn::None && doc && containsPt(listViewportRect(bounds), x, y)) {
            for (size_t vis = 0; vis < count; ++vis) {
                const D2D1_RECT_F row = rowRectForVisualIndex(vis, bounds);
                if (!containsPt(row, x, y)) continue;
                nextVis = static_cast<int>(vis);
                if (containsPt(eyeButtonRect(row), x, y)) nextEye = static_cast<int>(vis);
                else if (containsPt(rowDeleteButtonRect(row), x, y)) nextDel = static_cast<int>(vis);
                break;
            }
        }
    }

    const bool changed = (nextVis != hoverVisualIdx_) || (nextEye != hoverEyeVisualIdx_) ||
                         (nextDel != hoverDeleteVisualIdx_) || (nextBtn != hoverHeaderBtn_);
    hoverVisualIdx_ = nextVis;
    hoverEyeVisualIdx_ = nextEye;
    hoverDeleteVisualIdx_ = nextDel;
    hoverHeaderBtn_ = nextBtn;
    return changed;
}

std::optional<LayerPanelAction> LayersPanel::onMouseUp(
    float /*x*/,
    float /*y*/,
    D2D1_RECT_F /*bounds*/,
    const FrameDocument* doc) {
    const bool wasDragging = draggingReorder_;
    const uint64_t draggedId = dragLayerId_;
    const int dropVisGap = dropInsertVisualIdx_;
    dragCandidate_ = false;
    draggingReorder_ = false;
    dragLayerId_ = 0;
    dropInsertVisualIdx_ = -1;

    if (!wasDragging || !doc || doc->annotations().size() < 2) return std::nullopt;
    const auto& anns = doc->annotations();
    const size_t count = anns.size();
    size_t curDocIdx = count;
    for (size_t i = 0; i < count; ++i) {
        if (anns[i].id == draggedId) {
            curDocIdx = i;
            break;
        }
    }
    if (curDocIdx >= count) return std::nullopt;
    const int curVisIdx = static_cast<int>(count - 1 - curDocIdx);

    // Compute final visual index after removing curVisIdx and inserting at dropVisGap
    int finalVisIdx = dropVisGap;
    if (dropVisGap > curVisIdx) --finalVisIdx;
    finalVisIdx = std::clamp(finalVisIdx, 0, static_cast<int>(count) - 1);
    const size_t targetDocIdx = count - 1 - static_cast<size_t>(finalVisIdx);
    if (targetDocIdx == curDocIdx) return std::nullopt;

    return LayerPanelAction{LayerPanelActionKind::ReorderLayer, draggedId, targetDocIdx};
}

void LayersPanel::onMouseLeave() {
    if (draggingReorder_) return;
    hoverVisualIdx_ = -1;
    hoverEyeVisualIdx_ = -1;
    hoverDeleteVisualIdx_ = -1;
    hoverHeaderBtn_ = HeaderBtn::None;
}

void LayersPanel::renderTooltip(ID2D1RenderTarget* rt, D2D1_RECT_F bounds, float windowWidth) const {
    if (!rt || draggingReorder_) return;
    std::wstring tip;
    D2D1_RECT_F anchor{};
    switch (hoverHeaderBtn_) {
        case HeaderBtn::Close:
            tip = L"Close Layers Panel (Ctrl+L)";
            anchor = closeButtonRect(bounds);
            break;
        case HeaderBtn::MoveUp:
            tip = L"Move Layer Up (Ctrl+])";
            anchor = actionButtonRect(bounds, 0);
            break;
        case HeaderBtn::MoveDown:
            tip = L"Move Layer Down (Ctrl+[)";
            anchor = actionButtonRect(bounds, 1);
            break;
        case HeaderBtn::Duplicate:
            tip = L"Duplicate Selected Layer";
            anchor = actionButtonRect(bounds, 2);
            break;
        case HeaderBtn::Delete:
            tip = L"Delete Selected Layer (Del)";
            anchor = actionButtonRect(bounds, 3);
            break;
        case HeaderBtn::None:
        default:
            if (hoverEyeVisualIdx_ >= 0) {
                tip = L"Toggle Layer Visibility";
                anchor = eyeButtonRect(rowRectForVisualIndex(static_cast<size_t>(hoverEyeVisualIdx_), bounds));
            } else if (hoverDeleteVisualIdx_ >= 0) {
                tip = L"Delete Layer";
                anchor = rowDeleteButtonRect(rowRectForVisualIndex(static_cast<size_t>(hoverDeleteVisualIdx_), bounds));
            } else {
                return;
            }
            break;
    }
    drawTooltipBubble(rt, d2d_.dwriteFactory(), tip, anchor.left - 8.0f, anchor.bottom + 6.0f, windowWidth);
}

bool LayersPanel::onMouseWheel(int delta, float x, float y, D2D1_RECT_F bounds, const FrameDocument* doc) {
    if (!containsPt(bounds, x, y)) return false;
    const size_t count = doc ? doc->annotations().size() : 0;
    const float prev = scrollY_;
    scrollY_ -= static_cast<float>(delta) * 0.35f;
    clampScroll(bounds, count);
    return std::abs(scrollY_ - prev) > 0.1f;
}

} // namespace fastsnip
