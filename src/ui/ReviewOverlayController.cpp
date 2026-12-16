#include "ui/ReviewOverlayController.h"

#include "review/ReviewBridge.h"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
bool hasNonWhitespaceNote(const std::wstring& s) noexcept {
    for (wchar_t ch : s) {
        if (ch != L' ' && ch != L'\t' && ch != L'\r' && ch != L'\n') return true;
    }
    return false;
}

int countUserFlaggedTiles(const std::vector<TileFlag>& flags) noexcept {
    int count = 0;
    for (const auto& f : flags) {
        if (f.status == TileFlagStatus::Fix || f.status == TileFlagStatus::Minor) {
            ++count;
        } else if (f.status != TileFlagStatus::AiFlag && hasNonWhitespaceNote(f.note)) {
            ++count;
        }
    }
    return count;
}
} // namespace

ReviewOverlayController::ReviewOverlayController(D2DContext& d2d) : d2d_(d2d) {}

void ReviewOverlayController::startSession(ReviewSessionConfig cfg, size_t initialFrameCount) {
    tileFlags_ = cfg.preFlags;
    summaryComment_.clear();
    hoveredTile_.reset();
    lastTouchedTile_.reset();
    tileFlagMode_ = cfg.hasGrid();
    splitWipeActive_ = cfg.isCompareMode();
    splitWipeRatio_ = 0.5f;
    draggingWipe_ = false;
    hoverBannerIdx_ = -1;

    const size_t effectiveCount = !cfg.images.empty() ? cfg.images.size() : initialFrameCount;
    const size_t initCount = (initialFrameCount > 0) ? initialFrameCount : cfg.images.size();
    perSheetMode_ = (cfg.mode == L"sheets" && effectiveCount >= 2) ||
                    (cfg.mode != L"compare" && effectiveCount >= 3);
    openSheetIndices_.clear();
    openSheetNotes_.clear();
    completedSheets_.clear();
    if (perSheetMode_) {
        openSheetIndices_.reserve(initCount);
        for (size_t i = 0; i < initCount; ++i) {
            openSheetIndices_.push_back(static_cast<int>(i));
        }
        openSheetNotes_.assign(initCount, L"");
    }
    session_ = std::move(cfg);
}

void ReviewOverlayController::clearSession() {
    session_.reset();
    tileFlags_.clear();
    summaryComment_.clear();
    perSheetMode_ = false;
    openSheetIndices_.clear();
    openSheetNotes_.clear();
    completedSheets_.clear();
    tileFlagMode_ = false;
    hoveredTile_.reset();
    lastTouchedTile_.reset();
    splitWipeActive_ = false;
    draggingWipe_ = false;
    bannerItems_.clear();
    hoverBannerIdx_ = -1;
}

void ReviewOverlayController::resetForNonReviewDoc() {
    clearSession();
}

std::optional<ReviewSessionSnapshot> ReviewOverlayController::captureSnapshot() const {
    if (!session_.has_value()) return std::nullopt;
    ReviewSessionSnapshot snap;
    snap.session = *session_;
    snap.tileFlags = tileFlags_;
    snap.summaryComment = summaryComment_;
    snap.tileFlagMode = tileFlagMode_;
    snap.splitWipeActive = splitWipeActive_;
    snap.splitWipeRatio = splitWipeRatio_;
    snap.perSheetMode = perSheetMode_;
    snap.openSheetIndices = openSheetIndices_;
    snap.openSheetNotes = openSheetNotes_;
    snap.completedSheets = completedSheets_;
    return snap;
}

void ReviewOverlayController::restoreSnapshot(const ReviewSessionSnapshot& snap) {
    session_ = snap.session;
    tileFlags_ = snap.tileFlags;
    summaryComment_ = snap.summaryComment;
    tileFlagMode_ = snap.tileFlagMode;
    splitWipeActive_ = snap.splitWipeActive;
    splitWipeRatio_ = snap.splitWipeRatio;
    perSheetMode_ = snap.perSheetMode;
    openSheetIndices_ = snap.openSheetIndices;
    openSheetNotes_ = snap.openSheetNotes;
    completedSheets_ = snap.completedSheets;
    if (perSheetMode_ && openSheetNotes_.size() != openSheetIndices_.size()) {
        openSheetNotes_.resize(openSheetIndices_.size());
    }
    hoveredTile_.reset();
    lastTouchedTile_.reset();
    draggingWipe_ = false;
    hoverBannerIdx_ = -1;
}

