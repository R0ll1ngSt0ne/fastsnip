# FastSnip

Ultra-low-latency native **C++20 / Direct2D / DXGI** screen capture and multi-frame annotation editor for Windows (built specifically for instant Godot & game debugging workflows).

Stays silently resident in the system tray (~10 MB idle RAM, 0% CPU) with pre-warmed Direct2D windows and capture buffers so pressing **`PrintScreen`** freezes your multi-monitor desktop in **milliseconds**.

---

## Global Hotkeys (Resident in System Tray)

| Hotkey | Action |
| :--- | :--- |
| **`PrintScreen`** | Instant full-virtual-desktop capture → Region Selector → Auto-copy + open Editor *(intercepts PrintScreen before Windows Snipping Tool)* |
| **`Shift + PrintScreen`** | **Start / Stop Timed Rapid Burst** (default 30 FPS via hardware DXGI Desktop Duplication, configurable 10/15/30/60 FPS) → Region Selector with live frame scrubbing & onion-skin → crops **all** frames identically and opens them all in the Editor |
| **`Ctrl + PrintScreen`** | **Multi-Tap Frame Capture** — press repeatedly to snap exact moments; press **`Enter`** (or click **Crop All** on the capture-excluded HUD pill) to select one region and crop all tapped frames into the Editor |
| **`Esc`** *(during Burst/Tap)* | Cancel active burst or multi-tap capture |

*(The floating Burst/Tap HUD uses `SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)` so it is visible to your eyes while staying 100% invisible in every captured frame.)*

---

## Region Selector Shortcuts

- **Drag & release**: Immediately crops all captured frames, copies Frame #1 to clipboard (`PNG` + `CF_DIB`), and opens the Editor.
- **`Ctrl` + release**: Quick Copy Only (copies to clipboard without opening Editor).
- **`Shift` + release**: Enter Fine-Tune Mode (drag handles or use `Arrow` keys to nudge `1 px` / `Shift+Arrow` to resize `1 px`, then `Enter`).
- **Double-Click**: Capture full monitor under cursor.
- **`M` / `A`**: Select active monitor / entire virtual desktop.
- **Multi-frame scrubbing**: `Mouse Wheel` or `←`/`→` scrubs frames, `Space` plays/pauses, `O` toggles Onion-Skin so you never clip moving animations.

---

## Editor Features & Shortcuts

- **Tools**:
  - `V` Select / Move (`Delete` removes selected)
  - `A` Arrow, `P` Freehand Pen, `H` Translucent Highlighter, `L` Line, `R` Rectangle, `E` Ellipse (`Shift` snaps 45° / square / circle)
  - `T` Inline Text (with optional dark readability pill, bold, size `A-`/`A+`)
  - `N` Auto-incrementing Step Number Badges (`1`, `2`, `3`...)
  - `B` Pixelate / Redact mosaic
  - `X` Eraser — toggle between **Erase Annotations** and **Erase Image Pixels** (true transparent holes)
  - `C` Interactive Crop (`Enter` applies; optionally crops **all frames** in sync)
  - `J` **Jagged Edge Tear**:
    - Toggle organic torn-paper borders on **Top / Bottom / Left / Right / All 4** with optional drop shadow, depth `-/+`, and **Re-Tear** seed randomizer.
    - **Drag vertically or horizontally across the canvas** to cut out a middle strip and stitch both halves back together with a jagged torn-paper seam!
- **Zoom & Pixel Inspection**:
  - `Mouse Wheel` / `+` / `-` smooth GPU zoom (`10%` – `3200%`), `0` Fit, `1` 100%, `G` Pixel Grid (nearest-neighbor sharp pixels at `>= 300%` + grid at `>= 400%`)
  - `Space + Drag` or Middle-Mouse Drag to pan
  - Live `(x, y)` coordinate + `#RRGGBB` pixel hex readout in status bar
- **Multi-Frame Filmstrip** *(when > 1 frame)*:
  - `←`/`→` or `,`/`.` switch frames, `Space` Play/Pause, `O` Onion-Skin, `Ann->All` copies active frame annotations to all frames, `Trash` deletes frame
- **Undo / Redo & Export**:
  - `Ctrl+Z` / `Ctrl+Y` full Undo/Redo across single-frame and multi-frame batch operations
  - `Ctrl+C` Copy current frame (`PNG` with alpha transparency for torn edges + `CF_DIB`)
  - `Ctrl+Shift+C` Copy labeled multi-frame **Contact Sheet / Sprite Strip** to clipboard
  - `Ctrl+S` Save PNG / JPG / BMP • `Ctrl+Shift+S` Save All Frames as numbered PNGs • **GIF** button exports a looping Animated GIF

---

## Building from Source (MSVC 2022 + CMake + Ninja)

```powershell
# Inside a Visual Studio 2022 x64 Native Tools environment:
cmake -S C:\Work\fastsnip -B C:\Work\fastsnip\build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build C:\Work\fastsnip\build
ctest --test-dir C:\Work\fastsnip\build --output-on-failure
```
