#pragma once

#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "review/ReviewSession.h"
#include "ui/EditorDocumentHistory.h"
#include "ui/EditorTheme.h"

#include <d2d1.h>
#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

enum class ReviewBannerActionKind {
    None = 0,
    ToggleTileFlagMode,
    ToggleSplitWipe,
    ApplyPresetTag,
    EditSummaryNote,
    Approve,
    SendFeedback,
    Cancel,
    ResumePausedReview,
    CancelPausedReview,
};

struct ReviewBannerAction {
    ReviewBannerActionKind kind = ReviewBannerActionKind::None;
    std::wstring tagText;
};

struct ReviewFeedbackSummary {
    int annotationCount = 0;
    int flaggedTileCount = 0;
    bool hasSummaryNote = false;

    bool any() const noexcept { return annotationCount > 0 || flaggedTileCount > 0 || hasSummaryNote; }
};

// Cohesive, zero-idle-overhead UI controller for Visual Review Mode (review action bar,
// grid tile-flag snap & badges, quick preset tags) AND universal multi-frame Before/After
// Split-Wipe comparison (`W`), composed cleanly into EditorWindow.
class ReviewOverlayController {
public:
    static constexpr float kBannerH = 38.0f;

    explicit ReviewOverlayController(D2DContext& d2d);

    void startSession(ReviewSessionConfig cfg, size_t initialFrameCount = 0);
    void clearSession();
    void resetForNonReviewDoc();

    std::optional<ReviewSessionSnapshot> captureSnapshot() const;
    void restoreSnapshot(const ReviewSessionSnapshot& snap);

    bool isActive() const noexcept { return session_.has_value(); }
    bool isPerSheetMode() const noexcept { return session_.has_value() && perSheetMode_; }
    size_t totalSheetCount() const noexcept;
    size_t remainingSheetCount() const noexcept;
    const std::vector<int>& openSheetIndices() const noexcept { return openSheetIndices_; }
    int sheetOrigIndexAt(size_t liveIdx) const noexcept;
    std::wstring sheetLabelAt(size_t liveIdx) const;
    bool hasGridForFrame(size_t liveIdx) const noexcept;
    bool isTileFlagModeForFrame(size_t liveIdx) const noexcept { return hasGridForFrame(liveIdx) && tileFlagMode_; }
    std::wstring sheetNoteAt(size_t liveIdx) const;
    void setSheetNoteAt(size_t liveIdx, std::wstring note);
    bool hasSheetNoteAt(size_t liveIdx) const noexcept;
    const ReviewSessionConfig* session() const noexcept { return session_ ? &(*session_) : nullptr; }
    float bannerHeight(const ReviewSessionSnapshot* pausedReview = nullptr) const noexcept {
        return (session_.has_value() || pausedReview != nullptr) ? kBannerH : 0.0f;
    }

    bool hasGrid() const noexcept { return session_.has_value() && session_->hasGrid(); }
    bool isTileFlagMode() const noexcept { return hasGrid() && tileFlagMode_; }
    void setTileFlagMode(bool on) noexcept { tileFlagMode_ = hasGrid() && on; }
    void toggleTileFlagMode() noexcept { if (hasGrid()) tileFlagMode_ = !tileFlagMode_; }

    // Universal Before/After split-wipe (works on ANY 2+ frame document, review or normal capture!).
    bool isSplitWipeActive() const noexcept { return splitWipeActive_; }
    float splitWipeRatio() const noexcept { return splitWipeRatio_; }
    bool isDraggingWipe() const noexcept { return draggingWipe_; }
    void setSplitWipeActive(bool on, size_t frameCount) noexcept;
    void toggleSplitWipe(size_t frameCount) noexcept;
    size_t compareBeforeFrameIndex(const CaptureDocument& doc) const noexcept;

    const std::vector<TileFlag>& tileFlags() const noexcept { return tileFlags_; }
    const std::wstring& summaryComment() const noexcept { return summaryComment_; }
    void setSummaryComment(std::wstring s) { summaryComment_ = std::move(s); }
    std::optional<int> hoveredTile() const noexcept { return hoveredTile_; }
    std::optional<int> lastTouchedTile() const noexcept { return lastTouchedTile_; }

