#include "ui/pdf/PdfSearchBar.h"

#include <algorithm>
#include <cmath>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
constexpr wchar_t kSearchBarProp[] = L"FastSnipPdfSearchBarPtr";
}

PdfSearchBar::PdfSearchBar(D2DContext& d2d) : d2d_(d2d) {}

PdfSearchBar::~PdfSearchBar() {
    destroy();
}

void PdfSearchBar::attachToParent(HWND parentHwnd, HINSTANCE hInstance, PdfSearchBarCallbacks cb) {
    parentHwnd_ = parentHwnd;
    hInstance_ = hInstance;
    callbacks_ = std::move(cb);
    recreateEditResources();

    if (parentHwnd_ && !editHwnd_) {
        editHwnd_ = CreateWindowExW(
            0,
            L"EDIT",
            L"",
            WS_CHILD | ES_AUTOHSCROLL,
            0, 0, 120, 22,
            parentHwnd_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditControlId)),
            hInstance_,
            nullptr);
        if (editHwnd_) {
            SendMessageW(editHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), FALSE);
            SetPropW(editHwnd_, kSearchBarProp, this);
            origEditProc_ = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(editHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(editSubclassProc)));
            ShowWindow(editHwnd_, SW_HIDE);
        }
    }
}

void PdfSearchBar::destroy() {
    if (editHwnd_) {
        if (origEditProc_) {
            SetWindowLongPtrW(editHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origEditProc_));
            origEditProc_ = nullptr;
        }
        RemovePropW(editHwnd_, kSearchBarProp);
        DestroyWindow(editHwnd_);
        editHwnd_ = nullptr;
    }
    if (editFont_) {
        DeleteObject(editFont_);
        editFont_ = nullptr;
    }
    if (editBgBrush_) {
        DeleteObject(editBgBrush_);
        editBgBrush_ = nullptr;
    }
}

