#include "model/CaptureDocument.h"

#include <algorithm>
#include <stdexcept>

namespace fastsnip {

void CaptureDocument::loadFrames(std::vector<FrameBuffer> frames, int playbackFps) {
    frames_.clear();
    undoStack_.clear();
    redoStack_.clear();
    metadata_ = {};
    frames_.reserve(frames.size());
    for (auto& f : frames) {
        if (f.isValid()) {
            frames_.emplace_back(std::move(f));
        }
    }
    activeIndex_ = 0;
    setPlaybackFps(playbackFps);
}

void CaptureDocument::clear() {
    frames_.clear();
    undoStack_.clear();
    redoStack_.clear();
    metadata_ = {};
    activeIndex_ = 0;
}

void CaptureDocument::setPlaybackFps(int fps) noexcept {
    playbackFps_ = std::clamp(fps, 1, 120);
}

bool CaptureDocument::setActiveIndex(size_t idx) noexcept {
    if (idx >= frames_.size()) return false;
    activeIndex_ = idx;
    return true;
}

FrameDocument& CaptureDocument::activeFrame() {
    if (frames_.empty()) throw std::out_of_range("CaptureDocument has no frames");
    return frames_[activeIndex_];
}

const FrameDocument& CaptureDocument::activeFrame() const {
    if (frames_.empty()) throw std::out_of_range("CaptureDocument has no frames");
    return frames_[activeIndex_];
}

FrameDocument& CaptureDocument::frameAt(size_t idx) {
    return frames_.at(idx);
}

const FrameDocument& CaptureDocument::frameAt(size_t idx) const {
    return frames_.at(idx);
}

CaptureDocument::UndoEntry CaptureDocument::captureEntry(bool fullDoc, size_t idx) const {
    UndoEntry e;
    e.isFullDocument = fullDoc;
    e.activeIndex = activeIndex_;
    if (fullDoc) {
        e.allStates.reserve(frames_.size());
        for (const auto& f : frames_) {
            e.allStates.push_back(f.captureState());
        }
    } else if (idx < frames_.size()) {
        e.frameIndex = idx;
        e.singleState = frames_[idx].captureState();
    }
    return e;
}

void CaptureDocument::applyEntry(const UndoEntry& entry) {
    if (entry.isFullDocument) {
        frames_.clear();
        frames_.reserve(entry.allStates.size());
        for (const auto& st : entry.allStates) {
            FrameDocument doc;
            doc.restoreState(st);
            frames_.push_back(std::move(doc));
        }
        activeIndex_ = frames_.empty() ? 0 : std::min(entry.activeIndex, frames_.size() - 1);
    } else if (entry.frameIndex < frames_.size()) {
        frames_[entry.frameIndex].restoreState(entry.singleState);
        activeIndex_ = std::min(entry.activeIndex, frames_.size() - 1);
    }
}

void CaptureDocument::trimHistory() {
    if (undoStack_.size() > kMaxHistory) {
        undoStack_.erase(undoStack_.begin(), undoStack_.begin() + static_cast<ptrdiff_t>(undoStack_.size() - kMaxHistory));
    }
}

void CaptureDocument::pushUndoSingleFrame(size_t idx) {
    if (idx >= frames_.size()) return;
    undoStack_.push_back(captureEntry(false, idx));
    redoStack_.clear();
    trimHistory();
}

void CaptureDocument::pushUndoAllFrames() {
    if (frames_.empty()) return;
    undoStack_.push_back(captureEntry(true, 0));
    redoStack_.clear();
    trimHistory();
}

bool CaptureDocument::undo() {
    if (undoStack_.empty()) return false;
    UndoEntry prev = std::move(undoStack_.back());
    undoStack_.pop_back();
    redoStack_.push_back(captureEntry(prev.isFullDocument, prev.frameIndex));
    applyEntry(prev);
    return true;
}

bool CaptureDocument::redo() {
    if (redoStack_.empty()) return false;
    UndoEntry next = std::move(redoStack_.back());
    redoStack_.pop_back();
    undoStack_.push_back(captureEntry(next.isFullDocument, next.frameIndex));
    applyEntry(next);
    return true;
}

bool CaptureDocument::cropActiveOrAll(const PixelRect& rect, bool applyToAll) {
    if (frames_.empty()) return false;
    if (applyToAll && frames_.size() > 1) {
        pushUndoAllFrames();
        bool any = false;
        for (auto& f : frames_) {
            any = f.crop(rect) || any;
        }
        if (!any) undoStack_.pop_back();
        return any;
    }
    pushUndoSingleFrame(activeIndex_);
    if (!frames_[activeIndex_].crop(rect)) {
        undoStack_.pop_back();
        return false;
    }
    return true;
}

void CaptureDocument::setTearBorderActiveOrAll(const TearBorderConfig& cfg, bool applyToAll) {
    if (frames_.empty()) return;
    if (applyToAll && frames_.size() > 1) {
        pushUndoAllFrames();
        for (auto& f : frames_) {
            f.setTearBorder(cfg);
        }
    } else {
        pushUndoSingleFrame(activeIndex_);
        frames_[activeIndex_].setTearBorder(cfg);
    }
}

bool CaptureDocument::applySplitTearActiveOrAll(const SplitTearCut& cut, bool applyToAll) {
    if (frames_.empty()) return false;
    if (applyToAll && frames_.size() > 1) {
        pushUndoAllFrames();
        bool any = false;
        for (auto& f : frames_) {
            any = f.applySplitTear(cut) || any;
        }
        if (!any) undoStack_.pop_back();
        return any;
    }
    pushUndoSingleFrame(activeIndex_);
    if (!frames_[activeIndex_].applySplitTear(cut)) {
        undoStack_.pop_back();
        return false;
    }
    return true;
}

bool CaptureDocument::rotateActiveOrAll(int deltaQuarterTurns, bool applyToAll) {
    if (frames_.empty()) return false;
    auto applyOne = [&](FrameDocument& f) {
        ImageTransform t = f.transform();
        const int q = ((deltaQuarterTurns % 4) + 4) % 4;
        if (q == 1) t.composeRotateCW(f.image().width, f.image().height);
        else if (q == 2) t.composeRotate180(f.image().width, f.image().height);
        else if (q == 3) t.composeRotateCCW(f.image().width, f.image().height);
        return f.applyTransform(t);
    };
    if (applyToAll && frames_.size() > 1) {
        pushUndoAllFrames();
        bool any = false;
        for (auto& f : frames_) any = applyOne(f) || any;
        if (!any) undoStack_.pop_back();
        return any;
    }
    pushUndoSingleFrame(activeIndex_);
    if (!applyOne(frames_[activeIndex_])) {
        undoStack_.pop_back();
        return false;
    }
    return true;
}

bool CaptureDocument::flipActiveOrAll(bool horizontal, bool applyToAll) {
    if (frames_.empty()) return false;
    auto applyOne = [&](FrameDocument& f) {
        ImageTransform t = f.transform();
        if (horizontal) t.composeFlipH(f.image().width, f.image().height);
        else t.composeFlipV(f.image().width, f.image().height);
        return f.applyTransform(t);
    };
    if (applyToAll && frames_.size() > 1) {
        pushUndoAllFrames();
        bool any = false;
        for (auto& f : frames_) any = applyOne(f) || any;
        if (!any) undoStack_.pop_back();
        return any;
    }
    pushUndoSingleFrame(activeIndex_);
    if (!applyOne(frames_[activeIndex_])) {
        undoStack_.pop_back();
        return false;
    }
    return true;
}

bool CaptureDocument::resizeActiveOrAll(int newW, int newH, bool lockAspect, bool applyToAll) {
    if (frames_.empty() || newW <= 0 || newH <= 0) return false;
    auto applyOne = [&](FrameDocument& f) {
        ImageTransform t = f.transform();
        t.setResize(newW, newH, lockAspect, f.image().width, f.image().height);
        return f.applyTransform(t);
    };
    if (applyToAll && frames_.size() > 1) {
        pushUndoAllFrames();
        bool any = false;
        for (auto& f : frames_) any = applyOne(f) || any;
        if (!any) undoStack_.pop_back();
        return any;
    }
    pushUndoSingleFrame(activeIndex_);
    if (!applyOne(frames_[activeIndex_])) {
        undoStack_.pop_back();
        return false;
    }
    return true;
}

bool CaptureDocument::resetTransformActiveOrAll(bool applyToAll) {
    if (frames_.empty()) return false;
    if (applyToAll && frames_.size() > 1) {
        pushUndoAllFrames();
        bool any = false;
        for (auto& f : frames_) any = f.resetTransform() || any;
        if (!any) undoStack_.pop_back();
        return any;
    }
    pushUndoSingleFrame(activeIndex_);
    if (!frames_[activeIndex_].resetTransform()) {
        undoStack_.pop_back();
        return false;
    }
    return true;
}

void CaptureDocument::copyAnnotationsFromActiveToAll() {
    if (frames_.size() <= 1) return;
    pushUndoAllFrames();
    const auto srcAnns = frames_[activeIndex_].annotations();
    for (size_t i = 0; i < frames_.size(); ++i) {
        if (i == activeIndex_) continue;
        for (const auto& ann : srcAnns) {
            frames_[i].addAnnotation(ann);
        }
        frames_[i].expandCanvasToFitAnnotations();
    }
}

bool CaptureDocument::deleteFrame(size_t idx) {
    if (frames_.size() <= 1 || idx >= frames_.size()) return false;
    pushUndoAllFrames();
    frames_.erase(frames_.begin() + static_cast<ptrdiff_t>(idx));
    if (activeIndex_ >= frames_.size()) {
        activeIndex_ = frames_.size() - 1;
    }
    return true;
}

bool CaptureDocument::removeFrameForReview(size_t idx) {
    if (idx >= frames_.size()) return false;
    frames_.erase(frames_.begin() + static_cast<ptrdiff_t>(idx));
    if (frames_.empty()) {
        activeIndex_ = 0;
        undoStack_.clear();
        redoStack_.clear();
        return true;
    }
    if (activeIndex_ >= frames_.size()) {
        activeIndex_ = frames_.size() - 1;
    }
    auto remapStack = [&](std::vector<UndoEntry>& stack) {
        std::vector<UndoEntry> kept;
        kept.reserve(stack.size());
        for (auto& e : stack) {
            if (e.isFullDocument || e.frameIndex == idx) continue;
            if (e.frameIndex > idx) --e.frameIndex;
            if (e.activeIndex > idx) --e.activeIndex;
            else if (e.activeIndex == idx) e.activeIndex = e.frameIndex;
            if (e.activeIndex >= frames_.size()) e.activeIndex = frames_.size() - 1;
            kept.push_back(std::move(e));
        }
        stack = std::move(kept);
    };
    remapStack(undoStack_);
    remapStack(redoStack_);
    return true;
}

} // namespace fastsnip
