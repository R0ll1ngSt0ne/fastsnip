#pragma once

namespace fastsnip {

enum class EditorWheelAction {
    None = 0,
    ResizeControl,   // ONLY when Ctrl is actively held AND the active tool has an adjustable size control
    ScrollRecents,   // Cursor inside visible Recent Captures sidebar (Ctrl NOT held)
    ScrollFilmstrip, // Cursor inside multi-frame Filmstrip bar (Ctrl NOT held)
    ZoomCanvas,      // ALWAYS zooms the canvas otherwise when a document is open
};

struct EditorWheelInput {
    bool hasDocument = false;
    bool wParamCtrlDown = false;      // (GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL) != 0
    bool asyncCtrlDown = false;       // (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0
    bool toolHasControlSize = false;  // Active tool or selected annotation has an adjustable size
    bool inRecentsPanel = false;
    bool inFilmstripBar = false;
};

// Pure wheel-routing policy for EditorWindow:
// 1. Plain wheel ALWAYS zooms the canvas (except when scrolling the Recents list or Filmstrip bar).
// 2. Control size changes ONLY when BOTH wParam MK_CONTROL AND live hardware VK_CONTROL are actively held,
//    eliminating stuck modifier state after Alt+Tab, Ctrl+PrintScreen, or unfocused hover-scroll.
inline EditorWheelAction resolveEditorWheelAction(const EditorWheelInput& in) noexcept {
    const bool ctrlActivelyHeld = in.wParamCtrlDown && in.asyncCtrlDown;
    if (ctrlActivelyHeld) {
        return (in.hasDocument && in.toolHasControlSize) ? EditorWheelAction::ResizeControl : EditorWheelAction::None;
    }
    if (in.inRecentsPanel) return EditorWheelAction::ScrollRecents;
    if (in.inFilmstripBar) return EditorWheelAction::ScrollFilmstrip;
    return in.hasDocument ? EditorWheelAction::ZoomCanvas : EditorWheelAction::None;
}

} // namespace fastsnip