size_t ReviewOverlayController::totalSheetCount() const noexcept {
    if (!session_) return 0;
    if (perSheetMode_) return openSheetIndices_.size() + completedSheets_.size();
    return std::max<size_t>(1u, session_->images.size());
}

size_t ReviewOverlayController::remainingSheetCount() const noexcept {
    if (!session_) return 0;
    return perSheetMode_ ? openSheetIndices_.size() : 1u;
}

int ReviewOverlayController::sheetOrigIndexAt(size_t liveIdx) const noexcept {
    if (perSheetMode_ && liveIdx < openSheetIndices_.size()) {
        return openSheetIndices_[liveIdx];
    }
    return static_cast<int>(liveIdx);
}

std::wstring ReviewOverlayController::sheetLabelAt(size_t liveIdx) const {
    if (!session_) return L"Frame " + std::to_wstring(liveIdx + 1);
    const int origIdx = sheetOrigIndexAt(liveIdx);
    return session_->frameLabelFor(static_cast<size_t>(std::max(0, origIdx)));
}

bool ReviewOverlayController::hasGridForFrame(size_t liveIdx) const noexcept {
    if (!hasGrid()) return false;
    return sheetOrigIndexAt(liveIdx) == 0;
}

std::wstring ReviewOverlayController::sheetNoteAt(size_t liveIdx) const {
    if (perSheetMode_) {
        return (liveIdx < openSheetNotes_.size()) ? openSheetNotes_[liveIdx] : L"";
    }
    return summaryComment_;
}

void ReviewOverlayController::setSheetNoteAt(size_t liveIdx, std::wstring note) {
    if (perSheetMode_) {
        if (liveIdx < openSheetNotes_.size()) {
            openSheetNotes_[liveIdx] = std::move(note);
        }
        return;
    }
    summaryComment_ = std::move(note);
}

bool ReviewOverlayController::hasSheetNoteAt(size_t liveIdx) const noexcept {
    if (perSheetMode_) {
        return liveIdx < openSheetNotes_.size() && hasNonWhitespaceNote(openSheetNotes_[liveIdx]);
    }
    return hasNonWhitespaceNote(summaryComment_);
}

void ReviewOverlayController::setSplitWipeActive(bool on, size_t frameCount) noexcept {
    splitWipeActive_ = (on && frameCount >= 2);
    if (!splitWipeActive_) draggingWipe_ = false;
}

void ReviewOverlayController::toggleSplitWipe(size_t frameCount) noexcept {
    if (frameCount < 2) {
        splitWipeActive_ = false;
        draggingWipe_ = false;
        return;
    }
    splitWipeActive_ = !splitWipeActive_;
    if (!splitWipeActive_) draggingWipe_ = false;
}

size_t ReviewOverlayController::compareBeforeFrameIndex(const CaptureDocument& doc) const noexcept {
    if (doc.frameCount() < 2) return 0;
    const size_t cur = doc.activeIndex();
    return cur > 0 ? (cur - 1) : 1;
}

TileFlag* ReviewOverlayController::findFlag(int tileIndex) noexcept {
    for (auto& f : tileFlags_) {
        if (f.tileIndex == tileIndex) return &f;
    }
    return nullptr;
}

const TileFlag* ReviewOverlayController::findFlag(int tileIndex) const noexcept {
    for (const auto& f : tileFlags_) {
        if (f.tileIndex == tileIndex) return &f;
    }
    return nullptr;
}

