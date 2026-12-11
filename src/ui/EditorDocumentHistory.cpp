#include "ui/EditorDocumentHistory.h"

#include <cwchar>
#include <utility>

namespace fastsnip {

std::vector<EditorDocumentSnapshot> EditorDocumentHistory::pushPrevious(EditorDocumentSnapshot outgoing) {
    std::vector<EditorDocumentSnapshot> evicted;

    // Preserve any paused review session sitting in redoStack_ rather than dropping it silently!
    std::vector<EditorDocumentSnapshot> rescuedReviews;
    for (auto& snap : redoStack_) {
        if (snap.hasReview()) {
            rescuedReviews.push_back(std::move(snap));
        } else if (!snap.doc.empty()) {
            evicted.push_back(std::move(snap));
        }
    }
    redoStack_.clear();

    for (auto& rev : rescuedReviews) {
        undoStack_.push_back(std::move(rev));
    }
    if (!outgoing.doc.empty()) {
        undoStack_.push_back(std::move(outgoing));
    }

    auto trimmed = trimToMaxDepth();
    for (auto& t : trimmed) {
        evicted.push_back(std::move(t));
    }
    return evicted;
}

std::vector<EditorDocumentSnapshot> EditorDocumentHistory::trimToMaxDepth() {
    std::vector<EditorDocumentSnapshot> evicted;
    while (undoStack_.size() > kMaxDepth) {
        // Evict the oldest non-review snapshot; NEVER silently drop a paused review session.
        size_t victim = undoStack_.size();
        for (size_t i = 0; i < undoStack_.size(); ++i) {
            if (!undoStack_[i].hasReview()) {
                victim = i;
                break;
            }
        }
        if (victim == undoStack_.size()) break;
        evicted.push_back(std::move(undoStack_[victim]));
        undoStack_.erase(undoStack_.begin() + static_cast<ptrdiff_t>(victim));
    }
    return evicted;
}

std::optional<EditorDocumentSnapshot> EditorDocumentHistory::undoSwap(EditorDocumentSnapshot current) {
    if (undoStack_.empty()) return std::nullopt;
    EditorDocumentSnapshot restored = std::move(undoStack_.back());
    undoStack_.pop_back();
    if (!current.doc.empty()) {
        redoStack_.push_back(std::move(current));
    }
    return restored;
}

std::optional<EditorDocumentSnapshot> EditorDocumentHistory::redoSwap(EditorDocumentSnapshot current) {
    if (redoStack_.empty()) return std::nullopt;
    EditorDocumentSnapshot restored = std::move(redoStack_.back());
    redoStack_.pop_back();
    if (!current.doc.empty()) {
        undoStack_.push_back(std::move(current));
    }
    return restored;
}

const ReviewSessionSnapshot* EditorDocumentHistory::suspendedReview() const noexcept {
    for (auto it = undoStack_.rbegin(); it != undoStack_.rend(); ++it) {
        if (it->review.has_value()) return &(*it->review);
    }
    for (auto it = redoStack_.rbegin(); it != redoStack_.rend(); ++it) {
        if (it->review.has_value()) return &(*it->review);
    }
    return nullptr;
}

std::optional<EditorDocumentSnapshot> EditorDocumentHistory::resumeSuspendedReview(EditorDocumentSnapshot current) {
    auto extractFrom = [](std::vector<EditorDocumentSnapshot>& stack) -> std::optional<EditorDocumentSnapshot> {
        for (size_t i = stack.size(); i-- > 0;) {
            if (stack[i].hasReview()) {
                EditorDocumentSnapshot found = std::move(stack[i]);
                stack.erase(stack.begin() + static_cast<ptrdiff_t>(i));
                return found;
            }
        }
        return std::nullopt;
    };

    auto restored = extractFrom(undoStack_);
    if (!restored) restored = extractFrom(redoStack_);
    if (!restored) return std::nullopt;

    if (!current.doc.empty()) {
        redoStack_.push_back(std::move(current));
    }
    return restored;
}

std::optional<EditorDocumentSnapshot> EditorDocumentHistory::takeSuspendedReview() {
    auto extractFrom = [](std::vector<EditorDocumentSnapshot>& stack) -> std::optional<EditorDocumentSnapshot> {
        for (size_t i = stack.size(); i-- > 0;) {
            if (stack[i].hasReview()) {
                EditorDocumentSnapshot found = std::move(stack[i]);
                stack.erase(stack.begin() + static_cast<ptrdiff_t>(i));
                return found;
            }
        }
        return std::nullopt;
    };
    if (auto found = extractFrom(undoStack_)) return found;
    return extractFrom(redoStack_);
}

void EditorDocumentHistory::clearBackedFileIfMatches(const std::wstring& deletedPath) {
    if (deletedPath.empty()) return;
    auto scrub = [&](std::vector<EditorDocumentSnapshot>& stack) {
        for (auto& snap : stack) {
            if (!snap.backedFilePath.empty() && _wcsicmp(snap.backedFilePath.c_str(), deletedPath.c_str()) == 0) {
                snap.backedFilePath.clear();
            }
        }
    };
    scrub(undoStack_);
    scrub(redoStack_);
}

std::vector<EditorDocumentSnapshot> EditorDocumentHistory::drainAll() {
    std::vector<EditorDocumentSnapshot> all;
    all.reserve(undoStack_.size() + redoStack_.size());
    for (auto& s : undoStack_) all.push_back(std::move(s));
    for (auto& s : redoStack_) all.push_back(std::move(s));
    undoStack_.clear();
    redoStack_.clear();
    return all;
}

} // namespace fastsnip
