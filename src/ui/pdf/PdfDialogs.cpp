#include "ui/pdf/PdfDialogs.h"

#include "ui/EditorTheme.h"

#include <algorithm>
#include <cmath>
#include <commdlg.h>
#include <iomanip>
#include <sstream>
#include <uxtheme.h>
#include <vector>

namespace fastsnip {

namespace {

struct ModalTheme {
    bool dark = false;
    COLORREF bg = RGB(246, 248, 251);
    COLORREF editBg = RGB(255, 255, 255);
    COLORREF text = RGB(15, 23, 42);
    COLORREF muted = RGB(75, 90, 114);
    HBRUSH bgBrush = nullptr;
    HBRUSH editBrush = nullptr;

    void init() {
        dark = EditorPalette::isDark();
        if (dark) {
            bg = RGB(28, 33, 43);
            editBg = RGB(20, 24, 33);
            text = RGB(236, 241, 248);
            muted = RGB(164, 178, 198);
        } else {
            bg = RGB(246, 248, 251);
            editBg = RGB(255, 255, 255);
            text = RGB(15, 23, 42);
            muted = RGB(75, 90, 114);
        }
        bgBrush = CreateSolidBrush(bg);
        editBrush = CreateSolidBrush(editBg);
    }

    void destroy() {
        if (bgBrush) { DeleteObject(bgBrush); bgBrush = nullptr; }
        if (editBrush) { DeleteObject(editBrush); editBrush = nullptr; }
    }
};

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring formatBytes(uint64_t bytes) {
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(bytes >= 1024 * 1024 ? 2 : 1);
    if (bytes >= 1024ull * 1024ull) {
        oss << (static_cast<double>(bytes) / (1024.0 * 1024.0)) << L" MB";
    } else if (bytes >= 1024ull) {
        oss << (static_cast<double>(bytes) / 1024.0) << L" KB";
    } else {
        oss << bytes << L" bytes";
    }
    return oss.str();
}

void centerWindowOnOwner(HWND hwnd, HWND owner) {
    RECT rc{};
    GetWindowRect(hwnd, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    RECT ref{};
    if (owner && IsWindow(owner) && IsWindowVisible(owner)) {
        GetWindowRect(owner, &ref);
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &ref, 0);
    }
    const int x = ref.left + ((ref.right - ref.left) - w) / 2;
    const int y = ref.top + ((ref.bottom - ref.top) - h) / 2;
    SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

void themeControl(HWND ctrl, bool dark) {
    if (ctrl) {
        SetWindowTheme(ctrl, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    }
}

struct SingleInputState {
    ModalTheme theme;
    HFONT font = nullptr;
    HWND edit = nullptr;
    bool accepted = false;
    bool done = false;
    std::wstring result;
};

LRESULT CALLBACK singleInputWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<SingleInputState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            if (st) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetBkColor(hdc, st->theme.bg);
                SetTextColor(hdc, st->theme.text);
                return reinterpret_cast<LRESULT>(st->theme.bgBrush);
            }
            break;
        case WM_CTLCOLOREDIT:
            if (st) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetBkColor(hdc, st->theme.editBg);
                SetTextColor(hdc, st->theme.text);
                return reinterpret_cast<LRESULT>(st->theme.editBrush);
            }
            break;
        case WM_COMMAND:
            if (st) {
                const WORD id = LOWORD(wParam);
                if (id == IDOK) {
                    const int len = GetWindowTextLengthW(st->edit);
                    st->result.assign(static_cast<size_t>(std::max(0, len)) + 1, L'\0');
                    if (len > 0) GetWindowTextW(st->edit, st->result.data(), len + 1);
                    st->result.resize(static_cast<size_t>(std::max(0, len)));
                    st->accepted = true;
                    st->done = true;
                    return 0;
                }
                if (id == IDCANCEL) {
                    st->accepted = false;
                    st->done = true;
                    return 0;
                }
            }
            break;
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

std::optional<std::wstring> runSingleInputModal(
    HWND owner,
    const std::wstring& title,
    const std::wstring& prompt,
    const std::wstring& initialValue,
    bool passwordMask,
    bool digitsOnly) {
    static bool registered = false;
    constexpr wchar_t kClass[] = L"FastSnipPdfInputModalClass";
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = singleInputWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        RegisterClassExW(&wc);
        registered = true;
    }

