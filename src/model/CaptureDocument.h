#pragma once

#include "capture/CapturedFrame.h"
#include "model/FrameDocument.h"
#include "model/ImageMetadata.h"

#include <cstddef>
#include <vector>

namespace fastsnip {

class CaptureDocument {
public:
    CaptureDocument() = default;

    void loadFrames(std::vector<FrameBuffer> frames, int playbackFps = 30);
    void clear();

    bool empty() const noexcept { return frames_.empty(); }
    size_t frameCount() const noexcept { return frames_.size(); }
    size_t activeIndex() const noexcept { return activeIndex_; }
    int playbackFps() const noexcept { return playbackFps_; }
    void setPlaybackFps(int fps) noexcept;
    const ImageMetadata& metadata() const noexcept { return metadata_; }
    ImageMetadata& mutableMetadata() noexcept { return metadata_; }
    void setMetadata(ImageMetadata meta) { metadata_ = std::move(meta); }
    bool isExternalViewerFile() const noexcept { return metadata_.isExternalViewerFile; }

    bool setActiveIndex(size_t idx) noexcept;
    FrameDocument& activeFrame();
    const FrameDocument& activeFrame() const;
    FrameDocument& frameAt(size_t idx);
    const FrameDocument& frameAt(size_t idx) const;

    // Undo / Redo across single-frame and multi-frame edits
    void pushUndoSingleFrame(size_t idx);
    void pushUndoAllFrames();
    bool canUndo() const noexcept { return !undoStack_.empty(); }
    bool canRedo() const noexcept { return !redoStack_.empty(); }
    bool undo();
    bool redo();

    // Multi-frame synchronized operations
    bool cropActiveOrAll(const PixelRect& rect, bool applyToAll);
    void setTearBorderActiveOrAll(const TearBorderConfig& cfg, bool applyToAll);
    bool applySplitTearActiveOrAll(const SplitTearCut& cut, bool applyToAll);
    bool rotateActiveOrAll(int deltaQuarterTurns, bool applyToAll);
    bool flipActiveOrAll(bool horizontal, bool applyToAll);
    bool resizeActiveOrAll(int newW, int newH, bool lockAspect, bool applyToAll);
    bool resetTransformActiveOrAll(bool applyToAll);
    void copyAnnotationsFromActiveToAll();
    bool deleteFrame(size_t idx);
    // Permanently removes a completed review sheet without recording an undo snapshot that
    // could resurrect it, while cleanly remapping single-frame undo/redo entries for remaining sheets.
    bool removeFrameForReview(size_t idx);

private:
    struct UndoEntry {
        bool isFullDocument = false;
        size_t frameIndex = 0;
        FrameState singleState;
        std::vector<FrameState> allStates;
        size_t activeIndex = 0;
    };

    UndoEntry captureEntry(bool fullDoc, size_t idx) const;
    void applyEntry(const UndoEntry& entry);
    void trimHistory();

    static constexpr size_t kMaxHistory = 36;

    std::vector<FrameDocument> frames_;
    size_t activeIndex_ = 0;
    int playbackFps_ = 30;
    ImageMetadata metadata_{};
    std::vector<UndoEntry> undoStack_;
    std::vector<UndoEntry> redoStack_;
};

} // namespace fastsnip
