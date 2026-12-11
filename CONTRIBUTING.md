# Contributing to FastSnip

Contributions, bug reports, and feature ideas are welcome!

## Engineering Guidelines

1. **Zero Runtime Dependencies**: Keep `FastSnip.exe` compiling purely against the standard Windows SDK (`d3d11`, `dxgi`, `d2d1`, `dwrite`, `windowscodecs`, `dwmapi`) with static `/MT` runtime linkage.
2. **SOLID / OOP Modularity**: Keep pure data/geometry/document logic in `src/model/` decoupled from Win32 `HWND` and Direct2D so core behaviors stay unit-testable in `tests/`.
3. **Warning-Free C++20**: Build cleanly with MSVC `/W4 /permissive-` and zero warnings.
4. **Latency Discipline**: Never block inside `GlobalHotkeyHook::lowLevelKeyboardProc`, never add fade-in animations to `OverlayWindow`, and release pixel buffers when hiding `EditorWindow`.

## Pull Request Checklist

- [ ] Built cleanly in Release x64 (`build.cmd`) with 0 warnings
- [ ] All unit tests pass (`ctest --test-dir build --output-on-failure -V`)
- [ ] Updated `README.md`, `docs/`, and `CHANGELOG.md` for any user-visible changes
