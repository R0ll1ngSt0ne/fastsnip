#include "ui/EditorFeatureDialogs.h"

#include "ui/EditorTheme.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <numeric>
#include <shellapi.h>
#include <sstream>
#include <uxtheme.h>
#include <vector>

namespace fastsnip {

namespace {

constexpr int kMaxResizeDim = 16384;
constexpr int kEditWidthId = 3101;
constexpr int kEditHeightId = 3102;
constexpr int kCheckLockAspectId = 3103;
constexpr int kBtnResetOrigId = 3104;
constexpr int kBtnPctBaseId = 3110;
constexpr int kBtnCopyInfoId = 3201;
constexpr int kBtnOpenFolderId = 3202;

bool copyUnicodeToClipboard(HWND owner, const std::wstring& text) {
    if (text.empty()) return false;
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hMem) return false;
    if (void* ptr = GlobalLock(hMem)) {
        std::memcpy(ptr, text.c_str(), bytes);
        GlobalUnlock(hMem);
    } else {
        GlobalFree(hMem);
        return false;
    }
    if (!OpenClipboard(owner)) {
        GlobalFree(hMem);
        return false;
    }
    EmptyClipboard();
    const bool ok = SetClipboardData(CF_UNICODETEXT, hMem) != nullptr;
    CloseClipboard();
    if (!ok) GlobalFree(hMem);
    return ok;
}

struct ResizeDlgState {
    int baseW = 1;
    int baseH = 1;
    HWND editW = nullptr;
    HWND editH = nullptr;
    HWND chkLock = nullptr;
    bool updating = false;
    bool accepted = false;
    bool resetToOriginal = false;
    bool done = false;
    int outW = 1;
    int outH = 1;
    bool outLock = true;
    bool darkMode = false;
    HBRUSH darkBg = nullptr;
    HBRUSH darkEdit = nullptr;

    int readInt(HWND hEdit, int fallback) const {
        wchar_t buf[32] = {};
        GetWindowTextW(hEdit, buf, 32);
        try {
            const int v = std::stoi(buf);
            return std::clamp(v, 1, kMaxResizeDim);
        } catch (...) {
            return fallback;
        }
    }

