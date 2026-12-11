#pragma once

#include "render/D2DContext.h"
#include "storage/RecentCapturesService.h"

#include <d2d1.h>
#include <wrl/client.h>

#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

struct RecentClickAction {
    std::wstring path;
    bool isDirectory = false;
};

// Collapsible left sidebar in EditorWindow displaying asynchronously loaded recent captures
// with cached GPU bitmaps, timestamp + burst/edit badges, and mouse-wheel scrolling.
class RecentCapturesPanel {
public:
    static constexpr float kWidth = 166.0f;

    explicit RecentCapturesPanel(D2DContext& d2d);

    void setEntries(std::vector<RecentCaptureEntry> entries, bool loading);
    void clearBitmaps();
    void render(ID2D1RenderTarget* rt, D2D1_RECT_F bounds);

    bool onMouseMove(float x, float y, D2D1_RECT_F bounds);
    void onMouseLeave();
    bool onMouseWheel(int delta, float x, float y, D2D1_RECT_F bounds);
    std::optional<RecentClickAction> onClick(float x, float y, D2D1_RECT_F bounds) const;

    size_t entryCount() const noexcept { return entries_.size(); }

private:
    static constexpr float kHeaderH = 30.0f;
    static constexpr float kCardW = 144.0f;
    static constexpr float kCardH = 86.0f;
    static constexpr float kCardGap = 10.0f;

    void ensureBitmaps(ID2D1RenderTarget* rt);

    D2DContext& d2d_;
    std::vector<RecentCaptureEntry> entries_;
    std::vector<Microsoft::WRL::ComPtr<ID2D1Bitmap>> bitmaps_;
    bool loading_ = false;
    float scrollY_ = 0.0f;
    int hoverIndex_ = -1;
};

} // namespace fastsnip
