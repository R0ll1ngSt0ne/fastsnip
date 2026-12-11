# FastSnip

[![CI](https://github.com/R0ll1ngSt0ne/fastsnip/actions/workflows/ci.yml/badge.svg)](https://github.com/R0ll1ngSt0ne/fastsnip/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/R0ll1ngSt0ne/fastsnip?display_name=tag)](https://github.com/R0ll1ngSt0ne/fastsnip/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-blue)](https://github.com/R0ll1ngSt0ne/fastsnip/releases)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

**Ultra-low-latency native C++20 / Direct2D / DXGI screen capture and multi-frame annotation editor for Windows.**

Built to replace Windows Snipping Tool when debugging games (Godot, Vulkan, D3D12) and fast-moving UIs. FastSnip stays quietly resident in the system tray (~10 MB idle RAM, 0% CPU) with pre-warmed Direct2D windows and capture buffers so pressing **`PrintScreen`** freezes your entire multi-monitor desktop in milliseconds — with **zero VC++ redistributable dependencies**.

---

## Download & Install

Grab the latest build from [**GitHub Releases**](https://github.com/R0ll1ngSt0ne/fastsnip/releases/latest):

- **Windows Installer (`FastSnip-Setup-*-x64.exe`)** — per-user or all-users Inno Setup installer with Start Menu entry, optional auto-start with Windows, and clean uninstall.
- **Portable ZIP (`FastSnip-*-win64-portable.zip`)** — standalone statically linked `FastSnip.exe`, run from anywhere.

---

## Key Features

- **Instant `PrintScreen` Takeover** — intercepts `PrintScreen` via a non-blocking `WH_KEYBOARD_LL` hook before Windows Snipping Tool wakes up.
- **Multi-Monitor & Per-Monitor DPI V2 Aware** — freezes arbitrary multi-monitor virtual desktops with a live **8× pixel magnifier loupe**, exact `(X, Y)` cursor readout, and `#RRGGBB` color sampler.
- **Capture-First Multi-Frame Burst & Multi-Tap**:
  - **`Shift + PrintScreen`** records a rapid burst via hardware **DXGI Desktop Duplication** (`10 / 15 / 30 / 60 FPS`) with a capture-excluded HUD (`WDA_EXCLUDEFROMCAPTURE` — invisible in screenshots).
  - **`Ctrl + PrintScreen`** snaps manual step-by-step keyframes until you press `Enter`.
  - Scrub frames (`Mouse Wheel` / `←` `→`), play/pause (`Space`), and toggle **Onion-Skin (`O`)** *right inside the region selector*, then draw one rectangle to **crop all frames identically** and open every frame in the Editor.
- **Hardware-Accelerated Direct2D Editor**:
  - **Annotate**: Select/Move (`V`), Arrow (`A`), Freehand Pen (`P`), translucent Highlighter (`H`), Line (`L`), Rectangle (`R`), Ellipse (`E`), inline Text (`T` with dark readability pill), auto-incrementing Step Badges (`N`), Pixelate/Redact (`B`), and dual-mode Eraser (`X` — erase vector annotations or carve transparent pixel holes).
  - **Jagged Edge Tear (`J`)**: organic torn-paper borders on any combination of Top/Bottom/Left/Right with drop shadow + **Split-Tear Strip Cut** (drag across the image to tear out a middle band and stitch both halves with a jagged torn seam).
  - **Crop (`C`) & Pixel-Inspection Zoom (`10%–3200%`)**: nearest-neighbor sharp pixels at `>= 300%`, toggleable pixel grid (`G`) at `>= 400%`, `Space+Drag` / Middle-Mouse pan, and synchronized multi-frame crop/tear.
  - **Fast Multi-Format Export**: `Ctrl+C` copies `PNG` (preserving transparent torn edges) + `CF_DIB`, `Ctrl+Shift+C` copies a labeled multi-frame **Contact Sheet**, `Ctrl+S` saves PNG/JPG/BMP, `Ctrl+Shift+S` exports numbered PNGs, and **GIF** exports a native looping Animated GIF.
- **Zero-Delay Background Auto-Save Queue & Retention Cleanup** — deposits every capture (and any unsaved annotated edits on editor close) to a configurable folder on a separate low-priority thread without slowing down the selector or editor, with configurable burst handling (PNG subfolder, contact sheet, GIF, first frame, or skip), Flat/Daily folder layout, and automatic Max Age / Max Size / Max Captures cleanup.
- **Rate-Limit-Free Update Notifications** — optional background WinHTTP `HEAD` redirect check against GitHub Releases (at most once per 24 hours, zero REST API usage, silent when offline) with clickable tray notifications and manual *Check for Updates…*.

---

## Global Hotkeys

| Hotkey | Action |
| :--- | :--- |
| **`PrintScreen`** | Instant region capture → auto-copy + open Editor |
| **`Shift + PrintScreen`** | Start / stop Timed Rapid Burst (`30 FPS` default) → crop all frames in selector |
| **`Ctrl + PrintScreen`** | Multi-Tap capture (press per keyframe, **`Enter`** to crop all frames) |
| **`Esc`** *(during Burst/Tap)* | Cancel active multi-frame recording |

---

## Documentation

- [**User Guide**](docs/USER_GUIDE.md) — complete walkthrough of single snip, burst/tap workflows, all editor tools, torn edges, and troubleshooting
- [**Architecture**](docs/ARCHITECTURE.md) — SOLID C++20 module design, latency pipeline, hybrid DXGI/GDI engine, and thread model
- [**Building & Packaging**](docs/BUILDING.md) — local MSVC/CMake/Ninja compilation, tests, benchmarks, and Inno Setup packaging
- [**Changelog**](CHANGELOG.md) • [**Contributing**](CONTRIBUTING.md) • [**MIT License**](LICENSE)
