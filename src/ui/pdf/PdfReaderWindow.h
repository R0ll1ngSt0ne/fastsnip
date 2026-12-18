#pragma once

#include "model/CaptureDocument.h"
#include "pdf/PdfDocument.h"
#include "pdf/PdfPageLayout.h"
#include "pdf/PdfTextSelection.h"
#include "pdf/PdfTileCache.h"
#include "render/D2DContext.h"
#include "ui/pdf/PdfCanvasRenderer.h"
#include "ui/pdf/PdfNavigationSidebar.h"
#include "ui/pdf/PdfReaderChrome.h"
#include "ui/pdf/PdfSearchBar.h"

#include <atomic>
#include <cstdint>
#include <d2d1.h>
#include <functional>
#include <string>
#include <vector>
#include <windows.h>
#include <wrl/client.h>

namespace fastsnip {

// Ultra-fast native Win32 + Direct2D PDF Reader window.
// Lazily instantiated on first PDF open and releases all PDF handles, tiles, and worker
// threads immediately on hide so FastSnip's tray idle memory stays minimal.
class PdfReaderWindow {
public:
    PdfReaderWindow(HINSTANCE hInstance, D2DContext& d2d);
    ~PdfReaderWindow();

    PdfReaderWindow(const PdfReaderWindow&) = delete;
    PdfReaderWindow& operator=(const PdfReaderWindow&) = delete;

    // Opens a PDF file (handles encrypted PDF password prompts cleanly).
    bool openFile(const std::wstring& path);
    void destroy();
    void hideAndReleaseMemory();
    void bringToFront();
    void applyTheme();

    bool isVisible() const noexcept;
    bool hasDocument() const noexcept { return doc_.isOpen(); }
    HWND hwnd() const noexcept { return hwnd_; }

    void setOnOpenSettings(std::function<void()> cb) { onOpenSettings_ = std::move(cb); }
    void setOnSnipPageToEditor(std::function<void(CaptureDocument, std::wstring)> cb) {
        onSnipPageToEditor_ = std::move(cb);
    }
    void setOnOpenOtherFile(std::function<void(std::wstring)> cb) { onOpenOtherFile_ = std::move(cb); }

private:
    static constexpr UINT WM_PDF_TILE_READY = WM_APP + 60;
    static constexpr UINT WM_PDF_SEARCH_UPDATED = WM_APP + 61;
    static constexpr UINT_PTR kTimerToast = 601;

    struct NavHistoryPoint {
        int pageIndex = 0;
        float scrollY = 0.0f;
    };

    bool ensureCreated();
    void ensureRenderTarget();
    void render();

    D2D1_RECT_F sidebarRect() const noexcept;
    D2D1_RECT_F viewportRect() const noexcept;
    PdfChromeState buildChromeState() const noexcept;
    void refreshWindowTitle();
    void showToast(const std::wstring& msg);
    void dispatchChromeAction(PdfChromeActionKind action);

    // Navigation & search helpers
    void pushNavHistory();
    void navBack();
    void navForward();
    void jumpToPageWithHistory(int pageIndex, float yFrac = 0.0f);
    void startLiveSearch(const std::wstring& query, bool matchCase, bool wholeWord);
    void stepSearchMatch(int delta);
    void scrollToActiveSearchMatch();
    void copySelectionToClipboard();
    void copyActivePageImageToClipboard();
    void sendCurrentPageToEditor();
    void toggleFullscreen();
    void showCanvasContextMenu(int screenX, int screenY);
    void openExternalUriSafely(const std::wstring& uri);

    // Input handlers
    void onKeyDown(WPARAM key, bool ctrl, bool shift, bool alt);
    void onMouseDown(float x, float y, bool doubleClick);
    void onMouseMove(float x, float y);
    void onMouseUp(float x, float y);
    void onMouseWheel(int delta, bool horizontal, float x, float y);
    bool hitScrollbarTrack(float x, float y, D2D1_RECT_F vp) const noexcept;
    void updateScrollFromThumbDrag(float y, D2D1_RECT_F vp);

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    HINSTANCE hInstance_;
    D2DContext& d2d_;
    HWND hwnd_ = nullptr;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;

    int clientW_ = 1140;
    int clientH_ = 820;
    UINT dpi_ = 96u;

    PdfDocument doc_;
    PdfPageLayout layout_;
    PdfTileCache tileCache_;
    PdfTextSelection selection_;
    PdfCanvasRenderer canvasRenderer_;
    PdfNavigationSidebar sidebar_;
    PdfSearchBar searchBar_;
    PdfReaderChrome chrome_;

    // Coalesced async message flags
    std::atomic<bool> tilePostPending_{false};
    std::atomic<bool> searchPostPending_{false};

    // UI state
    bool sidebarOpen_ = true;
    bool darkPaper_ = false;
    bool isFullscreen_ = false;
    WINDOWPLACEMENT savedPlacement_{sizeof(WINDOWPLACEMENT)};
    DWORD savedStyle_ = 0;

    // Navigation history
    std::vector<NavHistoryPoint> navHistory_;
    int navHistoryPos_ = -1;

    // Search state snapshot (UI thread mirror)
    PdfSearchSnapshot searchSnap_{};
    int activeMatchIndex_ = -1;
    bool searchScrolledFirst_ = false;

    // Pointer interaction state
    bool spaceDown_ = false;
    bool isPanning_ = false;
    float panLastX_ = 0.0f;
    float panLastY_ = 0.0f;
    bool draggingScrollbar_ = false;
    float scrollbarGrabOffsetY_ = 0.0f;
    DWORD lastClickTick_ = 0;
    int clickCount_ = 0;
    float lastClickX_ = 0.0f;
    float lastClickY_ = 0.0f;

    // Hover feedback
    PdfLinkTarget hoverLink_{};
    bool hoverOverText_ = false;
    bool mouseTracked_ = false;

    std::wstring toastText_;
    DWORD toastExpireTick_ = 0;

    std::function<void()> onOpenSettings_;
    std::function<void(CaptureDocument, std::wstring)> onSnipPageToEditor_;
    std::function<void(std::wstring)> onOpenOtherFile_;
};

} // namespace fastsnip
