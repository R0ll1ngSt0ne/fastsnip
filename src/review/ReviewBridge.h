#pragma once

#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "render/Exporter.h"
#include "review/ReviewSession.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

struct ReviewLoadResult {
    bool ok = false;
    std::wstring error;
    CaptureDocument doc;
    std::optional<ReviewSessionConfig> reviewConfig; // set for --review sessions, nullopt for plain URL/image opens
    std::wstring displayName;
};

struct ReviewSubmitResult {
    bool ok = false;
    std::wstring resultPath;
    std::wstring annotatedImagePath;
};

// Zero-idle-overhead bridge for loading image URLs / review manifests and atomically exporting
// structured review feedback + signaling Windows Named Events.
class ReviewBridge {
public:
    explicit ReviewBridge(D2DContext& d2d);

    // Loads a single local path, file:// URL, or http(s):// image URL synchronously (call on worker thread).
    ReviewLoadResult loadSingleTargetSync(const std::wstring& target) const;

    // Loads a `--review <manifest.json>` session (fetching any URLs and building a multi-frame CaptureDocument).
    ReviewLoadResult loadReviewManifestSync(const std::wstring& manifestPath) const;

    // Renders flattened annotated PNG(s) (including tile-flag overlays), atomically writes result.json,
    // and signals cfg.doneEventName so waiting scripts/agents wake up instantaneously.
    ReviewSubmitResult submitReviewResult(
        const ReviewSessionConfig& cfg,
        ReviewVerdict verdict,
        const std::wstring& summaryComment,
        const CaptureDocument& doc,
        const std::vector<TileFlag>& flags) const;

    // Renders & saves a single review sheet (`<stem>_f<origFrameIndex>.png`) when closed progressively.
    std::wstring saveSingleReviewSheetPng(
        const ReviewSessionConfig& cfg,
        int origFrameIndex,
        const FrameDocument& frame,
        const std::vector<TileFlag>& flags) const;

    // Finalizes a per-sheet multi-sheet review: copies primary PNG to annotatedImagePath,
    // atomically writes result.json with `sheetResults`, and signals cfg.doneEventName.
    ReviewSubmitResult submitMultiSheetReviewResult(
        const ReviewSessionConfig& cfg,
        ReviewVerdict overallVerdict,
        std::vector<ReviewSheetResult> completedSheets) const;

    // Helper: draws crisp tile-flag borders & corner badges onto any Direct2D render target
    // (shared between live canvas preview and exported annotated.png!).
    static void renderTileFlags(
        D2DContext& d2d,
        ID2D1RenderTarget* rt,
        const ReviewGridSpec& grid,
        const std::vector<TileFlag>& flags,
        std::optional<int> hoveredTile = std::nullopt);

    // Helper: signals an OS Named Event (exposed for unit testing & reuse).
    static bool signalNamedEvent(const std::wstring& eventName) noexcept;

private:
    bool downloadUrlToFile(const std::wstring& url, std::wstring& outLocalPath) const;
    bool decodeLocalImageFrames(const std::wstring& path, std::vector<FrameBuffer>& outFrames) const;
    FrameBuffer renderAnnotatedFrameWithFlags(
        const FrameDocument& frame,
        const std::optional<ReviewGridSpec>& grid,
        const std::vector<TileFlag>& flags) const;

    D2DContext& d2d_;
    Exporter exporter_;
};

} // namespace fastsnip