void PdfSearchBar::recreateEditResources() {
    if (editBgBrush_) {
        DeleteObject(editBgBrush_);
        editBgBrush_ = nullptr;
    }
    const UiPalette& pal = EditorPalette::current();
    editBgColor_ = RGB(
        static_cast<int>(std::lround(pal.inputBg.r * 255.0f)),
        static_cast<int>(std::lround(pal.inputBg.g * 255.0f)),
        static_cast<int>(std::lround(pal.inputBg.b * 255.0f)));
    editTextColor_ = RGB(
        static_cast<int>(std::lround(pal.text.r * 255.0f)),
        static_cast<int>(std::lround(pal.text.g * 255.0f)),
        static_cast<int>(std::lround(pal.text.b * 255.0f)));
    editBgBrush_ = CreateSolidBrush(editBgColor_);

    if (!editFont_) {
        const UINT dpi = parentHwnd_ ? GetDpiForWindow(parentHwnd_) : 96u;
        const int pxH = -MulDiv(10, static_cast<int>(dpi), 72);
        editFont_ = CreateFontW(
            pxH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }
}

void PdfSearchBar::applyTheme() {
    recreateEditResources();
    if (editHwnd_) {
        InvalidateRect(editHwnd_, nullptr, TRUE);
    }
}

void PdfSearchBar::updateLayout(D2D1_RECT_F viewportBounds) {
    const float w = std::min(kBarW, std::max(240.0f, (viewportBounds.right - viewportBounds.left) - 24.0f));
    const float right = viewportBounds.right - 16.0f;
    const float top = viewportBounds.top + 10.0f;
    barRect_ = D2D1::RectF(right - w, top, right, top + kBarH);
    syncEditChildGeometry();
}

void PdfSearchBar::syncEditChildGeometry() {
    if (!editHwnd_ || !parentHwnd_) return;
    if (!open_) {
        ShowWindow(editHwnd_, SW_HIDE);
        return;
    }

    const UINT dpi = GetDpiForWindow(parentHwnd_);
    const float scale = static_cast<float>(dpi) / 96.0f;
    const float editLeftDip = barRect_.left + 30.0f;
    const float editRightDip = barRect_.right - 196.0f;
    const float editTopDip = barRect_.top + 10.0f;
    const float editH = 20.0f;

    const int x = static_cast<int>(std::lround(editLeftDip * scale));
    const int y = static_cast<int>(std::lround(editTopDip * scale));
    const int w = std::max(60, static_cast<int>(std::lround((editRightDip - editLeftDip) * scale)));
    const int h = std::max(18, static_cast<int>(std::lround(editH * scale)));

    SetWindowPos(editHwnd_, HWND_TOP, x, y, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

void PdfSearchBar::open(D2D1_RECT_F viewportBounds) {
    open_ = true;
    updateLayout(viewportBounds);
    if (editHwnd_) {
        ShowWindow(editHwnd_, SW_SHOW);
        SetFocus(editHwnd_);
        SendMessageW(editHwnd_, EM_SETSEL, 0, -1);
    }
}

void PdfSearchBar::close() {
    if (!open_) return;
    open_ = false;
    hoverBtn_ = BtnId::None;
    if (editHwnd_) {
        ShowWindow(editHwnd_, SW_HIDE);
    }
    if (parentHwnd_) {
        SetFocus(parentHwnd_);
    }
    if (callbacks_.onClose) callbacks_.onClose();
}

void PdfSearchBar::setStatus(int currentMatch1Based, int totalMatches, bool searching) {
    currentMatch_ = currentMatch1Based;
    totalMatches_ = totalMatches;
    searching_ = searching;
}

std::wstring PdfSearchBar::query() const {
    if (!editHwnd_) return {};
    const int len = GetWindowTextLengthW(editHwnd_);
    if (len <= 0) return {};
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(editHwnd_, text.data(), len + 1);
    text.resize(static_cast<size_t>(len));
    return text;
}

D2D1_RECT_F PdfSearchBar::buttonRect(BtnId id) const noexcept {
    const float btnH = 26.0f;
    const float top = barRect_.top + (kBarH - btnH) * 0.5f;
    const float r = barRect_.right - 6.0f;
    switch (id) {
        case BtnId::Close: return D2D1::RectF(r - 24.0f, top, r, top + btnH);
        case BtnId::Next: return D2D1::RectF(r - 50.0f, top, r - 26.0f, top + btnH);
        case BtnId::Prev: return D2D1::RectF(r - 76.0f, top, r - 52.0f, top + btnH);
        case BtnId::WholeWord: return D2D1::RectF(r - 104.0f, top, r - 80.0f, top + btnH);
        case BtnId::MatchCase: return D2D1::RectF(r - 130.0f, top, r - 106.0f, top + btnH);
        default: return D2D1::RectF(0, 0, 0, 0);
    }
}

void PdfSearchBar::render(ID2D1RenderTarget* rt) const {
    if (!open_ || !rt) return;

    const UiPalette& pal = EditorPalette::current();
    ComPtr<ID2D1SolidColorBrush> shadowBrush, bgBrush, inputBrush, borderBrush, hoverBrush, activeBrush, accentBrush, textBrush, mutedBrush;
    rt->CreateSolidColorBrush(pal.canvasShadow, &shadowBrush);
    rt->CreateSolidColorBrush(pal.pillBg, &bgBrush);
    rt->CreateSolidColorBrush(pal.inputBg, &inputBrush);
    rt->CreateSolidColorBrush(pal.border, &borderBrush);
    rt->CreateSolidColorBrush(pal.btnHover, &hoverBrush);
    rt->CreateSolidColorBrush(pal.btnActive, &activeBrush);
    rt->CreateSolidColorBrush(pal.accent, &accentBrush);
    rt->CreateSolidColorBrush(pal.text, &textBrush);
    rt->CreateSolidColorBrush(pal.mutedText, &mutedBrush);

    // Subtle elevation shadow + pill container
    D2D1_RECT_F shadowR = barRect_;
    shadowR.left -= 1.0f;
    shadowR.right += 1.0f;
    shadowR.top += 2.0f;
    shadowR.bottom += 4.0f;
    rt->FillRoundedRectangle(D2D1::RoundedRect(shadowR, 10.0f, 10.0f), shadowBrush.Get());
    rt->FillRoundedRectangle(D2D1::RoundedRect(barRect_, 9.0f, 9.0f), bgBrush.Get());
    rt->DrawRoundedRectangle(D2D1::RoundedRect(barRect_, 9.0f, 9.0f), borderBrush.Get(), 1.0f);

    // Input backdrop box
    const D2D1_RECT_F inputBox = D2D1::RectF(barRect_.left + 7.0f, barRect_.top + 6.0f, barRect_.right - 192.0f, barRect_.bottom - 6.0f);
    rt->FillRoundedRectangle(D2D1::RoundedRect(inputBox, 6.0f, 6.0f), inputBrush.Get());
    rt->DrawRoundedRectangle(D2D1::RoundedRect(inputBox, 6.0f, 6.0f), borderBrush.Get(), 1.0f);

    drawVectorIcon(rt, d2d_.d2dFactory(), IconId::Search,
                   D2D1::RectF(inputBox.left + 5.0f, inputBox.top + 6.0f, inputBox.left + 20.0f, inputBox.bottom - 6.0f),
                   mutedBrush.Get());

    // Match counter readout
    std::wstring status;
    const std::wstring q = query();
    if (!q.empty()) {
        if (totalMatches_ > 0) {
            status = std::to_wstring(std::max(1, currentMatch_)) + L" / " + std::to_wstring(totalMatches_);
            if (searching_) status += L"+";
        } else if (searching_) {
            status = L"…";
        } else {
            status = L"0 / 0";
        }
    }
    if (!status.empty()) {
        ComPtr<IDWriteTextFormat> cntFmt = d2d_.createTextFormat(11.0f, false);
        cntFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        cntFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        const D2D1_RECT_F cntR = D2D1::RectF(barRect_.right - 190.0f, barRect_.top + 6.0f, barRect_.right - 134.0f, barRect_.bottom - 6.0f);
        rt->DrawText(status.c_str(), static_cast<UINT32>(status.size()), cntFmt.Get(), cntR, mutedBrush.Get());
    }

    ComPtr<IDWriteTextFormat> chipFmt = d2d_.createTextFormat(11.0f, true);
    chipFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    chipFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    auto drawTextBtn = [&](BtnId id, const wchar_t* label, bool active) {
        const D2D1_RECT_F br = buttonRect(id);
        if (active || hoverBtn_ == id) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(br, 5.0f, 5.0f), active ? activeBrush.Get() : hoverBrush.Get());
        }
        if (active) {
            rt->DrawRoundedRectangle(D2D1::RoundedRect(br, 5.0f, 5.0f), accentBrush.Get(), 1.0f);
        }
        rt->DrawText(label, static_cast<UINT32>(wcslen(label)), chipFmt.Get(), br,
                     active ? accentBrush.Get() : textBrush.Get());
    };

    auto drawIconBtn = [&](BtnId id, IconId icon) {
        const D2D1_RECT_F br = buttonRect(id);
        if (hoverBtn_ == id) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(br, 5.0f, 5.0f), hoverBrush.Get());
        }
        drawVectorIcon(rt, d2d_.d2dFactory(), icon,
                       D2D1::RectF(br.left + 5.0f, br.top + 6.0f, br.right - 5.0f, br.bottom - 6.0f),
                       textBrush.Get());
    };

    drawTextBtn(BtnId::MatchCase, L"Aa", matchCase_);
    drawTextBtn(BtnId::WholeWord, L"W", wholeWord_);
    drawIconBtn(BtnId::Prev, IconId::MoveUp);
    drawIconBtn(BtnId::Next, IconId::MoveDown);
    drawIconBtn(BtnId::Close, IconId::CloseIcon);
}

