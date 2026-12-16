#include "ui/EditorMenuBar.h"

#include <algorithm>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
constexpr float kDropdownMinW = 244.0f;
constexpr float kDropdownItemH = 26.0f;
constexpr float kDropdownSepH = 9.0f;
constexpr float kDropdownPadY = 5.0f;
} // namespace

EditorMenuBar::EditorMenuBar(D2DContext& d2d) : d2d_(d2d) {}

void EditorMenuBar::dismiss() noexcept {
    openMenuIndex_ = -1;
    hoveredItemIndex_ = -1;
    dropdownRect_ = {};
}

D2D1_RECT_F EditorMenuBar::topMenuRect(size_t idx) const noexcept {
    return idx < topMenus_.size() ? topMenus_[idx].rect : D2D1::RectF(0, 0, 0, 0);
}

bool EditorMenuBar::hasDropdownAction(MenuActionKind kind) const noexcept {
    if (openMenuIndex_ < 0 || static_cast<size_t>(openMenuIndex_) >= topMenus_.size()) return false;
    for (const auto& it : topMenus_[static_cast<size_t>(openMenuIndex_)].items) {
        if (!it.isSeparator && it.action == kind) return true;
    }
    return false;
}

void EditorMenuBar::layout(float windowWidth, const MenuBarState& s) {
    width_ = windowWidth;
    topMenus_.clear();
    topMenus_.reserve(5);

    auto makeItem = [](const wchar_t* lbl, const wchar_t* sc, MenuActionKind act, bool en = true, bool chk = false) {
        MenuItem mi;
        mi.label = lbl;
        mi.shortcut = sc;
        mi.action = act;
        mi.enabled = en;
        mi.checked = chk;
        return mi;
    };
    auto makeSep = []() {
        MenuItem mi;
        mi.isSeparator = true;
        return mi;
    };

    // 1. File
    {
        TopMenu m;
        m.label = L"File";
        m.items = {
            makeItem(L"New Snip", L"PrintScreen", MenuActionKind::NewCapture, true),
            makeItem(L"Open Image / .fsnip...", L"Ctrl+O", MenuActionKind::OpenFile, true),
            makeSep(),
            makeItem(L"Save", L"Ctrl+S", MenuActionKind::Save, s.hasDocument),
            makeItem(L"Save As...", L"Ctrl+Shift+S", MenuActionKind::SaveAs, s.hasDocument),
            makeItem(L"Export All Frames (PNG)...", L"", MenuActionKind::ExportAllPng, s.hasDocument && s.isMultiFrame),
            makeItem(L"Export Animated GIF...", L"", MenuActionKind::ExportGif, s.hasDocument && s.isMultiFrame),
            makeSep(),
            makeItem(L"Print...", L"Ctrl+P", MenuActionKind::Print, s.hasDocument),
            makeItem(L"Image Info...", L"Alt+Enter", MenuActionKind::ImageInfo, s.hasDocument),
            makeSep(),
            makeItem(L"Settings...", L"Ctrl+,", MenuActionKind::OpenSettings, true),
            makeItem(L"Close Window", L"Esc", MenuActionKind::CloseWindow, true),
        };
        topMenus_.push_back(std::move(m));
    }

    // 2. Edit
    {
        TopMenu m;
        m.label = L"Edit";
        m.items = {
            makeItem(L"Undo", L"Ctrl+Z", MenuActionKind::Undo, s.canUndo),
            makeItem(L"Redo", L"Ctrl+Y", MenuActionKind::Redo, s.canRedo),
            makeSep(),
            makeItem(s.hasRegionSelection ? L"Copy Selection" : L"Copy Image", L"Ctrl+C", MenuActionKind::Copy, s.hasDocument),
            makeItem(L"Copy Contact Sheet", L"Ctrl+Shift+C", MenuActionKind::CopyContactSheet, s.hasDocument && s.isMultiFrame),
            makeItem(L"Paste Image", L"Ctrl+V", MenuActionKind::PasteImage, s.canPasteImage),
            makeSep(),
            makeItem(L"Select All", L"Ctrl+A", MenuActionKind::SelectAll, s.hasDocument),
            makeItem(L"Deselect", L"Ctrl+D", MenuActionKind::ClearSelection, s.hasRegionSelection || s.hasAnnotationSelected),
            makeItem(L"Delete Selected Annotation", L"Del", MenuActionKind::DeleteSelected, s.hasAnnotationSelected),
        };
        topMenus_.push_back(std::move(m));
    }

    // 3. Image
    {
        TopMenu m;
        m.label = L"Image";
        m.items = {
            makeItem(L"Resize Image...", L"Ctrl+Alt+I", MenuActionKind::ResizeImage, s.hasDocument),
            makeSep(),
            makeItem(L"Rotate 90° Clockwise", L"Ctrl+Right", MenuActionKind::RotateCW, s.hasDocument),
            makeItem(L"Rotate 90° Counter-Clockwise", L"Ctrl+Left", MenuActionKind::RotateCCW, s.hasDocument),
            makeItem(L"Rotate 180°", L"", MenuActionKind::Rotate180, s.hasDocument),
            makeSep(),
            makeItem(L"Flip Horizontal", L"Shift+H", MenuActionKind::FlipHorizontal, s.hasDocument),
            makeItem(L"Flip Vertical", L"Shift+V", MenuActionKind::FlipVertical, s.hasDocument),
            makeSep(),
            makeItem(L"Reset Image Transforms", L"", MenuActionKind::ResetTransforms, s.hasDocument && s.hasImageTransform),
            makeSep(),
            makeItem(L"Clone Stamp Tool", L"S", MenuActionKind::SelectCloneStampTool, s.hasDocument),
            makeItem(L"Crop Canvas", L"C", MenuActionKind::SelectCropTool, s.hasDocument),
            makeItem(L"Jagged Edge Tear", L"J", MenuActionKind::SelectTearTool, s.hasDocument),
        };
        topMenus_.push_back(std::move(m));
    }

    // 4. View
    {
        TopMenu m;
        m.label = L"View";
        m.items = {
            makeItem(L"Zoom In", L"+", MenuActionKind::ZoomIn, s.hasDocument),
            makeItem(L"Zoom Out", L"-", MenuActionKind::ZoomOut, s.hasDocument),
            makeItem(L"Actual Size (100%)", L"1", MenuActionKind::Zoom100, s.hasDocument),
            makeItem(L"Fit to Window", L"0", MenuActionKind::ZoomFit, s.hasDocument),
            makeSep(),
            makeItem(L"Pixel Grid (>=400%)", L"G", MenuActionKind::TogglePixelGrid, s.hasDocument, s.showPixelGrid),
            makeItem(L"Recent Captures Sidebar", L"Ctrl+R", MenuActionKind::ToggleRecents, true, s.recentsOpen),
            makeItem(L"Fullscreen", L"F11", MenuActionKind::ToggleFullscreen, true, s.isFullscreen),
            makeSep(),
            makeItem(L"Previous Image in Folder", L"Left", MenuActionKind::PrevGalleryImage, s.hasGallery),
            makeItem(L"Next Image in Folder", L"Right", MenuActionKind::NextGalleryImage, s.hasGallery),
        };
        topMenus_.push_back(std::move(m));
    }

    // 5. Help
    {
        TopMenu m;
        m.label = L"Help";
        m.items = {
            makeItem(L"Keyboard Shortcuts...", L"F1", MenuActionKind::KeyboardShortcuts, true),
            makeItem(L"Check for Updates", L"", MenuActionKind::CheckUpdates, true),
            makeSep(),
            makeItem(L"About FastSnip...", L"", MenuActionKind::AboutFastSnip, true),
        };
        topMenus_.push_back(std::move(m));
    }

    float x = 6.0f;
    const float widths[] = {40.0f, 40.0f, 52.0f, 44.0f, 44.0f};
    for (size_t i = 0; i < topMenus_.size(); ++i) {
        const float w = widths[i];
        topMenus_[i].rect = D2D1::RectF(x, 2.0f, x + w, kHeight - 2.0f);
        x += w + 2.0f;
    }

    hasGalleryPager_ = s.hasGallery && !s.galleryPosition.empty() && windowWidth >= 420.0f;
    if (hasGalleryPager_) {
        const float right = windowWidth - 10.0f;
        const float btnW = 24.0f;
        const float lblW = 72.0f;
        nextGalleryRect_ = D2D1::RectF(right - btnW, 3.0f, right, kHeight - 3.0f);
        galleryLabelRect_ = D2D1::RectF(nextGalleryRect_.left - lblW, 2.0f, nextGalleryRect_.left, kHeight - 2.0f);
        prevGalleryRect_ = D2D1::RectF(galleryLabelRect_.left - btnW, 3.0f, galleryLabelRect_.left, kHeight - 3.0f);
    } else {
        prevGalleryRect_ = nextGalleryRect_ = galleryLabelRect_ = {};
    }

    if (openMenuIndex_ >= static_cast<int>(topMenus_.size())) {
        openMenuIndex_ = -1;
    }
    if (openMenuIndex_ >= 0) {
        layoutDropdownFor(openMenuIndex_);
    } else {
        dropdownRect_ = {};
    }
}

