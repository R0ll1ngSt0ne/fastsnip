#pragma once

#include "model/ToolbarConfig.h"
#include "render/D2DContext.h"
#include "ui/EditorTheme.h"

#include <d2d1.h>
#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

enum class ToolbarMenuActionKind {
    HideSlot,
    ToggleSlot,
    ShowAllEditingIcons,
    RestoreDefaults,
    OpenCustomizeSettings,
};

struct ToolbarMenuAction {
    ToolbarMenuActionKind kind = ToolbarMenuActionKind::OpenCustomizeSettings;
    ToolbarSlot slot = ToolbarSlot::None;
};

// Light/Dark/System-themed Direct2D right-click context menu for Row 1 toolbar management:
// hide the clicked button, toggle editing/viewer icons inline, show all / reset defaults,
// or jump directly to Settings -> Toolbar Icons.
class ToolbarContextMenu {
public:
    explicit ToolbarContextMenu(D2DContext& d2d);

    void openAt(float x, float y, float windowW, float windowH, ToolbarSlot clickedSlot, const ToolbarConfig& cfg);
    void dismiss() noexcept;
    bool isOpen() const noexcept { return open_; }

    void render(ID2D1RenderTarget* rt) const;
    bool onMouseMove(float x, float y);
    void onMouseLeave();
    std::optional<ToolbarMenuAction> onMouseDown(float x, float y, bool& consumed);

    // Inspection helpers for unit tests
    D2D1_RECT_F popupRect() const noexcept { return popupRect_; }
    bool hasAction(ToolbarMenuActionKind kind, ToolbarSlot slot = ToolbarSlot::None) const noexcept;
    std::optional<D2D1_RECT_F> rectForAction(ToolbarMenuActionKind kind, ToolbarSlot slot = ToolbarSlot::None) const noexcept;
    bool allItemsFitSingleLine() const;

private:
    struct Item {
        bool isSeparator = false;
        std::wstring label;
        ToolbarMenuAction action{};
        std::optional<IconId> icon;
        bool checked = false;
        D2D1_RECT_F rect{};
        D2D1_RECT_F iconRect{};
        D2D1_RECT_F labelRect{};
    };

    float measureTextWidth(const std::wstring& text, IDWriteTextFormat* fmt) const;
    static bool ptInRect(float x, float y, D2D1_RECT_F r) noexcept {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    D2DContext& d2d_;
    bool open_ = false;
    D2D1_RECT_F popupRect_{};
    std::vector<Item> items_;
    int hoveredIndex_ = -1;
};

} // namespace fastsnip
