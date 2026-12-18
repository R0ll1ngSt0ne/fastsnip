#pragma once

#include "render/D2DContext.h"
#include "ui/EditorTheme.h"

#include <d2d1.h>
#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

enum class MenuActionKind {
    // File
    NewCapture,
    OpenFile,
    Save,
    SaveAs,
    ExportAllPng,
    ExportGif,
    Print,
    ImageInfo,
    OpenSettings,
    CloseWindow,
    // Edit
    Undo,
    Redo,
    Copy,
    CopyContactSheet,
    PasteImage,
    SelectAll,
    ClearSelection,
    BringLayerForward,
    SendLayerBackward,
    DeleteSelected,
    // Image
    FreeTransform,
    ResizeImage,
    RotateCW,
    RotateCCW,
    Rotate180,
    FlipHorizontal,
    FlipVertical,
    ResetTransforms,
    SelectCropTool,
    SelectTearTool,
    SelectCloneStampTool,
    // View
    ZoomIn,
    ZoomOut,
    Zoom100,
    ZoomFit,
    TogglePixelGrid,
    ToggleRecents,
    ToggleLayers,
    ToggleViewerMode,
    ToggleFullscreen,
    PrevGalleryImage,
    NextGalleryImage,
    // Help
    KeyboardShortcuts,
    CheckUpdates,
    AboutFastSnip,
};

struct MenuBarState {
    bool hasDocument = false;
    bool isMultiFrame = false;
    bool canUndo = false;
    bool canRedo = false;
    bool hasRegionSelection = false;
    bool hasAnnotationSelected = false;
    bool hasImageTransform = false;
    bool canPasteImage = false;
    bool showPixelGrid = true;
    bool recentsOpen = true;
    bool layersOpen = false;
    bool viewerMode = false;
    bool isFullscreen = false;
    bool hasGallery = false;
    std::wstring galleryPosition; // e.g. L"3 / 18"
};

// Slim custom-themed Direct2D top menu bar (File | Edit | Image | View | Help)
// with matching Light/Dark/System dropdown popups and inline folder-gallery pager.
class EditorMenuBar {
public:
    static constexpr float kHeight = 26.0f;

    explicit EditorMenuBar(D2DContext& d2d);

    void layout(float windowWidth, const MenuBarState& state);
    void renderBar(ID2D1RenderTarget* rt, const MenuBarState& state) const;
    void renderOpenDropdown(ID2D1RenderTarget* rt) const;

    bool isDropdownOpen() const noexcept { return openMenuIndex_ >= 0; }
    void dismiss() noexcept;

    bool onMouseMove(float x, float y);
    void onMouseLeave();

    // Returns an action when a dropdown item or inline gallery pager button is clicked.
    // Sets `consumed = true` whenever the menu bar or open dropdown swallowed the click.
    std::optional<MenuActionKind> onMouseDown(float x, float y, bool& consumed);

    // Inspection helpers for unit tests
    size_t topMenuCount() const noexcept { return topMenus_.size(); }
    int openMenuIndex() const noexcept { return openMenuIndex_; }
    D2D1_RECT_F topMenuRect(size_t idx) const noexcept;
    D2D1_RECT_F dropdownRect() const noexcept { return dropdownRect_; }
    bool hasDropdownAction(MenuActionKind kind) const noexcept;
    bool allOpenMenuItemsFitSingleLine() const;
    bool allOpenMenuItemsHaveIcons() const noexcept;

private:
    struct MenuItem {
        bool isSeparator = false;
        std::wstring label;
        std::wstring shortcut;
        MenuActionKind action = MenuActionKind::NewCapture;
        std::optional<IconId> icon;
        bool enabled = true;
        bool checked = false;
        D2D1_RECT_F rect{};
        D2D1_RECT_F iconRect{};
        D2D1_RECT_F labelRect{};
        D2D1_RECT_F shortcutRect{};
    };

    struct TopMenu {
        std::wstring label;
        D2D1_RECT_F rect{};
        std::vector<MenuItem> items;
    };

    void layoutDropdownFor(int menuIdx);
    float measureTextWidth(const std::wstring& text, IDWriteTextFormat* fmt) const;
    static bool ptInRect(float x, float y, D2D1_RECT_F r) noexcept {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    D2DContext& d2d_;
    float width_ = 0.0f;
    std::vector<TopMenu> topMenus_;
    int hoveredTopIndex_ = -1;
    int openMenuIndex_ = -1;
    int hoveredItemIndex_ = -1;
    D2D1_RECT_F dropdownRect_{};

    // Right-aligned subtle folder gallery prev/next controls when browsing a folder
    bool hasGalleryPager_ = false;
    D2D1_RECT_F prevGalleryRect_{};
    D2D1_RECT_F nextGalleryRect_{};
    D2D1_RECT_F galleryLabelRect_{};
    int hoveredPagerBtn_ = 0; // 0 = none, -1 = prev, +1 = next
};

} // namespace fastsnip
