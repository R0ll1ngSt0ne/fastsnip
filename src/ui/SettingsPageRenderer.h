#pragma once

#include "app/AppConfig.h"
#include "render/D2DContext.h"
#include "storage/AutoSaveCleaner.h"
#include "ui/SettingsWidgets.h"

#include <d2d1.h>
#include <functional>
#include <string>
#include <windows.h>

namespace fastsnip {

enum class SettingsCategory : int {
    GeneralCapture = 0,
    Toolbar = 1,
    AutoSaveQueue = 2,
    RetentionCleanup = 3,
    UpdatesAbout = 4,
};

struct SettingsCallbacks {
    std::function<void(const AppConfig&)> onConfigChanged;
    std::function<void(bool)> onAutoStartToggled;
    std::function<void(bool)> onRunElevatedToggled;
    std::function<void(bool)> onFileAssocToggled;
    std::function<void(bool)> onViewerRegistryToggled;
    std::function<void(bool)> onPdfReaderRegistryToggled;
    std::function<void()> onOpenDefaultAppsSettings;
    std::function<void()> onRunCleanupNow;
    std::function<void()> onCheckUpdatesNow;
    std::function<void()> onOpenUpdateUrl;
    std::function<void()> onOpenAutoSaveFolder;
    std::function<void()> onOpenConfigIni;
    std::function<void()> onResetDefaults;
};

struct SettingsPageContext {
    HWND ownerHwnd = nullptr;
    AppConfig* config = nullptr;
    bool* autoStartEnabled = nullptr;
    bool* fsnipAssociated = nullptr;
    bool* viewerRegistered = nullptr;
    bool* pdfReaderRegistered = nullptr;
    bool isElevated = false;
    const std::wstring* appVersion = nullptr;
    const std::wstring* availableUpdateVersion = nullptr;
    const FolderUsageStats* folderStats = nullptr;
    const SettingsCallbacks* callbacks = nullptr;
    std::function<void(const std::wstring&)> commitConfigChange;
    std::function<void(const std::wstring&)> showToast;
    std::function<void()> refreshFolderStats;
};

// Dedicated Direct2D page renderer for the 5 SettingsWindow categories
// (General & Capture, Toolbar Icons, Auto-Save Queue, Retention & Cleanup, Updates & About).
class SettingsPageRenderer {
public:
    SettingsPageRenderer(D2DContext& d2d, SettingsWidgets& widgets);

    void renderPageHeader(ID2D1RenderTarget* rt, SettingsCategory category, float x, float y, float w) const;

    // Renders (or measures when rt == nullptr) all cards for the active category. Returns bottom Y.
    float renderCategoryCards(
        ID2D1RenderTarget* rt,
        SettingsCategory category,
        float x,
        float y,
        float w,
        const SettingsPageContext& ctx) const;

private:
    float renderGeneralCards(ID2D1RenderTarget* rt, float x, float y, float w, const SettingsPageContext& ctx) const;
    float renderToolbarCards(ID2D1RenderTarget* rt, float x, float y, float w, const SettingsPageContext& ctx) const;
    float renderAutoSaveCards(ID2D1RenderTarget* rt, float x, float y, float w, const SettingsPageContext& ctx) const;
    float renderRetentionCards(ID2D1RenderTarget* rt, float x, float y, float w, const SettingsPageContext& ctx) const;
    float renderUpdatesCards(ID2D1RenderTarget* rt, float x, float y, float w, const SettingsPageContext& ctx) const;

    D2DContext& d2d_;
    SettingsWidgets& widgets_;
};

} // namespace fastsnip
