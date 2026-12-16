#pragma once

#include "model/ImageMetadata.h"
#include "model/ImageTransform.h"

#include <cstdint>
#include <optional>
#include <string>
#include <windows.h>

namespace fastsnip {

struct ResizeDialogResult {
    int width = 0;
    int height = 0;
    bool lockAspect = true;
    bool resetToOriginal = false;
};

struct ImageInfoSummary {
    int rawWidth = 0;
    int rawHeight = 0;
    int displayWidth = 0;
    int displayHeight = 0;
    size_t frameCount = 1;
    int playbackFps = 30;
    size_t annotationCount = 0;
    uint64_t memoryBytes = 0;
    ImageTransform transform{};
    ImageMetadata metadata{};
};

// Light/Dark/System-themed native feature dialogs for FastSnip v2.0:
// Resize Image, Image Info / EXIF Properties, Keyboard Shortcuts, and About.
class EditorFeatureDialogs {
public:
    // Pure aspect-ratio helpers (unit-tested).
    static int computeAspectLockedHeight(int newWidth, int baseW, int baseH) noexcept;
    static int computeAspectLockedWidth(int newHeight, int baseW, int baseH) noexcept;

    // Pure text formatter for Image Info / EXIF dialog and Copy Info clipboard action.
    static std::wstring formatImageInfoText(const ImageInfoSummary& info);
    static std::wstring formatByteSize(uint64_t bytes);

    // Non-destructive Resize Image dialog with Width/Height inputs, Lock Aspect Ratio,
    // percentage quick presets, and Reset to Original button.
    static std::optional<ResizeDialogResult> promptResizeImage(
        HWND owner,
        int baseOrientedW,
        int baseOrientedH,
        int currentW,
        int currentH,
        bool initialLockAspect,
        int rawOrigW,
        int rawOrigH);

    // Image Info & EXIF properties modal with Copy Info + Open Containing Folder buttons.
    static void showImageInfoDialog(HWND owner, const ImageInfoSummary& info);

    // Quick keyboard shortcuts & About dialogs.
    static void showKeyboardShortcutsDialog(HWND owner);
    static void showAboutDialog(HWND owner, const std::wstring& version);
};

} // namespace fastsnip