TileFlagStatus ReviewOverlayController::cycleTileFlag(int tileIndex) {
    if (!hasGrid() || tileIndex < 0 || tileIndex >= session_->grid->totalTiles()) {
        return TileFlagStatus::None;
    }
    lastTouchedTile_ = tileIndex;
    TileFlag* existing = findFlag(tileIndex);
    TileFlagStatus next = TileFlagStatus::Fix;
    if (existing) {
        switch (existing->status) {
            case TileFlagStatus::None:
            case TileFlagStatus::AiFlag: next = TileFlagStatus::Fix; break;
            case TileFlagStatus::Fix:    next = TileFlagStatus::Minor; break;
            case TileFlagStatus::Minor:  next = TileFlagStatus::Pass; break;
            case TileFlagStatus::Pass:   next = TileFlagStatus::None; break;
        }
        existing->status = next;
        if (next == TileFlagStatus::None) existing->note.clear();
        return next;
    }
    TileFlag tf;
    tf.tileIndex = tileIndex;
    tf.tileLabel = session_->grid->labelFor(tileIndex);
    tf.status = TileFlagStatus::Fix;
    tileFlags_.push_back(std::move(tf));
    return TileFlagStatus::Fix;
}

bool ReviewOverlayController::clearTileFlag(int tileIndex) {
    TileFlag* existing = findFlag(tileIndex);
    if (!existing || existing->status == TileFlagStatus::None) return false;
    existing->status = TileFlagStatus::None;
    existing->note.clear();
    return true;
}

void ReviewOverlayController::setTileNote(int tileIndex, const std::wstring& note) {
    if (!hasGrid() || tileIndex < 0 || tileIndex >= session_->grid->totalTiles()) return;
    lastTouchedTile_ = tileIndex;
    if (TileFlag* existing = findFlag(tileIndex)) {
        existing->note = note;
        if (existing->status == TileFlagStatus::None && !note.empty()) {
            existing->status = TileFlagStatus::Fix;
        }
        return;
    }
    if (!note.empty()) {
        TileFlag tf;
        tf.tileIndex = tileIndex;
        tf.tileLabel = session_->grid->labelFor(tileIndex);
        tf.status = TileFlagStatus::Fix;
        tf.note = note;
        tileFlags_.push_back(std::move(tf));
    }
}

std::wstring ReviewOverlayController::applyPresetTag(const std::wstring& tag, size_t activeFrameIdx) {
    if (tag.empty()) return L"";
    if (isPerSheetMode()) {
        if (activeFrameIdx < openSheetNotes_.size()) {
            auto& dst = openSheetNotes_[activeFrameIdx];
            if (dst.empty()) dst = tag;
            else if (dst.find(tag) == std::wstring::npos) dst += L", " + tag;
        }
        return sheetLabelAt(activeFrameIdx) + L" note";
    }
    if (lastTouchedTile_.has_value() && hasGrid()) {
        TileFlag* f = findFlag(*lastTouchedTile_);
        if (f && f->status != TileFlagStatus::None) {
            if (f->note.empty()) f->note = tag;
            else if (f->note.find(tag) == std::wstring::npos) f->note += L", " + tag;
            return L"Tagged " + f->tileLabel + L": " + tag;
        }
    }
    if (summaryComment_.empty()) summaryComment_ = tag;
    else if (summaryComment_.find(tag) == std::wstring::npos) summaryComment_ += L", " + tag;
    return L"Added review tag: " + tag;
}

ReviewFeedbackSummary ReviewOverlayController::summarizeFeedback(const CaptureDocument& doc) const noexcept {
    ReviewFeedbackSummary s;
    s.hasSummaryNote = hasNonWhitespaceNote(summaryComment_);
    s.flaggedTileCount = countUserFlaggedTiles(tileFlags_);
    for (size_t i = 0; i < doc.frameCount(); ++i) {
        s.annotationCount += static_cast<int>(doc.frameAt(i).annotations().size());
    }
    return s;
}

ReviewFeedbackSummary ReviewOverlayController::summarizeSheetFeedback(
    const CaptureDocument& doc,
    size_t liveIdx) const noexcept {
    ReviewFeedbackSummary s;
    s.hasSummaryNote = hasSheetNoteAt(liveIdx);
    if (hasGridForFrame(liveIdx)) {
        s.flaggedTileCount = countUserFlaggedTiles(tileFlags_);
    }
    if (liveIdx < doc.frameCount()) {
        s.annotationCount = static_cast<int>(doc.frameAt(liveIdx).annotations().size());
    }
    return s;
}

