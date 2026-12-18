# FastSnip

[![CI](https://github.com/R0ll1ngSt0ne/fastsnip/actions/workflows/ci.yml/badge.svg)](https://github.com/R0ll1ngSt0ne/fastsnip/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/R0ll1ngSt0ne/fastsnip?display_name=tag)](https://github.com/R0ll1ngSt0ne/fastsnip/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-blue)](https://github.com/R0ll1ngSt0ne/fastsnip/releases)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

**Ultra-low-latency native C++20 / Direct2D / DXGI screen capture tool, native PDF reader, default Windows image viewer, and non-destructive layered annotation editor.**

Built to replace Windows Snipping Tool when debugging games (Godot, Vulkan, D3D12) and fast-moving UIs. FastSnip stays quietly resident in the system tray (~10 MB idle RAM, 0% CPU) with pre-warmed Direct2D windows and capture buffers so pressing **`PrintScreen`** freezes your entire multi-monitor desktop in milliseconds — with **zero VC++ redistributable dependencies**.

---

## Download & Install

Grab the latest build from [**GitHub Releases**](https://github.com/R0ll1ngSt0ne/fastsnip/releases/latest):

- **Windows Installer (`FastSnip-Setup-*-x64.exe`)** — per-user or all-users Inno Setup installer with Start Menu entry, optional auto-start with Windows, and clean uninstall.
- **Portable ZIP (`FastSnip-*-win64-portable.zip`)** — standalone statically linked `FastSnip.exe`, run from anywhere.

### Code Signing & Security

Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/). See [**CODE_SIGNING.md**](CODE_SIGNING.md) for our complete Code Signing Policy, build provenance pipeline, and zero-telemetry privacy disclosure.

---

## Key Features

- **Instant `PrintScreen` Takeover (With Optional Elevated Admin-Window Mode)** — intercepts `PrintScreen` via a non-blocking `WH_KEYBOARD_LL` hook before Windows Snipping Tool wakes up; optional **Run Elevated** toggle in **Settings → General** (backed by a silent per-user Task Scheduler logon task with zero UAC prompts on reboot) lets `PrintScreen` trigger even when Administrator windows (Task Manager, installers, disk imagers) have focus.
- **Multi-Monitor & Per-Monitor DPI V2 Aware** — freezes arbitrary multi-monitor virtual desktops with a pixel-corner **8× magnifier loupe**, exact `(X, Y)` cursor readout, `#RRGGBB` color sampler, and **`Alt` Precision Mode (`0.2×` slow-mouse + expanded `256×256` `16×` zoom loupe)** for effortless single-pixel selection.
- **Capture-First Multi-Frame Burst & Multi-Tap**:
  - **`Shift + PrintScreen`** records a rapid burst via hardware **DXGI Desktop Duplication** (`10 / 15 / 30 / 60 FPS`) with a capture-excluded HUD (`WDA_EXCLUDEFROMCAPTURE` — invisible in screenshots).
  - **`Ctrl + PrintScreen`** snaps manual step-by-step keyframes until you press `Enter`.
  - Opens right into **`Start+End` Merge** (50/50 first+last composite with Cyan Start / Amber End motion outlines) or 1-click **`Alternate`** (Start ↔ End blink every 450 ms) *inside the region selector*, plus **`Single`** scrubbing (`Mouse Wheel` / `←` `→`) and live `Space` playback — then draw one rectangle to **crop all frames identically** and open every frame in the Editor.
- **Ultra-Fast Native PDF Reader (Delay-Loaded PDFium, Zero Idle Overhead)**:
  - Open any `.pdf` instantaneously from Windows Explorer, drag-and-drop, `Ctrl+O`, or the tray menu (`Open PDF Reader…`) using demand-paged memory-mapped I/O and two-tier progressive tiled Direct2D rendering (`512×512` physical-pixel sharp tiles + instant page previews + background prefetch).
  - Full reader ergonomics in **Light / Dark / System** themes: **Continuous Scroll**, **Single Page**, and **Two-Page Spread** modes; cursor-anchored **`Ctrl+Wheel`** zoom (`25%–800%`), **Fit Width (`Ctrl+0`)**, **Fit Page (`Ctrl+2`)**, **Rotate (`Ctrl+R`)**, **Dark Reading Paper (`Ctrl+I`)**, **`F11` Fullscreen**, **Thumbnails & Bookmarks Sidebar (`Ctrl+B`)**, drag/double/triple-click **Text Selection & Copy (`Ctrl+C`)**, non-blocking **`Ctrl+F`** search with Case/Whole-Word toggles, clickable internal & web links with **`Alt+←`/`Alt+→`** history, encrypted PDF password prompts, **Multi-Page Vector Print Preview (`Ctrl+P`)** with custom page ranges, 1-click **`Markup (E)`** handoff into FastSnip's layered Editor, and optional per-user Windows `.pdf` Default Apps registration in **Settings → General**.
  - `pdfium.dll` (Apache-2.0, zero VC++ redist dependencies) is loaded strictly on demand via `LoadLibraryW` only when a PDF is opened — keeping idle tray memory (~10 MB) and `PrintScreen` latency untouched.
- **Default Windows Image Viewer, Clean Photo Viewer Mode & Instant Folder Gallery**:
  - Register FastSnip per-user (zero admin required) under **Settings → General → Set as Default Image Viewer…** (or during install) for `.png`, `.jpg`, `.jpeg`, `.bmp`, `.gif`, `.webp`, `.tif`, `.tiff`, `.ico`, and `.fsnip`.
  - Opening any external image file launches directly into distraction-free **Clean Photo Viewer Mode** (hiding the menu bar, editing toolbars, sidebars, and status bar in favor of a sleek floating bottom pill + edge chevrons, direct drag-to-pan, double-click `100%` ↔ `Fit`, and **`←` / `→` / `PageUp` / `PageDown` / `Space` / `Backspace` / `Home` / `End`** folder flipping) with instant 1-click / **`E`** / **`Ctrl+E`** toggle into full **Edit Mode** on demand.
  - Decodes EXIF-rotated camera JPEGs in a single pass with L1-cache-tiled in-memory orientation (`~20–30 ms`), scans large folders asynchronously off the UI thread with natural Explorer sorting + background 1-ahead/1-behind prefetch, decodes **Animated GIFs**, pastes clipboard images via **`Ctrl+V`**, and toggles **`F11` Fullscreen** (without ever duplicating external photos into your screenshot auto-save folder).
- **Hardware-Accelerated Direct2D Editor (Light / Dark / System Themes & Custom Menu Bar)**:
  - **Slim Themed Menu Bar with Icons (`File | Edit | Image | View | Help`) & Configurable Toolbar (`Settings → Toolbar Icons`)**: Custom Direct2D top menu strip with crisp vector icons on every item, non-wrapping dynamic dropdown sizing, and live Settings toggles to show/hide any annotation, transform, or quick-action icon on the Row 1 toolbar.
  - **Visual Free Transform (`Q` / `Ctrl+T`) & Non-Destructive Resize/Flip/Rotate (`Ctrl+Alt+I`, `Ctrl+Left/Right`, `Shift+H/V`)**: Select any region (or whole image) to visually **rotate to arbitrary angles, translate, and scale** with on-canvas handles AND floating **editable `∠° / X / Y / W / H` numeric boxes** right next to the handles (Cut & Move or Duplicate, lossless patch persisted in `.fsnip` v4), plus whole-image non-destructive Resize (with magnetic-snap `10%–400%` scale drag bar + synchronized `Scale (%)` & `W/H` entry), Flip, and Rotate preserving the untouched original lossless layer underneath.
  - **Annotate, Clone Stamp (`S`) & Partial Region Copy**: Select/Move/Marquee (`V` — drag to select any image portion and `Ctrl+C` copies just that cropped region with annotations, or click annotations to move/reshape), Arrow (`A`), Freehand Pen (`P`), translucent Highlighter (`H`), Line (`L`), Rectangle (`R`), Ellipse (`E`), inline Text (`T` with dark readability pill), auto-renumbering Step Badges (`N`), configurable-block-size Pixelate/Redact (`B`), **Non-Destructive Clone Stamp (`S`)** (`Alt+Click` source anchor + live source crosshair + Hard/Soft/Airbrush feathering), and a **Non-Destructive Circular Mask Eraser (`X`)** (overlays dynamic geometric exclusion masks on freehand splines, Clone Stamp strokes, Arrows, Shapes, and Text without ever altering curve smoothing, or switches to Image Pixel / Whole Object erase).
  - **Native Print (`Ctrl+P`) & Image Info / EXIF (`Alt+Enter`)**: Prints the full composited output with auto portrait/landscape fit via `PrintDlgExW`, and inspects original vs transformed dimensions, DPI, memory footprint, and camera EXIF metadata with 1-click Copy Info / Open Folder.
  - **Auto-Expanding Canvas & Contextual Sub-Toolbar**: Placing, moving, or typing any annotation outside the captured image automatically expands the canvas with transparent padding (with zero viewport jump and atomic Undo). Row 2 dynamically shows only controls relevant to the active tool or selected annotation (e.g., no color swatches in Eraser/Pixelate modes, Pixelate block-size slider, no stroke slider in Text mode, Copy/Crop/Clear pills for image region selections).
  - **Strict Wheel Zoom + Live `Ctrl`-Only Circular Brush Sizing**: Plain mouse wheel **always zooms** the canvas with immediate focus; hold **`Ctrl + Wheel`**, **`Ctrl + Right-Drag`**, **`[`/`]`**, or drag the continuous **Brush Size Slider (`1–64 px`)** to resize the active tool with a live circular brush/eraser cursor on canvas.
  - **Jagged Edge Tear (`J`)**: organic torn-paper borders on any combination of Top/Bottom/Left/Right with drop shadow + **Split-Tear Strip Cut** (drag across the image to tear out a middle band and stitch both halves with a jagged torn seam).
  - **Crop (`C`) & Pixel-Inspection Zoom (`10%–3200%`)**: nearest-neighbor sharp pixels at `>= 300%`, toggleable pixel grid (`G`) at `>= 400%`, `Space+Drag` / Middle-Mouse pan, minimum window size lock + bottom-right resize grip, and synchronized multi-frame crop/tear.
  - **Async Recent Captures Sidebar (`Ctrl+R`)**: Collapsible left rail powered by a background worker + local `%LOCALAPPDATA%\FastSnip\thumb_cache\` SSD cache (safe for SMB network shares) with a 1-click **Open Folder** header button and per-card **Delete to Recycle Bin** buttons.
  - **Before/After Split-Wipe Comparison (`W`)**: Works on any 2+ frame document (burst captures, multi-tap captures, or side-by-side image reviews) with a draggable comparison divider and instant **`Space`** blink-toggle on 2-frame pairs.
  - **Open Image URLs & Structured Visual Review Mode (`--review`)**: Pass any `http(s)://` / `file://` image URL or `--review <session.json>` manifest on the command line (instantaneously forwarded to the resident tray instance via `WM_COPYDATA` with zero idle overhead). In Review Mode, a compact contextual action bar unlocks **Grid Tile-Flag Snap (`K`)**, configurable 1-click issue tags, **Approve (`Ctrl+Shift+Enter`)**, **Send / Save (`Ctrl+S` / `Ctrl+Enter`)**, **Per-Sheet Multi-Sheet Review** (independent per-sheet notes/tags, progressive sheet closing with `Approve Sheet` / `Submit Sheet`, stable sheet numbering & markup badges on the filmstrip, and structured `sheetResults` output for `mode: "sheets"` or 3+ image manifests), atomic structured JSON + flattened PNG export, and zero-polling Windows Named Event completion signaling.
  - **Fast Multi-Format Export**: `Ctrl+C` copies `PNG` (preserving transparent torn edges) + `CF_DIB`, `Ctrl+Shift+C` copies a labeled multi-frame **Contact Sheet**, `Ctrl+S` saves **Layered `.fsnip`** / PNG / JPG / BMP, `Ctrl+O` opens `.fsnip`/images, `Ctrl+Shift+S` exports numbered PNGs, and **GIF** exports a native looping Animated GIF.
- **Snagit-Style Layered `.fsnip` Queue, Explorer Thumbnail Previews & Dedicated Settings Window (`Ctrl+,`)** — background queue saves editable layered `.fsnip` projects with per-user `HKCU` double-click file association AND a native Windows Explorer **`FastSnipShellExt.dll`** thumbnail provider (`IThumbnailProvider`, zero admin privileges required), plus a native Direct2D category-tree Settings window launchable from both the Tray and Editor.
- **Rate-Limit-Free Update Notifications** — optional background WinHTTP `HEAD` redirect check against GitHub Releases (at most once per 24 hours, zero REST API usage, silent when offline) with clickable tray notifications and manual *Check for Updates…*.

---

## Global Hotkeys

| Hotkey | Action |
| :--- | :--- |
| **`PrintScreen`** | Instant region capture → auto-copy + open Editor |
| **`Shift + PrintScreen`** | Start / stop Timed Rapid Burst (`30 FPS` default) → crop all frames in selector |
| **`Ctrl + PrintScreen`** | Multi-Tap capture (press per keyframe, **`Enter`** to crop all frames) |
| **`Esc`** *(during Snip/Burst/Tap)* | Cancel active region capture or multi-frame recording |
| **`Alt`** *(hold during Snip)* | Slow mouse to **`0.2×` (`5:1`)** precision mode and expand loupe to **`256×256` (`16×` zoom)** |

---

## Documentation

- [**User Guide**](docs/USER_GUIDE.md) — complete walkthrough of single snip, burst/tap workflows, all editor tools, torn edges, and troubleshooting
- [**Architecture**](docs/ARCHITECTURE.md) — SOLID C++20 module design, latency pipeline, hybrid DXGI/GDI engine, and thread model
- [**Building & Packaging**](docs/BUILDING.md) — local MSVC/CMake/Ninja compilation, tests, benchmarks, and Inno Setup packaging
- [**Changelog**](CHANGELOG.md) • [**Contributing**](CONTRIBUTING.md) • [**MIT License**](LICENSE)