    void setInt(HWND hEdit, int val) {
        updating = true;
        SetWindowTextW(hEdit, std::to_wstring(std::clamp(val, 1, kMaxResizeDim)).c_str());
        updating = false;
    }
};

LRESULT CALLBACK resizeDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<ResizeDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_ERASEBKGND:
            if (st && st->darkMode && st->darkBg) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                FillRect(reinterpret_cast<HDC>(wParam), &rc, st->darkBg);
                return 1;
            }
            break;
        case WM_CTLCOLORDLG:
            if (st && st->darkMode && st->darkBg) return reinterpret_cast<LRESULT>(st->darkBg);
            break;
        case WM_CTLCOLORSTATIC:
            if (st && st->darkMode && st->darkBg) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, RGB(236, 241, 248));
                SetBkColor(hdc, RGB(28, 33, 43));
                return reinterpret_cast<LRESULT>(st->darkBg);
            }
            break;
        case WM_CTLCOLOREDIT:
            if (st && st->darkMode && st->darkEdit) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, RGB(240, 244, 250));
                SetBkColor(hdc, RGB(20, 24, 33));
                return reinterpret_cast<LRESULT>(st->darkEdit);
            }
            break;
        case WM_COMMAND: {
            if (!st) return 0;
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);
            if (!st->updating && code == EN_CHANGE) {
                const bool locked = (SendMessageW(st->chkLock, BM_GETCHECK, 0, 0) == BST_CHECKED);
                if (locked && id == kEditWidthId) {
                    const int w = st->readInt(st->editW, st->baseW);
                    st->setInt(st->editH, EditorFeatureDialogs::computeAspectLockedHeight(w, st->baseW, st->baseH));
                } else if (locked && id == kEditHeightId) {
                    const int h = st->readInt(st->editH, st->baseH);
                    st->setInt(st->editW, EditorFeatureDialogs::computeAspectLockedWidth(h, st->baseW, st->baseH));
                }
                return 0;
            }
            if (code == BN_CLICKED || code == 0) {
                if (id == IDOK) {
                    st->outW = st->readInt(st->editW, st->baseW);
                    st->outH = st->readInt(st->editH, st->baseH);
                    st->outLock = (SendMessageW(st->chkLock, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    st->accepted = true;
                    st->done = true;
                    return 0;
                }
                if (id == IDCANCEL) {
                    st->accepted = false;
                    st->done = true;
                    return 0;
                }
                if (id == kBtnResetOrigId) {
                    st->resetToOriginal = true;
                    st->accepted = true;
                    st->done = true;
                    return 0;
                }
                if (id >= kBtnPctBaseId && id < kBtnPctBaseId + 6) {
                    static constexpr int kPcts[6] = {25, 50, 75, 100, 150, 200};
                    const int pct = kPcts[id - kBtnPctBaseId];
                    const int nw = std::clamp(static_cast<int>(std::round(static_cast<double>(st->baseW) * pct / 100.0)), 1, kMaxResizeDim);
                    const int nh = std::clamp(static_cast<int>(std::round(static_cast<double>(st->baseH) * pct / 100.0)), 1, kMaxResizeDim);
                    st->setInt(st->editW, nw);
                    st->setInt(st->editH, nh);
                    return 0;
                }
            }
            break;
        }
        case WM_CLOSE:
            if (st) {
                st->accepted = false;
                st->done = true;
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

struct TextInfoDlgState {
    HWND editHwnd = nullptr;
    std::wstring copyPayload;
    std::wstring folderFilePath;
    bool done = false;
    bool darkMode = false;
    HBRUSH darkBg = nullptr;
    HBRUSH darkEdit = nullptr;
};

LRESULT CALLBACK textInfoDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<TextInfoDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_ERASEBKGND:
            if (st && st->darkMode && st->darkBg) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                FillRect(reinterpret_cast<HDC>(wParam), &rc, st->darkBg);
                return 1;
            }
            break;
        case WM_CTLCOLORDLG:
            if (st && st->darkMode && st->darkBg) return reinterpret_cast<LRESULT>(st->darkBg);
            break;
        case WM_CTLCOLORSTATIC:
            if (st && st->darkMode && st->darkEdit) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, RGB(236, 241, 248));
                if (reinterpret_cast<HWND>(lParam) == st->editHwnd) {
                    SetBkColor(hdc, RGB(20, 24, 33));
                    return reinterpret_cast<LRESULT>(st->darkEdit);
                }
                SetBkColor(hdc, RGB(28, 33, 43));
                return reinterpret_cast<LRESULT>(st->darkBg);
            }
            break;
        case WM_COMMAND: {
            if (!st) return 0;
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);
            if (code != BN_CLICKED && code != 0) break;
            if (id == IDOK || id == IDCANCEL) {
                st->done = true;
                return 0;
            }
            if (id == kBtnCopyInfoId) {
                copyUnicodeToClipboard(hwnd, st->copyPayload);
                return 0;
            }
            if (id == kBtnOpenFolderId && !st->folderFilePath.empty()) {
                const std::wstring args = L"/select,\"" + st->folderFilePath + L"\"";
                ShellExecuteW(hwnd, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) st->done = true;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void showReadOnlyTextModal(
    HWND owner,
    const std::wstring& title,
    const std::wstring& bodyCrLf,
    const std::wstring& copyPayload,
    const std::wstring& filePathForFolderBtn,
    int dlgW,
    int dlgH,
    bool monospace) {
    static constexpr wchar_t kClassName[] = L"FastSnipInfoModalClass";
    static bool registered = false;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = textInfoDlgProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    RECT refRect{};
    if (!owner || !GetWindowRect(owner, &refRect)) {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &refRect, 0);
    }
    const int x = refRect.left + std::max(0, static_cast<int>(refRect.right - refRect.left) - dlgW) / 2;
    const int y = refRect.top + std::max(0, static_cast<int>(refRect.bottom - refRect.top) - dlgH) / 2;

    TextInfoDlgState st;
    st.copyPayload = copyPayload;
    st.folderFilePath = filePathForFolderBtn;

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kClassName,
        title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, dlgW, dlgH,
        owner, nullptr, hInst, &st);
    if (!dlg) return;

    st.darkMode = EditorPalette::isDark();
    if (st.darkMode) {
        st.darkBg = CreateSolidBrush(RGB(28, 33, 43));
        st.darkEdit = CreateSolidBrush(RGB(20, 24, 33));
    }
    EditorPalette::applyWindowTitleBarTheme(dlg);

    HFONT uiFont = CreateFontW(
        -14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT textFont = CreateFontW(
        monospace ? -13 : -14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, monospace ? L"Consolas" : L"Segoe UI");

    RECT cr{};
    GetClientRect(dlg, &cr);
    const int cw = std::max(320, static_cast<int>(cr.right - cr.left));
    const int ch = std::max(200, static_cast<int>(cr.bottom - cr.top));
    const int pad = 14;
    const int btnH = 28;
    const int btnY = ch - btnH - 12;

    st.editHwnd = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", bodyCrLf.c_str(),
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
        pad, pad, cw - pad * 2, btnY - pad - 10,
        dlg, nullptr, hInst, nullptr);
    if (textFont) SendMessageW(st.editHwnd, WM_SETFONT, reinterpret_cast<WPARAM>(textFont), FALSE);

    std::vector<HWND> buttons;
    if (!copyPayload.empty()) {
        HWND bCopy = CreateWindowExW(
            0, L"BUTTON", L"Copy Info",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            pad, btnY, 96, btnH,
            dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kBtnCopyInfoId)), hInst, nullptr);
        buttons.push_back(bCopy);
    }
    if (!filePathForFolderBtn.empty()) {
        HWND bFolder = CreateWindowExW(
            0, L"BUTTON", L"Open Folder",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            pad + (copyPayload.empty() ? 0 : 104), btnY, 108, btnH,
            dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kBtnOpenFolderId)), hInst, nullptr);
        buttons.push_back(bFolder);
    }
    HWND bClose = CreateWindowExW(
        0, L"BUTTON", L"Close",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        cw - pad - 88, btnY, 88, btnH,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)), hInst, nullptr);
    buttons.push_back(bClose);

    for (HWND b : buttons) {
        if (uiFont) SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), FALSE);
        if (st.darkMode) SetWindowTheme(b, L"DarkMode_Explorer", nullptr);
    }
    if (st.darkMode) SetWindowTheme(st.editHwnd, L"DarkMode_Explorer", nullptr);

    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);
    SetFocus(bClose);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && (msg.wParam == VK_ESCAPE || msg.wParam == VK_RETURN)) {
            PostMessageW(dlg, WM_COMMAND, IDOK, 0);
            continue;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
        SetFocus(owner);
    }
    DestroyWindow(dlg);
    if (uiFont) DeleteObject(uiFont);
    if (textFont) DeleteObject(textFont);
    if (st.darkBg) DeleteObject(st.darkBg);
    if (st.darkEdit) DeleteObject(st.darkEdit);
}

} // namespace