std::wstring ReviewOverlayController::formatFeedbackSummary(const ReviewFeedbackSummary& s, bool sheetScoped) {
    std::vector<std::wstring> parts;
    if (s.annotationCount > 0) {
        parts.push_back(std::to_wstring(s.annotationCount) + (s.annotationCount == 1 ? L" annotation" : L" annotations"));
    }
    if (s.flaggedTileCount > 0) {
        parts.push_back(std::to_wstring(s.flaggedTileCount) + (s.flaggedTileCount == 1 ? L" flagged tile" : L" flagged tiles"));
    }
    if (s.hasSummaryNote) {
        parts.push_back(sheetScoped ? L"a sheet note" : L"a summary note");
    }
    if (parts.empty()) return L"markup";
    if (parts.size() == 1) return parts[0];
    if (parts.size() == 2) return parts[0] + L" and " + parts[1];
    return parts[0] + L", " + parts[1] + L", and " + parts[2];
}

bool ReviewOverlayController::hasAnyFeedback(const CaptureDocument& doc) const noexcept {
    return summarizeFeedback(doc).any();
}

bool ReviewOverlayController::hasSheetFeedback(const CaptureDocument& doc, size_t liveIdx) const noexcept {
    return summarizeSheetFeedback(doc, liveIdx).any();
}

bool ReviewOverlayController::completeActiveSheet(
    size_t liveIdx,
    ReviewVerdict verdict,
    std::wstring annotatedPath,
    std::vector<Annotation> annotations,
    std::vector<TileFlag> sheetFlags) {
    if (!isPerSheetMode() || liveIdx >= openSheetIndices_.size()) return false;

    const int origIdx = openSheetIndices_[liveIdx];
    ReviewSheetResult res;
    res.frameIndex = origIdx;
    res.frameLabel = sheetLabelAt(liveIdx);
    res.verdict = verdict;
    res.note = (liveIdx < openSheetNotes_.size()) ? openSheetNotes_[liveIdx] : L"";
    res.annotatedImagePath = std::move(annotatedPath);
    res.tileFlags = std::move(sheetFlags);
    res.annotations = std::move(annotations);
    completedSheets_.push_back(std::move(res));

    openSheetIndices_.erase(openSheetIndices_.begin() + static_cast<ptrdiff_t>(liveIdx));
    if (liveIdx < openSheetNotes_.size()) {
        openSheetNotes_.erase(openSheetNotes_.begin() + static_cast<ptrdiff_t>(liveIdx));
    }
    if (origIdx == 0) {
        tileFlagMode_ = false;
        hoveredTile_.reset();
        lastTouchedTile_.reset();
    }
    return openSheetIndices_.empty();
}

ReviewVerdict ReviewOverlayController::computeCompletedOverallVerdict() const noexcept {
    for (const auto& s : completedSheets_) {
        if (s.verdict == ReviewVerdict::NeedsFix) return ReviewVerdict::NeedsFix;
    }
    return ReviewVerdict::Approve;
}

std::vector<ReviewSheetResult> ReviewOverlayController::takeCompletedSheets() {
    std::vector<ReviewSheetResult> out = std::move(completedSheets_);
    completedSheets_.clear();
    return out;
}

