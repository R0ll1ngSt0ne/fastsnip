#include "ui/EditorDialogs.h"
#include "ui/EditorTheme.h"

#include <commdlg.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <uxtheme.h>
#include <algorithm>

namespace fastsnip {

std::optional<std::wstring> EditorDialogs::pickSaveImagePath(HWND owner, const wchar_t* defaultName) {
    wchar_t fileBuf[MAX_PATH] = {};
    wcsncpy_s(fileBuf, defaultName, _TRUNCATE);

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter =
        L"PNG Image (*.png)\0*.png\0"
        L"FastSnip Layered Project (*.fsnip)\0*.fsnip\0"
        L"JPEG Image (*.jpg)\0*.jpg\0"
        L"Bitmap (*.bmp)\0*.bmp\0"
        L"TIFF Image (*.tif)\0*.tif\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"png";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (GetSaveFileNameW(&ofn)) {
        return std::wstring(fileBuf);
    }
    return std::nullopt;
}

std::optional<std::wstring> EditorDialogs::pickOpenDocumentPath(HWND owner) {
    wchar_t fileBuf[MAX_PATH] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter =
        L"All Supported Files (Images, .fsnip, PDF)\0"
        L"*.fsnip;*.pdf;*.png;*.jpg;*.jpeg;*.jfif;*.bmp;*.gif;*.webp;*.tif;*.tiff;*.ico;*.avif;*.heic\0"
        L"PDF Documents (*.pdf)\0*.pdf\0"
        L"FastSnip Layered Project (*.fsnip)\0*.fsnip\0"
        L"All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) {
        return std::wstring(fileBuf);
    }
    return std::nullopt;
}

std::optional<std::wstring> EditorDialogs::pickSaveGifPath(HWND owner, const wchar_t* defaultName) {
    wchar_t fileBuf[MAX_PATH] = {};
    wcsncpy_s(fileBuf, defaultName, _TRUNCATE);

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"Animated GIF (*.gif)\0*.gif\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"gif";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (GetSaveFileNameW(&ofn)) {
        return std::wstring(fileBuf);
    }
    return std::nullopt;
}

std::optional<std::wstring> EditorDialogs::pickOutputFolder(HWND owner, const wchar_t* title) {
    std::optional<std::wstring> result;
    IFileOpenDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        dlg->SetTitle(title);
        if (SUCCEEDED(dlg->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item))) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = std::wstring(path);
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dlg->Release();
    }
    return result;
}

std::optional<ColorRGBA> EditorDialogs::pickCustomColor(HWND owner, ColorRGBA initial) {
    static COLORREF customColors[16] = {};
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = owner;
    cc.rgbResult = RGB(initial.r, initial.g, initial.b);
    cc.lpCustColors = customColors;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&cc)) {
        return ColorRGBA{GetRValue(cc.rgbResult), GetGValue(cc.rgbResult), GetBValue(cc.rgbResult), 255};
    }
    return std::nullopt;
}

namespace {

constexpr int kNoteEditId = 1101;
constexpr int kTagBtnBaseId = 1200;
constexpr int kMinNoteDlgW = 440;
constexpr int kMinNoteDlgH = 260;

struct NoteDialogState {
    HWND lblHwnd = nullptr;
    HWND editHwnd = nullptr;
    HWND hintHwnd = nullptr;
    HWND okHwnd = nullptr;
    HWND cancelHwnd = nullptr;
    std::vector<HWND> tagHwnds;
    std::vector<std::wstring> tags;
    std::wstring resultText;
    bool accepted = false;
    bool done = false;
    bool darkMode = false;
    COLORREF bgColor = RGB(246, 248, 251);
    COLORREF editBgColor = RGB(255, 255, 255);
    COLORREF textColor = RGB(15, 23, 42);
    HBRUSH bgBrush = nullptr;
    HBRUSH editBrush = nullptr;