int EditorFeatureDialogs::computeAspectLockedHeight(int newWidth, int baseW, int baseH) noexcept {
    if (baseW <= 0 || baseH <= 0) return std::clamp(newWidth, 1, kMaxResizeDim);
    const double h = static_cast<double>(std::max(1, newWidth)) * static_cast<double>(baseH) / static_cast<double>(baseW);
    return std::clamp(static_cast<int>(std::round(h)), 1, kMaxResizeDim);
}

int EditorFeatureDialogs::computeAspectLockedWidth(int newHeight, int baseW, int baseH) noexcept {
    if (baseW <= 0 || baseH <= 0) return std::clamp(newHeight, 1, kMaxResizeDim);
    const double w = static_cast<double>(std::max(1, newHeight)) * static_cast<double>(baseW) / static_cast<double>(baseH);
    return std::clamp(static_cast<int>(std::round(w)), 1, kMaxResizeDim);
}

std::wstring EditorFeatureDialogs::formatByteSize(uint64_t bytes) {
    std::wostringstream oss;
    oss << std::fixed;
    if (bytes < 1024u) {
        oss << bytes << L" B";
    } else if (bytes < 1024u * 1024u) {
        oss << std::setprecision(1) << (static_cast<double>(bytes) / 1024.0) << L" KB";
    } else {
        oss << std::setprecision(2) << (static_cast<double>(bytes) / (1024.0 * 1024.0)) << L" MB";
    }
    return oss.str();
}