bool PdfSearchBar::isPointInside(float x, float y) const noexcept {
    return open_ && ptInRect(barRect_, x, y);
}

bool PdfSearchBar::onMouseMove(float x, float y) {
    if (!open_) return false;
    const BtnId old = hoverBtn_;
    hoverBtn_ = BtnId::None;
    for (BtnId id : {BtnId::MatchCase, BtnId::WholeWord, BtnId::Prev, BtnId::Next, BtnId::Close}) {
        if (ptInRect(buttonRect(id), x, y)) {
            hoverBtn_ = id;
            break;
        }
    }
    return old != hoverBtn_;
}

void PdfSearchBar::onMouseLeave() {
    hoverBtn_ = BtnId::None;
}

bool PdfSearchBar::onMouseDown(float x, float y) {
    if (!open_ || !ptInRect(barRect_, x, y)) return false;

    if (ptInRect(buttonRect(BtnId::MatchCase), x, y)) {
        matchCase_ = !matchCase_;
        if (callbacks_.onQueryChanged) callbacks_.onQueryChanged(query(), matchCase_, wholeWord_);
        return true;
    }
    if (ptInRect(buttonRect(BtnId::WholeWord), x, y)) {
        wholeWord_ = !wholeWord_;
        if (callbacks_.onQueryChanged) callbacks_.onQueryChanged(query(), matchCase_, wholeWord_);
        return true;
    }
    if (ptInRect(buttonRect(BtnId::Prev), x, y)) {
        if (callbacks_.onFindPrev) callbacks_.onFindPrev();
        return true;
    }
    if (ptInRect(buttonRect(BtnId::Next), x, y)) {
        if (callbacks_.onFindNext) callbacks_.onFindNext();
        return true;
    }
    if (ptInRect(buttonRect(BtnId::Close), x, y)) {
        close();
        return true;
    }
    if (editHwnd_) SetFocus(editHwnd_);
    return true;
}