void EditorMenuBar::layoutDropdownFor(int menuIdx) {
    if (menuIdx < 0 || static_cast<size_t>(menuIdx) >= topMenus_.size()) {
        dropdownRect_ = {};
        return;
    }
    auto& menu = topMenus_[static_cast<size_t>(menuIdx)];
    float totalH = kDropdownPadY * 2.0f;
    for (const auto& it : menu.items) {
        totalH += it.isSeparator ? kDropdownSepH : kDropdownItemH;
    }
    const float w = kDropdownMinW;
    const float left = std::clamp(menu.rect.left, 4.0f, std::max(4.0f, width_ - w - 4.0f));
    const float top = kHeight;
    dropdownRect_ = D2D1::RectF(left, top, left + w, top + totalH);

    float y = top + kDropdownPadY;
    for (auto& it : menu.items) {
        const float h = it.isSeparator ? kDropdownSepH : kDropdownItemH;
        it.rect = D2D1::RectF(left + 4.0f, y, left + w - 4.0f, y + h);
        y += h;
    }
}

void EditorMenuBar::renderBar(ID2D1RenderTarget* rt, const MenuBarState& s) const {
    if (!rt) return;
    const auto& pal = EditorPalette::current();

    ComPtr<ID2D1SolidColorBrush> bg, border, hover, active, text, muted, onAccent;
    rt->CreateSolidColorBrush(pal.subBarBg, &bg);
    rt->CreateSolidColorBrush(pal.border, &border);
    rt->CreateSolidColorBrush(pal.btnHover, &hover);
    rt->CreateSolidColorBrush(pal.btnActive, &active);
    rt->CreateSolidColorBrush(pal.text, &text);
    rt->CreateSolidColorBrush(pal.mutedText, &muted);
    rt->CreateSolidColorBrush(pal.textOnAccent, &onAccent);

    rt->FillRectangle(D2D1::RectF(0.0f, 0.0f, width_, kHeight), bg.Get());
    rt->DrawLine(D2D1::Point2F(0.0f, kHeight), D2D1::Point2F(width_, kHeight), border.Get(), 1.0f);

    auto fmt = d2d_.createTextFormat(12.0f, false);
    if (fmt) {
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    for (size_t i = 0; i < topMenus_.size(); ++i) {
        const auto& m = topMenus_[i];
        const bool isOpen = (static_cast<int>(i) == openMenuIndex_);
        const bool isHover = (static_cast<int>(i) == hoveredTopIndex_);
        if (isOpen) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(m.rect, 4.0f, 4.0f), active.Get());
        } else if (isHover) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(m.rect, 4.0f, 4.0f), hover.Get());
        }
        if (fmt) {
            rt->DrawTextW(
                m.label.c_str(),
                static_cast<UINT32>(m.label.size()),
                fmt.Get(),
                m.rect,
                isOpen ? onAccent.Get() : text.Get());
        }
    }

    if (hasGalleryPager_) {
        if (hoveredPagerBtn_ == -1) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(prevGalleryRect_, 4.0f, 4.0f), hover.Get());
        }
        if (hoveredPagerBtn_ == 1) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(nextGalleryRect_, 4.0f, 4.0f), hover.Get());
        }
        if (fmt) {
            rt->DrawTextW(L"‹", 1, fmt.Get(), prevGalleryRect_, text.Get());
            rt->DrawTextW(L"›", 1, fmt.Get(), nextGalleryRect_, text.Get());
        }
        if (auto mono = d2d_.createTextFormat(11.0f, true, L"Consolas")) {
            mono->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            mono->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            rt->DrawTextW(
                s.galleryPosition.c_str(),
                static_cast<UINT32>(s.galleryPosition.size()),
                mono.Get(),
                galleryLabelRect_,
                muted.Get());
        }
    }
}

