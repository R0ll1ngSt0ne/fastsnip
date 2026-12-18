#include "ui/SettingsPageRenderer.h"

#include "ui/EditorDialogs.h"
#include "ui/EditorTheme.h"

#include <iomanip>
#include <sstream>
#include <vector>
#include <windows.h>
#include <shellapi.h>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

namespace {
const std::vector<int> kFpsValues = {10, 15, 30, 60};
const std::vector<int> kMaxFrameValues = {30, 60, 90, 150};
const std::vector<int> kAgeValues = {0, 7, 14, 30, 90};
const std::vector<int> kSizeValues = {0, 250, 500, 1024, 2048};
const std::vector<int> kCountValues = {0, 100, 250, 500, 1000};

int indexOfValue(const std::vector<int>& list, int value, int fallback = 0) noexcept {
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i] == value) return static_cast<int>(i);
    }
    return fallback;
}
} // namespace

SettingsPageRenderer::SettingsPageRenderer(D2DContext& d2d, SettingsWidgets& widgets)
    : d2d_(d2d), widgets_(widgets) {}

void SettingsPageRenderer::renderPageHeader(
    ID2D1RenderTarget* rt,
    SettingsCategory category,
    float x,
    float y,
    float w) const {
    switch (category) {
        case SettingsCategory::GeneralCapture:
            widgets_.drawPageHeader(rt, x, y, w, L"General & Capture", L"Configure theme appearance, startup behavior, file associations, and burst defaults.");
            break;
        case SettingsCategory::Toolbar:
            widgets_.drawPageHeader(rt, x, y, w, L"Toolbar Icons", L"Choose which tools and action buttons appear on the Editor toolbar (all remain in menus).");
            break;
        case SettingsCategory::AutoSaveQueue:
            widgets_.drawPageHeader(rt, x, y, w, L"Auto-Save Queue", L"Persist screenshots asynchronously on a dedicated background thread with zero UI delay.");
            break;
        case SettingsCategory::RetentionCleanup:
            widgets_.drawPageHeader(rt, x, y, w, L"Retention & Cleanup", L"Keep your auto-save folder tidy automatically without ever deleting unrelated files.");
            break;
        case SettingsCategory::UpdatesAbout:
            widgets_.drawPageHeader(rt, x, y, w, L"Updates & About", L"Rate-limit-free GitHub Releases update notifications and configuration shortcuts.");
            break;
    }
}

float SettingsPageRenderer::renderCategoryCards(
    ID2D1RenderTarget* rt,
    SettingsCategory category,
    float x,
    float y,
    float w,
    const SettingsPageContext& ctx) const {
    switch (category) {
        case SettingsCategory::GeneralCapture: return renderGeneralCards(rt, x, y, w, ctx);
        case SettingsCategory::Toolbar: return renderToolbarCards(rt, x, y, w, ctx);
        case SettingsCategory::AutoSaveQueue: return renderAutoSaveCards(rt, x, y, w, ctx);
        case SettingsCategory::RetentionCleanup: return renderRetentionCards(rt, x, y, w, ctx);
        case SettingsCategory::UpdatesAbout: return renderUpdatesCards(rt, x, y, w, ctx);
    }
    return y;
}

