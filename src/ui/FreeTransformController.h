#pragma once

#include "model/Annotation.h"
#include "model/AnnotationTransform.h"
#include "model/FrameDocument.h"
#include "model/Geometry.h"

#include <array>
#include <cstdint>
#include <d2d1.h>
#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

enum class TransformHandle {
    None = 0,
    Move,
    ScaleTL,
    ScaleT,
    ScaleTR,
    ScaleR,
    ScaleBR,
    ScaleB,
    ScaleBL,
    ScaleL,
    Rotate,
};

enum class TransformField {
    None = 0,
    Angle,
    PosX,
    PosY,
    Width,
    Height,
};

struct TransformFieldBox {
    TransformField field = TransformField::None;
    D2D1_RECT_F rect{};
    std::wstring prefix; // e.g. L"∠", L"X", L"Y", L"W", L"H"
    std::wstring suffix; // e.g. L"°", L"px"
    std::wstring displayValue;
};

struct TransformViewport {
    float zoom = 1.0f;
    float panX = 0.0f;
    float panY = 0.0f;
    D2D1_RECT_F viewportRect{};

    Vec2 canvasToScreen(Vec2 p) const noexcept {
        return {panX + p.x * zoom, panY + p.y * zoom};
    }
    Vec2 screenToCanvas(Vec2 s) const noexcept {
        const float z = (zoom > 1e-4f) ? zoom : 1.0f;
        return {(s.x - panX) / z, (s.y - panY) / z};
    }
};

// Pure OOP state machine & math engine for interactive Visual Free Transform
// (arbitrary rotation, translation, 8-handle scaling + on-canvas editable numeric value boxes).
class FreeTransformController {
public:
    bool isActive() const noexcept { return active_; }
    bool isDraggingRegionPick() const noexcept { return pickingRegion_; }
    bool isDraggingHandle() const noexcept { return activeHandle_ != TransformHandle::None; }
    bool isEditingField() const noexcept { return editingField_ != TransformField::None; }

    // Start transforming a chosen canvas rectangle (lifted from effective image).
    // Automatically includes fully-contained annotations as live transforming companions
    // and records any partially-overlapping annotations for live visual warning.
    bool beginFromRegion(const FrameDocument& doc, const PixelRect& region, bool cutSource = true, bool wholeImageMode = false);

    // Start transforming the entire display canvas + all visible annotations as live vectors.
    bool beginFromWholeImage(const FrameDocument& doc, bool cutSource = true);

    // Lift an existing committed TransformedRegion annotation back into live handles (zero blur!).
    bool beginFromExistingAnnotation(const FrameDocument& doc, uint64_t annId);

    // Region-pick drag when user activates Transform tool with no selection yet.
    void beginRegionPick(Vec2 canvasPt);
    void updateRegionPick(Vec2 canvasPt, int canvasW, int canvasH);
    bool finishRegionPick(const FrameDocument& doc);
    PixelRect pendingPickRect() const noexcept;

    // Commit live draft onto FrameDocument (returns committed annotation ID) or cancel.
    std::optional<uint64_t> commit(FrameDocument& doc);
    void cancel();

    // Quick programmatic & toolbar adjustments
    void setCutSource(bool cut) noexcept;
    bool isCutSource() const noexcept { return draft_.eraseSourceCutout; }
    void setLockAspect(bool lock) noexcept { lockAspect_ = lock; }
    bool isLockAspect() const noexcept { return lockAspect_; }
    void setAngleDeg(float deg) noexcept;
    void nudgeAngleDeg(float deltaDeg) noexcept;
    void setCenter(Vec2 c) noexcept;
    void setSize(float w, float h, bool respectAspect = false) noexcept;
    void resetTransformValues() noexcept;

    // Geometry queries (canvas coordinates)
    std::array<Vec2, 4> cornersCanvas() const noexcept; // TL, TR, BR, BL
    std::array<Vec2, 8> scaleHandlesCanvas() const noexcept; // TL, T, TR, R, BR, B, BL, L
    Vec2 rotateKnobCanvas(float zoom) const noexcept;
    Vec2 topCenterCanvas() const noexcept;

    // Screen-space editable value boxes positioned cleanly right next to the handles,
    // plus the interactive W↔H Aspect Link icon button nestled directly between W and H.
    std::array<TransformFieldBox, 5> computeFieldBoxes(const TransformViewport& vp) const;
    D2D1_RECT_F computeAspectLinkRect(const TransformViewport& vp) const;

