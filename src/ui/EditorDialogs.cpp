#include "ui/EditorDialogs.h"

#include <commdlg.h>
#include <dwmapi.h>
#include <shlobj.h>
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
        L"Bitmap (*.bmp)\0*.bmp\0";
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
        L"FastSnip & Images (*.fsnip;*.png;*.jpg;*.bmp;*.gif)\0*.fsnip;*.png;*.jpg;*.jpeg;*.bmp;*.gif\0"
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

struct NoteDialogState {
    HWND editHwnd = nullptr;
    std::vector<std::wstring> tags;
    std::wstring resultText;
    bool accepted = false;
    bool done = false;
};

LRESULT CALLBACK reviewNoteDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<NoteDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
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
                st->resultText = std::move(text);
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
                    if (!cur.empty() && cur.back() != L' ' && cur.back() != L',') cur += L", ";
                    cur += tag;
                    SetWindowTextW(st->editHwnd, cur.c_str());
                }
                SetFocus(st->editHwnd);
                const LPARAM endPos = static_cast<LPARAM>(cur.size());
                SendMessageW(st->editHwnd, EM_SETSEL, static_cast<WPARAM>(endPos), endPos);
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
    const int dlgW = 500;
    const int dlgH = hasTags ? 196 : 160;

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
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, dlgW, dlgH,
        owner, nullptr, hInst, &st);
    if (!dlg) return std::nullopt;

    const BOOL dark = TRUE;
    DwmSetWindowAttribute(dlg, 20, &dark, sizeof(dark));

    HFONT font = CreateFontW(
        -14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    RECT rc{};
    GetClientRect(dlg, &rc);
    const int cw = rc.right - rc.left;
    const int ch = rc.bottom - rc.top;
    const int pad = 14;

    HWND lbl = CreateWindowExW(
        0, L"STATIC", prompt.c_str(),
        WS_CHILD | WS_VISIBLE,
        pad, 12, cw - pad * 2, 20,
        dlg, nullptr, hInst, nullptr);
    st.editHwnd = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", initialText.c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        pad, 36, cw - pad * 2, 26,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kNoteEditId)), hInst, nullptr);

    if (font) {
        SendMessageW(lbl, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        SendMessageW(st.editHwnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    }

    if (hasTags) {
        int tx = pad;
        const int ty = 70;
        for (size_t i = 0; i < st.tags.size(); ++i) {
            const int bw = std::clamp(static_cast<int>(st.tags[i].size()) * 7 + 16, 52, 92);
            if (tx + bw > cw - pad) break;
            HWND btn = CreateWindowExW(
                0, L"BUTTON", st.tags[i].c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                tx, ty, bw, 24,
                dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kTagBtnBaseId + static_cast<int>(i))), hInst, nullptr);
            if (font) SendMessageW(btn, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            tx += bw + 6;
        }
    }

    const int btnW = 86;
    const int btnH = 28;
    const int btnY = ch - btnH - 12;
    HWND okBtn = CreateWindowExW(
        0, L"BUTTON", L"Save Note",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        cw - pad - btnW * 2 - 8, btnY, btnW, btnH,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)), hInst, nullptr);
    HWND cancelBtn = CreateWindowExW(
        0, L"BUTTON", L"Cancel",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        cw - pad - btnW, btnY, btnW, btnH,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)), hInst, nullptr);
    if (font) {
        SendMessageW(okBtn, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        SendMessageW(cancelBtn, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    }

    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);
    SetFocus(st.editHwnd);
    SendMessageW(st.editHwnd, EM_SETSEL, 0, -1);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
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
    if (font) DeleteObject(font);

    if (st.accepted) return st.resultText;
    return std::nullopt;
}

} // namespace fastsnip