float SettingsPageRenderer::renderGeneralCards(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    const SettingsPageContext& ctx) const {
    y = widgets_.drawCard(rt, x, y, w, L"APPEARANCE", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        const std::wstring themeLabel =
            (ctx.config->themeMode == ThemeMode::System)
                ? (std::wstring(L"Theme  (Following Windows: ") + (EditorPalette::isDark() ? L"Dark)" : L"Light)"))
                : L"Theme";
        return widgets_.drawSegmentedRow(
            t, ix, iy, iw, 95, themeLabel,
            {L"System", L"Light", L"Dark"},
            static_cast<int>(ctx.config->themeMode),
            [ctx](int idx) {
                ctx.config->themeMode = static_cast<ThemeMode>(idx);
                const wchar_t* names[] = {L"Theme: System", L"Theme: Light", L"Theme: Dark"};
                ctx.commitConfigChange(names[std::clamp(idx, 0, 2)]);
            });
    });

    y = widgets_.drawCard(rt, x, y, w, L"BEHAVIOR & FILE ASSOCIATION", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        float cy = iy;
        cy = widgets_.drawToggleRow(t, ix, cy, iw, 100,
                                    L"Start FastSnip with Windows",
                                    ctx.isElevated
                                        ? L"Uses a silent elevated Task Scheduler logon task (no UAC prompt on reboot)"
                                        : L"Launch silently into the system tray when signing in",
                                    *ctx.autoStartEnabled, [ctx]() {
                                        *ctx.autoStartEnabled = !(*ctx.autoStartEnabled);
                                        if (ctx.callbacks->onAutoStartToggled) ctx.callbacks->onAutoStartToggled(*ctx.autoStartEnabled);
                                        ctx.showToast(*ctx.autoStartEnabled ? L"Auto-start enabled" : L"Auto-start disabled");
                                    });
        cy = widgets_.drawDivider(t, ix, cy, iw);
        cy = widgets_.drawToggleRow(t, ix, cy, iw, 104,
                                    L"Capture over Administrator windows (Run Elevated)",
                                    ctx.isElevated
                                        ? L"Running as Administrator — PrintScreen works over Task Manager & Admin apps"
                                        : L"Relaunches elevated (UAC once) so PrintScreen works over Admin apps",
                                    ctx.config->runElevated || ctx.isElevated, [ctx]() {
                                        const bool wantElevated = !(ctx.config->runElevated || ctx.isElevated);
                                        ctx.config->runElevated = wantElevated;
                                        if (ctx.callbacks->onRunElevatedToggled) {
                                            ctx.callbacks->onRunElevatedToggled(wantElevated);
                                        } else {
                                            ctx.commitConfigChange(wantElevated ? L"Run elevated enabled" : L"Run elevated disabled");
                                        }
                                    });
        cy = widgets_.drawDivider(t, ix, cy, iw);
        cy = widgets_.drawToggleRow(t, ix, cy, iw, 103,
                                    L"Associate .fsnip layered files with FastSnip",
                                    L"Double-click .fsnip files in Explorer to reopen editable layers (per-user, no admin)",
                                    *ctx.fsnipAssociated, [ctx]() {
                                        *ctx.fsnipAssociated = !(*ctx.fsnipAssociated);
                                        if (ctx.callbacks->onFileAssocToggled) ctx.callbacks->onFileAssocToggled(*ctx.fsnipAssociated);
                                        ctx.showToast(*ctx.fsnipAssociated ? L".fsnip associated for current user" : L".fsnip association removed");
                                    });
        cy = widgets_.drawDivider(t, ix, cy, iw);
        if (ctx.viewerRegistered) {
            cy = widgets_.drawToggleRow(t, ix, cy, iw, 105,
                                        L"Register as Windows Image Viewer (PNG, JPG, GIF, WebP, BMP, TIFF)",
                                        L"Adds FastSnip to Windows Default Apps & Explorer 'Open with' (per-user, no admin)",
                                        *ctx.viewerRegistered, [ctx]() {
                                            *ctx.viewerRegistered = !(*ctx.viewerRegistered);
                                            if (ctx.callbacks->onViewerRegistryToggled) ctx.callbacks->onViewerRegistryToggled(*ctx.viewerRegistered);
                                            ctx.showToast(*ctx.viewerRegistered
                                                              ? L"Registered as Windows Image Viewer — click Set Default Apps"
                                                              : L"Image Viewer registration removed");
                                        });
            if (ctx.pdfReaderRegistered) {
                cy = widgets_.drawDivider(t, ix, cy, iw);
                cy = widgets_.drawToggleRow(t, ix, cy, iw, 107,
                                            L"Register as Windows PDF Reader (.pdf)",
                                            L"Opens .pdf files in FastSnip's ultra-fast native PDF Reader via Default Apps & 'Open with'",
                                            *ctx.pdfReaderRegistered, [ctx]() {
                                                *ctx.pdfReaderRegistered = !(*ctx.pdfReaderRegistered);
                                                if (ctx.callbacks->onPdfReaderRegistryToggled) ctx.callbacks->onPdfReaderRegistryToggled(*ctx.pdfReaderRegistered);
                                                ctx.showToast(*ctx.pdfReaderRegistered
                                                                  ? L"Registered as Windows PDF Reader — click Set Default Apps"
                                                                  : L"PDF Reader registration removed");
                                            });
            }
            cy += 4.0f;
            widgets_.drawButton(t, D2D1::RectF(ix, cy, ix + 240.0f, cy + 30.0f), 106, L"Set Default Apps in Windows...", false, [ctx]() {
                if (ctx.viewerRegistered && !(*ctx.viewerRegistered) &&
                    (!ctx.pdfReaderRegistered || !(*ctx.pdfReaderRegistered))) {
                    *ctx.viewerRegistered = true;
                    if (ctx.callbacks->onViewerRegistryToggled) ctx.callbacks->onViewerRegistryToggled(true);
                }
                if (ctx.callbacks->onOpenDefaultAppsSettings) ctx.callbacks->onOpenDefaultAppsSettings();
                ctx.showToast(L"Opened Windows Default Apps — select FastSnip to set defaults");
            });
            cy += 36.0f;
            cy = widgets_.drawDivider(t, ix, cy, iw);
        }
        cy = widgets_.drawToggleRow(t, ix, cy, iw, 101,
                                    L"Auto-copy selection to clipboard",
                                    L"Immediately places PNG + CF_DIB on clipboard after region selection",
                                    ctx.config->autoCopyOnSelect, [ctx]() {
                                        ctx.config->autoCopyOnSelect = !ctx.config->autoCopyOnSelect;
                                        ctx.commitConfigChange(L"Settings saved");
                                    });
        cy = widgets_.drawDivider(t, ix, cy, iw);
        cy = widgets_.drawToggleRow(t, ix, cy, iw, 102,
                                    L"Open Editor automatically after capture",
                                    L"Hold Ctrl while releasing selection to copy without opening the editor",
                                    ctx.config->openEditorByDefault, [ctx]() {
                                        ctx.config->openEditorByDefault = !ctx.config->openEditorByDefault;
                                        ctx.commitConfigChange(L"Settings saved");
                                    });
        return cy;
    });

    y = widgets_.drawCard(rt, x, y, w, L"MULTI-FRAME BURST DEFAULTS", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        float cy = iy;
        cy = widgets_.drawSegmentedRow(
            t, ix, cy, iw, 110, L"Burst Capture Speed (DXGI)",
            {L"10 FPS", L"15 FPS", L"30 FPS", L"60 FPS"},
            indexOfValue(kFpsValues, ctx.config->burstFps, 2),
            [ctx](int idx) {
                ctx.config->burstFps = kFpsValues[static_cast<size_t>(idx)];
                ctx.commitConfigChange(L"Settings saved");
            });
        cy += SettingsWidgets::kRowGap;
        cy = widgets_.drawSegmentedRow(
            t, ix, cy, iw, 120, L"Max Burst Frames",
            {L"30 frames", L"60 frames", L"90 frames", L"150 frames"},
            indexOfValue(kMaxFrameValues, ctx.config->maxBurstFrames, 2),
            [ctx](int idx) {
                ctx.config->maxBurstFrames = kMaxFrameValues[static_cast<size_t>(idx)];
                ctx.commitConfigChange(L"Settings saved");
            });
        return cy;
    });

    y = widgets_.drawCard(rt, x, y, w, L"GLOBAL HOTKEYS", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        float cy = iy;
        cy = widgets_.drawKeyValueRow(t, ix, cy, iw, L"Single Region Snip", L"PrintScreen");
        cy += 4.0f;
        cy = widgets_.drawKeyValueRow(t, ix, cy, iw, L"Start / Stop Rapid Burst", L"Shift + PrintScreen");
        cy += 4.0f;
        cy = widgets_.drawKeyValueRow(t, ix, cy, iw, L"Step-by-Step Multi-Tap", L"Ctrl + PrintScreen");
        return cy;
    });
    return y;
}

