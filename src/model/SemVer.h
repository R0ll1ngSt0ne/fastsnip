#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace fastsnip {

struct SemVer {
    int major = 0;
    int minor = 0;
    int patch = 0;

    bool operator==(const SemVer& o) const noexcept {
        return major == o.major && minor == o.minor && patch == o.patch;
    }

    bool operator>(const SemVer& o) const noexcept {
        if (major != o.major) return major > o.major;
        if (minor != o.minor) return minor > o.minor;
        return patch > o.patch;
    }

    bool operator<(const SemVer& o) const noexcept {
        return o > *this;
    }

    std::wstring toString() const {
        return std::to_wstring(major) + L"." + std::to_wstring(minor) + L"." + std::to_wstring(patch);
    }

    static std::optional<SemVer> parse(std::wstring_view text) noexcept {
        while (!text.empty() && (text.front() == L' ' || text.front() == L'\t')) {
            text.remove_prefix(1);
        }
        if (!text.empty() && (text.front() == L'v' || text.front() == L'V')) {
            text.remove_prefix(1);
        }
        if (text.empty() || text.front() < L'0' || text.front() > L'9') {
            return std::nullopt;
        }

        auto readPart = [&](int& out) -> bool {
            if (text.empty() || text.front() < L'0' || text.front() > L'9') return false;
            int val = 0;
            while (!text.empty() && text.front() >= L'0' && text.front() <= L'9') {
                val = val * 10 + (text.front() - L'0');
                if (val > 100000) return false;
                text.remove_prefix(1);
            }
            out = val;
            return true;
        };

        SemVer v{};
        if (!readPart(v.major)) return std::nullopt;
        if (text.empty() || text.front() != L'.') return std::nullopt;
        text.remove_prefix(1);
        if (!readPart(v.minor)) return std::nullopt;
        if (!text.empty() && text.front() == L'.') {
            text.remove_prefix(1);
            if (!readPart(v.patch)) return std::nullopt;
        }
        return v;
    }

    // Parses tag version from GitHub redirect Location header:
    // e.g. "https://github.com/R0ll1ngSt0ne/fastsnip/releases/tag/v1.1.0"
    static std::optional<SemVer> parseFromReleaseUrl(std::wstring_view locationUrl) noexcept {
        constexpr std::wstring_view kMarker = L"/releases/tag/";
        const size_t pos = locationUrl.find(kMarker);
        if (pos == std::wstring_view::npos) return std::nullopt;

        std::wstring_view tag = locationUrl.substr(pos + kMarker.size());
        const size_t end = tag.find_first_of(L"/?#");
        if (end != std::wstring_view::npos) {
            tag = tag.substr(0, end);
        }
        return parse(tag);
    }

    // Returns true if an automatic update check should run (default 24h interval).
    static bool isUpdateCheckDue(
        int64_t lastCheckEpochSec,
        int64_t nowEpochSec,
        int64_t intervalSec = 86400) noexcept {
        if (lastCheckEpochSec <= 0) return true;
        if (nowEpochSec < lastCheckEpochSec) return true; // handle backward clock adjustment
        return (nowEpochSec - lastCheckEpochSec) >= intervalSec;
    }
};

} // namespace fastsnip
