#include "ui/EditorTheme.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <dwmapi.h>
#include <wrl/client.h>

namespace fastsnip {

namespace {

constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;

std::atomic<int> g_activeThemeMode{static_cast<int>(ThemeMode::System)};
std::atomic<bool> g_activeIsDark{true};
std::atomic<bool> g_themeInitialized{false};

float linearizeSrgb(float c) noexcept {
    c = std::clamp(c, 0.0f, 1.0f);
    return (c <= 0.03928f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float relativeLuminance(D2D1_COLOR_F c) noexcept {
    return 0.2126f * linearizeSrgb(c.r) + 0.7152f * linearizeSrgb(c.g) + 0.0722f * linearizeSrgb(c.b);
}

UiPalette makeDarkPalette() noexcept {
    UiPalette p{};
    p.isDark = true;

    p.windowBg = {0.09f, 0.10f, 0.13f, 1.0f};
    p.barBg = {0.12f, 0.14f, 0.18f, 1.0f};
    p.subBarBg = {0.10f, 0.12f, 0.16f, 1.0f};
    p.cardBg = {0.115f, 0.135f, 0.175f, 1.0f};
    p.inputBg = {0.08f, 0.10f, 0.14f, 1.0f};
    p.pillBg = {0.15f, 0.175f, 0.225f, 1.0f};
    p.rowHoverBg = {0.16f, 0.19f, 0.25f, 0.85f};
    p.btnBg = {0.16f, 0.185f, 0.24f, 1.0f};
    p.btnHover = {0.20f, 0.24f, 0.31f, 1.0f};
    p.btnActive = {0.10f, 0.41f, 0.72f, 1.0f};
    p.sidebarActiveBg = {0.14f, 0.25f, 0.38f, 1.0f};

    p.border = {0.22f, 0.25f, 0.32f, 1.0f};
    p.subtleLine = {0.20f, 0.23f, 0.30f, 0.60f};

    p.accent = {0.22f, 0.75f, 1.0f, 1.0f};
    p.primaryBtn = {0.06f, 0.37f, 0.72f, 1.0f};
    p.primaryBtnHover = {0.09f, 0.45f, 0.82f, 1.0f};
    p.toggleTrackOff = {0.24f, 0.27f, 0.34f, 1.0f};
    p.toggleThumb = {1.0f, 1.0f, 1.0f, 1.0f};
    p.scrollbarThumb = {0.45f, 0.52f, 0.64f, 0.55f};

    p.text = {0.93f, 0.95f, 0.98f, 1.0f};
    p.mutedText = {0.64f, 0.70f, 0.80f, 1.0f};
    p.textOnAccent = {1.0f, 1.0f, 1.0f, 1.0f};

    p.success = {0.18f, 0.78f, 0.45f, 1.0f};
    p.toastBg = {0.06f, 0.15f, 0.11f, 0.95f};
    p.toastText = {0.93f, 0.97f, 0.95f, 1.0f};
    p.tooltipBg = {0.05f, 0.07f, 0.11f, 0.96f};
    p.tooltipText = {0.94f, 0.96f, 0.99f, 1.0f};
    p.badgeBg = {0.05f, 0.07f, 0.11f, 0.86f};
    p.badgeText = {0.96f, 0.97f, 1.0f, 1.0f};
    p.dangerBg = {0.84f, 0.22f, 0.24f, 0.94f};
    p.reviewBannerBg = {0.11f, 0.14f, 0.20f, 1.0f};
    p.pausedBannerBg = {0.18f, 0.14f, 0.08f, 1.0f};
    p.reviewNeutralBtn = {0.18f, 0.20f, 0.25f, 1.0f};
    p.reviewNeutralHover = {0.24f, 0.28f, 0.36f, 1.0f};
    p.reviewChipBg = {0.15f, 0.18f, 0.24f, 1.0f};
    p.reviewChipHover = {0.24f, 0.29f, 0.38f, 1.0f};
    p.reviewApproveBg = {0.08f, 0.45f, 0.26f, 1.0f};
    p.reviewApproveHover = {0.10f, 0.50f, 0.29f, 1.0f};
    p.reviewCancelHover = {0.36f, 0.22f, 0.24f, 1.0f};

    p.checkerLight = {0.22f, 0.24f, 0.28f, 1.0f};
    p.checkerDark = {0.16f, 0.18f, 0.22f, 1.0f};
    p.canvasShadow = {0.0f, 0.0f, 0.0f, 0.35f};
    p.gripLight = {0.62f, 0.68f, 0.78f, 0.85f};
    p.gripDark = {0.05f, 0.06f, 0.09f, 0.85f};
    p.swatchActiveRing = {1.0f, 1.0f, 1.0f, 1.0f};
    return p;
}

UiPalette makeLightPalette() noexcept {
    UiPalette p{};
    p.isDark = false;

    p.windowBg = {0.922f, 0.941f, 0.965f, 1.0f};        // #EBF0F6 cool workspace canvas
    p.barBg = {1.0f, 1.0f, 1.0f, 1.0f};                  // #FFFFFF primary chrome
    p.subBarBg = {0.965f, 0.973f, 0.984f, 1.0f};         // #F6F8FB sub-toolbar & status bar
    p.cardBg = {1.0f, 1.0f, 1.0f, 1.0f};                 // #FFFFFF settings cards
    p.inputBg = {0.945f, 0.961f, 0.976f, 1.0f};          // #F1F5F9 path box / keycap / thumb slot
    p.pillBg = {0.918f, 0.937f, 0.965f, 1.0f};           // #EAEFF6 segmented unselected
    p.rowHoverBg = {0.925f, 0.949f, 0.976f, 0.95f};      // subtle row hover
    p.btnBg = {0.925f, 0.945f, 0.969f, 1.0f};            // #ECF1F7 secondary button
    p.btnHover = {0.851f, 0.890f, 0.937f, 1.0f};         // #D9E3EF hover
    p.btnActive = {0.024f, 0.408f, 0.678f, 1.0f};        // #0668AD high-contrast active blue (>= 5.8:1 with white)
    p.sidebarActiveBg = {0.863f, 0.929f, 0.984f, 1.0f};  // #DCEDFB soft sky active nav pill

    p.border = {0.784f, 0.824f, 0.875f, 1.0f};           // #C8D2DF crisp slate border
    p.subtleLine = {0.875f, 0.902f, 0.933f, 1.0f};       // #DFE6EE hairline divider

    p.accent = {0.012f, 0.412f, 0.631f, 1.0f};           // #0369A1 (>= 5.9:1 on white!)
    p.primaryBtn = {0.035f, 0.412f, 0.761f, 1.0f};       // #0969C2 (>= 5.4:1 with white)
    p.primaryBtnHover = {0.024f, 0.337f, 0.647f, 1.0f};  // #0656A5 (>= 7.3:1 with white)
    p.toggleTrackOff = {0.580f, 0.639f, 0.722f, 1.0f};   // #94A3B8 clear off-state pill
    p.toggleThumb = {1.0f, 1.0f, 1.0f, 1.0f};
    p.scrollbarThumb = {0.580f, 0.639f, 0.722f, 0.75f};

    p.text = {0.059f, 0.090f, 0.165f, 1.0f};             // #0F172A deep slate ink (17.8:1 on white)
    p.mutedText = {0.278f, 0.333f, 0.412f, 1.0f};        // #475569 slate secondary (7.6:1 on white)
    p.textOnAccent = {1.0f, 1.0f, 1.0f, 1.0f};

    p.success = {0.020f, 0.588f, 0.412f, 1.0f};          // #059669 emerald
    p.toastBg = {0.925f, 0.992f, 0.961f, 0.97f};         // #ECFDF5 soft mint toast
    p.toastText = {0.024f, 0.306f, 0.231f, 1.0f};        // #064E3B deep emerald ink (9.4:1)
    p.tooltipBg = {1.0f, 1.0f, 1.0f, 0.98f};
    p.tooltipText = {0.059f, 0.090f, 0.165f, 1.0f};
    p.badgeBg = {0.06f, 0.09f, 0.16f, 0.84f};            // high-contrast scrim over screenshot thumbnails
    p.badgeText = {1.0f, 1.0f, 1.0f, 1.0f};
    p.dangerBg = {0.82f, 0.19f, 0.22f, 0.95f};
    p.reviewBannerBg = {0.910f, 0.941f, 0.988f, 1.0f};   // #E8F0FC cool blue review strip
    p.pausedBannerBg = {0.996f, 0.953f, 0.780f, 1.0f};   // #FEF3C7 warm amber paused strip
    p.reviewNeutralBtn = {0.890f, 0.918f, 0.957f, 1.0f};
    p.reviewNeutralHover = {0.820f, 0.863f, 0.922f, 1.0f};
    p.reviewChipBg = {0.965f, 0.976f, 0.992f, 1.0f};
    p.reviewChipHover = {0.863f, 0.910f, 0.969f, 1.0f};
    p.reviewApproveBg = {0.067f, 0.490f, 0.275f, 1.0f};  // #117D46 (>= 5.1:1 with white)
    p.reviewApproveHover = {0.047f, 0.400f, 0.220f, 1.0f};
    p.reviewCancelHover = {0.965f, 0.835f, 0.843f, 1.0f};

    p.checkerLight = {0.949f, 0.961f, 0.976f, 1.0f};
    p.checkerDark = {0.855f, 0.882f, 0.918f, 1.0f};
    p.canvasShadow = {0.06f, 0.09f, 0.16f, 0.16f};
    p.gripLight = {0.42f, 0.48f, 0.56f, 0.85f};
    p.gripDark = {1.0f, 1.0f, 1.0f, 0.90f};
    p.swatchActiveRing = {0.059f, 0.090f, 0.165f, 1.0f};
    return p;
}

void ensureThemeInitialized() noexcept {
    if (!g_themeInitialized.exchange(true, std::memory_order_acq_rel)) {
        const ThemeMode m = static_cast<ThemeMode>(g_activeThemeMode.load(std::memory_order_acquire));
        g_activeIsDark.store(EditorPalette::resolveIsDark(m, EditorPalette::querySystemPrefersLight()), std::memory_order_release);
    }
}

} // namespace

const UiPalette& EditorPalette::darkPalette() noexcept {
    static const UiPalette kDark = makeDarkPalette();
    return kDark;
}

const UiPalette& EditorPalette::lightPalette() noexcept {
    static const UiPalette kLight = makeLightPalette();
    return kLight;
}

const UiPalette& EditorPalette::paletteFor(bool isDark) noexcept {
    return isDark ? darkPalette() : lightPalette();
}

bool EditorPalette::querySystemPrefersLight() noexcept {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0,
            KEY_READ,
            &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD val = 0;
    DWORD sz = sizeof(val);
    DWORD type = 0;
    const LONG rc = RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, &type, reinterpret_cast<BYTE*>(&val), &sz);
    RegCloseKey(hKey);
    return (rc == ERROR_SUCCESS && type == REG_DWORD && val != 0);
}

bool EditorPalette::resolveIsDark(ThemeMode mode, bool systemPrefersLight) noexcept {
    switch (mode) {
        case ThemeMode::Light: return false;
        case ThemeMode::Dark: return true;
        case ThemeMode::System:
        default: return !systemPrefersLight;
    }
}

ThemeMode EditorPalette::activeThemeMode() noexcept {
    ensureThemeInitialized();
    return static_cast<ThemeMode>(g_activeThemeMode.load(std::memory_order_acquire));
}

bool EditorPalette::isDark() noexcept {
    ensureThemeInitialized();
    return g_activeIsDark.load(std::memory_order_acquire);
}

const UiPalette& EditorPalette::current() noexcept {
    return paletteFor(isDark());
}

bool EditorPalette::setActiveThemeMode(ThemeMode mode) noexcept {
    g_themeInitialized.store(true, std::memory_order_release);
    g_activeThemeMode.store(static_cast<int>(mode), std::memory_order_release);
    const bool nextDark = resolveIsDark(mode, querySystemPrefersLight());
    const bool prevDark = g_activeIsDark.exchange(nextDark, std::memory_order_acq_rel);
    return nextDark != prevDark;
}

bool EditorPalette::refreshFromSystem() noexcept {
    const ThemeMode mode = activeThemeMode();
    const bool nextDark = resolveIsDark(mode, querySystemPrefersLight());
    const bool prevDark = g_activeIsDark.exchange(nextDark, std::memory_order_acq_rel);
    return nextDark != prevDark;
}

void EditorPalette::applyWindowTitleBarTheme(HWND hwnd) noexcept {
    if (!hwnd) return;
    const BOOL dark = isDark() ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
    if (IsWindowVisible(hwnd)) {
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

float EditorPalette::contrastRatio(D2D1_COLOR_F a, D2D1_COLOR_F b) noexcept {
    const float la = relativeLuminance(a);
    const float lb = relativeLuminance(b);
    const float hi = std::max(la, lb);
    const float lo = std::min(la, lb);
    return (hi + 0.05f) / (lo + 0.05f);
}

void drawTooltipBubble(
    ID2D1RenderTarget* rt,
    IDWriteFactory* dwrite,
    const std::wstring& text,
    float preferredLeft,
    float preferredTop,
    float windowWidth) {
    if (!rt || !dwrite || text.empty()) return;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt;
    if (FAILED(dwrite->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"en-us", &fmt)) || !fmt) {
        return;
    }
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dwrite->CreateTextLayout(
            text.c_str(), static_cast<UINT32>(text.size()), fmt.Get(), 460.0f, 28.0f, &layout)) || !layout) {
        return;
    }
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);

    const float tipW = std::ceil(m.width) + 16.0f;
    const float tipH = 22.0f;
    const float tx = std::clamp(preferredLeft, 8.0f, std::max(8.0f, windowWidth - tipW - 8.0f));
    const float ty = std::max(4.0f, preferredTop);
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(tx, ty, tx + tipW, ty + tipH), 5.0f, 5.0f);

    const auto& pal = EditorPalette::current();
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> bg, border, fg;
    rt->CreateSolidColorBrush(pal.tooltipBg, &bg);
    rt->CreateSolidColorBrush(pal.accent, &border);
    rt->CreateSolidColorBrush(pal.tooltipText, &fg);
    rt->FillRoundedRectangle(rr, bg.Get());
    rt->DrawRoundedRectangle(rr, border.Get(), 1.0f);
    rt->DrawTextLayout(D2D1::Point2F(tx + 8.0f, ty + 3.0f), layout.Get(), fg.Get());
}

} // namespace fastsnip
