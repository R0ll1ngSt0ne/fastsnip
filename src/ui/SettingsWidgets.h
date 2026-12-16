#pragma once

#include "render/D2DContext.h"
#include "ui/EditorTheme.h"

#include <d2d1.h>
#include <functional>
#include <string>
#include <vector>

namespace fastsnip {

struct SettingsHitItem {
    D2D1_RECT_F rect{};
    int id = 0;
    std::function<void()> onClick;
};

// Reusable Direct2D widget primitives for SettingsWindow with a unified 16px inner card grid
// and dual measure/render support (passing rt == nullptr computes exact vertical metrics without drawing).
class SettingsWidgets {
public:
    static constexpr float kCardPadX = 16.0f;
    static constexpr float kCardHeaderH = 38.0f;
    static constexpr float kCardPadBottom = 12.0f;
    static constexpr float kCardGap = 11.0f;
    static constexpr float kControlGap = 8.0f;
    static constexpr float kRowGap = 10.0f;

    explicit SettingsWidgets(D2DContext& d2d);

    void beginLayout(std::vector<SettingsHitItem>& hitList, int hoveredId) noexcept;

    // Draws the sticky page header. Returns height consumed (72px including divider).
    float drawPageHeader(
        ID2D1RenderTarget* rt,
        float x,
        float y,
        float w,
        const std::wstring& title,
        const std::wstring& subtitle) const;

    // Auto-measures content height via pass 1 (rt == nullptr), draws exact-fit card container,
    // and renders controls on the unified [x + kCardPadX .. x + w - kCardPadX] grid.
    // Returns Y coordinate for the next card (cardBottom + kCardGap).
    float drawCard(
        ID2D1RenderTarget* rt,
        float x,
        float y,
        float w,
        const std::wstring& title,
        const std::function<float(ID2D1RenderTarget* target, float innerX, float innerY, float innerW)>& contentFn) const;

    // Draws a subtle hairline separator inside a card. Returns next Y.
    float drawDivider(ID2D1RenderTarget* rt, float x, float y, float w) const;

    // Draws a labeled row with an optional leading toolbar icon preview chip (1 or 2 paired icons)
    // and a modern pill toggle switch aligned flush to [x .. x + w]. Returns exact bottom Y.
    float drawToggleRow(
        ID2D1RenderTarget* rt,
        float x,
        float y,
        float w,
        int hitId,
        const std::wstring& title,
        const std::wstring& subtitle,
        bool checked,
        std::function<void()> onToggle,
        const std::vector<IconId>& leadingIcons = {});

    // Draws a labeled horizontal/grid segmented option group aligned flush to [x .. x + w]. Returns exact bottom Y.
    float drawSegmentedRow(
        ID2D1RenderTarget* rt,
        float x,
        float y,
        float w,
        int baseHitId,
        const std::wstring& label,
        const std::vector<std::wstring>& options,
        int selectedIndex,
        std::function<void(int)> onSelect,
        int columnsPerRow = 0);

    // Draws a standalone rounded action button (no-op when rt == nullptr).
    void drawButton(
        ID2D1RenderTarget* rt,
        D2D1_RECT_F rect,
        int hitId,
        const std::wstring& label,
        bool primary,
        std::function<void()> onClick);

    // Draws a read-only info row with a right-aligned value/keycap pill aligned flush to [x .. x + w]. Returns exact bottom Y.
    float drawKeyValueRow(
        ID2D1RenderTarget* rt,
        float x,
        float y,
        float w,
        const std::wstring& label,
        const std::wstring& pillText) const;

    // Draws a path display box with clean right-ellipsis clipping (no-op when rt == nullptr).
    void drawPathBox(ID2D1RenderTarget* rt, D2D1_RECT_F rect, const std::wstring& pathText) const;

private:
    void drawSectionCardFrame(ID2D1RenderTarget* rt, float x, float y, float w, float h, const std::wstring& label) const;

    D2DContext& d2d_;
    std::vector<SettingsHitItem>* hits_ = nullptr;
    int hoveredId_ = -1;
};

} // namespace fastsnip
