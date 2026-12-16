# FastSnip User Guide

This guide covers every capture workflow, shortcut, editor tool, and tray option in **FastSnip**.

---

## 1. Running Resident in the System Tray

When launched, FastSnip pre-warms its Direct2D factories, capture buffers, region selector overlay, and editor window in the background (~10 MB RAM idle, 0% CPU) and adds a dark-slate viewfinder icon to the Windows system tray.

- **Left-click** the tray icon to start an immediate region capture.
- **Right-click** the tray icon for quick actions (`Capture Region`, `Rapid Burst`, `Multi-Tap`, `Open Editor / Recent Captures`, `Open Auto-Save Folder`, `Check for Updates…`, and **`Settings…`**).
- Open the full **Native Settings Window** from either **Tray → Settings…** or the **Editor gear icon (`Ctrl+,`)** to configure:
  - **General & Capture**: Theme (`System` / `Light` / `Dark`), Start with Windows, **Run Elevated** (capture over Admin windows), per-user `.fsnip` association, **Register as Windows Image Viewer** + 1-click **Set as Default Image Viewer…**, clipboard/editor defaults, and DXGI burst FPS/max frames.
  - **Auto-Save Queue**: Background queue toggle, save edits on close, document format (**Layered `.fsnip`**, **Flattened PNG / Burst**, or **Both**), destination folder (`Browse…` / `Open`), Flat vs Daily (`YYYY-MM-DD`) layout, and burst handling modes.
  - **Retention & Cleanup**: Live folder usage readout, Max Age / Max Size / Max Captures pruning rules, and **Run Cleanup Now**.
  - **Updates & About**: Automatic 24-hour WinHTTP update check toggle, manual check, and quick links to `config.ini` and GitHub Releases.

Settings persist automatically in `%APPDATA%\FastSnip\config.ini`.

---

## 2. Capture Modes

### Single Frame (`PrintScreen`)
1. Press **`PrintScreen`** from anywhere (including fullscreen/borderless Godot games).
2. Your multi-monitor desktop freezes instantly.
3. Drag a rectangle over the target area:
   - **Normal release**: copies to clipboard and opens the Editor.
   - **`Ctrl` + release**: copies straight to clipboard without opening the Editor.
   - **`Shift` + release**: pauses in **Fine-Tune Mode** so you can adjust corners/edges or nudge by `1 px` (`Arrow` keys move, `Shift+Arrow` resizes, `Enter` confirms).
   - **Double-click**: captures the full monitor under the cursor.
   - **`M`** / **`A`**: selects the active monitor / entire virtual desktop.
   - **`Esc` or Right-Click**: cancels instantly.

### Timed Rapid Burst (`Shift + PrintScreen`)
Ideal for capturing animation glitches, lip-sync frames, hitboxes, or frame-to-frame transitions:
1. Press **`Shift + PrintScreen`** to begin recording across all monitors using hardware **DXGI Desktop Duplication**.
2. A compact floating pill appears at top-center (`REC 14/90 • 30 FPS`). Because it uses `WDA_EXCLUDEFROMCAPTURE`, it is visible to your eyes while **100% invisible inside every captured frame**.
3. Press **`Shift + PrintScreen`** again or **`Enter`** (or click **Crop All**) to stop recording. (Press **`Esc`** to discard.)
4. The region selector opens over the recorded sequence:
   - Opens automatically in **`Start+End`** mode (50/50 first+last composite with **Cyan** Start and **Amber** End motion outlines) so you immediately see where moving objects begin and end.
   - Click **`Alternate`** (or press **`O`** / **`2`**) to blink between full-opacity Start and End frames every `450 ms`, or **`Single`** (`3`) / **`Mouse Wheel`** / **`←` `→`** to scrub individual frames and **`Space`** to play/pause the full sequence.
5. Drag and release once → **all captured frames** are cropped identically to that exact rectangle and opened together in the Editor!

