#pragma once

#include "render/D2DContext.h"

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

// Reusable Direct2D widget primitives for SettingsWindow (toggle switches, segmented pills,
// section cards, buttons, and keycap rows) with unified hit-test registration.
class SettingsWidgets {
public:
    explicit SettingsWidgets(D2DContext& d2d);

    void beginLayout(std::vector<SettingsHitItem>& hitList, int hoveredId) noexcept;

    void drawPageHeader(ID2D1RenderTarget* rt, float x, float y, float w, const std::wstring& title, const std::wstring& subtitle) const;

    void drawSectionCard(ID2D1RenderTarget* rt, float x, float y, float w, float h, const std::wstring& label) const;

    // Draws a labeled row with a modern pill toggle switch on the right. Returns next Y.
    float drawToggleRow(
        ID2D1RenderTarget* rt,
        float x,
        float y,
        float w,
        int hitId,
        const std::wstring& title,
        const std::wstring& subtitle,
        bool checked,
        std::function<void()> onToggle);

    // Draws a labeled horizontal segmented option group. Returns next Y.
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

    // Draws a standalone rounded action button.
    void drawButton(
        ID2D1RenderTarget* rt,
        D2D1_RECT_F rect,
        int hitId,
        const std::wstring& label,
        bool primary,
        std::function<void()> onClick);

    // Draws a read-only info row with a right-aligned keycap/value pill. Returns next Y.
    float drawKeyValueRow(
        ID2D1RenderTarget* rt,
        float x,
        float y,
        float w,
        const std::wstring& label,
        const std::wstring& pillText) const;

    // Draws a path box with text clipped cleanly.
    void drawPathBox(ID2D1RenderTarget* rt, D2D1_RECT_F rect, const std::wstring& pathText) const;

private:
    D2DContext& d2d_;
    std::vector<SettingsHitItem>* hits_ = nullptr;
    int hoveredId_ = -1;
};

} // namespace fastsnip