std::wstring EditorFeatureDialogs::formatImageInfoText(const ImageInfoSummary& info) {
    std::wostringstream oss;
    auto line = [&](const wchar_t* key, const std::wstring& val) {
        oss << std::left << std::setw(20) << key << L": " << val << L"\r\n";
    };

    if (!info.metadata.filePath.empty()) {
        const std::filesystem::path p(info.metadata.filePath);
        line(L"File Name", p.filename().wstring());
        line(L"Location", p.parent_path().wstring());
    } else {
        line(L"Source", L"In-memory Screen Capture / Clipboard");
    }

    line(L"Format", info.metadata.formatName.empty() ? L"Raw BGRA (32-bit)" : info.metadata.formatName);
    if (info.metadata.fileSizeBytes > 0) {
        line(L"File Size", formatByteSize(info.metadata.fileSizeBytes));
    }

    oss << L"\r\n";
    const int g = std::gcd(std::max(1, info.displayWidth), std::max(1, info.displayHeight));
    const std::wstring ratio = std::to_wstring(info.displayWidth / g) + L":" + std::to_wstring(info.displayHeight / g);
    line(L"Display Size", std::to_wstring(info.displayWidth) + L" × " + std::to_wstring(info.displayHeight) + L" px  (" + ratio + L")");
    line(L"Original Layer", std::to_wstring(info.rawWidth) + L" × " + std::to_wstring(info.rawHeight) + L" px  (lossless)");
    line(L"Active Transforms", info.transform.describe(info.rawWidth, info.rawHeight));

    std::wostringstream dpiStr;
    dpiStr << static_cast<int>(std::round(info.metadata.dpiX)) << L" × " << static_cast<int>(std::round(info.metadata.dpiY)) << L" DPI";
    line(L"Resolution", dpiStr.str());
    line(L"Color Depth", std::to_wstring(info.metadata.bitsPerPixel) + L"-bit BGRA");
    line(L"Frames", std::to_wstring(info.frameCount) + (info.frameCount > 1 ? (L"  (" + std::to_wstring(info.playbackFps) + L" FPS)") : L""));
    line(L"Annotation Layers", std::to_wstring(info.annotationCount));
    if (info.memoryBytes > 0) {
        line(L"Memory Footprint", formatByteSize(info.memoryBytes));
    }

    if (info.metadata.hasExifCameraData() || info.metadata.exifOrientation > 1) {
        oss << L"\r\n--- EXIF / Camera Metadata ---\r\n";
        if (!info.metadata.cameraMake.empty() || !info.metadata.cameraModel.empty()) {
            std::wstring cam = info.metadata.cameraMake;
            if (!info.metadata.cameraModel.empty()) {
                if (!cam.empty() && info.metadata.cameraModel.find(cam) == std::wstring::npos) cam += L" ";
                else cam.clear();
                cam += info.metadata.cameraModel;
            }
            line(L"Camera", cam);
        }
        if (!info.metadata.dateTaken.empty()) line(L"Date Taken", info.metadata.dateTaken);
        if (!info.metadata.exposureTime.empty()) line(L"Shutter Speed", info.metadata.exposureTime);
        if (!info.metadata.fNumber.empty()) line(L"Aperture", info.metadata.fNumber);
        if (!info.metadata.isoSpeed.empty()) line(L"ISO", info.metadata.isoSpeed);
        if (!info.metadata.focalLength.empty()) line(L"Focal Length", info.metadata.focalLength);
        if (info.metadata.exifOrientation > 1) {
            line(L"EXIF Orientation", std::to_wstring(info.metadata.exifOrientation) + L" (auto-oriented on load)");
        }
    }

    return oss.str();
}