### Step-by-Step Multi-Tap (`Ctrl + PrintScreen`)
Ideal for comparing before/after states or stepping a debugger frame by frame:
1. Press **`Ctrl + PrintScreen`** to snap Frame #1. A capture-excluded HUD pill shows `TAP 1 frame`.
2. Advance your game/UI and press **`Ctrl + PrintScreen`** again for each moment you want (up to 60 frames).
3. Press **`Enter`** (or `Ctrl+Shift+PrintScreen`, or click **Crop All**) to select one region and crop every tapped frame into the Editor.

---

## 3. Editor Tools & Shortcuts

| Key | Tool | Usage Notes |
| :--- | :--- | :--- |
| **`V`** | Select / Marquee | Drag empty canvas (or **`Shift+Drag`** over annotations) to select a rectangular portion of the image so **`Ctrl+C`** / **Copy** copies just that cropped portion with annotations (`Ctrl+A` selects all, `Esc`/`Ctrl+D` clears). Click any annotation to select, move, resize/reshape, live-edit width/color, or `Delete` |
| **`A`** | Arrow | Drag from tail to tip; hold **`Shift`** to snap to 45° increments |
| **`P`** | Freehand Pen | Smooth anti-aliased quadratic ink curve |
| **`H`** | Highlighter | Translucent flat-cap marker that preserves underlying text/art |
| **`L`** | Line | Straight line; hold **`Shift`** to snap to 45° |
| **`R`** | Rectangle | Outlined or translucent-filled (`Filled` toggle); hold **`Shift`** for square |
| **`E`** | Ellipse | Outlined or translucent-filled (`Filled` toggle); hold **`Shift`** for circle |
| **`T`** | Text | Click canvas to place; type directly; `Enter` inserts newline; `Ctrl+Enter` or click outside commits. Sub-bar controls `A-`/`A+`, `Bold`, and dark readability `Pill BG` |
| **`N`** | Step Badge | Click to place auto-incrementing numbered callouts (`1`, `2`, `3`...). Deleting a badge in the middle automatically renumbers remaining markers sequentially (`Undo` restores original numbers) |
| **`B`** | Pixelate / Redact | Drag box to mosaic-blur sensitive tokens, keys, or names; adjust block coarseness (`4–48 px`) via slider, `[` / `]`, or `Ctrl + Wheel` |
| **`S`** | Clone Stamp | **`Alt+Click`** on the image to pick a source point, then drag to non-destructively clone pixels with a live circular brush & tracking source crosshair. Cycle **Edge: Hard / Soft / Airbrush** in Row 2, erase selectively with **`X`**, and keep original pixels untouched in `.fsnip` v4 |
| **`Q` / `Ctrl+T`** | Visual Free Transform | Select a region (or drag one directly on canvas / click **Transform Whole Image**) to get live **rotate, translate, and 8 scale handles** for arbitrary angles (`Shift` 15° snap / aspect-lock) PLUS floating **editable `∠°`, `X`, `Y`, `W`, `H` numeric boxes** right near the handles (`Tab` cycles, `Up/Down` nudges, `Enter` applies, `Esc` cancels). Double-click any committed transformed region to re-edit its untouched lossless patch! |
| **`X`** | Circular Eraser | Sub-bar cycles between **Selective Mask** (non-destructively masks touched circular areas on any annotation—including freehand Pen/Highlighter splines, Clone Stamp strokes, Transformed Regions, Arrows, Shapes, and Text—with zero curve distortion), **Erase Image Pixels** (carves transparent holes in the base screenshot), and **Whole Object** |
| **`C`** | Crop | Drag a box on canvas and press **`Enter`** (or click **Apply Crop**). In multi-frame captures, toggle **Crop All Frames: ON/OFF** |
| **`J`** | Jagged Edge Tear | Two modes in one tool — see Section 4 below |

