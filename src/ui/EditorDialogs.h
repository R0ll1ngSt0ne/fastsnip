#pragma once

#include "model/Geometry.h"

#include <optional>
#include <string>
#include <vector>
#include <windows.h>

namespace fastsnip {

enum class ApproveMarkupChoice {
    Cancel = 0,
    SendFeedbackInstead,
    ApproveAnyway,
};

class EditorDialogs {
public:
    static std::optional<std::wstring> pickSaveImagePath(HWND owner, const wchar_t* defaultName = L"fastsnip_capture.png");
    static std::optional<std::wstring> pickOpenDocumentPath(HWND owner);
    static std::optional<std::wstring> pickSaveGifPath(HWND owner, const wchar_t* defaultName = L"fastsnip_burst.gif");
    static std::optional<std::wstring> pickOutputFolder(HWND owner, const wchar_t* title);
    static std::optional<ColorRGBA> pickCustomColor(HWND owner, ColorRGBA initial);

    // Lightweight native modal multiline note prompt with optional clickable preset tag chips (zero external deps).
    // Supports Enter for newlines, Ctrl+Enter to save, Ctrl+A to select all, Esc to cancel, and window resizing.
    static std::optional<std::wstring> promptReviewNote(
        HWND owner,
        const std::wstring& title,
        const std::wstring& prompt,
        const std::wstring& initialText,
        const std::vector<std::wstring>& presetTags = {});

    // Safeguard confirmation dialog shown when approving a review (or individual sheet) that already contains markup/notes.
    // Defaults focus to Cancel so accidental Enter/Esc never silently approves.
    static ApproveMarkupChoice confirmApproveWithMarkup(
        HWND owner,
        const std::wstring& feedbackSummary,
        const std::wstring& sheetLabel = L"",
        bool isMultiSheetStep = false);

    // Pure line-ending helpers between LF (\n) domain strings and Win32 EDIT CRLF (\r\n).
    static std::wstring toEditCrLf(const std::wstring& lfText);
    static std::wstring toDomainLf(const std::wstring& editText);
};

} // namespace fastsnip