std::optional<ResizeDialogResult> EditorFeatureDialogs::promptResizeImage(
    HWND owner,
    int baseOrientedW,
    int baseOrientedH,
    int currentW,
    int currentH,
    bool initialLockAspect,
    int rawOrigW,
    int rawOrigH) {
    static constexpr wchar_t kClassName[] = L"FastSnipResizeDlgClass";
    static bool registered = false;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = resizeDlgProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    constexpr int kW = 436;
    constexpr int kH = 266;
    RECT refRect{};
    if (!owner || !GetWindowRect(owner, &refRect)) {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &refRect, 0);
    }
    const int x = refRect.left + std::max(0, static_cast<int>(refRect.right - refRect.left) - kW) / 2;
    const int y = refRect.top + std::max(0, static_cast<int>(refRect.bottom - refRect.top) - kH) / 2;

    ResizeDlgState st;
    st.baseW = std::max(1, baseOrientedW);
    st.baseH = std::max(1, baseOrientedH);
    st.outW = std::max(1, currentW);
    st.outH = std::max(1, currentH);
    st.outLock = initialLockAspect;

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kClassName,
        L"Resize Image (Non-Destructive)",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, kW, kH,
        owner, nullptr, hInst, &st);
    if (!dlg) return std::nullopt;

    st.darkMode = EditorPalette::isDark();
    if (st.darkMode) {
        st.darkBg = CreateSolidBrush(RGB(28, 33, 43));
        st.darkEdit = CreateSolidBrush(RGB(20, 24, 33));
    }
    EditorPalette::applyWindowTitleBarTheme(dlg);

    HFONT font = CreateFontW(
        -14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT smallFont = CreateFontW(
        -12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    RECT cr{};
    GetClientRect(dlg, &cr);
    const int cw = std::max(360, static_cast<int>(cr.right - cr.left));
    const int ch = std::max(200, static_cast<int>(cr.bottom - cr.top));

    const std::wstring origInfo =
        L"Original lossless layer: " + std::to_wstring(rawOrigW) + L" × " + std::to_wstring(rawOrigH) +
        L" px (preserved untouched underneath)";
    HWND lblOrig = CreateWindowExW(0, L"STATIC", origInfo.c_str(), WS_CHILD | WS_VISIBLE, 16, 14, cw - 32, 20, dlg, nullptr, hInst, nullptr);

    HWND lblW = CreateWindowExW(0, L"STATIC", L"Width (px):", WS_CHILD | WS_VISIBLE, 16, 48, 82, 22, dlg, nullptr, hInst, nullptr);
    st.editW = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", std::to_wstring(st.outW).c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER,
        102, 44, 90, 26, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditWidthId)), hInst, nullptr);

    HWND lblH = CreateWindowExW(0, L"STATIC", L"Height (px):", WS_CHILD | WS_VISIBLE, 212, 48, 84, 22, dlg, nullptr, hInst, nullptr);
    st.editH = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", std::to_wstring(st.outH).c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER,
        300, 44, 90, 26, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditHeightId)), hInst, nullptr);

    st.chkLock = CreateWindowExW(
        0, L"BUTTON", L"Lock aspect ratio",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        16, 82, 180, 22, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCheckLockAspectId)), hInst, nullptr);
    SendMessageW(st.chkLock, BM_SETCHECK, initialLockAspect ? BST_CHECKED : BST_UNCHECKED, 0);

    HWND lblPct = CreateWindowExW(0, L"STATIC", L"Quick Scale (% of original):", WS_CHILD | WS_VISIBLE, 16, 114, cw - 32, 18, dlg, nullptr, hInst, nullptr);

    static constexpr const wchar_t* kPctLabels[6] = {L"25%", L"50%", L"75%", L"100%", L"150%", L"200%"};
    std::vector<HWND> controls = {lblW, st.editW, lblH, st.editH, st.chkLock};
    const int pctBtnW = 58;
    const int pctGap = 6;
    for (int i = 0; i < 6; ++i) {
        HWND b = CreateWindowExW(
            0, L"BUTTON", kPctLabels[i],
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            16 + i * (pctBtnW + pctGap), 138, pctBtnW, 26,
            dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kBtnPctBaseId + i)), hInst, nullptr);
        controls.push_back(b);
    }

    const int btnY = ch - 42;
    HWND bReset = CreateWindowExW(
        0, L"BUTTON", L"Reset Original",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        16, btnY, 112, 28, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kBtnResetOrigId)), hInst, nullptr);
    HWND bApply = CreateWindowExW(
        0, L"BUTTON", L"Apply Resize",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        cw - 16 - 86 - 8 - 102, btnY, 102, 28, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)), hInst, nullptr);
    HWND bCancel = CreateWindowExW(
        0, L"BUTTON", L"Cancel",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        cw - 16 - 86, btnY, 86, 28, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)), hInst, nullptr);
    controls.push_back(bReset);
    controls.push_back(bApply);
    controls.push_back(bCancel);

    if (smallFont) {
        SendMessageW(lblOrig, WM_SETFONT, reinterpret_cast<WPARAM>(smallFont), FALSE);
        SendMessageW(lblPct, WM_SETFONT, reinterpret_cast<WPARAM>(smallFont), FALSE);
    }
    for (HWND c : controls) {
        if (font) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if (st.darkMode && c != lblW && c != lblH) {
            SetWindowTheme(c, L"DarkMode_Explorer", nullptr);
        }
    }

    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);
    SetFocus(st.editW);
    SendMessageW(st.editW, EM_SETSEL, 0, -1);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
                continue;
            }
            if (msg.wParam == VK_RETURN) {
                PostMessageW(dlg, WM_COMMAND, IDOK, 0);
                continue;
            }
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
        SetFocus(owner);
    }
    DestroyWindow(dlg);
    if (font) DeleteObject(font);
    if (smallFont) DeleteObject(smallFont);
    if (st.darkBg) DeleteObject(st.darkBg);
    if (st.darkEdit) DeleteObject(st.darkEdit);

    if (!st.accepted) return std::nullopt;
    return ResizeDialogResult{st.outW, st.outH, st.outLock, st.resetToOriginal};
}

