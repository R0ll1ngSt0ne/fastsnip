#pragma once

#include "model/CaptureDocument.h"
#include "model/Geometry.h"

#include <optional>
#include <string>
#include <vector>

namespace fastsnip {

enum class TileFlagStatus {
    None = 0,
    AiFlag, // Pre-flagged by an external/automated reviewer (amber)
    Fix,    // Confirmed must-fix by human reviewer (red)
    Minor,  // Minor polish / note (yellow-orange)
    Pass,   // Explicitly approved (green)
};

enum class ReviewVerdict {
    Approve,
    NeedsFix,
    Cancel,
};

struct ReviewGridSpec {
    int cols = 0;
    int rows = 0;
    int pad = 0;
    int headerH = 0;
    int tileW = 0;
    int tileH = 0;
    std::vector<std::wstring> labels;

    bool valid() const noexcept {
        return cols > 0 && rows > 0 && tileW > 0 && tileH > 0;
    }

    int totalTiles() const noexcept {
        return valid() ? (cols * rows) : 0;
    }

    RectF tileRect(int index) const noexcept;
    RectF tileContentRect(int index) const noexcept;
    std::optional<int> hitTestTile(Vec2 imgPt) const noexcept;
    std::wstring labelFor(int index) const;
};

struct TileFlag {
    int tileIndex = -1;
    std::wstring tileLabel;
    TileFlagStatus status = TileFlagStatus::None;
    std::wstring note;
};

struct ReviewSessionConfig {
    int schemaVersion = 1;
    std::wstring sessionId;
    std::wstring title = L"Visual Review";
    std::wstring subtitle;
    std::wstring mode = L"single"; // "single", "grid", "compare"
    std::vector<std::wstring> images;
    std::vector<std::wstring> frameLabels;
    std::wstring resultPath;
    std::wstring annotatedImagePath;
    std::wstring doneEventName;
    std::vector<std::wstring> presetTags;
    std::optional<ReviewGridSpec> grid;
    std::vector<TileFlag> preFlags;

    bool hasGrid() const noexcept { return grid.has_value() && grid->valid(); }
    bool isCompareMode() const noexcept { return mode == L"compare" || images.size() == 2; }
    std::wstring frameLabelFor(size_t idx) const;
};

// Pure UTF-8 / UTF-16 helpers (zero Win32 dependency so core tests stay portable & fast).
std::string wideToUtf8(const std::wstring& s);
std::wstring utf8ToWide(const std::string& s);

// URL classification & file:// decoding helpers.
bool isHttpUrl(const std::wstring& target) noexcept;
bool isFileUrl(const std::wstring& target) noexcept;
std::wstring decodeFileUrlToPath(const std::wstring& url);

// Status & verdict enum string codecs.
std::string tileFlagStatusToString(TileFlagStatus st);
TileFlagStatus parseTileFlagStatus(const std::string& s) noexcept;
std::string reviewVerdictToString(ReviewVerdict v);

// Parses a ReviewSessionConfig from a UTF-8 JSON manifest (`session.json`).
std::optional<ReviewSessionConfig> parseReviewSessionJson(const std::string& utf8Json);

// Serializes the complete structured review feedback (`result.json`) including every vector
// annotation (with auto-resolved grid tile labels & tile-local bounds) and every tile flag.
std::string serializeReviewResultJson(
    const ReviewSessionConfig& cfg,
    ReviewVerdict verdict,
    const std::wstring& summaryComment,
    const CaptureDocument& doc,
    const std::vector<TileFlag>& flags,
    const std::wstring& annotatedImagePath,
    const std::vector<std::wstring>& annotatedFramePaths);

} // namespace fastsnip