void ReviewOverlayController::layoutBanner(
    D2D1_RECT_F r,
    size_t frameCount,
    size_t activeFrameIdx,
    const ReviewSessionSnapshot* pausedReview) {
    bannerItems_.clear();
    const auto& pal = EditorPalette::current();
    const float btnH = 26.0f;
    const float btnY = r.top + (r.bottom - r.top - btnH) * 0.5f;

    float rx = r.right - 10.0f;
    auto addRight = [&](float w, const wchar_t* lbl, ReviewBannerActionKind kind, D2D1_COLOR_F bg, D2D1_COLOR_F hover, D2D1_COLOR_F fgCol) {
        BannerItem it;
        it.rect = D2D1::RectF(rx - w, btnY, rx, btnY + btnH);
        it.action = {kind};
        it.label = lbl;
        it.bg = bg;
        it.bgHover = hover;
        it.fg = fgCol;
        bannerItems_.push_back(std::move(it));
        rx -= (w + 6.0f);
    };

    // Paused review return strip (shown only when a live --review session was suspended by a snapshot/doc swap)
    if (!session_) {
        if (!pausedReview) return;
        addRight(106.0f, L"Cancel Review", ReviewBannerActionKind::CancelPausedReview,
                 pal.reviewNeutralBtn, pal.reviewCancelHover, pal.text);
        addRight(176.0f, L"Resume Review (Ctrl+Z)", ReviewBannerActionKind::ResumePausedReview,
                 pal.primaryBtn, pal.primaryBtnHover, pal.textOnAccent);
        return;
    }

    // Right-anchored primary actions
    addRight(66.0f, L"Cancel", ReviewBannerActionKind::Cancel,
             pal.reviewNeutralBtn, pal.reviewCancelHover, pal.text);
    if (isPerSheetMode()) {
        const bool isLast = remainingSheetCount() <= 1;
        addRight(isLast ? 112.0f : 106.0f, isLast ? L"Finish & Send" : L"Submit Sheet",
                 ReviewBannerActionKind::SendFeedback, pal.primaryBtn, pal.primaryBtnHover, pal.textOnAccent);
        addRight(isLast ? 126.0f : 112.0f, isLast ? L"Approve & Finish" : L"Approve Sheet",
                 ReviewBannerActionKind::Approve, pal.reviewApproveBg, pal.reviewApproveHover, pal.textOnAccent);
        addRight(100.0f, hasSheetNoteAt(activeFrameIdx) ? L"Sheet Note *" : L"Sheet Note...",
                 ReviewBannerActionKind::EditSummaryNote, pal.reviewNeutralBtn, pal.reviewNeutralHover, pal.text);
    } else {
        addRight(122.0f, L"Send to Agent", ReviewBannerActionKind::SendFeedback,
                 pal.primaryBtn, pal.primaryBtnHover, pal.textOnAccent);
        addRight(82.0f, L"Approve", ReviewBannerActionKind::Approve,
                 pal.reviewApproveBg, pal.reviewApproveHover, pal.textOnAccent);
        addRight(summaryComment_.empty() ? 66.0f : 86.0f, summaryComment_.empty() ? L"Note..." : L"Note *",
                 ReviewBannerActionKind::EditSummaryNote, pal.reviewNeutralBtn, pal.reviewNeutralHover, pal.text);
    }

    // Left-anchored mode toggles (after title/counters area)
    float lx = r.left + (isPerSheetMode() ? 282.0f : 260.0f);
    auto addLeftToggle = [&](float w, const wchar_t* lbl, ReviewBannerActionKind kind, bool active) {
        if (lx + w + 6.0f > rx) return;
        BannerItem it;
        it.rect = D2D1::RectF(lx, btnY, lx + w, btnY + btnH);
        it.action = {kind};
        it.label = lbl;
        it.bg = active ? pal.btnActive : pal.reviewNeutralBtn;
        it.bgHover = active ? pal.primaryBtnHover : pal.reviewNeutralHover;
        it.fg = active ? pal.textOnAccent : pal.text;
        it.active = active;
        bannerItems_.push_back(std::move(it));
        lx += w + 6.0f;
    };
    if (hasGridForFrame(activeFrameIdx)) addLeftToggle(96.0f, L"Tile Flag [K]", ReviewBannerActionKind::ToggleTileFlagMode, tileFlagMode_);
    if (frameCount >= 2) addLeftToggle(82.0f, L"Wipe [W]", ReviewBannerActionKind::ToggleSplitWipe, splitWipeActive_);

    // Quick preset tag chips in remaining middle space (universal tags from session manifest!)
    for (const auto& tag : session_->presetTags) {
        const float tw = std::max(54.0f, static_cast<float>(tag.size()) * 6.8f + 16.0f);
        if (lx + tw + 8.0f > rx) break;
        BannerItem chip;
        chip.rect = D2D1::RectF(lx, btnY + 2.0f, lx + tw, btnY + btnH - 2.0f);
        chip.action = {ReviewBannerActionKind::ApplyPresetTag, tag};
        chip.label = tag;
        chip.bg = pal.reviewChipBg;
        chip.bgHover = pal.reviewChipHover;
        chip.fg = pal.text;
        chip.pill = true;
        bannerItems_.push_back(std::move(chip));
        lx += tw + 5.0f;
    }
}