    // Hit testing (screen coordinates for pixel-crisp handle & numeric-box targeting)
    bool hitTestAspectLink(Vec2 screenPt, const TransformViewport& vp) const;
    TransformField hitTestFieldBox(Vec2 screenPt, const TransformViewport& vp) const;
    TransformHandle hitTestHandle(Vec2 screenPt, const TransformViewport& vp) const;

    // Pointer interaction
    bool onMouseDown(Vec2 screenPt, const TransformViewport& vp, bool shiftHeld);
    bool onMouseMove(Vec2 screenPt, const TransformViewport& vp, bool shiftHeld, bool altHeld);
    bool onMouseUp();

    // Hover state for live cursor & visual highlight
    bool updateHover(Vec2 screenPt, const TransformViewport& vp);
    TransformHandle hoveredHandle() const noexcept { return hoveredHandle_; }
    TransformField hoveredField() const noexcept { return hoveredField_; }
    bool hoveredAspectLink() const noexcept { return hoveredAspectLink_; }

    // Inline numeric box editing (exact numerical entry + Tab/Up/Down/Enter/Esc)
    void focusField(TransformField field);
    TransformField editingField() const noexcept { return editingField_; }
    const std::wstring& editBuffer() const noexcept { return editBuffer_; }
    bool editSelectAll() const noexcept { return editSelectAll_; }
    bool onChar(wchar_t ch);
    // Returns true if key was consumed; sets `outRequestCommitAll` if Enter was pressed with no field focused,
    // or `outRequestCancelAll` if Esc was pressed with no field focused.
    bool onKeyDown(
        WPARAM vk,
        bool shiftHeld,
        bool ctrlHeld,
        bool& outRequestCommitAll,
        bool& outRequestCancelAll);
    bool applyFieldEdit();
    void cancelFieldEdit() noexcept;

    // Accessors for CanvasRenderer & TransformOverlayRenderer
    const Annotation* draftAnnotation() const noexcept { return active_ ? &draft_ : nullptr; }
    std::optional<uint64_t> editingExistingId() const noexcept { return editingExistingId_; }
    TransformHandle activeHandle() const noexcept { return activeHandle_; }
    bool isWholeImageMode() const noexcept { return wholeImageMode_; }
    const std::vector<Annotation>& liveCompanionAnnotations() const noexcept { return liveCompanions_; }
    const std::vector<uint64_t>& partialOverlapIds() const noexcept { return partialOverlapIds_; }
    size_t includedAnnotationCount() const noexcept { return origCompanions_.size(); }
    size_t partialOverlapCount() const noexcept { return partialOverlapIds_.size(); }

    float angleDeg() const noexcept { return draft_.transformAngleDeg; }
    Vec2 center() const noexcept { return draft_.transformCenter; }
    float width() const noexcept { return draft_.transformWidth; }
    float height() const noexcept { return draft_.transformHeight; }

    static float normalizeAngleDeg(float deg) noexcept;
    static std::wstring formatNumber(float value, int maxDecimals = 1);

private:
    float currentFieldValue(TransformField f) const noexcept;
    void setFieldValue(TransformField f, float val) noexcept;
    FreeTransformMapping currentMapping() const noexcept;
    void syncLiveCompanions();
    Vec2 localToCanvas(Vec2 local) const noexcept;
    Vec2 canvasToLocal(Vec2 canvasPt) const noexcept;

    bool active_ = false;
    bool wholeImageMode_ = false;
    Annotation draft_{};
    std::optional<uint64_t> editingExistingId_;
    std::vector<Annotation> origCompanions_;
    std::vector<Annotation> liveCompanions_;
    std::vector<uint64_t> partialOverlapIds_;

    // Original starting geometry for Reset 0° / 100%
    Vec2 origCenter_{};
    float origWidth_ = 1.0f;
    float origHeight_ = 1.0f;
    bool lockAspect_ = false;

    // Region pick state (when entering Transform without an active selection)
    bool pickingRegion_ = false;
    Vec2 pickStart_{};
    Vec2 pickEnd_{};

    // Active drag snapshot
    TransformHandle activeHandle_ = TransformHandle::None;
    TransformHandle hoveredHandle_ = TransformHandle::None;
    TransformField hoveredField_ = TransformField::None;
    bool hoveredAspectLink_ = false;
    Vec2 dragStartCanvas_{};
    Vec2 dragStartCenter_{};
    float dragStartWidth_ = 1.0f;
    float dragStartHeight_ = 1.0f;
    float dragStartAngleDeg_ = 0.0f;
    float dragStartPointerAngleRad_ = 0.0f;

    // Active inline numeric box editing state
    TransformField editingField_ = TransformField::None;
    std::wstring editBuffer_;
    bool editSelectAll_ = false;
};

} // namespace fastsnip