float SettingsPageRenderer::renderToolbarCards(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    const SettingsPageContext& ctx) const {
    auto addToggle = [&](ID2D1RenderTarget* t, float ix, float cy, float iw, int hitId,
                         const std::vector<IconId>& icons,
                         const wchar_t* title, const wchar_t* sub, bool ToolbarConfig::* member, bool withDiv) -> float {
        if (withDiv) cy = widgets_.drawDivider(t, ix, cy, iw);
        const bool current = ctx.config->toolbar.*member;
        return widgets_.drawToggleRow(t, ix, cy, iw, hitId, title, sub, current, [ctx, member]() {
            ctx.config->toolbar.*member = !(ctx.config->toolbar.*member);
            ctx.commitConfigChange(L"Toolbar updated");
        }, icons);
    };

    y = widgets_.drawCard(rt, x, y, w, L"QUICK PRESETS", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        constexpr float kBtnW = 190.0f;
        widgets_.drawButton(t, D2D1::RectF(ix, iy, ix + kBtnW, iy + 32.0f), 500, L"Restore Default Toolbar", false, [ctx]() {
            ctx.config->toolbar = ToolbarConfig::defaults();
            ctx.commitConfigChange(L"Toolbar restored to defaults");
        });
        const float x2 = ix + kBtnW + SettingsWidgets::kControlGap;
        widgets_.drawButton(t, D2D1::RectF(x2, iy, std::min(ix + iw, x2 + kBtnW + 10.0f), iy + 32.0f), 501, L"Show All Editing Icons", true, [ctx]() {
            ctx.config->toolbar = ToolbarConfig::allEditingVisible();
            ctx.commitConfigChange(L"All editing icons enabled");
        });
        return iy + 32.0f;
    });

    y = widgets_.drawCard(rt, x, y, w, L"TRANSFORMS & IMAGE EDITING", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        float cy = iy;
        cy = addToggle(t, ix, cy, iw, 510, {IconId::TransformRegion}, L"Visual Free Transform (Q / Ctrl+T)", L"Interactive on-canvas rotate, translate, and scale handles with editable value boxes", &ToolbarConfig::showFreeTransform, false);
        cy = addToggle(t, ix, cy, iw, 511, {IconId::CloneStamp}, L"Clone Stamp Tool (S)", L"Non-destructive Alt+Click pixel cloning brush", &ToolbarConfig::showCloneStamp, true);
        cy = addToggle(t, ix, cy, iw, 512, {IconId::Crop}, L"Crop Canvas (C)", L"Interactive canvas cropping tool", &ToolbarConfig::showCrop, true);
        cy = addToggle(t, ix, cy, iw, 513, {IconId::Tear}, L"Jagged Edge Tear (J)", L"Torn paper border and horizontal/vertical split-cut tool", &ToolbarConfig::showTear, true);
        cy = addToggle(t, ix, cy, iw, 514, {IconId::Resize}, L"Resize Image Button (Ctrl+Alt+I)", L"Quick non-destructive Resize dialog with scale drag bar", &ToolbarConfig::showResizeBtn, true);
        cy = addToggle(t, ix, cy, iw, 515, {IconId::RotateCCW, IconId::RotateCW}, L"Rotate 90° ↺ & ↻ Buttons", L"One-click non-destructive counter-clockwise and clockwise rotation", &ToolbarConfig::showRotateButtons, true);
        cy = addToggle(t, ix, cy, iw, 516, {IconId::FlipH, IconId::FlipV}, L"Flip Horizontal & Vertical Buttons", L"One-click non-destructive horizontal and vertical mirror buttons", &ToolbarConfig::showFlipButtons, true);
        cy = addToggle(t, ix, cy, iw, 517, {IconId::ResetTransform}, L"Reset Image Transforms Button", L"Restores the untouched original lossless image layer in one click", &ToolbarConfig::showResetTransformBtn, true);
        return cy;
    });

    y = widgets_.drawCard(rt, x, y, w, L"ANNOTATION TOOLS", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        float cy = iy;
        cy = addToggle(t, ix, cy, iw, 520, {IconId::Select}, L"Select / Region Copy (V)", L"Select annotations or drag a region to copy, crop, or transform", &ToolbarConfig::showSelect, false);
        cy = addToggle(t, ix, cy, iw, 521, {IconId::Arrow}, L"Arrow (A)", L"Crisp directional callout arrow", &ToolbarConfig::showArrow, true);
        cy = addToggle(t, ix, cy, iw, 522, {IconId::Pen}, L"Freehand Pen (P)", L"Smooth pressure-clean freehand drawing brush", &ToolbarConfig::showPen, true);
        cy = addToggle(t, ix, cy, iw, 523, {IconId::Highlighter}, L"Highlighter (H)", L"Translucent marker highlight stroke", &ToolbarConfig::showHighlighter, true);
        cy = addToggle(t, ix, cy, iw, 524, {IconId::Line}, L"Line (L)", L"Straight vector line", &ToolbarConfig::showLine, true);
        cy = addToggle(t, ix, cy, iw, 525, {IconId::Rect}, L"Rectangle (R)", L"Outlined or translucent-filled rectangle", &ToolbarConfig::showRect, true);
        cy = addToggle(t, ix, cy, iw, 526, {IconId::Ellipse}, L"Ellipse (E)", L"Outlined or translucent-filled ellipse", &ToolbarConfig::showEllipse, true);
        cy = addToggle(t, ix, cy, iw, 527, {IconId::Text}, L"Text Label (T)", L"Inline editable text callout with optional backdrop pill", &ToolbarConfig::showText, true);
        cy = addToggle(t, ix, cy, iw, 528, {IconId::StepBadge}, L"Step Number Badge (N)", L"Auto-incrementing numbered badges with auto-renumbering on delete", &ToolbarConfig::showStepBadge, true);
        cy = addToggle(t, ix, cy, iw, 529, {IconId::Pixelate}, L"Pixelate / Redact (B)", L"Mosaic blur redaction box with adjustable block size", &ToolbarConfig::showPixelate, true);
        cy = addToggle(t, ix, cy, iw, 530, {IconId::Eraser}, L"Circular Eraser (X)", L"Selective annotation mask, pixel eraser, or whole-object delete", &ToolbarConfig::showEraser, true);
        return cy;
    });

    y = widgets_.drawCard(rt, x, y, w, L"QUICK ACTIONS & VIEWER", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        float cy = iy;
        cy = addToggle(t, ix, cy, iw, 540, {IconId::Recents}, L"Recent Captures Sidebar Button (Ctrl+R)", L"Toggle recent captures thumbnail strip", &ToolbarConfig::showRecentsBtn, false);
        cy = addToggle(t, ix, cy, iw, 546, {IconId::Layers}, L"Layers Panel Button (Ctrl+L)", L"Toggle interactive right-side layer stack, visibility, and reorder panel", &ToolbarConfig::showLayersBtn, true);
        cy = addToggle(t, ix, cy, iw, 541, {IconId::Undo, IconId::Redo}, L"Undo & Redo Buttons (Ctrl+Z / Ctrl+Y)", L"Quick history buttons on the toolbar", &ToolbarConfig::showUndoRedo, true);
        cy = addToggle(t, ix, cy, iw, 542, {IconId::Paste}, L"Paste Image Button (Ctrl+V)", L"Open an image directly from the Windows clipboard", &ToolbarConfig::showPasteBtn, true);
        cy = addToggle(t, ix, cy, iw, 543, {IconId::Print}, L"Print Button (Ctrl+P)", L"Print the composited image via Windows Print Dialog", &ToolbarConfig::showPrintBtn, true);
        cy = addToggle(t, ix, cy, iw, 544, {IconId::Info}, L"Image Info & EXIF Button (Alt+Enter)", L"View dimensions, lossless layer info, and EXIF camera metadata", &ToolbarConfig::showImageInfoBtn, true);
        cy = addToggle(t, ix, cy, iw, 545, {IconId::Fullscreen}, L"Fullscreen Viewer Button (F11)", L"Toggle borderless distraction-free image viewer mode", &ToolbarConfig::showFullscreenBtn, true);
        return cy;
    });
    return y;
}

