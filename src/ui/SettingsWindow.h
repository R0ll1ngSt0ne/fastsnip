#pragma once

#include "app/AppConfig.h"
#include "render/D2DContext.h"
#include "storage/AutoSaveCleaner.h"
#include "ui/SettingsWidgets.h"

#include <d2d1.h>
#include <wrl/client.h>

#include <functional>
#include <string>
#include <vector>
#include <windows.h>

namespace fastsnip {

enum class SettingsCategory : int {
    GeneralCapture = 0,
    AutoSaveQueue = 1,
    RetentionCleanup = 2,
    UpdatesAbout = 3,
};

struct SettingsCallbacks {
    std::function<void(const AppConfig&)> onConfigChanged;
    std::function<void(bool)> onAutoStartToggled;
    std::function<void(bool)> onFileAssocToggled;
    std::function<void()> onRunCleanupNow;
    std::function<void()> onCheckUpdatesNow;
    std::function<void()> onOpenUpdateUrl;
    std::function<void()> onOpenAutoSaveFolder;
    std::function<void()> onOpenConfigIni;
    std::function<void()> onResetDefaults;
};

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
        SettingsCategory initialCategory = SettingsCategory::GeneralCapture);

    void syncState(
        const AppConfig& config,
        bool autoStartEnabled,
        bool fsnipAssociated,
        const std::wstring& availableUpdateVersion,
        const std::wstring& statusBanner = L"");

    void refreshFolderStats();
    void hide();
    bool isVisible() const noexcept;

private:
    static constexpr float kSidebarW = 204.0f;
    static constexpr int kMinWindowW = 760;
    static constexpr int kMinWindowH = 540;

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void ensureRenderTarget();
    void render();
    void renderSidebar();
    void renderActivePage();
    void renderGeneralPage(float x, float y, float w);
    void renderAutoSavePage(float x, float y, float w);
    void renderRetentionPage(float x, float y, float w);
    void renderUpdatesPage(float x, float y, float w);
    void renderToast();

    void commitConfigChange(const std::wstring& toastMsg = L"Settings saved");
    void showToast(const std::wstring& msg);

    HINSTANCE hInstance_;
    D2DContext& d2d_;
    SettingsWidgets widgets_;
    SettingsCallbacks callbacks_;

    HWND hwnd_ = nullptr;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    int clientW_ = 840;
    int clientH_ = 580;

    SettingsCategory activeCategory_ = SettingsCategory::GeneralCapture;
    AppConfig config_{};
    bool autoStartEnabled_ = false;
    bool fsnipAssociated_ = false;
    std::wstring appVersion_ = L"1.3.0";
    std::wstring availableUpdateVersion_;
    FolderUsageStats folderStats_{};

    std::vector<SettingsHitItem> hits_;
    int hoveredHitId_ = -1;

    std::wstring toastText_;
    DWORD toastExpireTick_ = 0;
};

} // namespace fastsnip