void ReviewOverlayController::renderBanner(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F r,
    size_t,
    size_t activeFrameIdx,
    const ReviewSessionSnapshot* pausedReview) const {
    if (!rt || (!session_ && !pausedReview)) return;
    const auto& pal = EditorPalette::current();

    ComPtr<ID2D1SolidColorBrush> bgBr, borderBr, accentBr, textBr, mutedBr;
    rt->CreateSolidColorBrush(session_ ? pal.reviewBannerBg : pal.pausedBannerBg, &bgBr);
    rt->CreateSolidColorBrush(pal.border, &borderBr);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.56f, 0.12f, 1.0f), &accentBr);
    rt->CreateSolidColorBrush(pal.text, &textBr);
    rt->CreateSolidColorBrush(pal.mutedText, &mutedBr);

    if (bgBr) rt->FillRectangle(r, bgBr.Get());
    if (borderBr) rt->DrawLine(D2D1::Point2F(r.left, r.bottom - 0.5f), D2D1::Point2F(r.right, r.bottom - 0.5f), borderBr.Get(), 1.0f);

    if (!session_ && pausedReview) {
        const D2D1_RECT_F badgeR = D2D1::RectF(r.left + 10.0f, r.top + 8.0f, r.left + 116.0f, r.bottom - 8.0f);
        if (accentBr) rt->FillRoundedRectangle(D2D1::RoundedRect(badgeR, 4.0f, 4.0f), accentBr.Get());
        if (auto bFmt = d2d_.createTextFormat(10.5f, true)) {
            bFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            bFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            ComPtr<ID2D1SolidColorBrush> darkTxt;
            rt->CreateSolidColorBrush(D2D1::ColorF(0.06f, 0.08f, 0.12f, 1.0f), &darkTxt);
            if (darkTxt) rt->DrawTextW(L"PAUSED REVIEW", 13, bFmt.Get(), badgeR, darkTxt.Get());
        }
        const std::wstring msg = pausedReview->session.title + L"  —  Saved in memory (Ctrl+Z or Esc to return)";
        if (auto tFmt = d2d_.createTextFormat(12.0f, false); tFmt && textBr) {
            tFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            tFmt->SetTrimming(&trim, nullptr);
            tFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            rt->DrawTextW(msg.c_str(), static_cast<UINT32>(msg.size()), tFmt.Get(),
                          D2D1::RectF(r.left + 124.0f, r.top, std::max(r.left + 160.0f, r.right - 306.0f), r.bottom),
                          textBr.Get());
        }
        auto btnFmt = d2d_.createTextFormat(11.5f, true);
        if (btnFmt) {
            btnFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            btnFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        for (size_t i = 0; i < bannerItems_.size(); ++i) {
            const auto& it = bannerItems_[i];
            const bool hov = (static_cast<int>(i) == hoverBannerIdx_);
            ComPtr<ID2D1SolidColorBrush> fillBr, fgBr;
            rt->CreateSolidColorBrush(hov ? it.bgHover : it.bg, &fillBr);
            rt->CreateSolidColorBrush(it.fg, &fgBr);
            if (fillBr) rt->FillRoundedRectangle(D2D1::RoundedRect(it.rect, 5.0f, 5.0f), fillBr.Get());
            if (btnFmt && fgBr) {
                rt->DrawTextW(it.label.c_str(), static_cast<UINT32>(it.label.size()), btnFmt.Get(), it.rect, fgBr.Get());
            }
        }
        return;
    }

    // Left REVIEW pill + title + counts
    const D2D1_RECT_F badgeR = D2D1::RectF(r.left + 10.0f, r.top + 8.0f, r.left + 68.0f, r.bottom - 8.0f);
    if (accentBr) rt->FillRoundedRectangle(D2D1::RoundedRect(badgeR, 4.0f, 4.0f), accentBr.Get());
    if (auto bFmt = d2d_.createTextFormat(10.5f, true)) {
        bFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        bFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        ComPtr<ID2D1SolidColorBrush> darkTxt;
        rt->CreateSolidColorBrush(D2D1::ColorF(0.06f, 0.08f, 0.12f, 1.0f), &darkTxt);
        if (darkTxt) rt->DrawTextW(L"REVIEW", 6, bFmt.Get(), badgeR, darkTxt.Get());
    }

    std::wostringstream titleLine;
    if (isPerSheetMode()) {
        const size_t total = totalSheetCount();
        const size_t rem = remainingSheetCount();
        if (completedSheets_.empty()) {
            titleLine << total << L" sheets • " << sheetLabelAt(activeFrameIdx);
        } else {
            titleLine << rem << L"/" << total << L" left • " << sheetLabelAt(activeFrameIdx);
        }
    } else {
        int nFix = 0, nAi = 0;
        for (const auto& f : tileFlags_) {
            if (f.status == TileFlagStatus::Fix || f.status == TileFlagStatus::Minor) ++nFix;
            else if (f.status == TileFlagStatus::AiFlag) ++nAi;
        }
        titleLine << session_->title;
        if (nFix > 0 || nAi > 0) {
            titleLine << L"  (";
            if (nFix > 0) titleLine << nFix << L" fix";
            if (nFix > 0 && nAi > 0) titleLine << L", ";
            if (nAi > 0) titleLine << nAi << L" AI";
            titleLine << L")";
        }
    }
    const std::wstring tStr = titleLine.str();
    if (auto tFmt = d2d_.createTextFormat(12.0f, true); tFmt && textBr) {
        tFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        tFmt->SetTrimming(&trim, nullptr);
        tFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        const float titleRight = r.left + (isPerSheetMode() ? 276.0f : 254.0f);
        rt->DrawTextW(tStr.c_str(), static_cast<UINT32>(tStr.size()), tFmt.Get(),
                      D2D1::RectF(r.left + 76.0f, r.top, titleRight, r.bottom), textBr.Get());
    }

    // Buttons & preset tag chips
    auto btnFmt = d2d_.createTextFormat(11.5f, true);
    auto chipFmt = d2d_.createTextFormat(10.5f, false);
    if (btnFmt) {
        btnFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        btnFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (chipFmt) {
        chipFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        chipFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    for (size_t i = 0; i < bannerItems_.size(); ++i) {
        const auto& it = bannerItems_[i];
        const bool hov = (static_cast<int>(i) == hoverBannerIdx_);
        ComPtr<ID2D1SolidColorBrush> fillBr, fgBr;
        rt->CreateSolidColorBrush(hov ? it.bgHover : it.bg, &fillBr);
        rt->CreateSolidColorBrush(it.fg, &fgBr);
        const float rad = it.pill ? 10.0f : 5.0f;
        if (fillBr) rt->FillRoundedRectangle(D2D1::RoundedRect(it.rect, rad, rad), fillBr.Get());
        if (it.pill && borderBr) rt->DrawRoundedRectangle(D2D1::RoundedRect(it.rect, rad, rad), borderBr.Get(), 1.0f);
        auto* fmt = it.pill ? chipFmt.Get() : btnFmt.Get();
        if (fmt && fgBr) {
            rt->DrawTextW(it.label.c_str(), static_cast<UINT32>(it.label.size()), fmt, it.rect, fgBr.Get());
        }
    }
}

void ReviewOverlayController::renderCanvasOverlays(ID2D1RenderTarget* rt, size_t activeFrameIdx) const {
    if (!rt || !hasGridForFrame(activeFrameIdx)) return;
    ReviewBridge::renderTileFlags(
        d2d_, rt, *session_->grid, tileFlags_,
        tileFlagMode_ ? hoveredTile_ : std::nullopt);
}

void ReviewOverlayController::renderSplitWipeOverlay(
    ID2D1RenderTarget* rt,
    D2D1_RECT_F vp,
    float splitScreenX,
    const std::wstring& leftLabel,
    const std::wstring& rightLabel) const {
    if (!rt || !splitWipeActive_) return;

    ComPtr<ID2D1SolidColorBrush> lineBr, darkBr, whiteBr, accentBr;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.98f, 1.0f, 0.92f), &lineBr);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.07f, 0.10f, 0.80f), &darkBr);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.96f, 0.98f, 1.0f, 1.0f), &whiteBr);
    rt->CreateSolidColorBrush(EditorPalette::current().accent, &accentBr);

    // Crisp vertical divider line + center draggable grip circle
    if (darkBr) rt->DrawLine(D2D1::Point2F(splitScreenX, vp.top), D2D1::Point2F(splitScreenX, vp.bottom), darkBr.Get(), 4.0f);
    if (lineBr) rt->DrawLine(D2D1::Point2F(splitScreenX, vp.top), D2D1::Point2F(splitScreenX, vp.bottom), lineBr.Get(), 2.0f);

    const float midY = (vp.top + vp.bottom) * 0.5f;
    const D2D1_ELLIPSE knob = D2D1::Ellipse(D2D1::Point2F(splitScreenX, midY), 13.0f, 13.0f);
    if (darkBr) rt->FillEllipse(knob, darkBr.Get());
    if (accentBr) rt->DrawEllipse(knob, accentBr.Get(), 2.0f);
    if (auto kFmt = d2d_.createTextFormat(12.0f, true); kFmt && whiteBr) {
        kFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        kFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt->DrawTextW(L"<>", 2, kFmt.Get(), D2D1::RectF(splitScreenX - 13.0f, midY - 12.0f, splitScreenX + 13.0f, midY + 12.0f), whiteBr.Get());
    }

    // Subtle top-left & top-right BEFORE / AFTER pills
    if (auto pFmt = d2d_.createTextFormat(11.0f, true); pFmt && darkBr && whiteBr) {
        pFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        pFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const D2D1_RECT_F lPill = D2D1::RectF(vp.left + 12.0f, vp.top + 10.0f, vp.left + 94.0f, vp.top + 32.0f);
        const D2D1_RECT_F rPill = D2D1::RectF(vp.right - 94.0f, vp.top + 10.0f, vp.right - 12.0f, vp.top + 32.0f);
        rt->FillRoundedRectangle(D2D1::RoundedRect(lPill, 5.0f, 5.0f), darkBr.Get());
        rt->FillRoundedRectangle(D2D1::RoundedRect(rPill, 5.0f, 5.0f), darkBr.Get());
        rt->DrawTextW(leftLabel.c_str(), static_cast<UINT32>(leftLabel.size()), pFmt.Get(), lPill, whiteBr.Get());
        rt->DrawTextW(rightLabel.c_str(), static_cast<UINT32>(rightLabel.size()), pFmt.Get(), rPill, whiteBr.Get());
    }
}