float SettingsPageRenderer::renderAutoSaveCards(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    const SettingsPageContext& ctx) const {
    y = widgets_.drawCard(rt, x, y, w, L"BACKGROUND QUEUE & FILE FORMAT", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        float cy = iy;
        cy = widgets_.drawToggleRow(t, ix, cy, iw, 200,
                                    L"Enable Background Auto-Save Queue",
                                    L"Queues every capture to disk immediately so closing the editor never loses it",
                                    ctx.config->autoSave.enabled, [ctx]() {
                                        ctx.config->autoSave.enabled = !ctx.config->autoSave.enabled;
                                        ctx.commitConfigChange(L"Settings saved");
                                    });
        cy = widgets_.drawDivider(t, ix, cy, iw);
        cy = widgets_.drawToggleRow(t, ix, cy, iw, 201,
                                    L"Auto-save edits when closing Editor",
                                    L"Updates .fsnip in place (or saves _edited PNG) when closing with unsaved edits",
                                    ctx.config->autoSave.saveEditedOnClose, [ctx]() {
                                        ctx.config->autoSave.saveEditedOnClose = !ctx.config->autoSave.saveEditedOnClose;
                                        ctx.commitConfigChange(L"Settings saved");
                                    });
        cy = widgets_.drawDivider(t, ix, cy, iw);
        cy = widgets_.drawSegmentedRow(
            t, ix, cy, iw, 205, L"Auto-Save Document Format",
            {L"Layered .fsnip (Editable)", L"Flattened PNG / Burst", L"Both .fsnip + PNG"},
            static_cast<int>(ctx.config->autoSave.format),
            [ctx](int idx) {
                ctx.config->autoSave.format = static_cast<AutoSaveFormat>(idx);
                ctx.commitConfigChange(L"Settings saved");
            });
        return cy;
    });

    y = widgets_.drawCard(rt, x, y, w, L"DESTINATION FOLDER & ORGANIZATION", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        float cy = iy;
        constexpr float kBtnW = 88.0f;
        constexpr float kGap = SettingsWidgets::kControlGap;
        const float openLeft = ix + iw - kBtnW;
        const float browseLeft = openLeft - kGap - kBtnW;
        const float pathRight = browseLeft - kGap;

        widgets_.drawPathBox(t, D2D1::RectF(ix, cy, pathRight, cy + 32.0f), ctx.config->autoSave.folderPath);
        widgets_.drawButton(t, D2D1::RectF(browseLeft, cy, browseLeft + kBtnW, cy + 32.0f), 202, L"Browse...", false, [ctx]() {
            if (auto picked = EditorDialogs::pickOutputFolder(ctx.ownerHwnd, L"Choose FastSnip Auto-Save Folder")) {
                ctx.config->autoSave.folderPath = *picked;
                ctx.refreshFolderStats();
                ctx.commitConfigChange(L"Auto-save folder updated");
            }
        });
        widgets_.drawButton(t, D2D1::RectF(openLeft, cy, ix + iw, cy + 32.0f), 203, L"Open", false, [ctx]() {
            if (ctx.callbacks->onOpenAutoSaveFolder) ctx.callbacks->onOpenAutoSaveFolder();
        });
        cy += 32.0f + SettingsWidgets::kRowGap;

        cy = widgets_.drawSegmentedRow(
            t, ix, cy, iw, 210, L"Folder Layout",
            {L"Flat Folder", L"Daily Subfolders (YYYY-MM-DD)"},
            static_cast<int>(ctx.config->autoSave.folderLayout),
            [ctx](int idx) {
                ctx.config->autoSave.folderLayout = static_cast<FolderLayout>(idx);
                ctx.commitConfigChange(L"Settings saved");
            });
        return cy;
    });

    y = widgets_.drawCard(rt, x, y, w, L"MULTI-FRAME BURST HANDLING", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        return widgets_.drawSegmentedRow(
            t, ix, iy, iw, 220, L"How multi-frame bursts & multi-tap captures are queued to disk",
            {L"PNG Subfolder", L"Contact Sheet PNG", L"Animated GIF", L"PNG Subfolder + GIF", L"First Frame Only", L"Skip Bursts"},
            static_cast<int>(ctx.config->autoSave.burstMode),
            [ctx](int idx) {
                ctx.config->autoSave.burstMode = static_cast<BurstAutoSaveMode>(idx);
                ctx.commitConfigChange(L"Settings saved");
            },
            3);
    });
    return y;
}

