#pragma once

#include "model/FrameDocument.h"
#include "render/D2DContext.h"
#include "ui/EditorTheme.h"

#include <cstdint>
#include <d2d1.h>
#include <optional>
#include <string>

namespace fastsnip {

enum class LayerPanelActionKind {
    None = 0,
    SelectLayer,
    EditTransformLayer,
    ToggleVisibility,
    DeleteLayer,
    MoveUp,
    MoveDown,
    DuplicateLayer,
    ReorderLayer,
    ClosePanel,
};

struct LayerPanelAction {
    LayerPanelActionKind kind = LayerPanelActionKind::None;
    uint64_t layerId = 0;
    size_t targetDocIndex = 0; // Used by ReorderLayer (0 = bottom, size-1 = top)
};

// Collapsible Light/Dark-themed right-side dock panel showing all editable annotation &
// transformed-region layers in visual top-to-bottom stacking order, with live drag-and-drop
// reordering, visibility toggles, duplicate/delete actions, and a pinned Background Image base row.
class LayersPanel {
public:
    static constexpr float kWidth = 236.0f;

    explicit LayersPanel(D2DContext& d2d);

    void render(
        ID2D1RenderTarget* rt,
        D2D1_RECT_F bounds,
        const FrameDocument* doc,
        std::optional<uint64_t> selectedLayerId);
    void renderTooltip(ID2D1RenderTarget* rt, D2D1_RECT_F bounds, float windowWidth) const;

    bool isDraggingReorder() const noexcept { return draggingReorder_; }

    // Pointer handling in EditorWindow client coordinates.
    bool onMouseDown(
        float x,
        float y,
        D2D1_RECT_F bounds,
        const FrameDocument* doc,
        std::optional<uint64_t> selectedLayerId,
        LayerPanelAction& outImmediateAction);
    bool onDoubleClick(
        float x,
        float y,
        D2D1_RECT_F bounds,
        const FrameDocument* doc,
        LayerPanelAction& outAction);
    bool onMouseMove(float x, float y, D2D1_RECT_F bounds, const FrameDocument* doc);
    std::optional<LayerPanelAction> onMouseUp(float x, float y, D2D1_RECT_F bounds, const FrameDocument* doc);
    void onMouseLeave();
    bool onMouseWheel(int delta, float x, float y, D2D1_RECT_F bounds, const FrameDocument* doc);

    // Human-readable label & matching IconId for any annotation layer (used by UI & tests).
    static std::wstring layerTitle(const Annotation& ann);
    static std::wstring layerSubtitle(const Annotation& ann);
    static IconId layerIcon(AnnotationKind kind) noexcept;

private:
    static constexpr float kHeaderH = 34.0f;
    static constexpr float kActionBarH = 34.0f;
    static constexpr float kRowH = 44.0f;
    static constexpr float kRowGap = 4.0f;
    static constexpr float kBaseFooterH = 50.0f;
    static constexpr float kPadX = 8.0f;

    enum class HeaderBtn : int {
        None = -1,
        MoveUp = 0,
        MoveDown = 1,
        Duplicate = 2,
        Delete = 3,
        Close = 4,
    };

    static D2D1_RECT_F closeButtonRect(D2D1_RECT_F bounds) noexcept;
    static D2D1_RECT_F actionButtonRect(D2D1_RECT_F bounds, int index) noexcept;
    static D2D1_RECT_F listViewportRect(D2D1_RECT_F bounds) noexcept;
    static D2D1_RECT_F baseFooterRect(D2D1_RECT_F bounds) noexcept;
    D2D1_RECT_F rowRectForVisualIndex(size_t visIdx, D2D1_RECT_F bounds) const noexcept;
    static D2D1_RECT_F eyeButtonRect(D2D1_RECT_F row) noexcept;
    static D2D1_RECT_F rowDeleteButtonRect(D2D1_RECT_F row) noexcept;
    static bool containsPt(D2D1_RECT_F r, float x, float y) noexcept;
    static size_t docIndexFromVisual(size_t visIdx, size_t count) noexcept;
    void clampScroll(D2D1_RECT_F bounds, size_t count) noexcept;

    D2DContext& d2d_;
    float scrollY_ = 0.0f;
    int hoverVisualIdx_ = -1;
    int hoverEyeVisualIdx_ = -1;
    int hoverDeleteVisualIdx_ = -1;
    HeaderBtn hoverHeaderBtn_ = HeaderBtn::None;

    // Drag-to-reorder state
    bool dragCandidate_ = false;
    bool draggingReorder_ = false;
    uint64_t dragLayerId_ = 0;
    float dragStartY_ = 0.0f;
    float dragCurrY_ = 0.0f;
    int dropInsertVisualIdx_ = -1; // [0..count] visual gap where dragged row will land
};

} // namespace fastsnip
