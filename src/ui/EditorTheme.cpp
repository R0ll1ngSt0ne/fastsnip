#include "ui/EditorTheme.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <dwmapi.h>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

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

void drawVectorIcon(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    IconId icon,
    D2D1_RECT_F box,
    ID2D1Brush* brush) {
    if (!rt || !factory || !brush) return;

    const float cx = (box.left + box.right) * 0.5f;
    const float cy = (box.top + box.bottom) * 0.5f;
    const float s = (box.right - box.left) * 0.5f;
    const float stroke = 1.65f;

    auto drawPath = [&](const D2D1_POINT_2F* pts, size_t count, bool closed, bool filled) {
        if (count < 2) return;
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(factory->CreatePathGeometry(&geo))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(&sink))) return;
        sink->BeginFigure(pts[0], filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        for (size_t i = 1; i < count; ++i) sink->AddLine(pts[i]);
        sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        sink->Close();
        if (filled) rt->FillGeometry(geo.Get(), brush);
        else rt->DrawGeometry(geo.Get(), brush, stroke);
    };

    switch (icon) {
        case IconId::Select: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.45f, cy - s * 0.65f},
                {cx - s * 0.45f, cy + s * 0.55f},
                {cx - s * 0.10f, cy + s * 0.24f},
                {cx + s * 0.16f, cy + s * 0.68f},
                {cx + s * 0.34f, cy + s * 0.56f},
                {cx + s * 0.08f, cy + s * 0.14f},
                {cx + s * 0.48f, cy + s * 0.10f},
            };
            drawPath(pts, 7, true, false);
            break;
        }
        case IconId::Pen: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.65f, cy + s * 0.65f},
                {cx - s * 0.45f, cy + s * 0.15f},
                {cx + s * 0.35f, cy - s * 0.65f},
                {cx + s * 0.65f, cy - s * 0.35f},
                {cx - s * 0.15f, cy + s * 0.45f},
            };
            drawPath(pts, 5, true, false);
            break;
        }
        case IconId::Highlighter: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.55f, cy + s * 0.35f},
                {cx + s * 0.25f, cy - s * 0.60f},
                {cx + s * 0.60f, cy - s * 0.25f},
                {cx - s * 0.20f, cy + s * 0.60f},
            };
            drawPath(pts, 4, true, false);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.65f, cy + s * 0.68f), D2D1::Point2F(cx + s * 0.45f, cy + s * 0.68f), brush, 2.5f);
            break;
        }
        case IconId::Arrow: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.62f, cy + s * 0.62f), D2D1::Point2F(cx + s * 0.55f, cy - s * 0.55f), brush, stroke + 0.2f);
            const D2D1_POINT_2F head[] = {
                {cx + s * 0.05f, cy - s * 0.58f},
                {cx + s * 0.58f, cy - s * 0.58f},
                {cx + s * 0.58f, cy - s * 0.05f},
            };
            drawPath(head, 3, false, false);
            break;
        }
        case IconId::Line: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.62f, cy + s * 0.62f), D2D1::Point2F(cx + s * 0.62f, cy - s * 0.62f), brush, stroke + 0.3f);
            break;
        }
        case IconId::Rect: {
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.62f, cy - s * 0.48f, cx + s * 0.62f, cy + s * 0.48f), brush, stroke);
            break;
        }
        case IconId::Ellipse: {
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), s * 0.62f, s * 0.48f), brush, stroke);
            break;
        }
        case IconId::Text: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.58f, cy - s * 0.56f), D2D1::Point2F(cx + s * 0.58f, cy - s * 0.56f), brush, stroke + 0.4f);
            rt->DrawLine(D2D1::Point2F(cx, cy - s * 0.56f), D2D1::Point2F(cx, cy + s * 0.62f), brush, stroke + 0.4f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.28f, cy + s * 0.62f), D2D1::Point2F(cx + s * 0.28f, cy + s * 0.62f), brush, stroke);
            break;
        }
        case IconId::StepBadge: {
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), s * 0.64f, s * 0.64f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx, cy - s * 0.32f), D2D1::Point2F(cx, cy + s * 0.34f), brush, stroke + 0.2f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.16f, cy - s * 0.16f), D2D1::Point2F(cx, cy - s * 0.32f), brush, stroke);
            break;
        }
        case IconId::Pixelate: {
            const float cell = s * 0.42f;
            for (int r = -1; r <= 1; ++r) {
                for (int c = -1; c <= 1; ++c) {
                    if (((r + c) & 1) == 0) {
                        rt->FillRectangle(
                            D2D1::RectF(cx + c * cell - cell * 0.45f, cy + r * cell - cell * 0.45f,
                                        cx + c * cell + cell * 0.45f, cy + r * cell + cell * 0.45f),
                            brush);
                    }
                }
            }
            break;
        }
        case IconId::CloneStamp: {
            // Crisp geometric rubber-stamp silhouette: round knob handle + flared neck + wide base + ink line
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - s * 0.42f), s * 0.24f, s * 0.24f), brush, stroke);
            const D2D1_POINT_2F neck[] = {
                {cx - s * 0.14f, cy - s * 0.18f},
                {cx - s * 0.22f, cy + s * 0.12f},
                {cx - s * 0.62f, cy + s * 0.12f},
                {cx - s * 0.62f, cy + s * 0.42f},
                {cx + s * 0.62f, cy + s * 0.42f},
                {cx + s * 0.62f, cy + s * 0.12f},
                {cx + s * 0.22f, cy + s * 0.12f},
                {cx + s * 0.14f, cy - s * 0.18f},
            };
            drawPath(neck, 8, false, false);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.56f, cy + s * 0.62f), D2D1::Point2F(cx + s * 0.56f, cy + s * 0.62f), brush, stroke + 0.2f);
            break;
        }
        case IconId::Eraser: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.60f, cy + s * 0.25f},
                {cx + s * 0.05f, cy - s * 0.55f},
                {cx + s * 0.65f, cy - s * 0.05f},
                {cx + s * 0.10f, cy + s * 0.58f},
                {cx - s * 0.35f, cy + s * 0.58f},
            };
            drawPath(pts, 5, true, false);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.45f, cy + s * 0.62f), D2D1::Point2F(cx + s * 0.62f, cy + s * 0.62f), brush, stroke);
            break;
        }
        case IconId::Crop: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.68f, cy - s * 0.35f), D2D1::Point2F(cx + s * 0.38f, cy - s * 0.35f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx + s * 0.38f, cy - s * 0.35f), D2D1::Point2F(cx + s * 0.38f, cy + s * 0.68f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.38f, cy - s * 0.68f), D2D1::Point2F(cx - s * 0.38f, cy + s * 0.35f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.38f, cy + s * 0.35f), D2D1::Point2F(cx + s * 0.68f, cy + s * 0.35f), brush, stroke);
            break;
        }
        case IconId::Tear: {
            // Torn-paper rectangle with jagged bottom edge
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.62f, cy - s * 0.55f},
                {cx + s * 0.62f, cy - s * 0.55f},
                {cx + s * 0.62f, cy + s * 0.25f},
                {cx + s * 0.36f, cy + s * 0.62f},
                {cx + s * 0.12f, cy + s * 0.25f},
                {cx - s * 0.12f, cy + s * 0.62f},
                {cx - s * 0.36f, cy + s * 0.25f},
                {cx - s * 0.62f, cy + s * 0.58f},
            };
            drawPath(pts, 8, true, false);
            break;
        }
        case IconId::Undo: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.22f, cy - s * 0.52f},
                {cx - s * 0.62f, cy - s * 0.18f},
                {cx - s * 0.22f, cy + s * 0.16f},
            };
            drawPath(pts, 3, false, false);
            const D2D1_POINT_2F arc[] = {
                {cx - s * 0.55f, cy - s * 0.18f},
                {cx + s * 0.32f, cy - s * 0.18f},
                {cx + s * 0.58f, cy + s * 0.08f},
                {cx + s * 0.58f, cy + s * 0.42f},
                {cx + s * 0.25f, cy + s * 0.58f},
            };
            drawPath(arc, 5, false, false);
            break;
        }
        case IconId::Redo: {
            const D2D1_POINT_2F pts[] = {
                {cx + s * 0.22f, cy - s * 0.52f},
                {cx + s * 0.62f, cy - s * 0.18f},
                {cx + s * 0.22f, cy + s * 0.16f},
            };
            drawPath(pts, 3, false, false);
            const D2D1_POINT_2F arc[] = {
                {cx + s * 0.55f, cy - s * 0.18f},
                {cx - s * 0.32f, cy - s * 0.18f},
                {cx - s * 0.58f, cy + s * 0.08f},
                {cx - s * 0.58f, cy + s * 0.42f},
                {cx - s * 0.25f, cy + s * 0.58f},
            };
            drawPath(arc, 5, false, false);
            break;
        }
        case IconId::Copy: {
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.22f, cy - s * 0.58f, cx + s * 0.58f, cy + s * 0.32f), brush, stroke);
            const D2D1_POINT_2F back[] = {
                {cx - s * 0.22f, cy - s * 0.28f},
                {cx - s * 0.55f, cy - s * 0.28f},
                {cx - s * 0.55f, cy + s * 0.60f},
                {cx + s * 0.25f, cy + s * 0.60f},
                {cx + s * 0.25f, cy + s * 0.32f},
            };
            drawPath(back, 5, false, false);
            break;
        }
        case IconId::Save: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.58f, cy - s * 0.58f},
                {cx + s * 0.32f, cy - s * 0.58f},
                {cx + s * 0.58f, cy - s * 0.32f},
                {cx + s * 0.58f, cy + s * 0.58f},
                {cx - s * 0.58f, cy + s * 0.58f},
            };
            drawPath(pts, 5, true, false);
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.32f, cy + s * 0.08f, cx + s * 0.32f, cy + s * 0.58f), brush, 1.3f);
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.32f, cy - s * 0.58f, cx + s * 0.16f, cy - s * 0.22f), brush, 1.3f);
            break;
        }
        case IconId::ContactSheet: {
            const float g = s * 0.10f;
            const float c = s * 0.52f;
            rt->DrawRectangle(D2D1::RectF(cx - c, cy - c, cx - g, cy - g), brush, 1.4f);
            rt->DrawRectangle(D2D1::RectF(cx + g, cy - c, cx + c, cy - g), brush, 1.4f);
            rt->DrawRectangle(D2D1::RectF(cx - c, cy + g, cx - g, cy + c), brush, 1.4f);
            rt->DrawRectangle(D2D1::RectF(cx + g, cy + g, cx + c, cy + c), brush, 1.4f);
            break;
        }
        case IconId::SaveAll: {
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.58f, cy - s * 0.35f, cx + s * 0.35f, cy + s * 0.58f), brush, 1.4f);
            const D2D1_POINT_2F top[] = {
                {cx - s * 0.32f, cy - s * 0.35f},
                {cx - s * 0.32f, cy - s * 0.58f},
                {cx + s * 0.58f, cy - s * 0.58f},
                {cx + s * 0.58f, cy + s * 0.32f},
                {cx + s * 0.35f, cy + s * 0.32f},
            };
            drawPath(top, 5, false, false);
            break;
        }
        case IconId::Gif: {
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - s * 0.65f, cy - s * 0.45f, cx + s * 0.65f, cy + s * 0.45f), 3.0f, 3.0f), brush, 1.5f);
            const D2D1_POINT_2F tri[] = {
                {cx - s * 0.16f, cy - s * 0.22f},
                {cx + s * 0.28f, cy},
                {cx - s * 0.16f, cy + s * 0.22f},
            };
            drawPath(tri, 3, true, true);
            break;
        }
        case IconId::Play: {
            const D2D1_POINT_2F tri[] = {
                {cx - s * 0.35f, cy - s * 0.52f},
                {cx + s * 0.52f, cy},
                {cx - s * 0.35f, cy + s * 0.52f},
            };
            drawPath(tri, 3, true, true);
            break;
        }
        case IconId::Pause: {
            rt->FillRectangle(D2D1::RectF(cx - s * 0.42f, cy - s * 0.48f, cx - s * 0.12f, cy + s * 0.48f), brush);
            rt->FillRectangle(D2D1::RectF(cx + s * 0.12f, cy - s * 0.48f, cx + s * 0.42f, cy + s * 0.48f), brush);
            break;
        }
        case IconId::Trash: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.55f, cy - s * 0.42f), D2D1::Point2F(cx + s * 0.55f, cy - s * 0.42f), brush, stroke);
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.38f, cy - s * 0.42f, cx + s * 0.38f, cy + s * 0.60f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.18f, cy - s * 0.60f), D2D1::Point2F(cx + s * 0.18f, cy - s * 0.60f), brush, stroke);
            break;
        }
        case IconId::Grid: {
            const float e = s * 0.58f;
            rt->DrawRectangle(D2D1::RectF(cx - e, cy - e, cx + e, cy + e), brush, 1.3f);
            rt->DrawLine(D2D1::Point2F(cx, cy - e), D2D1::Point2F(cx, cy + e), brush, 1.2f);
            rt->DrawLine(D2D1::Point2F(cx - e, cy), D2D1::Point2F(cx + e, cy), brush, 1.2f);
            break;
        }
        case IconId::Settings: {
            // Crisp geometric gear icon (outer ring + 8 radial teeth + inner hole)
            const float rIn = s * 0.25f;
            const float rMid = s * 0.52f;
            const float rOut = s * 0.72f;
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rIn, rIn), brush, 1.4f);
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rMid, rMid), brush, 1.5f);
            constexpr float kPi = 3.14159265f;
            for (int i = 0; i < 8; ++i) {
                const float a = static_cast<float>(i) * (kPi * 0.25f);
                const float ca = std::cos(a);
                const float sa = std::sin(a);
                rt->DrawLine(
                    D2D1::Point2F(cx + ca * rMid, cy + sa * rMid),
                    D2D1::Point2F(cx + ca * rOut, cy + sa * rOut),
                    brush,
                    2.0f);
            }
            break;
        }
        case IconId::Recents: {
            // Crisp history clock icon
            const float r = s * 0.62f;
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush, 1.5f);
            rt->DrawLine(D2D1::Point2F(cx, cy), D2D1::Point2F(cx, cy - r * 0.58f), brush, 1.6f);
            rt->DrawLine(D2D1::Point2F(cx, cy), D2D1::Point2F(cx + r * 0.48f, cy + r * 0.22f), brush, 1.6f);
            break;
        }
        case IconId::Folder: {
            // Crisp geometric folder silhouette
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.68f, cy - s * 0.48f},
                {cx - s * 0.18f, cy - s * 0.48f},
                {cx - s * 0.02f, cy - s * 0.28f},
                {cx + s * 0.68f, cy - s * 0.28f},
                {cx + s * 0.68f, cy + s * 0.52f},
                {cx - s * 0.68f, cy + s * 0.52f},
            };
            drawPath(pts, 6, true, false);
            break;
        }
        case IconId::ColorPicker: {
            // Crisp eyedropper / pipette silhouette (top-right bulb, collar, tapered tube, tip)
            const D2D1_POINT_2F bulb[] = {
                {cx + s * 0.08f, cy - s * 0.36f},
                {cx + s * 0.34f, cy - s * 0.62f},
                {cx + s * 0.62f, cy - s * 0.34f},
                {cx + s * 0.36f, cy - s * 0.08f},
            };
            drawPath(bulb, 4, true, true);
            // Collar bar perpendicular to shaft
            rt->DrawLine(
                D2D1::Point2F(cx - s * 0.04f, cy - s * 0.42f),
                D2D1::Point2F(cx + s * 0.42f, cy + s * 0.04f),
                brush,
                2.2f);
            // Tapered pipette glass barrel down to bottom-left tip
            const D2D1_POINT_2F barrel[] = {
                {cx + s * 0.02f, cy - s * 0.24f},
                {cx - s * 0.50f, cy + s * 0.28f},
                {cx - s * 0.64f, cy + s * 0.64f},
                {cx - s * 0.28f, cy + s * 0.50f},
                {cx + s * 0.24f, cy - s * 0.02f},
            };
            drawPath(barrel, 5, true, false);
            break;
        }
        case IconId::TransformRegion: {
            // Dashed/framed box with corner squares + top rotation stem & knob
            const float bx = s * 0.56f;
            const float byTop = cy - s * 0.22f;
            const float byBot = cy + s * 0.62f;
            rt->DrawRectangle(D2D1::RectF(cx - bx, byTop, cx + bx, byBot), brush, 1.4f);
            rt->DrawLine(D2D1::Point2F(cx, byTop), D2D1::Point2F(cx, cy - s * 0.58f), brush, 1.4f);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - s * 0.64f), s * 0.16f, s * 0.16f), brush);
            const float h = s * 0.14f;
            rt->FillRectangle(D2D1::RectF(cx - bx - h, byTop - h, cx - bx + h, byTop + h), brush);
            rt->FillRectangle(D2D1::RectF(cx + bx - h, byTop - h, cx + bx + h, byTop + h), brush);
            rt->FillRectangle(D2D1::RectF(cx - bx - h, byBot - h, cx - bx + h, byBot + h), brush);
            rt->FillRectangle(D2D1::RectF(cx + bx - h, byBot - h, cx + bx + h, byBot + h), brush);
            break;
        }
        case IconId::Resize: {
            // Outer frame + diagonal expand arrows
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.62f, cy - s * 0.62f, cx + s * 0.62f, cy + s * 0.62f), brush, 1.35f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.34f, cy + s * 0.34f), D2D1::Point2F(cx + s * 0.34f, cy - s * 0.34f), brush, 1.5f);
            const D2D1_POINT_2F tr[] = {{cx + s * 0.04f, cy - s * 0.36f}, {cx + s * 0.36f, cy - s * 0.36f}, {cx + s * 0.36f, cy - s * 0.04f}};
            const D2D1_POINT_2F bl[] = {{cx - s * 0.04f, cy + s * 0.36f}, {cx - s * 0.36f, cy + s * 0.36f}, {cx - s * 0.36f, cy + s * 0.04f}};
            drawPath(tr, 3, false, false);
            drawPath(bl, 3, false, false);
            break;
        }
        case IconId::RotateCW: {
            const D2D1_POINT_2F arc[] = {
                {cx - s * 0.45f, cy + s * 0.36f},
                {cx - s * 0.56f, cy - s * 0.08f},
                {cx - s * 0.25f, cy - s * 0.52f},
                {cx + s * 0.25f, cy - s * 0.52f},
                {cx + s * 0.54f, cy - s * 0.14f},
            };
            drawPath(arc, 5, false, false);
            const D2D1_POINT_2F head[] = {
                {cx + s * 0.20f, cy - s * 0.14f},
                {cx + s * 0.56f, cy - s * 0.12f},
                {cx + s * 0.56f, cy - s * 0.48f},
            };
            drawPath(head, 3, false, false);
            break;
        }
        case IconId::RotateCCW: {
            const D2D1_POINT_2F arc[] = {
                {cx + s * 0.45f, cy + s * 0.36f},
                {cx + s * 0.56f, cy - s * 0.08f},
                {cx + s * 0.25f, cy - s * 0.52f},
                {cx - s * 0.25f, cy - s * 0.52f},
                {cx - s * 0.54f, cy - s * 0.14f},
            };
            drawPath(arc, 5, false, false);
            const D2D1_POINT_2F head[] = {
                {cx - s * 0.20f, cy - s * 0.14f},
                {cx - s * 0.56f, cy - s * 0.12f},
                {cx - s * 0.56f, cy - s * 0.48f},
            };
            drawPath(head, 3, false, false);
            break;
        }
        case IconId::Rotate180: {
            const D2D1_POINT_2F top[] = {
                {cx - s * 0.52f, cy - s * 0.16f},
                {cx - s * 0.25f, cy - s * 0.54f},
                {cx + s * 0.28f, cy - s * 0.54f},
                {cx + s * 0.52f, cy - s * 0.18f},
            };
            const D2D1_POINT_2F bot[] = {
                {cx + s * 0.52f, cy + s * 0.16f},
                {cx + s * 0.25f, cy + s * 0.54f},
                {cx - s * 0.28f, cy + s * 0.54f},
                {cx - s * 0.52f, cy + s * 0.18f},
            };
            drawPath(top, 4, false, false);
            drawPath(bot, 4, false, false);
            rt->DrawLine(D2D1::Point2F(cx + s * 0.26f, cy - s * 0.20f), D2D1::Point2F(cx + s * 0.54f, cy - s * 0.18f), brush, 1.5f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.26f, cy + s * 0.20f), D2D1::Point2F(cx - s * 0.54f, cy + s * 0.18f), brush, 1.5f);
            break;
        }
        case IconId::FlipH: {
            rt->DrawLine(D2D1::Point2F(cx, cy - s * 0.66f), D2D1::Point2F(cx, cy + s * 0.66f), brush, 1.3f);
            const D2D1_POINT_2F leftTri[] = {{cx - s * 0.20f, cy - s * 0.46f}, {cx - s * 0.66f, cy + s * 0.44f}, {cx - s * 0.20f, cy + s * 0.44f}};
            const D2D1_POINT_2F rightTri[] = {{cx + s * 0.20f, cy - s * 0.46f}, {cx + s * 0.66f, cy + s * 0.44f}, {cx + s * 0.20f, cy + s * 0.44f}};
            drawPath(leftTri, 3, true, true);
            drawPath(rightTri, 3, true, false);
            break;
        }
        case IconId::FlipV: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.66f, cy), D2D1::Point2F(cx + s * 0.66f, cy), brush, 1.3f);
            const D2D1_POINT_2F topTri[] = {{cx - s * 0.46f, cy - s * 0.20f}, {cx + s * 0.46f, cy - s * 0.20f}, {cx - s * 0.46f, cy - s * 0.64f}};
            const D2D1_POINT_2F botTri[] = {{cx - s * 0.46f, cy + s * 0.20f}, {cx + s * 0.46f, cy + s * 0.20f}, {cx - s * 0.46f, cy + s * 0.64f}};
            drawPath(topTri, 3, true, true);
            drawPath(botTri, 3, true, false);
            break;
        }
        case IconId::ResetTransform: {
            const D2D1_POINT_2F arc[] = {
                {cx + s * 0.48f, cy + s * 0.24f},
                {cx + s * 0.12f, cy + s * 0.56f},
                {cx - s * 0.42f, cy + s * 0.36f},
                {cx - s * 0.52f, cy - s * 0.18f},
                {cx - s * 0.12f, cy - s * 0.56f},
                {cx + s * 0.42f, cy - s * 0.36f},
            };
            drawPath(arc, 6, false, false);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), s * 0.14f, s * 0.14f), brush);
            break;
        }
        case IconId::Print: {
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.38f, cy - s * 0.64f, cx + s * 0.38f, cy - s * 0.22f), brush, 1.4f);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - s * 0.64f, cy - s * 0.22f, cx + s * 0.64f, cy + s * 0.30f), 2.0f, 2.0f), brush, 1.5f);
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.36f, cy + s * 0.10f, cx + s * 0.36f, cy + s * 0.62f), brush, 1.4f);
            break;
        }
        case IconId::Info: {
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), s * 0.64f, s * 0.64f), brush, 1.5f);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - s * 0.28f), s * 0.10f, s * 0.10f), brush);
            rt->DrawLine(D2D1::Point2F(cx, cy - s * 0.06f), D2D1::Point2F(cx, cy + s * 0.38f), brush, 1.9f);
            break;
        }
        case IconId::Paste: {
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.52f, cy - s * 0.44f, cx + s * 0.52f, cy + s * 0.64f), brush, 1.45f);
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.24f, cy - s * 0.64f, cx + s * 0.24f, cy - s * 0.34f), brush, 1.45f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.26f, cy + s * 0.04f), D2D1::Point2F(cx + s * 0.26f, cy + s * 0.04f), brush, 1.3f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.26f, cy + s * 0.30f), D2D1::Point2F(cx + s * 0.18f, cy + s * 0.30f), brush, 1.3f);
            break;
        }
        case IconId::Fullscreen: {
            const float e = s * 0.60f;
            const float arm = s * 0.28f;
            const D2D1_POINT_2F tl[] = {{cx - e, cy - e + arm}, {cx - e, cy - e}, {cx - e + arm, cy - e}};
            const D2D1_POINT_2F tr[] = {{cx + e - arm, cy - e}, {cx + e, cy - e}, {cx + e, cy - e + arm}};
            const D2D1_POINT_2F bl[] = {{cx - e, cy + e - arm}, {cx - e, cy + e}, {cx - e + arm, cy + e}};
            const D2D1_POINT_2F br[] = {{cx + e - arm, cy + e}, {cx + e, cy + e}, {cx + e, cy + e - arm}};
            drawPath(tl, 3, false, false);
            drawPath(tr, 3, false, false);
            drawPath(bl, 3, false, false);
            drawPath(br, 3, false, false);
            break;
        }
        case IconId::NewSnip: {
            const float e = s * 0.60f;
            const float arm = s * 0.26f;
            const D2D1_POINT_2F tl[] = {{cx - e, cy - e + arm}, {cx - e, cy - e}, {cx - e + arm, cy - e}};
            const D2D1_POINT_2F tr[] = {{cx + e - arm, cy - e}, {cx + e, cy - e}, {cx + e, cy - e + arm}};
            const D2D1_POINT_2F bl[] = {{cx - e, cy + e - arm}, {cx - e, cy + e}, {cx - e + arm, cy + e}};
            const D2D1_POINT_2F br[] = {{cx + e - arm, cy + e}, {cx + e, cy + e}, {cx + e, cy + e - arm}};
            drawPath(tl, 3, false, false);
            drawPath(tr, 3, false, false);
            drawPath(bl, 3, false, false);
            drawPath(br, 3, false, false);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), s * 0.22f, s * 0.22f), brush);
            break;
        }
        case IconId::ZoomIn: {
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx - s * 0.14f, cy - s * 0.14f), s * 0.46f, s * 0.46f), brush, 1.5f);
            rt->DrawLine(D2D1::Point2F(cx + s * 0.20f, cy + s * 0.20f), D2D1::Point2F(cx + s * 0.62f, cy + s * 0.62f), brush, 1.9f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.34f, cy - s * 0.14f), D2D1::Point2F(cx + s * 0.06f, cy - s * 0.14f), brush, 1.4f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.14f, cy - s * 0.34f), D2D1::Point2F(cx - s * 0.14f, cy + s * 0.06f), brush, 1.4f);
            break;
        }
        case IconId::ZoomOut: {
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx - s * 0.14f, cy - s * 0.14f), s * 0.46f, s * 0.46f), brush, 1.5f);
            rt->DrawLine(D2D1::Point2F(cx + s * 0.20f, cy + s * 0.20f), D2D1::Point2F(cx + s * 0.62f, cy + s * 0.62f), brush, 1.9f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.34f, cy - s * 0.14f), D2D1::Point2F(cx + s * 0.06f, cy - s * 0.14f), brush, 1.4f);
            break;
        }
        case IconId::Zoom100: {
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - s * 0.62f, cy - s * 0.46f, cx + s * 0.62f, cy + s * 0.46f), 2.5f, 2.5f), brush, 1.45f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.30f, cy - s * 0.22f), D2D1::Point2F(cx - s * 0.30f, cy + s * 0.22f), brush, 1.5f);
            rt->DrawLine(D2D1::Point2F(cx + s * 0.30f, cy - s * 0.22f), D2D1::Point2F(cx + s * 0.30f, cy + s * 0.22f), brush, 1.5f);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - s * 0.12f), s * 0.07f, s * 0.07f), brush);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + s * 0.12f), s * 0.07f, s * 0.07f), brush);
            break;
        }
        case IconId::ZoomFit: {
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.60f, cy - s * 0.48f, cx + s * 0.60f, cy + s * 0.48f), brush, 1.4f);
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.30f, cy - s * 0.24f, cx + s * 0.30f, cy + s * 0.24f), brush, 1.3f);
            break;
        }
        case IconId::Keyboard: {
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - s * 0.66f, cy - s * 0.42f, cx + s * 0.66f, cy + s * 0.42f), 2.0f, 2.0f), brush, 1.45f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.36f, cy + s * 0.18f), D2D1::Point2F(cx + s * 0.36f, cy + s * 0.18f), brush, 1.5f);
            for (int k = -2; k <= 2; ++k) {
                rt->FillRectangle(D2D1::RectF(cx + k * s * 0.22f - 1.0f, cy - s * 0.16f, cx + k * s * 0.22f + 1.0f, cy - s * 0.02f), brush);
            }
            break;
        }
        case IconId::Update: {
            const D2D1_POINT_2F arc[] = {
                {cx - s * 0.50f, cy - s * 0.12f},
                {cx - s * 0.14f, cy - s * 0.54f},
                {cx + s * 0.42f, cy - s * 0.36f},
                {cx + s * 0.52f, cy + s * 0.18f},
                {cx + s * 0.12f, cy + s * 0.54f},
                {cx - s * 0.40f, cy + s * 0.38f},
            };
            drawPath(arc, 6, false, false);
            rt->DrawLine(D2D1::Point2F(cx, cy - s * 0.24f), D2D1::Point2F(cx, cy + s * 0.22f), brush, 1.6f);
            const D2D1_POINT_2F tip[] = {{cx - s * 0.20f, cy - s * 0.04f}, {cx, cy - s * 0.26f}, {cx + s * 0.20f, cy - s * 0.04f}};
            drawPath(tip, 3, false, false);
            break;
        }
        case IconId::CloseIcon: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.48f, cy - s * 0.48f), D2D1::Point2F(cx + s * 0.48f, cy + s * 0.48f), brush, 1.7f);
            rt->DrawLine(D2D1::Point2F(cx + s * 0.48f, cy - s * 0.48f), D2D1::Point2F(cx - s * 0.48f, cy + s * 0.48f), brush, 1.7f);
            break;
        }
        case IconId::SelectAllIcon: {
            const float e = s * 0.58f;
            rt->DrawRectangle(D2D1::RectF(cx - e, cy - e, cx + e, cy + e), brush, 1.3f);
            rt->FillRectangle(D2D1::RectF(cx - e * 0.48f, cy - e * 0.48f, cx + e * 0.48f, cy + e * 0.48f), brush);
            break;
        }
        case IconId::ArrowLeft: {
            const D2D1_POINT_2F chev[] = {{cx + s * 0.25f, cy - s * 0.48f}, {cx - s * 0.28f, cy}, {cx + s * 0.25f, cy + s * 0.48f}};
            drawPath(chev, 3, false, false);
            break;
        }
        case IconId::ArrowRight: {
            const D2D1_POINT_2F chev[] = {{cx - s * 0.25f, cy - s * 0.48f}, {cx + s * 0.28f, cy}, {cx - s * 0.25f, cy + s * 0.48f}};
            drawPath(chev, 3, false, false);
            break;
        }
        case IconId::Layers: {
            const D2D1_POINT_2F top[] = {
                {cx, cy - s * 0.62f},
                {cx + s * 0.66f, cy - s * 0.24f},
                {cx, cy + s * 0.12f},
                {cx - s * 0.66f, cy - s * 0.24f},
            };
            drawPath(top, 4, true, false);
            const D2D1_POINT_2F mid[] = {
                {cx - s * 0.66f, cy + s * 0.06f},
                {cx, cy + s * 0.40f},
                {cx + s * 0.66f, cy + s * 0.06f},
            };
            drawPath(mid, 3, false, false);
            const D2D1_POINT_2F bot[] = {
                {cx - s * 0.66f, cy + s * 0.34f},
                {cx, cy + s * 0.66f},
                {cx + s * 0.66f, cy + s * 0.34f},
            };
            drawPath(bot, 3, false, false);
            break;
        }
        case IconId::Eye:
        case IconId::EyeOff: {
            const D2D1_POINT_2F topArc[] = {
                {cx - s * 0.68f, cy},
                {cx - s * 0.30f, cy - s * 0.38f},
                {cx, cy - s * 0.44f},
                {cx + s * 0.30f, cy - s * 0.38f},
                {cx + s * 0.68f, cy},
            };
            const D2D1_POINT_2F botArc[] = {
                {cx - s * 0.68f, cy},
                {cx - s * 0.30f, cy + s * 0.38f},
                {cx, cy + s * 0.44f},
                {cx + s * 0.30f, cy + s * 0.38f},
                {cx + s * 0.68f, cy},
            };
            drawPath(topArc, 5, false, false);
            drawPath(botArc, 5, false, false);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), s * 0.20f, s * 0.20f), brush);
            if (icon == IconId::EyeOff) {
                rt->DrawLine(
                    D2D1::Point2F(cx - s * 0.58f, cy + s * 0.54f),
                    D2D1::Point2F(cx + s * 0.58f, cy - s * 0.54f),
                    brush, stroke + 0.25f);
            }
            break;
        }
        case IconId::MoveUp: {
            rt->DrawLine(D2D1::Point2F(cx, cy + s * 0.52f), D2D1::Point2F(cx, cy - s * 0.44f), brush, stroke);
            const D2D1_POINT_2F tip[] = {
                {cx - s * 0.38f, cy - s * 0.08f},
                {cx, cy - s * 0.50f},
                {cx + s * 0.38f, cy - s * 0.08f},
            };
            drawPath(tip, 3, false, false);
            break;
        }
        case IconId::MoveDown: {
            rt->DrawLine(D2D1::Point2F(cx, cy - s * 0.52f), D2D1::Point2F(cx, cy + s * 0.44f), brush, stroke);
            const D2D1_POINT_2F tip[] = {
                {cx - s * 0.38f, cy + s * 0.08f},
                {cx, cy + s * 0.50f},
                {cx + s * 0.38f, cy + s * 0.08f},
            };
            drawPath(tip, 3, false, false);
            break;
        }
        case IconId::Lock: {
            const D2D1_ROUNDED_RECT body = D2D1::RoundedRect(
                D2D1::RectF(cx - s * 0.48f, cy - s * 0.05f, cx + s * 0.48f, cy + s * 0.60f), 2.0f, 2.0f);
            rt->DrawRoundedRectangle(body, brush, stroke);
            const D2D1_POINT_2F shackle[] = {
                {cx - s * 0.28f, cy - s * 0.05f},
                {cx - s * 0.28f, cy - s * 0.42f},
                {cx - s * 0.14f, cy - s * 0.58f},
                {cx + s * 0.14f, cy - s * 0.58f},
                {cx + s * 0.28f, cy - s * 0.42f},
                {cx + s * 0.28f, cy - s * 0.05f},
            };
            drawPath(shackle, 6, false, false);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + s * 0.26f), s * 0.10f, s * 0.10f), brush);
            break;
        }
        case IconId::Sidebar: {
            rt->DrawRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(cx - s * 0.64f, cy - s * 0.52f, cx + s * 0.64f, cy + s * 0.52f), 2.0f, 2.0f),
                brush, stroke);
            rt->DrawLine(
                D2D1::Point2F(cx - s * 0.20f, cy - s * 0.52f),
                D2D1::Point2F(cx - s * 0.20f, cy + s * 0.52f),
                brush, stroke);
            break;
        }
        case IconId::Search: {
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx - s * 0.14f, cy - s * 0.14f), s * 0.44f, s * 0.44f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx + s * 0.18f, cy + s * 0.18f), D2D1::Point2F(cx + s * 0.60f, cy + s * 0.60f), brush, stroke + 0.35f);
            break;
        }
        case IconId::Bookmark: {
            const D2D1_POINT_2F ribbon[] = {
                {cx - s * 0.42f, cy - s * 0.60f},
                {cx + s * 0.42f, cy - s * 0.60f},
                {cx + s * 0.42f, cy + s * 0.60f},
                {cx, cy + s * 0.26f},
                {cx - s * 0.42f, cy + s * 0.60f},
            };
            drawPath(ribbon, 5, true, false);
            break;
        }
        case IconId::SinglePage: {
            rt->DrawRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(cx - s * 0.46f, cy - s * 0.60f, cx + s * 0.46f, cy + s * 0.60f), 1.8f, 1.8f),
                brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.24f, cy - s * 0.22f), D2D1::Point2F(cx + s * 0.24f, cy - s * 0.22f), brush, 1.2f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.24f, cy + s * 0.04f), D2D1::Point2F(cx + s * 0.24f, cy + s * 0.04f), brush, 1.2f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.24f, cy + s * 0.30f), D2D1::Point2F(cx + s * 0.12f, cy + s * 0.30f), brush, 1.2f);
            break;
        }
        case IconId::ContinuousScroll: {
            rt->DrawRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(cx - s * 0.46f, cy - s * 0.66f, cx + s * 0.46f, cy - s * 0.06f), 1.5f, 1.5f),
                brush, stroke);
            rt->DrawRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(cx - s * 0.46f, cy + s * 0.08f, cx + s * 0.46f, cy + s * 0.66f), 1.5f, 1.5f),
                brush, stroke);
            break;
        }
        case IconId::TwoPageSpread: {
            rt->DrawRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(cx - s * 0.66f, cy - s * 0.50f, cx - s * 0.04f, cy + s * 0.50f), 1.5f, 1.5f),
                brush, stroke);
            rt->DrawRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(cx + s * 0.04f, cy - s * 0.50f, cx + s * 0.66f, cy + s * 0.50f), 1.5f, 1.5f),
                brush, stroke);
            break;
        }
        case IconId::FitWidth: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.62f, cy - s * 0.48f), D2D1::Point2F(cx - s * 0.62f, cy + s * 0.48f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx + s * 0.62f, cy - s * 0.48f), D2D1::Point2F(cx + s * 0.62f, cy + s * 0.48f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.38f, cy), D2D1::Point2F(cx + s * 0.38f, cy), brush, stroke);
            const D2D1_POINT_2F lTip[] = {{cx - s * 0.22f, cy - s * 0.22f}, {cx - s * 0.42f, cy}, {cx - s * 0.22f, cy + s * 0.22f}};
            const D2D1_POINT_2F rTip[] = {{cx + s * 0.22f, cy - s * 0.22f}, {cx + s * 0.42f, cy}, {cx + s * 0.22f, cy + s * 0.22f}};
            drawPath(lTip, 3, false, false);
            drawPath(rTip, 3, false, false);
            break;
        }
        case IconId::Moon: {
            const D2D1_POINT_2F crescent[] = {
                {cx + s * 0.14f, cy - s * 0.56f},
                {cx - s * 0.36f, cy - s * 0.36f},
                {cx - s * 0.52f, cy + s * 0.08f},
                {cx - s * 0.24f, cy + s * 0.52f},
                {cx + s * 0.30f, cy + s * 0.54f},
                {cx + s * 0.56f, cy + s * 0.24f},
                {cx + s * 0.18f, cy + s * 0.24f},
                {cx - s * 0.06f, cy - s * 0.02f},
                {cx - s * 0.02f, cy - s * 0.36f},
            };
            drawPath(crescent, 9, true, false);
            break;
        }
        case IconId::PdfDoc: {
            const D2D1_POINT_2F sheet[] = {
                {cx - s * 0.48f, cy - s * 0.62f},
                {cx + s * 0.16f, cy - s * 0.62f},
                {cx + s * 0.48f, cy - s * 0.30f},
                {cx + s * 0.48f, cy + s * 0.62f},
                {cx - s * 0.48f, cy + s * 0.62f},
            };
            drawPath(sheet, 5, true, false);
            const D2D1_POINT_2F fold[] = {
                {cx + s * 0.16f, cy - s * 0.62f},
                {cx + s * 0.16f, cy - s * 0.30f},
                {cx + s * 0.48f, cy - s * 0.30f},
            };
            drawPath(fold, 3, false, false);
            break;
        }
    }
}

} // namespace fastsnip
