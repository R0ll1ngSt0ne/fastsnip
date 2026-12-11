# Changelog

All notable changes to **FastSnip** are documented in this file.

## [1.2.0] - 2026-12-11

### Added
- **Zero-Delay Background Auto-Save Queue (`AutoSaveQueue`)**:
  - Immediately enqueues captured single frames and multi-frame bursts onto a dedicated low-priority background writer thread (with its own isolated COM/D2D/WIC context) — zero impact on region selector or editor responsiveness, and graceful queue drain on app exit so screenshots are never lost even if you take many captures back-to-back or accidentally close the editor.
  - **Accidental-Close Edit Protection**: Closing the editor (`Esc` / `X`) after annotating, cropping, or tearing without manually saving automatically enqueues an `_edited` snapshot in the background via zero-copy move.
  - **Configurable Folder & Organization**: Defaults to `%USERPROFILE%\Pictures\FastSnip` (customizable via tray folder picker), supporting **Flat** or **Daily Subfolders (`YYYY-MM-DD`)**.
  - **Configurable Burst Auto-Save Handling**: Choose between **Timestamped Subfolder of PNGs (Default)**, **Single Contact Sheet PNG**, **Looping Animated GIF**, **PNG Subfolder + Animated GIF**, **First Frame Only**, or **Skip Bursts**.
  - **Automatic Folder Retention & Cleanup (`AutoSaveCleaner`)**: Configure **Max Age** (`Forever / 7 / 14 / 30 / 90 days`), **Max Folder Size** (`Unlimited / 250 MB / 500 MB / 1 GB / 2 GB`), and **Max Captures** (`Unlimited / 100 / 250 / 500 / 1000`), plus **Run Cleanup Now** in the tray menu. Safely prunes only FastSnip-named captures and empty daily subfolders without ever touching unrelated user files.
- **Automated Conventional-Commit Semantic Release CI/CD**: Merging PRs with Conventional Commits (`feat:`, `fix:`, `perf:`, `feat!:`) to `main` now automatically calculates the next SemVer version, builds the x64 installer + portable ZIP, creates the git tag, and publishes the GitHub Release.
- Unit & multi-threaded integration tests covering `AutoSaveQueue` burst modes, retention limits, and unrelated-file safety.

## [1.1.0] - 2026-12-11

### Added
- **Lightweight Rate-Limit-Free Update Notifications**:
  - Uses a single background WinHTTP `HEAD` request to `github.com/R0ll1ngSt0ne/fastsnip/releases/latest` with redirects disabled to read the `302 Location` tag directly — zero GitHub REST API quota, zero JSON body download, and zero impact on startup or `PrintScreen` latency.
  - Automatically throttled to at most once every 24 hours (persisted in `%APPDATA%\FastSnip\config.ini`) with a 35–65 s jittered startup delay and silent offline failure.
  - Tray menu now includes **Check for Updates Automatically** (toggleable), **Check for Updates…** (manual check), clickable update notification balloons, and a **Download Update (vX.Y.Z)…** menu shortcut whenever a new version is detected.
- Pure `SemVer` parsing, redirect URL extraction, and 24-hour throttle unit tests.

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
