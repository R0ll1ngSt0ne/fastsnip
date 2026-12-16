#include "review/ReviewSession.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cwctype>
#include <iomanip>
#include <map>
#include <sstream>
#include <variant>

namespace fastsnip {

namespace {

// Minimal self-contained JSON value & recursive-descent parser (zero external deps, ~150 lines).
struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::map<std::string, JsonValue>;

struct JsonValue {
    std::variant<std::nullptr_t, bool, double, std::string, JsonArray, JsonObject> data = nullptr;

    bool isObject() const noexcept { return std::holds_alternative<JsonObject>(data); }
    bool isArray() const noexcept { return std::holds_alternative<JsonArray>(data); }
    bool isString() const noexcept { return std::holds_alternative<std::string>(data); }
    bool isNumber() const noexcept { return std::holds_alternative<double>(data); }

    const JsonObject* asObject() const noexcept { return std::get_if<JsonObject>(&data); }
    const JsonArray* asArray() const noexcept { return std::get_if<JsonArray>(&data); }
    std::string asString(const std::string& def = "") const {
        return isString() ? std::get<std::string>(data) : def;
    }
    int asInt(int def = 0) const noexcept {
        return isNumber() ? static_cast<int>(std::llround(std::get<double>(data))) : def;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : s_(src) {}

    std::optional<JsonValue> parse() {
        skipWs();
        auto v = parseValue();
        if (!v) return std::nullopt;
        skipWs();
        return v;
    }

private:
    void skipWs() noexcept {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\r' || s_[pos_] == '\n')) {
            ++pos_;
        }
    }