float SettingsPageRenderer::renderRetentionCards(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    const SettingsPageContext& ctx) const {
    y = widgets_.drawCard(rt, x, y, w, L"CURRENT AUTO-SAVE USAGE", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        constexpr float kRowH = 34.0f;
        constexpr float kBtnW = 148.0f;
        if (t) {
            std::wostringstream usageOss;
            usageOss << ctx.folderStats->captureCount
                     << (ctx.folderStats->captureCount == 1 ? L" managed capture  •  " : L" managed captures  •  ")
                     << std::fixed << std::setprecision(1)
                     << (static_cast<double>(ctx.folderStats->totalBytes) / (1024.0 * 1024.0))
                     << L" MB used";
            const std::wstring usageStr = usageOss.str();
            ComPtr<ID2D1SolidColorBrush> fg;
            t->CreateSolidColorBrush(EditorPalette::current().text, &fg);
            if (auto fmt = d2d_.createTextFormat(14.0f, true)) {
                fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                t->DrawTextW(usageStr.c_str(), static_cast<UINT32>(usageStr.size()), fmt.Get(),
                             D2D1::RectF(ix, iy, ix + iw - kBtnW - 12.0f, iy + kRowH), fg.Get());
            }
            widgets_.drawButton(t, D2D1::RectF(ix + iw - kBtnW, iy, ix + iw, iy + kRowH), 300, L"Run Cleanup Now", true, [ctx]() {
                if (ctx.callbacks->onRunCleanupNow) ctx.callbacks->onRunCleanupNow();
            });
        }
        return iy + kRowH;
    });

    y = widgets_.drawCard(rt, x, y, w, L"AUTOMATIC PRUNING RULES (OLDEST FIRST)", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        float cy = iy;
        cy = widgets_.drawSegmentedRow(
            t, ix, cy, iw, 310, L"Maximum Capture Age",
            {L"Forever", L"7 Days", L"14 Days", L"30 Days", L"90 Days"},
            indexOfValue(kAgeValues, ctx.config->autoSave.maxAgeDays, 3),
            [ctx](int idx) {
                ctx.config->autoSave.maxAgeDays = kAgeValues[static_cast<size_t>(idx)];
                ctx.commitConfigChange(L"Settings saved");
            });
        cy += SettingsWidgets::kRowGap;
        cy = widgets_.drawSegmentedRow(
            t, ix, cy, iw, 320, L"Maximum Folder Size",
            {L"Unlimited", L"250 MB", L"500 MB", L"1 GB", L"2 GB"},
            indexOfValue(kSizeValues, ctx.config->autoSave.maxFolderSizeMB, 2),
            [ctx](int idx) {
                ctx.config->autoSave.maxFolderSizeMB = kSizeValues[static_cast<size_t>(idx)];
                ctx.commitConfigChange(L"Settings saved");
            });
        cy += SettingsWidgets::kRowGap;
        cy = widgets_.drawSegmentedRow(
            t, ix, cy, iw, 330, L"Maximum Managed Captures",
            {L"Unlimited", L"100", L"250", L"500", L"1000"},
            indexOfValue(kCountValues, ctx.config->autoSave.maxCaptures, 3),
            [ctx](int idx) {
                ctx.config->autoSave.maxCaptures = kCountValues[static_cast<size_t>(idx)];
                ctx.commitConfigChange(L"Settings saved");
            });
        return cy;
    });

    if (rt) {
        ComPtr<ID2D1SolidColorBrush> muted;
        rt->CreateSolidColorBrush(EditorPalette::current().mutedText, &muted);
        if (auto noteFmt = d2d_.createTextFormat(11.5f, false)) {
            const std::wstring note =
                L"Safety guarantee: Cleanup runs on the background thread and removes only FastSnip-timestamped files/burst folders "
                L"and empty YYYY-MM-DD folders. Any unrelated files in the chosen directory are never touched.";
            rt->DrawTextW(note.c_str(), static_cast<UINT32>(note.size()), noteFmt.Get(),
                          D2D1::RectF(x + 2.0f, y, x + w - 2.0f, y + 44.0f), muted.Get());
        }
    }
    return y + 46.0f;
}