bool PdfSearchBar::handleParentCommand(WPARAM wParam, LPARAM lParam) {
    if (!open_ || suppressingChange_) return false;
    if (reinterpret_cast<HWND>(lParam) == editHwnd_ && HIWORD(wParam) == EN_CHANGE) {
        if (callbacks_.onQueryChanged) {
            callbacks_.onQueryChanged(query(), matchCase_, wholeWord_);
        }
        return true;
    }
    return false;
}

HBRUSH PdfSearchBar::handleCtlColorEdit(HDC hdc, HWND ctrl) const {
    if (ctrl != editHwnd_ || !editBgBrush_) return nullptr;
    SetBkColor(hdc, editBgColor_);
    SetTextColor(hdc, editTextColor_);
    return editBgBrush_;
}

LRESULT CALLBACK PdfSearchBar::editSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<PdfSearchBar*>(GetPropW(hwnd, kSearchBarProp));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

    if (msg == WM_KEYDOWN) {
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (wParam == VK_ESCAPE) {
            self->close();
            return 0;
        }
        if (wParam == VK_RETURN) {
            if (shift) {
                if (self->callbacks_.onFindPrev) self->callbacks_.onFindPrev();
            } else {
                if (self->callbacks_.onFindNext) self->callbacks_.onFindNext();
            }
            return 0;
        }
        if (wParam == VK_F3) {
            if (shift) {
                if (self->callbacks_.onFindPrev) self->callbacks_.onFindPrev();
            } else {
                if (self->callbacks_.onFindNext) self->callbacks_.onFindNext();
            }
            return 0;
        }
        if (ctrl && wParam == 'A') {
            SendMessageW(hwnd, EM_SETSEL, 0, -1);
            return 0;
        }
    } else if (msg == WM_CHAR && (wParam == VK_RETURN || wParam == VK_ESCAPE)) {
        return 0; // Suppress Windows system beep on Enter/Esc inside single-line EDIT
    }

    return CallWindowProcW(self->origEditProc_, hwnd, msg, wParam, lParam);
}

} // namespace fastsnip