    SingleInputState st{};
    st.theme.init();
    const UINT dpi = owner ? GetDpiForWindow(owner) : 96u;
    const auto sc = [dpi](int v) { return MulDiv(v, static_cast<int>(dpi), 96); };
    st.font = CreateFontW(-MulDiv(10, static_cast<int>(dpi), 72), 0, 0, 0, FW_NORMAL,
                          FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                          CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT wr{0, 0, sc(380), sc(148)};
    AdjustWindowRectExForDpi(&wr, style, FALSE, WS_EX_DLGMODALFRAME, dpi);

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, kClass, title.c_str(), style,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        owner, nullptr, hInst, &st);
    if (!dlg) {
        if (st.font) DeleteObject(st.font);
        st.theme.destroy();
        return std::nullopt;
    }

    SetClassLongPtrW(dlg, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(st.theme.bgBrush));
    EditorPalette::applyWindowTitleBarTheme(dlg);

    HWND lbl = CreateWindowExW(0, L"STATIC", prompt.c_str(), WS_CHILD | WS_VISIBLE,
                               sc(16), sc(14), sc(348), sc(36), dlg, nullptr, hInst, nullptr);
    DWORD editStyle = WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL;
    if (passwordMask) editStyle |= ES_PASSWORD;
    if (digitsOnly) editStyle |= ES_NUMBER;
    st.edit = CreateWindowExW(0, L"EDIT", initialValue.c_str(), editStyle,
                              sc(16), sc(56), sc(348), sc(26), dlg, reinterpret_cast<HMENU>(101), hInst, nullptr);
    HWND btnOk = CreateWindowExW(0, L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                 sc(196), sc(100), sc(80), sc(30), dlg, reinterpret_cast<HMENU>(IDOK), hInst, nullptr);
    HWND btnCancel = CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     sc(284), sc(100), sc(80), sc(30), dlg, reinterpret_cast<HMENU>(IDCANCEL), hInst, nullptr);

    for (HWND c : {lbl, st.edit, btnOk, btnCancel}) {
        if (c) {
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(st.font), FALSE);
            themeControl(c, st.theme.dark);
        }
    }

    centerWindowOnOwner(dlg, owner);
    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetFocus(st.edit);
    SendMessageW(st.edit, EM_SETSEL, 0, -1);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            st.accepted = false;
            st.done = true;
            break;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            SendMessageW(dlg, WM_COMMAND, IDOK, 0);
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
    }
    DestroyWindow(dlg);
    if (st.font) DeleteObject(st.font);
    st.theme.destroy();

    if (!st.accepted) return std::nullopt;
    return st.result;
}

struct InfoModalState {
    ModalTheme theme;
    HFONT font = nullptr;
    bool done = false;
};

LRESULT CALLBACK infoModalWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<InfoModalState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            if (st) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetBkColor(hdc, st->theme.bg);
                SetTextColor(hdc, st->theme.text);
                return reinterpret_cast<LRESULT>(st->theme.bgBrush);
            }
            break;
        case WM_CTLCOLOREDIT:
            if (st) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetBkColor(hdc, st->theme.editBg);
                SetTextColor(hdc, st->theme.text);
                return reinterpret_cast<LRESULT>(st->theme.editBrush);
            }
            break;
        case WM_COMMAND:
            if (st && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)) {
                st->done = true;
                return 0;
            }
            break;
        case WM_CLOSE:
            if (st) st->done = true;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

std::optional<std::wstring> PdfDialogs::pickOpenPdfPath(HWND owner) {
    wchar_t buf[MAX_PATH * 2] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter =
        L"PDF Documents (*.pdf)\0*.pdf\0"
        L"All Files (*.*)\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = static_cast<DWORD>(std::size(buf));
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    ofn.lpstrTitle = L"Open PDF Document";
    if (!GetOpenFileNameW(&ofn)) return std::nullopt;
    return std::wstring(buf);
}

std::optional<std::string> PdfDialogs::promptPassword(
    HWND owner,
    const std::wstring& fileName,
    bool incorrectPreviousAttempt) {
    const std::wstring prompt = incorrectPreviousAttempt
                                    ? (L"Incorrect password for \"" + fileName + L"\". Please try again:")
                                    : (L"\"" + fileName + L"\" is password-protected. Enter password to open:");
    auto wide = runSingleInputModal(owner, L"Password Required", prompt, L"", true, false);
    if (!wide) return std::nullopt;
    return wideToUtf8(*wide);
}