bool ReviewOverlayController::onBannerMouseMove(float x, float y) {
    int hit = -1;
    for (size_t i = 0; i < bannerItems_.size(); ++i) {
        const auto& r = bannerItems_[i].rect;
        if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom) {
            hit = static_cast<int>(i);
            break;
        }
    }
    const bool changed = (hit != hoverBannerIdx_);
    hoverBannerIdx_ = hit;
    return changed;
}

void ReviewOverlayController::onMouseLeave() noexcept {
    hoverBannerIdx_ = -1;
    hoveredTile_.reset();
}

std::optional<ReviewBannerAction> ReviewOverlayController::onBannerMouseDown(float x, float y) const {
    for (const auto& it : bannerItems_) {
        if (x >= it.rect.left && x <= it.rect.right && y >= it.rect.top && y <= it.rect.bottom) {
            return it.action;
        }
    }
    return std::nullopt;
}

bool ReviewOverlayController::hitTestWipeDivider(float screenX, float splitScreenX, float tolerance) const noexcept {
    return splitWipeActive_ && std::abs(screenX - splitScreenX) <= tolerance;
}

void ReviewOverlayController::updateWipeDrag(float screenX, float imgLeftScreenX, float imgWidthScreen) noexcept {
    if (!draggingWipe_ || imgWidthScreen < 2.0f) return;
    splitWipeRatio_ = std::clamp((screenX - imgLeftScreenX) / imgWidthScreen, 0.0f, 1.0f);
}

bool ReviewOverlayController::updateHoveredTile(Vec2 imgPt) noexcept {
    const std::optional<int> next = isTileFlagMode() ? session_->grid->hitTestTile(imgPt) : std::nullopt;
    const bool changed = (next != hoveredTile_);
    hoveredTile_ = next;
    return changed;
}

} // namespace fastsnip
