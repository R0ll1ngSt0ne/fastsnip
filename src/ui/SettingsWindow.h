#pragma once

#include "app/AppConfig.h"
#include "render/D2DContext.h"
#include "storage/AutoSaveCleaner.h"
#include "ui/SettingsPageRenderer.h"
#include "ui/SettingsWidgets.h"

#include <d2d1.h>
#include <wrl/client.h>

#include <optional>
#include <string>
#include <vector>
#include <windows.h>

namespace fastsnip {

// Thin Win32 + Direct2D Settings shell hosting the left category sidebar,
// sticky header, scrollable viewport, resize grip, and SettingsPageRenderer.
class SettingsWindow {
public:
    SettingsWindow(HINSTANCE hInstance, D2DContext& d2d);
    ~SettingsWindow();

    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    bool create();
    void destroy();

    void setCallbacks(SettingsCallbacks callbacks) { callbacks_ = std::move(callbacks); }

    void open(
        const AppConfig& config,
        bool autoStartEnabled,
        bool fsnipAssociated,
        const std::wstring& appVersion,
        const std::wstring& availableUpdateVersion,
        SettingsCategory initialCategory = SettingsCategory::GeneralCapture,
        bool isElevated = false,
        bool viewerRegistered = false,
        bool pdfReaderRegistered = false);

    void syncState(
        const AppConfig& config,
        bool autoStartEnabled,
        bool fsnipAssociated,
        const std::wstring& availableUpdateVersion,
        const std::wstring& statusBanner = L"",
        bool isElevated = false,
        bool viewerRegistered = false,
        bool pdfReaderRegistered = false);

    void refreshFolderStats();
    void applyTheme();
    void hide();
    bool isVisible() const noexcept;
    HWND hwnd() const noexcept { return hwnd_; }

    void renderToTarget(ID2D1RenderTarget* rt, int width, int height, bool isMaximized = false);

    // Copies the matching hit callback out of `hits_` before invoking so re-entrant paints
    // (e.g. ShellExecuteW / modal pickers / showToast) can never destroy the active closure.
    bool dispatchClickAt(float mx, float my);

    // Inspection helper for hit-test & re-entrancy regression tests.
    std::optional<D2D1_RECT_F> hitRectForId(int hitId) const noexcept;

    void setStateForPreview(
        const AppConfig& config,
        bool autoStartEnabled,
        bool fsnipAssociated,
        const std::wstring& appVersion,
        const std::wstring& availableUpdateVersion,
        SettingsCategory category,
        const FolderUsageStats& stats,
        bool isElevated = false);

private:
    static constexpr float kSidebarW = 212.0f;
    static constexpr float kHeaderAreaH = 78.0f;
    static constexpr int kMinWindowW = 780;
    static constexpr int kMinWindowH = 540;

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void ensureRenderTarget();
    void render();
    void renderSidebar(ID2D1RenderTarget* rt, float h);
    void renderActivePage(ID2D1RenderTarget* rt, float clientW, float clientH);
    void renderResizeGrip(ID2D1RenderTarget* rt, float clientW, float clientH, bool isMaximized) const;
    void renderToast(ID2D1RenderTarget* rt, float clientW, float clientH) const;
    SettingsPageContext buildPageContext();

    void commitConfigChange(const std::wstring& toastMsg = L"Settings saved");
    void showToast(const std::wstring& msg);

    HINSTANCE hInstance_;
    D2DContext& d2d_;
    SettingsWidgets widgets_;
    SettingsPageRenderer pageRenderer_;
    SettingsCallbacks callbacks_;

    HWND hwnd_ = nullptr;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    int clientW_ = 884;
    int clientH_ = 670;

    SettingsCategory activeCategory_ = SettingsCategory::GeneralCapture;
    float scrollY_ = 0.0f;
    float maxScrollY_ = 0.0f;

    AppConfig config_{};
    bool autoStartEnabled_ = false;
    bool fsnipAssociated_ = false;
    bool viewerRegistered_ = false;
    bool pdfReaderRegistered_ = false;
    bool isElevated_ = false;
    std::wstring appVersion_ = L"1.3.2";
    std::wstring availableUpdateVersion_;
    FolderUsageStats folderStats_{};

    std::vector<SettingsHitItem> hits_;
    int hoveredHitId_ = -1;

    std::wstring toastText_;
    DWORD toastExpireTick_ = 0;
};

} // namespace fastsnip