    bool consume(char c) noexcept {
        skipWs();
        if (pos_ < s_.size() && s_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    std::optional<JsonValue> parseValue() {
        skipWs();
        if (pos_ >= s_.size()) return std::nullopt;
        const char ch = s_[pos_];
        if (ch == '{') return parseObject();
        if (ch == '[') return parseArray();
        if (ch == '"') {
            auto str = parseString();
            if (!str) return std::nullopt;
            return JsonValue{*str};
        }
        if (ch == 't' && s_.compare(pos_, 4, "true") == 0) { pos_ += 4; return JsonValue{true}; }
        if (ch == 'f' && s_.compare(pos_, 5, "false") == 0) { pos_ += 5; return JsonValue{false}; }
        if (ch == 'n' && s_.compare(pos_, 4, "null") == 0) { pos_ += 4; return JsonValue{nullptr}; }
        if (ch == '-' || (ch >= '0' && ch <= '9')) return parseNumber();
        return std::nullopt;
    }

    std::optional<std::string> parseString() {
        if (!consume('"')) return std::nullopt;
        std::string out;
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') return out;
            if (c == '\\') {
                if (pos_ >= s_.size()) return std::nullopt;
                const char e = s_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > s_.size()) return std::nullopt;
                        unsigned int cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            const char h = s_[pos_++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= static_cast<unsigned int>(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned int>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned int>(h - 'A' + 10);
                            else return std::nullopt;
                        }
                        if (cp < 0x80) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return std::nullopt;
    }

    std::optional<JsonValue> parseNumber() {
        const size_t start = pos_;
        if (s_[pos_] == '-') ++pos_;
        while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        try {
            return JsonValue{std::stod(s_.substr(start, pos_ - start))};
        } catch (...) {
            return std::nullopt;
        }
    }

    std::optional<JsonValue> parseArray() {
        if (!consume('[')) return std::nullopt;
        JsonArray arr;
        if (consume(']')) return JsonValue{std::move(arr)};
        while (true) {
            auto el = parseValue();
            if (!el) return std::nullopt;
            arr.push_back(std::move(*el));
            if (consume(']')) return JsonValue{std::move(arr)};
            if (!consume(',')) return std::nullopt;
        }
    }

    std::optional<JsonValue> parseObject() {
        if (!consume('{')) return std::nullopt;
        JsonObject obj;
        if (consume('}')) return JsonValue{std::move(obj)};
        while (true) {
            skipWs();
            auto key = parseString();
            if (!key || !consume(':')) return std::nullopt;
            auto val = parseValue();
            if (!val) return std::nullopt;
            obj.emplace(std::move(*key), std::move(*val));
            if (consume('}')) return JsonValue{std::move(obj)};
            if (!consume(',')) return std::nullopt;
        }
    }

    const std::string& s_;
    size_t pos_ = 0;
};

std::string jsonEscape(const std::string& raw) {
    std::string out;
    out.reserve(raw.size() + 8);
    out.push_back('"');
    for (unsigned char c : raw) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

std::string annotationKindToString(AnnotationKind k) {
    switch (k) {
        case AnnotationKind::Pen: return "pen";
        case AnnotationKind::Highlighter: return "highlighter";
        case AnnotationKind::Arrow: return "arrow";
        case AnnotationKind::Line: return "line";
        case AnnotationKind::Rect: return "rect";
        case AnnotationKind::Ellipse: return "ellipse";
        case AnnotationKind::Text: return "text";
        case AnnotationKind::StepBadge: return "step_badge";
        case AnnotationKind::Pixelate: return "pixelate";
        case AnnotationKind::PixelErase: return "pixel_erase";
        case AnnotationKind::CloneStamp: return "clone_stamp";
        case AnnotationKind::TransformedRegion: return "transformed_region";
        default: return "unknown";
    }
}

std::string colorToHex(const ColorRGBA& c) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", c.r, c.g, c.b);
    return buf;
}

bool hasNonWhitespaceW(const std::wstring& s) noexcept {
    for (wchar_t ch : s) {
        if (ch != L' ' && ch != L'\t' && ch != L'\r' && ch != L'\n') return true;
    }
    return false;
}

std::wstring resolveSheetLabel(const ReviewSessionConfig& cfg, const ReviewSheetResult& s) {
    return !s.frameLabel.empty() ? s.frameLabel : cfg.frameLabelFor(static_cast<size_t>(std::max(0, s.frameIndex)));
}

void appendResultHeaderJson(
    std::ostringstream& oss,
    const ReviewSessionConfig& cfg,
    ReviewVerdict verdict,
    const std::wstring& summaryComment,
    const std::wstring& annotatedImagePath,
    const std::vector<std::wstring>& annotatedFramePaths) {
    oss << std::fixed << std::setprecision(1) << "{\n"
        << "  \"schemaVersion\": " << cfg.schemaVersion << ",\n"
        << "  \"sessionId\": " << jsonEscape(wideToUtf8(cfg.sessionId)) << ",\n"
        << "  \"verdict\": " << jsonEscape(reviewVerdictToString(verdict)) << ",\n"
        << "  \"summaryComment\": " << jsonEscape(wideToUtf8(summaryComment)) << ",\n"
        << "  \"annotatedImagePath\": " << jsonEscape(wideToUtf8(annotatedImagePath)) << ",\n"
        << "  \"annotatedFramePaths\": [";
    for (size_t i = 0; i < annotatedFramePaths.size(); ++i) {
        if (i > 0) oss << ", ";
        oss << jsonEscape(wideToUtf8(annotatedFramePaths[i]));
    }
    oss << "],\n";
}

void appendTileFlagsJson(std::ostringstream& oss, const ReviewSessionConfig& cfg, const std::vector<TileFlag>& flags) {
    oss << "  \"tileFlags\": [\n";
    bool first = true;
    for (const auto& f : flags) {
        if (f.status == TileFlagStatus::None) continue;
        if (!first) oss << ",\n";
        first = false;
        const std::wstring lbl = !f.tileLabel.empty() ? f.tileLabel : (cfg.hasGrid() ? cfg.grid->labelFor(f.tileIndex) : L"");
        oss << "    {\"tileIndex\": " << f.tileIndex
            << ", \"tileLabel\": " << jsonEscape(wideToUtf8(lbl))
            << ", \"status\": " << jsonEscape(tileFlagStatusToString(f.status))
            << ", \"note\": " << jsonEscape(wideToUtf8(f.note)) << "}";
    }
    oss << (first ? "  ],\n" : "\n  ],\n");
}

void appendAnnotationJson(
    std::ostringstream& oss, const ReviewSessionConfig& cfg,
    int frameIndex, const std::wstring& frameLabel, const Annotation& ann) {
    const RectF bb = ann.boundingBox().normalized();
    const Vec2 center{(bb.left + bb.right) * 0.5f, (bb.top + bb.bottom) * 0.5f};
    oss << "    {\"frameIndex\": " << frameIndex
        << ", \"frameLabel\": " << jsonEscape(wideToUtf8(frameLabel))
        << ", \"id\": " << ann.id
        << ", \"kind\": " << jsonEscape(annotationKindToString(ann.kind))
        << ", \"color\": " << jsonEscape(colorToHex(ann.color))
        << ", \"strokeWidth\": " << ann.strokeWidth
        << ", \"bounds\": {\"left\": " << bb.left << ", \"top\": " << bb.top
        << ", \"right\": " << bb.right << ", \"bottom\": " << bb.bottom << "}"
        << ", \"start\": {\"x\": " << ann.start.x << ", \"y\": " << ann.start.y << "}"
        << ", \"end\": {\"x\": " << ann.end.x << ", \"y\": " << ann.end.y << "}"
        << ", \"text\": " << jsonEscape(wideToUtf8(ann.text))
        << ", \"stepNumber\": " << (ann.kind == AnnotationKind::StepBadge ? ann.stepNumber : 0);
    if (cfg.hasGrid() && frameIndex == 0) {
        std::optional<int> ti;
        if (ann.kind == AnnotationKind::Arrow) {
            ti = cfg.grid->hitTestTile(ann.end);
            if (!ti) ti = cfg.grid->hitTestTile(center);
            if (!ti) ti = cfg.grid->hitTestTile(ann.start);
        } else if (ann.kind == AnnotationKind::Text || ann.kind == AnnotationKind::StepBadge) {
            ti = cfg.grid->hitTestTile(ann.start);
            if (!ti) ti = cfg.grid->hitTestTile(center);
        } else {
            ti = cfg.grid->hitTestTile(center);
            if (!ti) ti = cfg.grid->hitTestTile(ann.start);
        }
        if (ti) {
            const RectF tc = cfg.grid->tileContentRect(*ti);
            oss << ", \"tileIndex\": " << *ti
                << ", \"tileLabel\": " << jsonEscape(wideToUtf8(cfg.grid->labelFor(*ti)))
                << ", \"tileLocalBounds\": {\"left\": " << (bb.left - tc.left)
                << ", \"top\": " << (bb.top - tc.top)
                << ", \"right\": " << (bb.right - tc.left)
                << ", \"bottom\": " << (bb.bottom - tc.top) << "}";
        }
    }
    oss << "}";
}

int hexVal(wchar_t ch) noexcept {
    if (ch >= L'0' && ch <= L'9') return ch - L'0';
    if (ch >= L'a' && ch <= L'f') return ch - L'a' + 10;
    if (ch >= L'A' && ch <= L'F') return ch - L'A' + 10;
    return -1;
}

} // namespace

std::string wideToUtf8(const std::wstring& s) {
    std::string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        uint32_t cp = static_cast<uint16_t>(s[i++]);
        if (cp >= 0xD800 && cp <= 0xDBFF && i < s.size()) {
            const uint32_t lo = static_cast<uint16_t>(s[i]);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                ++i;
            }
        }
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

std::wstring utf8ToWide(const std::string& s) {
    std::wstring out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        const uint8_t b0 = static_cast<uint8_t>(s[i++]);
        uint32_t cp = 0;
        if (b0 < 0x80) {
            cp = b0;
        } else if ((b0 & 0xE0) == 0xC0 && i < s.size()) {
            cp = ((b0 & 0x1Fu) << 6) | (static_cast<uint8_t>(s[i++]) & 0x3Fu);
        } else if ((b0 & 0xF0) == 0xE0 && i + 1 < s.size()) {
            const uint8_t b1 = static_cast<uint8_t>(s[i++]);
            const uint8_t b2 = static_cast<uint8_t>(s[i++]);
            cp = ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
        } else if ((b0 & 0xF8) == 0xF0 && i + 2 < s.size()) {
            const uint8_t b1 = static_cast<uint8_t>(s[i++]);
            const uint8_t b2 = static_cast<uint8_t>(s[i++]);
            const uint8_t b3 = static_cast<uint8_t>(s[i++]);
            cp = ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
        } else {
            cp = 0xFFFD;
        }
        if (cp <= 0xFFFF) {
            out.push_back(static_cast<wchar_t>(cp));
        } else {
            cp -= 0x10000u;
            out.push_back(static_cast<wchar_t>(0xD800u + (cp >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00u + (cp & 0x3FFu)));
        }
    }
    return out;
}

bool isHttpUrl(const std::wstring& target) noexcept {
    if (target.size() < 8) return false;
    auto starts = [&](const wchar_t* prefix) {
        for (size_t i = 0; prefix[i] != L'\0'; ++i) {
            if (i >= target.size() || std::towlower(target[i]) != prefix[i]) return false;
        }
        return true;
    };
    return starts(L"http://") || starts(L"https://");
}

bool isFileUrl(const std::wstring& target) noexcept {
    if (target.size() < 7) return false;
    const wchar_t* p = L"file://";
    for (size_t i = 0; p[i] != L'\0'; ++i) {
        if (std::towlower(target[i]) != p[i]) return false;
    }
    return true;
}

std::wstring decodeFileUrlToPath(const std::wstring& url) {
    if (!isFileUrl(url)) return url;
    std::wstring rest = url.substr(7);
    if (rest.size() >= 3 && rest[0] == L'/' && rest[2] == L':') {
        rest = rest.substr(1); // file:///C:/foo -> C:/foo
    } else if (rest.rfind(L"localhost/", 0) == 0) {
        rest = rest.substr(10);
    } else if (!rest.empty() && rest[0] != L'/') {
        rest = L"//" + rest; // file://server/share/foo -> \\server\share\foo
    }
    std::string decodedBytes;
    for (size_t i = 0; i < rest.size(); ++i) {
        if (rest[i] == L'%' && i + 2 < rest.size()) {
            const int hi = hexVal(rest[i + 1]);
            const int lo = hexVal(rest[i + 2]);
            if (hi >= 0 && lo >= 0) {
                decodedBytes.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        if (rest[i] == L'/') {
            decodedBytes.push_back('\\');
        } else if (rest[i] < 128) {
            decodedBytes.push_back(static_cast<char>(rest[i]));
        } else {
            decodedBytes += wideToUtf8(std::wstring(1, rest[i]));
        }
    }
    return utf8ToWide(decodedBytes);
}

RectF ReviewGridSpec::tileRect(int index) const noexcept {
    if (!valid() || index < 0 || index >= totalTiles()) return {};
    const int r = index / cols;
    const int c = index % cols;
    const float cellW = static_cast<float>(tileW);
    const float cellH = static_cast<float>(tileH + headerH);
    const float x0 = static_cast<float>(pad + c * (tileW + pad));
    const float y0 = static_cast<float>(pad + r * (tileH + headerH + pad));
    return {x0, y0, x0 + cellW, y0 + cellH};
}

RectF ReviewGridSpec::tileContentRect(int index) const noexcept {
    RectF r = tileRect(index);
    if (!r.isEmpty()) r.top += static_cast<float>(headerH);
    return r;
}

std::optional<int> ReviewGridSpec::hitTestTile(Vec2 imgPt) const noexcept {
    if (!valid()) return std::nullopt;
    const int stepX = tileW + pad;
    const int stepY = tileH + headerH + pad;
    const float rx = imgPt.x - static_cast<float>(pad);
    const float ry = imgPt.y - static_cast<float>(pad);
    if (rx < 0.0f || ry < 0.0f) return std::nullopt;
    const int c = static_cast<int>(rx) / stepX;
    const int r = static_cast<int>(ry) / stepY;
    if (c < 0 || c >= cols || r < 0 || r >= rows) return std::nullopt;
    const int idx = r * cols + c;
    if (!tileRect(idx).contains(imgPt)) return std::nullopt;
    return idx;
}

std::wstring ReviewGridSpec::labelFor(int index) const {
    if (index >= 0 && static_cast<size_t>(index) < labels.size() && !labels[static_cast<size_t>(index)].empty()) {
        return labels[static_cast<size_t>(index)];
    }
    return L"#" + std::to_wstring(index);
}

std::wstring ReviewSessionConfig::frameLabelFor(size_t idx) const {
    if (idx < frameLabels.size() && !frameLabels[idx].empty()) {
        return frameLabels[idx];
    }
    if (isCompareMode() && images.size() == 2) {
        return idx == 0 ? L"Before" : L"After";
    }
    return L"Frame " + std::to_wstring(idx + 1);
}

std::string tileFlagStatusToString(TileFlagStatus st) {
    switch (st) {
        case TileFlagStatus::AiFlag: return "ai_flag";
        case TileFlagStatus::Fix: return "fix";
        case TileFlagStatus::Minor: return "minor";
        case TileFlagStatus::Pass: return "pass";
        default: return "none";
    }
}

TileFlagStatus parseTileFlagStatus(const std::string& s) noexcept {
    if (s == "ai_flag" || s == "ai") return TileFlagStatus::AiFlag;
    if (s == "fix" || s == "blocker" || s == "error") return TileFlagStatus::Fix;
    if (s == "minor" || s == "warn" || s == "warning") return TileFlagStatus::Minor;
    if (s == "pass" || s == "ok" || s == "approve") return TileFlagStatus::Pass;
    return TileFlagStatus::None;
}

std::string reviewVerdictToString(ReviewVerdict v) {
    switch (v) {
        case ReviewVerdict::Approve: return "approve";
        case ReviewVerdict::NeedsFix: return "needs_fix";
        default: return "cancel";
    }
}

std::optional<ReviewSessionConfig> parseReviewSessionJson(const std::string& utf8Json) {
    JsonParser parser(utf8Json);
    auto rootVal = parser.parse();
    if (!rootVal || !rootVal->isObject()) return std::nullopt;
    const auto& obj = *rootVal->asObject();

    auto getStr = [&](const char* k, const std::string& def = "") -> std::string {
        auto it = obj.find(k);
        return (it != obj.end()) ? it->second.asString(def) : def;
    };

    ReviewSessionConfig cfg;
    if (auto it = obj.find("schemaVersion"); it != obj.end()) cfg.schemaVersion = it->second.asInt(1);
    cfg.sessionId = utf8ToWide(getStr("sessionId"));
    cfg.title = utf8ToWide(getStr("title", "Visual Review"));
    cfg.subtitle = utf8ToWide(getStr("subtitle"));
    cfg.mode = utf8ToWide(getStr("mode", "single"));
    cfg.resultPath = utf8ToWide(getStr("resultPath"));
    cfg.annotatedImagePath = utf8ToWide(getStr("annotatedImagePath"));
    cfg.doneEventName = utf8ToWide(getStr("doneEventName"));

    auto readStrArray = [&](const char* key, std::vector<std::wstring>& dst, bool skipEmpty) {
        if (auto it = obj.find(key); it != obj.end() && it->second.isArray()) {
            for (const auto& item : *it->second.asArray()) {
                const std::string v = item.asString();
                if (!skipEmpty || !v.empty()) dst.push_back(utf8ToWide(v));
            }
        }
    };
    readStrArray("images", cfg.images, true);
    readStrArray("frameLabels", cfg.frameLabels, false);
    readStrArray("presetTags", cfg.presetTags, true);
    if (cfg.presetTags.empty()) {
        cfg.presetTags = {L"Artifact", L"Alignment", L"Edge/Halo", L"Color/Light", L"Layout", L"Text", L"Regenerate"};
    }

    if (auto it = obj.find("grid"); it != obj.end() && it->second.isObject()) {
        const auto& gobj = *it->second.asObject();
        auto gi = [&](const char* k, int def = 0) {
            auto f = gobj.find(k);
            return (f != gobj.end()) ? f->second.asInt(def) : def;
        };
        ReviewGridSpec g;
        g.cols = gi("cols");
        g.rows = gi("rows");
        g.pad = gi("pad");
        g.headerH = gi("headerH");
        g.tileW = gi("tileW");
        g.tileH = gi("tileH");
        if (auto lit = gobj.find("labels"); lit != gobj.end() && lit->second.isArray()) {
            for (const auto& lbl : *lit->second.asArray()) {
                g.labels.push_back(utf8ToWide(lbl.asString()));
            }
        }
        if (g.valid()) cfg.grid = std::move(g);
    }

    if (auto it = obj.find("preFlags"); it != obj.end() && it->second.isArray()) {
        for (const auto& pf : *it->second.asArray()) {
            if (!pf.isObject()) continue;
            const auto& pobj = *pf.asObject();
            TileFlag tf;
            if (auto f = pobj.find("tileIndex"); f != pobj.end()) tf.tileIndex = f->second.asInt(-1);
            if (auto f = pobj.find("tileLabel"); f != pobj.end()) tf.tileLabel = utf8ToWide(f->second.asString());
            if (auto f = pobj.find("severity"); f != pobj.end()) tf.status = parseTileFlagStatus(f->second.asString("ai_flag"));
            else if (auto f2 = pobj.find("status"); f2 != pobj.end()) tf.status = parseTileFlagStatus(f2->second.asString("ai_flag"));
            else tf.status = TileFlagStatus::AiFlag;
            if (auto f = pobj.find("note"); f != pobj.end()) tf.note = utf8ToWide(f->second.asString());
            if (tf.tileIndex < 0 && cfg.hasGrid() && !tf.tileLabel.empty()) {
                for (int i = 0; i < cfg.grid->totalTiles(); ++i) {
                    if (cfg.grid->labelFor(i) == tf.tileLabel) {
                        tf.tileIndex = i;
                        break;
                    }
                }
            }
            if (tf.tileIndex >= 0 && tf.status != TileFlagStatus::None) {
                if (tf.tileLabel.empty() && cfg.hasGrid()) tf.tileLabel = cfg.grid->labelFor(tf.tileIndex);
                cfg.preFlags.push_back(std::move(tf));
            }
        }
    }

    if (cfg.images.empty()) return std::nullopt;
    return cfg;
}

std::string serializeReviewResultJson(
    const ReviewSessionConfig& cfg, ReviewVerdict verdict, const std::wstring& summaryComment,
    const CaptureDocument& doc, const std::vector<TileFlag>& flags,
    const std::wstring& annotatedImagePath, const std::vector<std::wstring>& annotatedFramePaths) {
    std::ostringstream oss;
    appendResultHeaderJson(oss, cfg, verdict, summaryComment, annotatedImagePath, annotatedFramePaths);
    appendTileFlagsJson(oss, cfg, flags);
    oss << "  \"annotations\": [\n";
    bool firstAnn = true;
    for (size_t fi = 0; fi < doc.frameCount(); ++fi) {
        const std::wstring flbl = cfg.frameLabelFor(fi);
        for (const auto& ann : doc.frameAt(fi).annotations()) {
            if (!firstAnn) oss << ",\n";
            firstAnn = false;
            appendAnnotationJson(oss, cfg, static_cast<int>(fi), flbl, ann);
        }
    }
    oss << (firstAnn ? "  ]\n}\n" : "\n  ]\n}\n");
    return oss.str();
}

std::string serializeMultiSheetReviewResultJson(
    const ReviewSessionConfig& cfg, ReviewVerdict overallVerdict,
    std::vector<ReviewSheetResult> completedSheets, const std::wstring& primaryAnnotatedImagePath) {
    std::ostringstream oss;
    if (overallVerdict == ReviewVerdict::Cancel) {
        appendResultHeaderJson(oss, cfg, ReviewVerdict::Cancel, L"", L"", {});
        oss << "  \"sheetResults\": [],\n  \"tileFlags\": [],\n  \"annotations\": []\n}\n";
        return oss.str();
    }

    std::stable_sort(completedSheets.begin(), completedSheets.end(),
                     [](const ReviewSheetResult& a, const ReviewSheetResult& b) { return a.frameIndex < b.frameIndex; });

    ReviewVerdict topVerdict = ReviewVerdict::Approve;
    std::wstring summaryComment;
    std::vector<std::wstring> framePaths;
    const std::vector<TileFlag>* gridSheetFlags = nullptr;
    for (const auto& s : completedSheets) {
        if (s.verdict == ReviewVerdict::NeedsFix) topVerdict = ReviewVerdict::NeedsFix;
        if (hasNonWhitespaceW(s.note)) {
            if (!summaryComment.empty()) summaryComment += L"\n\n";
            summaryComment += L"[" + resolveSheetLabel(cfg, s) + L"] " + s.note;
        }
        if (!s.annotatedImagePath.empty()) framePaths.push_back(s.annotatedImagePath);
        if (cfg.hasGrid() && s.frameIndex == 0 && !gridSheetFlags) gridSheetFlags = &s.tileFlags;
    }

    appendResultHeaderJson(oss, cfg, topVerdict, summaryComment, primaryAnnotatedImagePath, framePaths);
    oss << "  \"sheetResults\": [\n";
    for (size_t i = 0; i < completedSheets.size(); ++i) {
        const auto& s = completedSheets[i];
        if (i > 0) oss << ",\n";
        oss << "    {\"frameIndex\": " << s.frameIndex
            << ", \"frameLabel\": " << jsonEscape(wideToUtf8(resolveSheetLabel(cfg, s)))
            << ", \"verdict\": " << jsonEscape(reviewVerdictToString(s.verdict))
            << ", \"note\": " << jsonEscape(wideToUtf8(s.note))
            << ", \"annotatedImagePath\": " << jsonEscape(wideToUtf8(s.annotatedImagePath))
            << ", \"annotationCount\": " << s.annotations.size() << "}";
    }
    oss << (completedSheets.empty() ? "  ],\n" : "\n  ],\n");

    static const std::vector<TileFlag> kEmptyFlags;
    appendTileFlagsJson(oss, cfg, gridSheetFlags ? *gridSheetFlags : kEmptyFlags);
    oss << "  \"annotations\": [\n";
    bool firstAnn = true;
    for (const auto& s : completedSheets) {
        const std::wstring lbl = resolveSheetLabel(cfg, s);
        for (const auto& ann : s.annotations) {
            if (!firstAnn) oss << ",\n";
            firstAnn = false;
            appendAnnotationJson(oss, cfg, s.frameIndex, lbl, ann);
        }
    }
    oss << (firstAnn ? "  ]\n}\n" : "\n  ]\n}\n");
    return oss.str();
}

} // namespace fastsnip
