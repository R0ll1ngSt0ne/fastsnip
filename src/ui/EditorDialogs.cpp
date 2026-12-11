#include "ui/EditorDialogs.h"

#include <commdlg.h>
#include <shlobj.h>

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

} // namespace fastsnip
