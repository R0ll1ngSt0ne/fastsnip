#include "ui/ScaleSliderControl.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace fastsnip {

namespace {

constexpr wchar_t kSliderClassName[] = L"FastSnipScaleSliderClass";
constexpr int kPadX = 14;
constexpr int kTrackY = 14;
constexpr int kTrackH = 5;
constexpr int kThumbRadius = 7;
constexpr float kMagneticSnapPx = 8.0f;

struct SliderState {
    int percent = 100;
    int controlId = 0;
    bool darkMode = false;
    bool dragging = false;
    bool hovering = false;
    bool altHeld = false;
    HFONT tickFont = nullptr;
};

int trackLeft(const RECT& rc) noexcept { return rc.left + kPadX; }
int trackRight(const RECT& rc) noexcept { return std::max(trackLeft(rc) + 20, static_cast<int>(rc.right) - kPadX); }

int percentToX(int percent, const RECT& rc) noexcept {
    const int l = trackLeft(rc);
    const int r = trackRight(rc);
    const double t = ScaleSliderControl::percentToNorm(static_cast<double>(percent));
    return l + static_cast<int>(std::round(t * static_cast<double>(r - l)));
}

void notifyParentChanged(HWND hwnd, const SliderState& st) {
    HWND parent = GetParent(hwnd);
    if (parent) {
        SendMessageW(
            parent,
            WM_COMMAND,
            MAKEWPARAM(static_cast<WORD>(st.controlId), ScaleSliderControl::kNotifyChanged),
            reinterpret_cast<LPARAM>(hwnd));
    }
}

void paintSlider(HWND hwnd, HDC hdc, const SliderState& st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int w = std::max(1, static_cast<int>(rc.right - rc.left));
    const int h = std::max(1, static_cast<int>(rc.bottom - rc.top));

    // Double-buffer for flicker-free dragging
    HDC memDc = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    const bool freeDrag = st.altHeld || ((GetKeyState(VK_MENU) & 0x8000) != 0);
    const COLORREF bgCol = st.darkMode ? RGB(28, 33, 43) : RGB(246, 248, 251);
    const COLORREF trackCol = st.darkMode ? RGB(56, 65, 82) : RGB(208, 217, 230);
    const COLORREF fillCol = freeDrag
        ? (st.darkMode ? RGB(250, 191, 36) : RGB(217, 119, 6))
        : (st.darkMode ? RGB(56, 189, 248) : RGB(10, 120, 214));
    const COLORREF tickCol = freeDrag
        ? (st.darkMode ? RGB(66, 74, 90) : RGB(202, 212, 226))
        : (st.darkMode ? RGB(106, 120, 144) : RGB(148, 163, 184));
    const COLORREF textCol = st.darkMode ? RGB(164, 178, 198) : RGB(75, 90, 114);
    const COLORREF activeTextCol = st.darkMode ? RGB(236, 241, 248) : RGB(15, 23, 42);
    const COLORREF thumbFill = st.darkMode ? RGB(240, 246, 252) : RGB(255, 255, 255);

    HBRUSH bgBr = CreateSolidBrush(bgCol);
    FillRect(memDc, &rc, bgBr);
    DeleteObject(bgBr);

    const int tl = trackLeft(rc);
    const int tr = trackRight(rc);
    const int thumbX = std::clamp(percentToX(st.percent, rc), tl, tr);

    // Track groove (unfilled + active filled left segment)
    HBRUSH trackBr = CreateSolidBrush(trackCol);
    HPEN nullPen = static_cast<HPEN>(GetStockObject(NULL_PEN));
    HGDIOBJ oldPen = SelectObject(memDc, nullPen);
    HGDIOBJ oldBr = SelectObject(memDc, trackBr);
    RoundRect(memDc, tl, kTrackY - kTrackH / 2, tr + 1, kTrackY + kTrackH / 2 + 1, 5, 5);
    DeleteObject(trackBr);

    HBRUSH fillBr = CreateSolidBrush(fillCol);
    SelectObject(memDc, fillBr);
    if (thumbX > tl) {
        RoundRect(memDc, tl, kTrackY - kTrackH / 2, thumbX + 1, kTrackY + kTrackH / 2 + 1, 5, 5);
    }
    DeleteObject(fillBr);

    // Preset snap ticks + crisp clickable labels underneath
    HPEN tickPen = CreatePen(PS_SOLID, 1, tickCol);
    HPEN activeTickPen = CreatePen(PS_SOLID, 2, fillCol);
    SetBkMode(memDc, TRANSPARENT);
    HGDIOBJ oldFont = st.tickFont ? SelectObject(memDc, st.tickFont) : nullptr;

    for (int preset : ScaleSliderControl::kPresetPercents) {
        const int px = percentToX(preset, rc);
        const bool isCurrent = (st.percent == preset);
        SelectObject(memDc, isCurrent ? activeTickPen : tickPen);
        MoveToEx(memDc, px, kTrackY + 6, nullptr);
        LineTo(memDc, px, kTrackY + (preset == 100 ? 13 : 11));

        // Keep labels uncluttered: show 25, 50, 75, 100, 150, 200, 300, 400 (compact without '%' except 100% or all compact)
        std::wstring lbl = std::to_wstring(preset) + L"%";
        SetTextColor(memDc, isCurrent ? activeTextCol : textCol);
        RECT lr{px - 20, kTrackY + 14, px + 20, h};
        DrawTextW(memDc, lbl.c_str(), static_cast<int>(lbl.size()), &lr, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOCLIP);
    }
    if (oldFont) SelectObject(memDc, oldFont);
    DeleteObject(tickPen);
    DeleteObject(activeTickPen);

    // Thumb circle with crisp accent ring
    HPEN thumbPen = CreatePen(PS_SOLID, (st.dragging || st.hovering) ? 3 : 2, fillCol);
    HBRUSH thumbBr = CreateSolidBrush(thumbFill);
    SelectObject(memDc, thumbPen);
    SelectObject(memDc, thumbBr);
    const int rad = st.dragging ? (kThumbRadius + 1) : kThumbRadius;
    Ellipse(memDc, thumbX - rad, kTrackY - rad, thumbX + rad + 1, kTrackY + rad + 1);
    DeleteObject(thumbPen);
    DeleteObject(thumbBr);

    // Live ALT modifier pill whenever Alt is held to bypass magnetic preset snaps
    if (freeDrag) {
        const wchar_t* tag = L"ALT • FREE SCALE (SNAP OFF)";
        HBRUSH pillBr = CreateSolidBrush(fillCol);
        SelectObject(memDc, nullPen);
        SelectObject(memDc, pillBr);
        const int pw = 166;
        const int px1 = std::max(tl + pw, tr);
        const int px0 = px1 - pw;
        RoundRect(memDc, px0, 0, px1, 15, 6, 6);
        DeleteObject(pillBr);
        HGDIOBJ prevF = st.tickFont ? SelectObject(memDc, st.tickFont) : nullptr;
        SetBkMode(memDc, TRANSPARENT);
        SetTextColor(memDc, st.darkMode ? RGB(18, 22, 28) : RGB(255, 255, 255));
        RECT trc{px0, 0, px1, 15};
        DrawTextW(memDc, tag, -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (prevF) SelectObject(memDc, prevF);
    }

    SelectObject(memDc, oldPen);
    SelectObject(memDc, oldBr);

    BitBlt(hdc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
}

void updateFromClientX(HWND hwnd, SliderState& st, int clientX, bool fromClick) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int tl = trackLeft(rc);
    const int tr = trackRight(rc);
    const float span = static_cast<float>(std::max(1, tr - tl));
    const double norm = std::clamp(static_cast<double>(clientX - tl) / static_cast<double>(span), 0.0, 1.0);
    const bool altHeld = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool altChanged = (altHeld != st.altHeld);
    st.altHeld = altHeld;
    const int newPct = ScaleSliderControl::snapPercentFromNorm(norm, span, altHeld);
    if (newPct != st.percent || fromClick || altChanged) {
        const bool pctChanged = (newPct != st.percent) || fromClick;
        st.percent = newPct;
        InvalidateRect(hwnd, nullptr, FALSE);
        if (pctChanged) notifyParentChanged(hwnd, st);
    }
}

LRESULT CALLBACK scaleSliderWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<SliderState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) paintSlider(hwnd, hdc, *st);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
            if (st) {
                SetFocus(hwnd);
                SetCapture(hwnd);
                st->dragging = true;
                updateFromClientX(hwnd, *st, static_cast<int>(static_cast<short>(LOWORD(lParam))), true);
            }
            return 0;
        case WM_MOUSEMOVE:
            if (st) {
                if (st->dragging) {
                    updateFromClientX(hwnd, *st, static_cast<int>(static_cast<short>(LOWORD(lParam))), false);
                } else if (!st->hovering) {
                    st->hovering = true;
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                    TrackMouseEvent(&tme);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        case WM_MOUSELEAVE:
            if (st && st->hovering) {
                st->hovering = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP:
            if (st && st->dragging) {
                st->dragging = false;
                ReleaseCapture();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (st && st->dragging) {
                st->dragging = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
            if (st && wParam == VK_MENU) {
                const bool nowAlt = (msg == WM_SYSKEYDOWN);
                if (nowAlt != st->altHeld) {
                    st->altHeld = nowAlt;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            break;
        case WM_KEYDOWN:
            if (st) {
                int delta = 0;
                if (wParam == VK_LEFT || wParam == VK_DOWN) delta = (GetKeyState(VK_SHIFT) & 0x8000) ? -10 : -1;
                else if (wParam == VK_RIGHT || wParam == VK_UP) delta = (GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1;
                else if (wParam == VK_HOME) st->percent = ScaleSliderControl::kMinPercent;
                else if (wParam == VK_END) st->percent = ScaleSliderControl::kMaxPercent;
                if (delta != 0 || wParam == VK_HOME || wParam == VK_END) {
                    st->percent = std::clamp(st->percent + delta, ScaleSliderControl::kMinPercent, ScaleSliderControl::kMaxPercent);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    notifyParentChanged(hwnd, *st);
                    return 0;
                }
            }
            break;
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS;
        case WM_NCDESTROY:
            if (st) {
                if (st->tickFont) DeleteObject(st->tickFont);
                delete st;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            break;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

double ScaleSliderControl::percentToNorm(double percent) noexcept {
    const double p = std::clamp(percent, static_cast<double>(kMinPercent), static_cast<double>(kMaxPercent));
    // Piecewise-linear zones so 25/50/75/100/150/200/300/400% are evenly spaced along the bar:
    // [10..100%] -> [0.00..0.45], [100..200%] -> [0.45..0.75], [200..400%] -> [0.75..1.00]
    if (p <= 100.0) {
        return ((p - 10.0) / 90.0) * 0.45;
    }
    if (p <= 200.0) {
        return 0.45 + ((p - 100.0) / 100.0) * 0.30;
    }
    return 0.75 + ((p - 200.0) / 200.0) * 0.25;
}

double ScaleSliderControl::normToPercent(double norm) noexcept {
    const double t = std::clamp(norm, 0.0, 1.0);
    if (t <= 0.45) {
        return 10.0 + (t / 0.45) * 90.0;
    }
    if (t <= 0.75) {
        return 100.0 + ((t - 0.45) / 0.30) * 100.0;
    }
    return 200.0 + ((t - 0.75) / 0.25) * 200.0;
}

int ScaleSliderControl::snapPercentFromNorm(double norm, float trackWidthPx, bool disableSnap) noexcept {
    const double clamped = std::clamp(norm, 0.0, 1.0);
    if (!disableSnap && trackWidthPx > 1.0f) {
        int bestPreset = -1;
        double bestDistPx = static_cast<double>(kMagneticSnapPx) + 0.001;
        for (int preset : kPresetPercents) {
            const double pt = percentToNorm(static_cast<double>(preset));
            const double distPx = std::abs(clamped - pt) * static_cast<double>(trackWidthPx);
            if (distPx <= bestDistPx) {
                bestDistPx = distPx;
                bestPreset = preset;
            }
        }
        if (bestPreset > 0) return bestPreset;
    }
    return std::clamp(static_cast<int>(std::round(normToPercent(clamped))), kMinPercent, kMaxPercent);
}

HWND ScaleSliderControl::create(
    HWND parent,
    int controlId,
    int x,
    int y,
    int w,
    int h,
    int initialPercent,
    bool darkMode) {
    static bool registered = false;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = scaleSliderWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
        wc.lpszClassName = kSliderClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    auto* st = new SliderState();
    st->percent = std::clamp(initialPercent, kMinPercent, kMaxPercent);
    st->controlId = controlId;
    st->darkMode = darkMode;
    st->tickFont = CreateFontW(
        -11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    HWND hwnd = CreateWindowExW(
        0,
        kSliderClassName,
        L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        x, y, w, h,
        parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(controlId)),
        hInst,
        st);
    if (!hwnd) {
        if (st->tickFont) DeleteObject(st->tickFont);
        delete st;
    }
    return hwnd;
}

void ScaleSliderControl::setPercent(HWND sliderHwnd, int percent) noexcept {
    if (!sliderHwnd) return;
    auto* st = reinterpret_cast<SliderState*>(GetWindowLongPtrW(sliderHwnd, GWLP_USERDATA));
    if (!st) return;
    const int clamped = std::clamp(percent, kMinPercent, kMaxPercent);
    if (st->percent != clamped) {
        st->percent = clamped;
        InvalidateRect(sliderHwnd, nullptr, FALSE);
    }
}

int ScaleSliderControl::getPercent(HWND sliderHwnd) noexcept {
    if (!sliderHwnd) return 100;
    const auto* st = reinterpret_cast<const SliderState*>(GetWindowLongPtrW(sliderHwnd, GWLP_USERDATA));
    return st ? st->percent : 100;
}

} // namespace fastsnip