    // Tile flag mutations
    TileFlag* findFlag(int tileIndex) noexcept;
    const TileFlag* findFlag(int tileIndex) const noexcept;
    TileFlagStatus cycleTileFlag(int tileIndex);
    bool clearTileFlag(int tileIndex);
    void setTileNote(int tileIndex, const std::wstring& note);
    std::wstring applyPresetTag(const std::wstring& tag, size_t activeFrameIdx = 0);
    ReviewFeedbackSummary summarizeFeedback(const CaptureDocument& doc) const noexcept;
    ReviewFeedbackSummary summarizeSheetFeedback(const CaptureDocument& doc, size_t liveIdx) const noexcept;
    static std::wstring formatFeedbackSummary(const ReviewFeedbackSummary& summary, bool sheetScoped = false);
    bool hasAnyFeedback(const CaptureDocument& doc) const noexcept;
    bool hasSheetFeedback(const CaptureDocument& doc, size_t liveIdx) const noexcept;

    // Progressive per-sheet completion
    bool completeActiveSheet(
        size_t liveIdx,
        ReviewVerdict verdict,
        std::wstring annotatedPath,
        std::vector<Annotation> annotations,
        std::vector<TileFlag> sheetFlags);
    ReviewVerdict computeCompletedOverallVerdict() const noexcept;
    std::vector<ReviewSheetResult> takeCompletedSheets();

    // Layout & rendering
    void layoutBanner(
        D2D1_RECT_F bannerRect,
        size_t frameCount,
        size_t activeFrameIdx = 0,
        const ReviewSessionSnapshot* pausedReview = nullptr);
    void renderBanner(
        ID2D1RenderTarget* rt,
        D2D1_RECT_F bannerRect,
        size_t frameCount,
        size_t activeFrameIdx = 0,
        const ReviewSessionSnapshot* pausedReview = nullptr) const;
    void renderCanvasOverlays(ID2D1RenderTarget* rt, size_t activeFrameIdx = 0) const;
    void renderSplitWipeOverlay(
        ID2D1RenderTarget* rt,
        D2D1_RECT_F viewport,
        float splitScreenX,
        const std::wstring& leftLabel,
        const std::wstring& rightLabel) const;

    // Input hit-testing
    bool onBannerMouseMove(float x, float y);
    void onMouseLeave() noexcept;
    std::optional<ReviewBannerAction> onBannerMouseDown(float x, float y) const;

    bool hitTestWipeDivider(float screenX, float splitScreenX, float tolerance = 10.0f) const noexcept;
    void beginWipeDrag() noexcept { draggingWipe_ = true; }
    void updateWipeDrag(float screenX, float imgLeftScreenX, float imgWidthScreen) noexcept;
    void endWipeDrag() noexcept { draggingWipe_ = false; }

    bool updateHoveredTile(Vec2 imgPt) noexcept;

private:
    struct BannerItem {
        D2D1_RECT_F rect{};
        ReviewBannerAction action{};
        std::wstring label;
        D2D1_COLOR_F bg{};
        D2D1_COLOR_F bgHover{};
        D2D1_COLOR_F fg{};
        bool active = false;
        bool pill = false;
    };

    D2DContext& d2d_;
    std::optional<ReviewSessionConfig> session_;
    std::vector<TileFlag> tileFlags_;
    std::wstring summaryComment_;
    bool perSheetMode_ = false;
    std::vector<int> openSheetIndices_;
    std::vector<std::wstring> openSheetNotes_;
    std::vector<ReviewSheetResult> completedSheets_;

    bool tileFlagMode_ = false;
    std::optional<int> hoveredTile_;
    std::optional<int> lastTouchedTile_;

    bool splitWipeActive_ = false;
    float splitWipeRatio_ = 0.5f;
    bool draggingWipe_ = false;

    std::vector<BannerItem> bannerItems_;
    int hoverBannerIdx_ = -1;
};

} // namespace fastsnip