### General Editor Shortcuts
- **Menu Bar (`File | Edit | Image | View | Help`) & Configurable Toolbar (`Settings → Toolbar Icons`)**: Access **Free Transform (`Ctrl+T`)**, **Resize Image (`Ctrl+Alt+I` — with magnetic-snap scale drag bar + synchronized `Scale (%)` and `Width/Height` inputs)**, **Rotate 90° ↻/↺ (`Ctrl+Right` / `Ctrl+Left`)**, **Rotate 180°**, **Flip Horizontal/Vertical (`Shift+H` / `Shift+V`)**, **Reset Transforms**, **Print (`Ctrl+P`)**, **Image Info / EXIF (`Alt+Enter`)**, **Paste Image (`Ctrl+V`)**, **Fullscreen (`F11`)**, and **Keyboard Shortcuts (`F1`)** from the slim icon-equipped top menu strip, and customize which toolbar buttons appear on Row 1 in **Settings → Toolbar Icons**.
- **Default Windows Image Viewer & Folder Gallery**: Enable **Register as Windows Image Viewer** in **Settings → General** (or during install) and click **Set as Default Image Viewer…** to open `.png`, `.jpg`, `.jpeg`, `.bmp`, `.gif` (including animated GIFs), `.webp`, `.tif`, `.tiff`, and `.ico` files directly in FastSnip with EXIF auto-orientation and instant **`←` / `→` / `Home` / `End`** folder browsing (external photos never duplicate into your screenshot auto-save folder).
- **Non-Destructive Transforms**: Whole-image Resize/Flip/Rotate AND region Visual Free Transform preserve untouched lossless layers underneath (undoable via `Ctrl+Z`, reversible anytime via **Image → Reset Transforms**, and saved in `.fsnip` v4).
- **Undo / Redo**: `Ctrl+Z` / `Ctrl+Y` (or `Ctrl+Shift+Z`) — atomically undoes both single-frame edits and multi-frame batch operations
- **Brush / Control Size**: **`Ctrl + Mouse Wheel`** (only when `Ctrl` is actively held), **`Ctrl + Right-Drag`** (left/right right over the image), **`[` / `]`**, or drag the continuous **Brush Size Slider (`1–64 px`)** in the sub-toolbar. Shows an exact-scale circular cursor overlay on canvas!
- **Auto-Expanding Canvas**: Drawing, placing, moving, reshaping, or typing any annotation outside the captured image boundaries automatically expands the canvas with transparent padding (without jumping the viewport) so nothing gets clipped; `Ctrl+Z` atomically restores the previous size.
- **Recent Captures Sidebar**: **`Ctrl+R`** (or clock icon in top-left of toolbar) toggles the asynchronous recent-captures rail backed by local `%LOCALAPPDATA%\FastSnip\thumb_cache\` caching (safe for SMB network shares). Click the header **Folder** icon to open your auto-save folder directly in Explorer, or click a card's bottom-right **Trash** icon to move a capture safely to the Windows Recycle Bin.
- **Windows Explorer `.fsnip` Previews**: When `.fsnip` association is enabled (during install or via **Settings → General**), FastSnip registers its native per-user `FastSnipShellExt.dll` thumbnail provider (`HKCU\Software\Classes`, zero admin required) so `.fsnip` projects show live preview thumbnails directly in Explorer.
- **Open File / Settings**: **`Ctrl+O`** opens `.fsnip` layered files or images; **`Ctrl+,`** (or top-right gear icon) opens **FastSnip Settings**.
- **Zoom**: `Mouse Wheel` (always zooms the canvas), `+` / `-`, `0` (Fit window), `1` (100% 1:1)
- **Pan**: `Space + Left-Drag` or **Middle-Mouse Drag**
- **Pixel Grid**: `G` (automatically renders crisp nearest-neighbor pixels at `>= 300%` and grid lines at `>= 400%`)
- **Multi-Frame Controls**: `←` / `→` (or `,` / `.`) switch frames, `Space` plays/pauses flipbook, `O` toggles Onion-Skin (on Frame #1 overlays the End frame)
- **Appearance Theme**: **Settings (`Ctrl+,`) → General → Appearance** lets you switch live between **`System`** *(default)*, **`Light`**, and **`Dark`** themes without restarting.
- **Close Editor (back to tray)**: `Esc` (clears captured frame memory immediately while staying pre-warmed in tray)

---

## 4. Jagged Edge Tear (`J`)

FastSnip implements both classic torn-paper visual effects:

1. **Torn Borders**: Click **`Top`**, **`Bot`**, **`Left`**, **`Right`**, **`All 4`**, or **`None`** in the sub-bar. Adjust **`Shadow`**, **`Depth-` / `Depth+`**, or click **`Re-Tear`** to randomize the organic tooth pattern. Exported PNGs and clipboard `PNG` data preserve full alpha transparency and drop shadows outside the torn edge.
2. **Split-Tear Strip Cut**: With the Tear tool active, **drag directly across the canvas**:
   - Drag **vertically** to tear out a horizontal strip and stitch the top + bottom halves together with a jagged torn seam.
   - Drag **horizontally** to tear out a vertical strip and stitch the left + right halves together.
   - Toggle **All Frames: ON** to apply the exact same border tear or split-tear cut across every frame in a burst capture.

---

## 5. Copying & Exporting

- **`Ctrl+C` / Copy**: Copies the active rendered frame to the Windows clipboard in **both** `PNG` (full transparency for Discord, Slack, Chrome, Figma, etc.) and `CF_DIB` (universal compatibility with Paint, Word, etc.).
- **`Ctrl+Shift+C` / Strip** *(multi-frame)*: Builds a labeled `#1, #2, #3...` grid **Contact Sheet** of all frames and copies it straight to the clipboard.
- **`Ctrl+S` / Save & `Ctrl+Shift+S` / Save As**: Saves in place (when backed by `.fsnip` or an existing raster file) or opens the Save dialog for layered **`.fsnip`** v3, `.png`, `.jpg`, `.bmp`, or `.tif`.
- **`Ctrl+P` / Print**: Prints the full composited output (transforms + annotations + Clone Stamp + torn borders) via native Windows Print dialog with automatic portrait/landscape fit.
- **`Alt+Enter` / Image Info**: Inspects display vs original lossless dimensions, active transforms, DPI, memory footprint, and camera EXIF metadata with 1-click **Copy Info** and **Open Folder**.
- **Export All Frames (PNG)** *(multi-frame)*: Exports every frame as `fastsnip_frame_001.png`, `fastsnip_frame_002.png`, ... into a chosen folder.
- **GIF** *(multi-frame)*: Encodes all frames into an infinitely looping Animated GIF at the selected playback FPS using Windows WIC.

---

## 6. Troubleshooting

- **Windows Snipping Tool still opens on `PrintScreen`**: Make sure `FastSnip.exe` is running (check the system tray). If you are inside an elevated (Administrator) window, Windows UIPI blocks non-elevated keyboard hooks from receiving keystrokes while that elevated window has focus — launch FastSnip as Administrator if you regularly capture inside elevated tools.
- **HDR Displays**: DXGI Desktop Duplication uses 8-bit SDR surfaces directly and automatically falls back to DWM-tone-mapped GDI capture when an HDR `RGBA16F` desktop surface is detected so screenshots stay properly exposed instead of washed out.
- **Does FastSnip auto-save screenshots so I don't lose them if I close the Editor?**: Yes — when **Auto-Save Queue** is enabled (default ON), every cropped capture is queued immediately onto a separate low-priority background writer thread and saved to `%USERPROFILE%\Pictures\FastSnip` (or any folder you choose) with zero UI delay. If you annotate/crop/tear a capture and close the Editor without hitting Save, an `_edited` copy is queued automatically as well. Retention cleanup deletes only FastSnip-timestamped captures and empty `YYYY-MM-DD` date folders, leaving any unrelated files untouched.