    void layoutControls(HWND dlg) const {
        if (!dlg) return;
        RECT rc{};
        GetClientRect(dlg, &rc);
        const int cw = std::max(200, static_cast<int>(rc.right - rc.left));
        const int ch = std::max(160, static_cast<int>(rc.bottom - rc.top));
        const int pad = 14;
        const int btnW = 92;
        const int btnH = 28;
        const int btnY = ch - btnH - 12;

        const bool hasTags = !tagHwnds.empty();
        const int tagRowH = hasTags ? 32 : 0;
        const int editTop = 36;
        const int editBottom = std::max(editTop + 72, btnY - 12 - tagRowH);

        if (lblHwnd) MoveWindow(lblHwnd, pad, 12, cw - pad * 2, 20, TRUE);
        if (editHwnd) MoveWindow(editHwnd, pad, editTop, cw - pad * 2, editBottom - editTop, TRUE);

        if (hasTags) {
            int tx = pad;
            const int ty = editBottom + 8;
            for (size_t i = 0; i < tagHwnds.size(); ++i) {
                const int bw = std::clamp(static_cast<int>(tags[i].size()) * 7 + 18, 56, 98);
                const bool fits = (tx + bw <= cw - pad);
                ShowWindow(tagHwnds[i], fits ? SW_SHOW : SW_HIDE);
                if (fits) {
                    MoveWindow(tagHwnds[i], tx, ty, bw, 24, TRUE);
                    tx += bw + 6;
                }
            }
        }

        if (hintHwnd) {
            const int hintW = std::max(80, cw - pad * 2 - btnW * 2 - 20);
            MoveWindow(hintHwnd, pad, btnY + 6, hintW, 20, TRUE);
        }
        if (okHwnd) MoveWindow(okHwnd, cw - pad - btnW * 2 - 8, btnY, btnW, btnH, TRUE);
        if (cancelHwnd) MoveWindow(cancelHwnd, cw - pad - btnW, btnY, btnW, btnH, TRUE);
    }
};

LRESULT CALLBACK reviewNoteDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<NoteDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = kMinNoteDlgW;
            mmi->ptMinTrackSize.y = kMinNoteDlgH;
            return 0;
        }
        case WM_ERASEBKGND:
            if (st && st->bgBrush) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                FillRect(reinterpret_cast<HDC>(wParam), &rc, st->bgBrush);
                return 1;
            }
            break;
        case WM_CTLCOLORDLG:
            if (st && st->bgBrush) {
                return reinterpret_cast<LRESULT>(st->bgBrush);
            }
            break;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            if (st && st->bgBrush) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, st->textColor);
                SetBkColor(hdc, st->bgColor);
                return reinterpret_cast<LRESULT>(st->bgBrush);
            }
            break;
        case WM_CTLCOLOREDIT:
            if (st && st->editBrush) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, st->textColor);
                SetBkColor(hdc, st->editBgColor);
                return reinterpret_cast<LRESULT>(st->editBrush);
            }
            break;
        case WM_SIZE:
            if (st) st->layoutControls(hwnd);
            return 0;
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);
            if (!st) return 0;
            if (id == IDOK && (code == BN_CLICKED || code == 0)) {
                const int len = GetWindowTextLengthW(st->editHwnd);
                std::wstring text(static_cast<size_t>(std::max(0, len)), L'\0');
                if (len > 0) {
                    GetWindowTextW(st->editHwnd, text.data(), len + 1);
                }
                st->resultText = EditorDialogs::toDomainLf(text);
                st->accepted = true;
                st->done = true;
                return 0;
            }
            if (id == IDCANCEL && (code == BN_CLICKED || code == 0)) {
                st->accepted = false;
                st->done = true;
                return 0;
            }
            if (id >= kTagBtnBaseId && id < kTagBtnBaseId + static_cast<int>(st->tags.size()) && code == BN_CLICKED) {
                const std::wstring& tag = st->tags[static_cast<size_t>(id - kTagBtnBaseId)];
                const int len = GetWindowTextLengthW(st->editHwnd);
                std::wstring cur(static_cast<size_t>(std::max(0, len)), L'\0');
                if (len > 0) GetWindowTextW(st->editHwnd, cur.data(), len + 1);
                if (cur.find(tag) == std::wstring::npos) {
                    if (!cur.empty() && cur.back() != L' ' && cur.back() != L',' && cur.back() != L'\n' && cur.back() != L'\r') {
                        cur += L", ";
                    }
                    cur += tag;
                    SetWindowTextW(st->editHwnd, cur.c_str());
                }
                SetFocus(st->editHwnd);
                const LPARAM endPos = static_cast<LPARAM>(cur.size());
                SendMessageW(st->editHwnd, EM_SETSEL, static_cast<WPARAM>(endPos), endPos);
                SendMessageW(st->editHwnd, EM_SCROLLCARET, 0, 0);
                return 0;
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

} // namespace

std::wstring EditorDialogs::toEditCrLf(const std::wstring& lfText) {
    std::wstring out;
    out.reserve(lfText.size() + 16);
    for (size_t i = 0; i < lfText.size(); ++i) {
        if (lfText[i] == L'\r') {
            out.push_back(L'\r');
            if (i + 1 < lfText.size() && lfText[i + 1] == L'\n') {
                out.push_back(L'\n');
                ++i;
            } else {
                out.push_back(L'\n');
            }
        } else if (lfText[i] == L'\n') {
            out.push_back(L'\r');
            out.push_back(L'\n');
        } else {
            out.push_back(lfText[i]);
        }
    }
    return out;
}