void EditorMenuBar::renderOpenDropdown(ID2D1RenderTarget* rt) const {
    if (!rt || openMenuIndex_ < 0 || static_cast<size_t>(openMenuIndex_) >= topMenus_.size()) return;

    const auto& pal = EditorPalette::current();
    const auto& menu = topMenus_[static_cast<size_t>(openMenuIndex_)];

    ComPtr<ID2D1SolidColorBrush> shadow, bg, border, sep, hover, text, muted, onAccent, accent;
    rt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, pal.isDark ? 0.45f : 0.16f), &shadow);
    rt->CreateSolidColorBrush(pal.cardBg, &bg);
    rt->CreateSolidColorBrush(pal.border, &border);
    rt->CreateSolidColorBrush(pal.subtleLine, &sep);
    rt->CreateSolidColorBrush(pal.btnActive, &hover);
    rt->CreateSolidColorBrush(pal.text, &text);
    rt->CreateSolidColorBrush(pal.mutedText, &muted);
    rt->CreateSolidColorBrush(pal.textOnAccent, &onAccent);
    rt->CreateSolidColorBrush(pal.accent, &accent);

    // Subtle elevation shadow + rounded themed popup surface
    const D2D1_ROUNDED_RECT shRect = D2D1::RoundedRect(
        D2D1::RectF(dropdownRect_.left + 2.0f, dropdownRect_.top + 4.0f, dropdownRect_.right + 3.0f, dropdownRect_.bottom + 5.0f),
        7.0f, 7.0f);
    const D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(dropdownRect_, 7.0f, 7.0f);
    rt->FillRoundedRectangle(shRect, shadow.Get());
    rt->FillRoundedRectangle(panel, bg.Get());
    rt->DrawRoundedRectangle(panel, border.Get(), 1.0f);

    auto lblFmt = d2d_.createTextFormat(12.0f, false);
    auto scFmt = d2d_.createTextFormat(11.0f, false, L"Consolas");
    auto chkFmt = d2d_.createTextFormat(12.0f, true);
    if (lblFmt) {
        lblFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        lblFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (scFmt) {
        scFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        scFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (chkFmt) {
        chkFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        chkFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    for (size_t i = 0; i < menu.items.size(); ++i) {
        const auto& it = menu.items[i];
        if (it.isSeparator) {
            const float midY = (it.rect.top + it.rect.bottom) * 0.5f;
            rt->DrawLine(
                D2D1::Point2F(dropdownRect_.left + 10.0f, midY),
                D2D1::Point2F(dropdownRect_.right - 10.0f, midY),
                sep.Get(),
                1.0f);
            continue;
        }

        const bool isHov = (static_cast<int>(i) == hoveredItemIndex_) && it.enabled;
        if (isHov) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(it.rect, 4.0f, 4.0f), hover.Get());
        }

        ID2D1SolidColorBrush* fg = isHov ? onAccent.Get() : (it.enabled ? text.Get() : muted.Get());
        ID2D1SolidColorBrush* scBrush = isHov ? onAccent.Get() : muted.Get();

        if (it.checked && chkFmt) {
            rt->DrawTextW(
                L"✓",
                1,
                chkFmt.Get(),
                D2D1::RectF(it.rect.left + 2.0f, it.rect.top, it.rect.left + 20.0f, it.rect.bottom),
                isHov ? onAccent.Get() : accent.Get());
        }

        if (lblFmt) {
            rt->DrawTextW(
                it.label.c_str(),
                static_cast<UINT32>(it.label.size()),
                lblFmt.Get(),
                D2D1::RectF(it.rect.left + 22.0f, it.rect.top, it.rect.right - 72.0f, it.rect.bottom),
                fg);
        }

        if (!it.shortcut.empty() && scFmt) {
            rt->DrawTextW(
                it.shortcut.c_str(),
                static_cast<UINT32>(it.shortcut.size()),
                scFmt.Get(),
                D2D1::RectF(it.rect.right - 96.0f, it.rect.top, it.rect.right - 8.0f, it.rect.bottom),
                scBrush);
        }
    }
}

