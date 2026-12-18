#pragma once

#include "model/CaptureDocument.h"
#include "review/ReviewSession.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

// Serializable in-memory state of an active Visual Review session so it can be paused
// cleanly when the user takes a quick PrintScreen snip or switches documents, without
// firing ReviewVerdict::Cancel or losing any annotations, tile flags, or summary notes.
struct ReviewSessionSnapshot {
    ReviewSessionConfig session;
    std::vector<TileFlag> tileFlags;
    std::wstring summaryComment;
    bool tileFlagMode = false;
    bool splitWipeActive = false;
    float splitWipeRatio = 0.5f;
    bool perSheetMode = false;
    std::vector<int> openSheetIndices;
    std::vector<std::wstring> openSheetNotes;
    std::vector<ReviewSheetResult> completedSheets;
};

struct EditorDocumentSnapshot {
    CaptureDocument doc;
    std::wstring backedFilePath;
    uint64_t initialRevisionSig = 0;
    uint64_t lastManualSaveSig = 0;
    bool showRecentsPanel = true;
    bool viewerMode = false;
    std::optional<ReviewSessionSnapshot> review;

    bool hasReview() const noexcept { return review.has_value(); }
    bool hasUnsavedNonReviewEdits(uint64_t currentSig) const noexcept {
        return !review.has_value() && !doc.empty() &&
               currentSig != initialRevisionSig && currentSig != lastManualSaveSig;
    }
};

// Bounded reversible history of swapped-out editor documents (enabling Ctrl+Z / Ctrl+Y across
// accidental document swaps, while guaranteeing any paused Visual Review session is never evicted).
class EditorDocumentHistory {
public:
    static constexpr size_t kMaxDepth = 8;

    // Pushes outgoing document before loading a new one. Returns any evicted non-review snapshot
    // (if depth exceeded kMaxDepth) so the caller can flush pending edits to AutoSaveQueue.
    std::vector<EditorDocumentSnapshot> pushPrevious(EditorDocumentSnapshot outgoing);

    bool canUndoSwap() const noexcept { return !undoStack_.empty(); }
    bool canRedoSwap() const noexcept { return !redoStack_.empty(); }

    // Swaps back to previous document (Ctrl+Z when current doc has no in-document undo left).
    std::optional<EditorDocumentSnapshot> undoSwap(EditorDocumentSnapshot current);
    // Swaps forward to next document (Ctrl+Y when current doc has no in-document redo left).
    std::optional<EditorDocumentSnapshot> redoSwap(EditorDocumentSnapshot current);

    // Suspended review helpers
    bool hasSuspendedReview() const noexcept { return suspendedReview() != nullptr; }
    const ReviewSessionSnapshot* suspendedReview() const noexcept;
    std::optional<EditorDocumentSnapshot> resumeSuspendedReview(EditorDocumentSnapshot current);
    std::optional<EditorDocumentSnapshot> takeSuspendedReview();

    void clearBackedFileIfMatches(const std::wstring& deletedPath);
    std::vector<EditorDocumentSnapshot> drainAll();

private:
    std::vector<EditorDocumentSnapshot> trimToMaxDepth();

    std::vector<EditorDocumentSnapshot> undoStack_;
    std::vector<EditorDocumentSnapshot> redoStack_;
};

} // namespace fastsnip