std::wstring EditorDialogs::toDomainLf(const std::wstring& editText) {
    std::wstring out;
    out.reserve(editText.size());
    for (size_t i = 0; i < editText.size(); ++i) {
        if (editText[i] == L'\r') {
            if (i + 1 < editText.size() && editText[i + 1] == L'\n') {
                ++i;
            }
            out.push_back(L'\n');
        } else {
            out.push_back(editText[i]);
        }
    }
    return out;
}

std::optional<std::wstring> EditorDialogs::promptReviewNote(
    HWND owner,
    const std::wstring& title,
    const std::wstring& prompt,
    const std::wstring& initialText,
    const std::vector<std::wstring>& presetTags) {
    static constexpr wchar_t kClassName[] = L"FastSnipReviewNoteDlgClass";
    static bool registered = false;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = reviewNoteDlgProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    NoteDialogState st;
    const size_t maxTags = std::min<size_t>(presetTags.size(), 7);
    st.tags.assign(presetTags.begin(), presetTags.begin() + static_cast<ptrdiff_t>(maxTags));

    const bool hasTags = !st.tags.empty();
    const int dlgW = 580;
    const int dlgH = hasTags ? 336 : 298;

    RECT refRect{};
    if (owner && GetWindowRect(owner, &refRect)) {
        // Center over owner window
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &refRect, 0);
    }
    const int x = refRect.left + std::max(0, static_cast<int>(refRect.right - refRect.left) - dlgW) / 2;
    const int y = refRect.top + std::max(0, static_cast<int>(refRect.bottom - refRect.top) - dlgH) / 2;

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kClassName,
        title.empty() ? L"Review Note" : title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME,
        x, y, dlgW, dlgH,
        owner, nullptr, hInst, &st);
    if (!dlg) return std::nullopt;

    st.darkMode = EditorPalette::isDark();
    st.bgColor = st.darkMode ? RGB(28, 33, 43) : RGB(246, 248, 251);
    st.editBgColor = st.darkMode ? RGB(20, 24, 33) : RGB(255, 255, 255);
    st.textColor = st.darkMode ? RGB(236, 241, 248) : RGB(15, 23, 42);
    st.bgBrush = CreateSolidBrush(st.bgColor);
    st.editBrush = CreateSolidBrush(st.editBgColor);
    EditorPalette::applyWindowTitleBarTheme(dlg);

    HFONT font = CreateFontW(
        -14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT hintFont = CreateFontW(
        -12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    const std::wstring initialEdit = toEditCrLf(initialText);

    st.lblHwnd = CreateWindowExW(
        0, L"STATIC", prompt.c_str(),
        WS_CHILD | WS_VISIBLE,
        0, 0, 100, 20,
        dlg, nullptr, hInst, nullptr);
    st.editHwnd = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", initialEdit.c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL,
        0, 0, 100, 140,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kNoteEditId)), hInst, nullptr);
    st.hintHwnd = CreateWindowExW(
        0, L"STATIC", L"Enter: newline  •  Ctrl+Enter: save  •  Esc: cancel",
        WS_CHILD | WS_VISIBLE,
        0, 0, 260, 20,
        dlg, nullptr, hInst, nullptr);

    if (font) {
        SendMessageW(st.lblHwnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        SendMessageW(st.editHwnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    }
    if (hintFont) {
        SendMessageW(st.hintHwnd, WM_SETFONT, reinterpret_cast<WPARAM>(hintFont), FALSE);
    }

    if (hasTags) {
        st.tagHwnds.reserve(st.tags.size());
        for (size_t i = 0; i < st.tags.size(); ++i) {
            HWND btn = CreateWindowExW(
                0, L"BUTTON", st.tags[i].c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 72, 24,
                dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kTagBtnBaseId + static_cast<int>(i))), hInst, nullptr);
            if (font) SendMessageW(btn, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            st.tagHwnds.push_back(btn);
        }
    }

    st.okHwnd = CreateWindowExW(
        0, L"BUTTON", L"Save Note",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 92, 28,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)), hInst, nullptr);
    st.cancelHwnd = CreateWindowExW(
        0, L"BUTTON", L"Cancel",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 92, 28,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)), hInst, nullptr);
    if (font) {
        SendMessageW(st.okHwnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        SendMessageW(st.cancelHwnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    }
    if (st.darkMode) {
        SetWindowTheme(st.editHwnd, L"DarkMode_Explorer", nullptr);
        SetWindowTheme(st.okHwnd, L"DarkMode_Explorer", nullptr);
        SetWindowTheme(st.cancelHwnd, L"DarkMode_Explorer", nullptr);
        for (HWND tb : st.tagHwnds) {
            SetWindowTheme(tb, L"DarkMode_Explorer", nullptr);
        }
    }

    st.layoutControls(dlg);

    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);
    SetFocus(st.editHwnd);
    const LPARAM endPos = static_cast<LPARAM>(initialEdit.size());
    SendMessageW(st.editHwnd, EM_SETSEL, static_cast<WPARAM>(endPos), endPos);
    SendMessageW(st.editHwnd, EM_SCROLLCARET, 0, 0);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN) {
            const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (msg.wParam == VK_ESCAPE) {
                PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
                continue;
            }
            if (ctrl && msg.wParam == VK_RETURN) {
                PostMessageW(dlg, WM_COMMAND, IDOK, 0);
                continue;
            }
            if (ctrl && msg.wParam == 'A' && msg.hwnd == st.editHwnd) {
                SendMessageW(st.editHwnd, EM_SETSEL, 0, -1);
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
    if (hintFont) DeleteObject(hintFont);
    if (st.bgBrush) DeleteObject(st.bgBrush);
    if (st.editBrush) DeleteObject(st.editBrush);

    if (st.accepted) return st.resultText;
    return std::nullopt;
}

namespace {

constexpr wchar_t kApproveWarnClassName[] = L"FastSnipApproveMarkupWarnDlg";
constexpr int kBtnSendInsteadId = 2001;
constexpr int kBtnApproveAnywayId = 2002;

struct ApproveWarnState {
    bool done = false;
    ApproveMarkupChoice choice = ApproveMarkupChoice::Cancel;
    bool darkMode = false;
    COLORREF bgColor = RGB(246, 248, 251);
    COLORREF textColor = RGB(15, 23, 42);
    HBRUSH bgBrush = nullptr;
};

LRESULT CALLBACK approveWarnDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<ApproveWarnState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_ERASEBKGND:
            if (st && st->bgBrush) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                FillRect(reinterpret_cast<HDC>(wParam), &rc, st->bgBrush);
                return 1;
            }
            break;
        case WM_CTLCOLORDLG:
            if (st && st->bgBrush) {
                return reinterpret_cast<LRESULT>(st->bgBrush);
            }
            break;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            if (st && st->bgBrush) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, st->textColor);
                SetBkColor(hdc, st->bgColor);
                return reinterpret_cast<LRESULT>(st->bgBrush);
            }
            break;
        case WM_COMMAND: {
            if (!st) return 0;
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);
            if (code != BN_CLICKED && code != 0) break;
            if (id == kBtnSendInsteadId) {
                st->choice = ApproveMarkupChoice::SendFeedbackInstead;
                st->done = true;
                return 0;
            }
            if (id == kBtnApproveAnywayId) {
                st->choice = ApproveMarkupChoice::ApproveAnyway;
                st->done = true;
                return 0;
            }
            if (id == IDCANCEL) {
                st->choice = ApproveMarkupChoice::Cancel;
                st->done = true;
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) {
                st->choice = ApproveMarkupChoice::Cancel;
                st->done = true;
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

ApproveMarkupChoice EditorDialogs::confirmApproveWithMarkup(
    HWND owner,
    const std::wstring& feedbackSummary,
    const std::wstring& sheetLabel,
    bool isMultiSheetStep) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static bool sWarnClassReg = false;
    if (!sWarnClassReg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = approveWarnDlgProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = kApproveWarnClassName;
        RegisterClassExW(&wc);
        sWarnClassReg = true;
    }

    constexpr int kW = 484;
    constexpr int kH = 212;
    int posX = 220;
    int posY = 220;
    if (owner) {
        RECT orct{};
        GetWindowRect(owner, &orct);
        posX = orct.left + std::max(0, static_cast<int>(orct.right - orct.left - kW) / 2);
        posY = orct.top + std::max(0, static_cast<int>(orct.bottom - orct.top - kH) / 2);
    }

    const bool hasSheet = !sheetLabel.empty();
    ApproveWarnState st;
    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE,
        kApproveWarnClassName,
        hasSheet ? L"Approve Sheet with Markup?" : L"Approve with Markup?",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        posX,
        posY,
        kW,
        kH,
        owner,
        nullptr,
        hInst,
        &st);
    if (!dlg) return ApproveMarkupChoice::Cancel;

    st.darkMode = EditorPalette::isDark();
    st.bgColor = st.darkMode ? RGB(28, 33, 43) : RGB(246, 248, 251);
    st.textColor = st.darkMode ? RGB(236, 241, 248) : RGB(15, 23, 42);
    st.bgBrush = CreateSolidBrush(st.bgColor);
    EditorPalette::applyWindowTitleBarTheme(dlg);

    HFONT titleFont = CreateFontW(
        -16, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT bodyFont = CreateFontW(
        -14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    RECT cr{};
    GetClientRect(dlg, &cr);
    const int cw = std::max(360, static_cast<int>(cr.right - cr.left));
    const int ch = std::max(140, static_cast<int>(cr.bottom - cr.top));

    HWND iconHwnd = CreateWindowExW(
        0, L"STATIC", nullptr,
        WS_CHILD | WS_VISIBLE | SS_ICON,
        18, 18, 32, 32,
        dlg, nullptr, hInst, nullptr);
    SendMessageW(iconHwnd, STM_SETICON, reinterpret_cast<WPARAM>(LoadIconW(nullptr, IDI_WARNING)), 0);

    const std::wstring headerText = hasSheet
        ? (L"Sheet \"" + sheetLabel + L"\" contains markup/feedback.")
        : L"This review contains markup/feedback.";
    HWND headHwnd = CreateWindowExW(
        0, L"STATIC", headerText.c_str(),
        WS_CHILD | WS_VISIBLE,
        62, 16, cw - 78, 24,
        dlg, nullptr, hInst, nullptr);

    const std::wstring bodyText =
        L"Detected " + (feedbackSummary.empty() ? std::wstring(L"markup") : feedbackSummary) +
        (hasSheet
            ? L".\r\n\r\nAre you sure you want to mark this sheet APPROVED, or did you mean to submit your markup as feedback?"
            : L".\r\n\r\nAre you sure you want to mark this review APPROVED, or did you mean to send your markup as feedback?");
    HWND bodyHwnd = CreateWindowExW(
        0, L"STATIC", bodyText.c_str(),
        WS_CHILD | WS_VISIBLE,
        62, 44, cw - 78, ch - 96,
        dlg, nullptr, hInst, nullptr);

    const int btnH = 30;
    const int btnY = ch - btnH - 14;
    const int cancelW = 86;
    const int approveW = 128;
    const int sendW = 124;
    const int gap = 8;
    const int cancelX = cw - 16 - cancelW;
    const int approveX = cancelX - gap - approveW;
    const int sendX = approveX - gap - sendW;

    const wchar_t* sendLabel = hasSheet
        ? (isMultiSheetStep ? L"Submit Sheet" : L"Finish & Send")
        : L"Send to Agent";
    HWND sendBtn = CreateWindowExW(
        0, L"BUTTON", sendLabel,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        sendX, btnY, sendW, btnH,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kBtnSendInsteadId)), hInst, nullptr);
    HWND approveBtn = CreateWindowExW(
        0, L"BUTTON", L"Approve Anyway",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        approveX, btnY, approveW, btnH,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kBtnApproveAnywayId)), hInst, nullptr);
    HWND cancelBtn = CreateWindowExW(
        0, L"BUTTON", L"Cancel",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        cancelX, btnY, cancelW, btnH,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)), hInst, nullptr);

    if (titleFont) SendMessageW(headHwnd, WM_SETFONT, reinterpret_cast<WPARAM>(titleFont), FALSE);
    if (bodyFont) {
        SendMessageW(bodyHwnd, WM_SETFONT, reinterpret_cast<WPARAM>(bodyFont), FALSE);
        SendMessageW(sendBtn, WM_SETFONT, reinterpret_cast<WPARAM>(bodyFont), FALSE);
        SendMessageW(approveBtn, WM_SETFONT, reinterpret_cast<WPARAM>(bodyFont), FALSE);
        SendMessageW(cancelBtn, WM_SETFONT, reinterpret_cast<WPARAM>(bodyFont), FALSE);
    }
    if (st.darkMode) {
        SetWindowTheme(sendBtn, L"DarkMode_Explorer", nullptr);
        SetWindowTheme(approveBtn, L"DarkMode_Explorer", nullptr);
        SetWindowTheme(cancelBtn, L"DarkMode_Explorer", nullptr);
    }

    if (owner) EnableWindow(owner, FALSE);
    MessageBeep(MB_ICONWARNING);
    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);
    SetFocus(cancelBtn);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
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
    if (titleFont) DeleteObject(titleFont);
    if (bodyFont) DeleteObject(bodyFont);
    if (st.bgBrush) DeleteObject(st.bgBrush);
    return st.choice;
}

} // namespace fastsnip