bool EditorMenuBar::onMouseMove(float x, float y) {
    bool changed = false;

    int hitTop = -1;
    if (y >= 0.0f && y <= kHeight) {
        for (size_t i = 0; i < topMenus_.size(); ++i) {
            if (ptInRect(x, y, topMenus_[i].rect)) {
                hitTop = static_cast<int>(i);
                break;
            }
        }
    }
    if (hitTop != hoveredTopIndex_) {
        hoveredTopIndex_ = hitTop;
        changed = true;
    }

    int hitPager = 0;
    if (hasGalleryPager_) {
        if (ptInRect(x, y, prevGalleryRect_)) hitPager = -1;
        else if (ptInRect(x, y, nextGalleryRect_)) hitPager = 1;
    }
    if (hitPager != hoveredPagerBtn_) {
        hoveredPagerBtn_ = hitPager;
        changed = true;
    }

    // Hover-switch between top menus smoothly while a dropdown is already open
    if (openMenuIndex_ >= 0 && hitTop >= 0 && hitTop != openMenuIndex_) {
        openMenuIndex_ = hitTop;
        hoveredItemIndex_ = -1;
        layoutDropdownFor(openMenuIndex_);
        changed = true;
    }

    int hitItem = -1;
    if (openMenuIndex_ >= 0 && static_cast<size_t>(openMenuIndex_) < topMenus_.size() && ptInRect(x, y, dropdownRect_)) {
        const auto& items = topMenus_[static_cast<size_t>(openMenuIndex_)].items;
        for (size_t i = 0; i < items.size(); ++i) {
            if (!items[i].isSeparator && ptInRect(x, y, items[i].rect)) {
                hitItem = static_cast<int>(i);
                break;
            }
        }
    }
    if (hitItem != hoveredItemIndex_) {
        hoveredItemIndex_ = hitItem;
        changed = true;
    }
    return changed;
}

