# Changelog

All notable changes to **FastSnip** are documented in this file.

## [1.0.0] - 2026-12-11

### Added
- Resident system tray application (`FastSnip.exe`, statically linked `/MT`, Per-Monitor DPI V2 aware) with global `PrintScreen` interception before Windows Snipping Tool.
- Multi-monitor virtual desktop capture engine combining pre-warmed GDI (`BitBlt`) for instant single shots and hardware **DXGI Desktop Duplication** for high-FPS bursts (`10/15/30/60 FPS`).
- Capture-excluded floating recording/multi-tap HUD (`WDA_EXCLUDEFROMCAPTURE`).
- **Timed Rapid Burst (`Shift+PrintScreen`)** and **Step-by-Step Multi-Tap (`Ctrl+PrintScreen`)** workflows with live frame scrubbing, playback, and Onion-Skin inside the region selector, batch-cropping all frames identically.
- Pre-warmed Direct2D Region Selector with 8× pixel magnifier loupe, `(X, Y)` + `#RRGGBB` readout, quick copy-only (`Ctrl`), and fine-tune handle/arrow nudging (`Shift`).
- Hardware-accelerated Direct2D Multi-Frame Editor:
  - Vector tools: Select/Move, Arrow, Pen, Highlighter, Line, Rectangle, Ellipse, Inline Text, Step Badges, Pixelate/Redact, dual-mode Eraser (Annotations or Transparent Image Pixels).
  - Interactive Crop (single-frame or synchronized across all frames).
  - **Jagged Edge Tear**: organic torn-paper borders (Top/Bottom/Left/Right/All, drop shadow, depth, seed randomizer) and interactive horizontal/vertical **Split-Tear Strip Cut**.
  - Smooth `10%–3200%` zoom, pixel grid at `>= 400%`, `Space+Drag` / Middle-Mouse pan, and bottom multi-frame filmstrip with playback, Onion-Skin, and annotation copy-to-all.
  - Exporters: `PNG + CF_DIB` clipboard copy, labeled multi-frame Contact Sheet copy, PNG/JPG/BMP save, numbered PNG sequence export, and looping Animated GIF export.
- Multi-resolution embedded application icon, Windows `VS_VERSION_INFO`, Inno Setup 6 x64 installer, portable ZIP packager, and GitHub Actions CI/CD release pipelines.