float SettingsPageRenderer::renderUpdatesCards(
    ID2D1RenderTarget* rt,
    float x,
    float y,
    float w,
    const SettingsPageContext& ctx) const {
    y = widgets_.drawCard(rt, x, y, w, L"AUTOMATIC UPDATE NOTIFICATIONS", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        float cy = iy;
        cy = widgets_.drawToggleRow(t, ix, cy, iw, 400,
                                    L"Check for updates automatically",
                                    L"Lightweight WinHTTP HEAD redirect once per 24h (zero GitHub REST API quota)",
                                    ctx.config->autoCheckUpdates, [ctx]() {
                                        ctx.config->autoCheckUpdates = !ctx.config->autoCheckUpdates;
                                        ctx.commitConfigChange(L"Settings saved");
                                    });
        cy += SettingsWidgets::kRowGap;
        constexpr float kBtnW = 180.0f;
        widgets_.drawButton(t, D2D1::RectF(ix, cy, ix + kBtnW, cy + 32.0f), 401, L"Check for Updates Now", true, [ctx]() {
            if (ctx.callbacks->onCheckUpdatesNow) ctx.callbacks->onCheckUpdatesNow();
            ctx.showToast(L"Checking GitHub Releases...");
        });
        if (!ctx.availableUpdateVersion->empty()) {
            const std::wstring dlText = L"Download v" + *ctx.availableUpdateVersion + L"...";
            const float dlX = ix + kBtnW + SettingsWidgets::kControlGap;
            widgets_.drawButton(t, D2D1::RectF(dlX, cy, dlX + kBtnW, cy + 32.0f), 402, dlText, false, [ctx]() {
                if (ctx.callbacks->onOpenUpdateUrl) ctx.callbacks->onOpenUpdateUrl();
            });
        }
        return cy + 32.0f;
    });

    y = widgets_.drawCard(rt, x, y, w, L"ABOUT FASTSNIP", [&](ID2D1RenderTarget* t, float ix, float iy, float iw) {
        float cy = iy;
        cy = widgets_.drawKeyValueRow(t, ix, cy, iw, L"Installed Version", L"v" + *ctx.appVersion + L" (x64)");
        cy += 4.0f;
        cy = widgets_.drawKeyValueRow(t, ix, cy, iw, L"Graphics & Capture Engine", L"Direct2D 1.1 + DXGI");
        cy += 4.0f;
        cy = widgets_.drawKeyValueRow(t, ix, cy, iw, L"Config File Location", L"%APPDATA%\\FastSnip");
        cy += SettingsWidgets::kRowGap;

        constexpr float kBtnW = 180.0f;
        widgets_.drawButton(t, D2D1::RectF(ix, cy, ix + kBtnW, cy + 32.0f), 403, L"Open config.ini", false, [ctx]() {
            if (ctx.callbacks->onOpenConfigIni) ctx.callbacks->onOpenConfigIni();
        });
        const float ghX = ix + kBtnW + SettingsWidgets::kControlGap;
        widgets_.drawButton(t, D2D1::RectF(ghX, cy, ghX + kBtnW, cy + 32.0f), 404, L"GitHub Releases Page", false, []() {
            ShellExecuteW(nullptr, L"open", L"https://github.com/R0ll1ngSt0ne/fastsnip/releases", nullptr, nullptr, SW_SHOWNORMAL);
        });
        return cy + 32.0f;
    });
    return y;
}

} // namespace fastsnip
