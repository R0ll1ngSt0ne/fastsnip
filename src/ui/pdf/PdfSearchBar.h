#pragma once

#include "render/D2DContext.h"
#include "ui/EditorTheme.h"

#include <d2d1.h>
#include <functional>
#include <string>
#include <windows.h>

namespace fastsnip {

struct PdfSearchBarCallbacks {
    std::function<void(const std::wstring& query, bool matchCase, bool wholeWord)> onQueryChanged;
    std::function<void()> onFindNext;
    std::function<void()> onFindPrev;
    std::function<void()> onClose;
};

// Sleek floating Light/Dark/System-themed Ctrl+F search pill embedded in PdfReaderWindow.
// Hosts a native Win32 borderless EDIT child control (full IME, selection, clipboard paste)
// alongside Direct2D match-counter, Case/Whole-Word toggles, and Prev/Next/Close buttons.
class PdfSearchBar {
public:
    static constexpr float kBarW = 382.0f;
    static constexpr float kBarH = 40.0f;
    static constexpr int kEditControlId = 5201;

    explicit PdfSearchBar(D2DContext& d2d);
    ~PdfSearchBar();

    PdfSearchBar(const PdfSearchBar&) = delete;
    PdfSearchBar& operator=(const PdfSearchBar&) = delete;

    void attachToParent(HWND parentHwnd, HINSTANCE hInstance, PdfSearchBarCallbacks cb);
    void destroy();

    void open(D2D1_RECT_F viewportBounds);
    void close();
    bool isOpen() const noexcept { return open_; }

    void setStatus(int currentMatch1Based, int totalMatches, bool searching);
    void applyTheme();
    void updateLayout(D2D1_RECT_F viewportBounds);

    std::wstring query() const;
    bool matchCase() const noexcept { return matchCase_; }
    bool wholeWord() const noexcept { return wholeWord_; }
    HWND editHwnd() const noexcept { return editHwnd_; }

    void render(ID2D1RenderTarget* rt) const;
    bool onMouseMove(float x, float y);
    void onMouseLeave();
    bool onMouseDown(float x, float y);
    bool isPointInside(float x, float y) const noexcept;

    // Handles EN_CHANGE from parent WM_COMMAND and WM_CTLCOLOREDIT for Light/Dark edit styling.
    bool handleParentCommand(WPARAM wParam, LPARAM lParam);
    HBRUSH handleCtlColorEdit(HDC hdc, HWND ctrl) const;

private:
    enum class BtnId : int {
        None = -1,
        MatchCase = 0,
        WholeWord = 1,
        Prev = 2,
        Next = 3,
        Close = 4,
    };

    static LRESULT CALLBACK editSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    D2D1_RECT_F buttonRect(BtnId id) const noexcept;
    void syncEditChildGeometry();
    void recreateEditResources();

    static bool ptInRect(D2D1_RECT_F r, float x, float y) noexcept {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    D2DContext& d2d_;
    HWND parentHwnd_ = nullptr;
    HINSTANCE hInstance_ = nullptr;
    HWND editHwnd_ = nullptr;
    WNDPROC origEditProc_ = nullptr;
    HFONT editFont_ = nullptr;
    HBRUSH editBgBrush_ = nullptr;
    COLORREF editBgColor_ = RGB(24, 28, 36);
    COLORREF editTextColor_ = RGB(236, 241, 248);

    PdfSearchBarCallbacks callbacks_;
    bool open_ = false;
    bool suppressingChange_ = false;
    bool matchCase_ = false;
    bool wholeWord_ = false;
    int currentMatch_ = 0;
    int totalMatches_ = 0;
    bool searching_ = false;

    D2D1_RECT_F barRect_{};
    BtnId hoverBtn_ = BtnId::None;
};

} // namespace fastsnip