void EditorFeatureDialogs::showImageInfoDialog(HWND owner, const ImageInfoSummary& info) {
    const std::wstring text = formatImageInfoText(info);
    showReadOnlyTextModal(
        owner,
        L"Image Info & Properties",
        text,
        text,
        info.metadata.filePath,
        540,
        420,
        true);
}

void EditorFeatureDialogs::showKeyboardShortcutsDialog(HWND owner) {
    const std::wstring text =
        L"CAPTURE HOTKEYS (GLOBAL)\r\n"
        L"  PrintScreen              Instant Region Snip (Alt: 5:1 Precision Loupe)\r\n"
        L"  Shift + PrintScreen      Start / Stop Rapid DXGI Burst\r\n"
        L"  Ctrl + PrintScreen       Multi-Tap Frame Capture (Enter to finish)\r\n"
        L"\r\n"
        L"FILE & VIEWER\r\n"
        L"  Ctrl + O                 Open Image or .fsnip Project\r\n"
        L"  Ctrl + S / Ctrl+Shift+S  Save / Save As\r\n"
        L"  Ctrl + P                 Print Composited Image\r\n"
        L"  Alt + Enter              Image Info & EXIF Properties\r\n"
        L"  Left / Right Arrows      Previous / Next Image in Folder (or Burst Frame)\r\n"
        L"  Home / End               First / Last Image in Folder\r\n"
        L"  F11                      Toggle Fullscreen Viewer\r\n"
        L"\r\n"
        L"EDIT & NON-DESTRUCTIVE TRANSFORMS\r\n"
        L"  Ctrl + C / Ctrl + V      Copy Image (or Selection) / Paste Image\r\n"
        L"  Ctrl + Z / Ctrl + Y      Undo / Redo (also restores swapped docs/reviews)\r\n"
        L"  Ctrl + Alt + I           Resize Image (Non-Destructive)\r\n"
        L"  Ctrl + Right / Left      Rotate 90° Clockwise / Counter-Clockwise\r\n"
        L"  Shift + H / Shift + V    Flip Horizontal / Flip Vertical\r\n"
        L"\r\n"
        L"TOOLS & ZOOM\r\n"
        L"  V / A / P / H / L        Select / Arrow / Pen / Highlighter / Line\r\n"
        L"  R / E / T / N / B        Rectangle / Ellipse / Text / Step Badge / Pixelate\r\n"
        L"  S                        Clone Stamp (Alt+Click picks source, drag paints)\r\n"
        L"  X / C / J                Circular Eraser / Crop / Jagged Edge Tear\r\n"
        L"  Mouse Wheel              Always Zoom Canvas\r\n"
        L"  Ctrl + Wheel / [ / ]     Resize Active Brush, Eraser, or Clone Stamp\r\n"
        L"  Space + Drag             Pan Canvas   |   0: Fit   |   1: 100%   |   G: Grid\r\n";

    showReadOnlyTextModal(owner, L"FastSnip Keyboard Shortcuts", text, L"", L"", 580, 480, true);
}

void EditorFeatureDialogs::showAboutDialog(HWND owner, const std::wstring& version) {
    const std::wstring text =
        L"FastSnip v" + version + L" (Windows x64 Native)\r\n\r\n"
        L"Ultra-fast native C++20 / Direct2D 1.1 / DXGI / WIC screen capture tool,\r\n"
        L"default Windows image viewer, and non-destructive layered annotation editor.\r\n\r\n"
        L"• Zero third-party runtime dependencies\r\n"
        L"• Non-destructive Resize, Flip & Rotate preserving lossless original layers\r\n"
        L"• Non-destructive Clone Stamp & dynamic circular eraser masks\r\n"
        L"• Multi-frame burst capture, animated GIF playback, and instant folder gallery\r\n"
        L"• Light, Dark, and System themes\r\n\r\n"
        L"Source & Releases: https://github.com/R0ll1ngSt0ne/fastsnip\r\n";

    showReadOnlyTextModal(owner, L"About FastSnip", text, L"", L"", 500, 310, false);
}

} // namespace fastsnip
