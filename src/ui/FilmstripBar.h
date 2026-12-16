#pragma once

#include "model/CaptureDocument.h"
#include "render/D2DContext.h"

#include <d2d1.h>
#include <wrl/client.h>

#include <optional>
#include <vector>

namespace fastsnip {

enum class FilmstripActionKind {
    SelectFrame,
    PrevFrame,
    NextFrame,
    TogglePlay,
    CycleFps,
    ToggleOnionSkin,
    CopyAnnToAll,
    DeleteActiveFrame,
};

struct FilmstripAction {
    FilmstripActionKind kind;
    size_t frameIndex = 0;
};

class FilmstripBar {
public:
    static constexpr float kHeight = 94.0f;

    explicit FilmstripBar(D2DContext& d2d);

    void clearCache();
    void render(
        ID2D1RenderTarget* rt,
        const CaptureDocument& doc,
        D2D1_RECT_F bounds,
        bool isPlaying,
        bool onionSkin,
        const std::vector<int>* displaySheetIndices = nullptr,
        const std::vector<bool>* sheetHasNote = nullptr);

    bool onMouseWheel(int delta, float x, float y, D2D1_RECT_F bounds);
    std::optional<FilmstripAction> onClick(float x, float y, const CaptureDocument& doc, D2D1_RECT_F bounds) const;

private:
    struct CachedThumb {
        uint64_t revision = 0;
        int srcW = 0;
        int srcH = 0;
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
    };

    void ensureThumbnails(ID2D1RenderTarget* rt, const CaptureDocument& doc);
    void computeControlRects(
        D2D1_RECT_F bounds,
        D2D1_RECT_F& prevBtn,
        D2D1_RECT_F& playBtn,
        D2D1_RECT_F& nextBtn,
        D2D1_RECT_F& fpsBtn,
        D2D1_RECT_F& onionBtn,
        D2D1_RECT_F& copyAnnBtn,
        D2D1_RECT_F& delBtn,
        D2D1_RECT_F& stripArea) const;

    D2DContext& d2d_;
    std::vector<CachedThumb> thumbs_;
    float scrollX_ = 0.0f;
};

} // namespace fastsnip