void EditorMenuBar::onMouseLeave() {
    hoveredTopIndex_ = -1;
    hoveredItemIndex_ = -1;
    hoveredPagerBtn_ = 0;
}

std::optional<MenuActionKind> EditorMenuBar::onMouseDown(float x, float y, bool& consumed) {
    consumed = false;

    // 1. Check open dropdown items first
    if (openMenuIndex_ >= 0 && static_cast<size_t>(openMenuIndex_) < topMenus_.size()) {
        if (ptInRect(x, y, dropdownRect_)) {
            consumed = true;
            const auto& items = topMenus_[static_cast<size_t>(openMenuIndex_)].items;
            for (const auto& it : items) {
                if (!it.isSeparator && it.enabled && ptInRect(x, y, it.rect)) {
                    const MenuActionKind act = it.action;
                    dismiss();
                    return act;
                }
            }
            return std::nullopt;
        }
    }

    // 2. Check top menu strip + inline gallery pager
    if (y >= 0.0f && y <= kHeight) {
        consumed = true;
        for (size_t i = 0; i < topMenus_.size(); ++i) {
            if (ptInRect(x, y, topMenus_[i].rect)) {
                if (openMenuIndex_ == static_cast<int>(i)) {
                    dismiss();
                } else {
                    openMenuIndex_ = static_cast<int>(i);
                    hoveredItemIndex_ = -1;
                    layoutDropdownFor(openMenuIndex_);
                }
                return std::nullopt;
            }
        }
        if (hasGalleryPager_) {
            if (ptInRect(x, y, prevGalleryRect_)) {
                dismiss();
                return MenuActionKind::PrevGalleryImage;
            }
            if (ptInRect(x, y, nextGalleryRect_)) {
                dismiss();
                return MenuActionKind::NextGalleryImage;
            }
        }
        dismiss();
        return std::nullopt;
    }

    // 3. Click outside dismisses any open dropdown and consumes the dismiss click cleanly
    if (openMenuIndex_ >= 0) {
        dismiss();
        consumed = true;
    }
    return std::nullopt;
}

} // namespace fastsnip