std::optional<int> PdfDialogs::promptGoToPage(HWND owner, int currentPage1Based, int totalPages) {
    if (totalPages <= 0) return std::nullopt;
    const std::wstring prompt = L"Enter page number (1 – " + std::to_wstring(totalPages) + L"):";
    auto txt = runSingleInputModal(owner, L"Go to Page", prompt, std::to_wstring(currentPage1Based), false, true);
    if (!txt || txt->empty()) return std::nullopt;
    try {
        const int page = std::stoi(*txt);
        return std::clamp(page, 1, totalPages);
    } catch (...) {
        return std::nullopt;
    }
}

void PdfDialogs::showDocumentInfo(HWND owner, const PdfDocument& doc, int currentPageIndex) {
    static bool registered = false;
    constexpr wchar_t kClass[] = L"FastSnipPdfInfoModalClass";
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = infoModalWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        RegisterClassExW(&wc);
        registered = true;
    }

    const PdfMetadata& meta = doc.metadata();
    const PdfPageMetrics pm = doc.pageMetrics(currentPageIndex);
    const double wIn = pm.widthPts / 72.0;
    const double hIn = pm.heightPts / 72.0;
    const double wMm = wIn * 25.4;
    const double hMm = hIn * 25.4;

    std::wostringstream oss;
    oss << L"File: " << (meta.fileName.empty() ? L"(Memory PDF)" : meta.fileName) << L"\r\n";
    if (!meta.filePath.empty()) oss << L"Path: " << meta.filePath << L"\r\n";
    oss << L"File Size: " << formatBytes(meta.fileSizeBytes) << L"\r\n";
    oss << L"PDF Version: " << meta.versionString() << L"\r\n";
    oss << L"Pages: " << meta.pageCount << L"\r\n";
    oss << std::fixed << std::setprecision(2);
    oss << L"Page " << (currentPageIndex + 1) << L" Size: "
        << wIn << L" × " << hIn << L" in  ("
        << std::setprecision(1) << wMm << L" × " << hMm << L" mm, "
        << static_cast<int>(std::lround(pm.widthPts)) << L" × " << static_cast<int>(std::lround(pm.heightPts)) << L" pt)\r\n";
    oss << L"Bookmarks: " << doc.bookmarks().size() << L"\r\n";
    if (!meta.title.empty()) oss << L"\r\nTitle: " << meta.title << L"\r\n";
    if (!meta.author.empty()) oss << L"Author: " << meta.author << L"\r\n";
    if (!meta.subject.empty()) oss << L"Subject: " << meta.subject << L"\r\n";
    if (!meta.keywords.empty()) oss << L"Keywords: " << meta.keywords << L"\r\n";
    if (!meta.creator.empty()) oss << L"Creator: " << meta.creator << L"\r\n";
    if (!meta.producer.empty()) oss << L"Producer: " << meta.producer << L"\r\n";

    InfoModalState st{};
    st.theme.init();
    const UINT dpi = owner ? GetDpiForWindow(owner) : 96u;
    const auto sc = [dpi](int v) { return MulDiv(v, static_cast<int>(dpi), 96); };
    st.font = CreateFontW(-MulDiv(10, static_cast<int>(dpi), 72), 0, 0, 0, FW_NORMAL,
                          FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                          CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT wr{0, 0, sc(490), sc(340)};
    AdjustWindowRectExForDpi(&wr, style, FALSE, WS_EX_DLGMODALFRAME, dpi);

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, kClass, L"PDF Document Properties", style,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        owner, nullptr, hInst, &st);
    if (!dlg) {
        if (st.font) DeleteObject(st.font);
        st.theme.destroy();
        return;
    }

    SetClassLongPtrW(dlg, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(st.theme.bgBrush));
    EditorPalette::applyWindowTitleBarTheme(dlg);

    const std::wstring infoStr = oss.str();
    HWND edit = CreateWindowExW(
        0, L"EDIT", infoStr.c_str(),
        WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
        sc(16), sc(16), sc(458), sc(268), dlg, nullptr, hInst, nullptr);
    HWND btnClose = CreateWindowExW(
        0, L"BUTTON", L"Close",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        sc(386), sc(296), sc(88), sc(30), dlg, reinterpret_cast<HMENU>(IDOK), hInst, nullptr);

    for (HWND c : {edit, btnClose}) {
        if (c) {
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(st.font), FALSE);
            themeControl(c, st.theme.dark);
        }
    }

    centerWindowOnOwner(dlg, owner);
    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetFocus(btnClose);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && (msg.wParam == VK_ESCAPE || msg.wParam == VK_RETURN)) {
            st.done = true;
            break;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    DestroyWindow(dlg);
    if (st.font) DeleteObject(st.font);
    st.theme.destroy();
}

} // namespace fastsnip
