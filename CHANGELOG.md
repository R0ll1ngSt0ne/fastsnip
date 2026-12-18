# Changelog

All notable changes to **FastSnip** are documented in this file.

## [2.5.0] - 2026-12-18

### Changed
- **Crisp 24×24 Bezier/Arc Vector Icon System (`VectorIcons`, `EditorTheme`, `EditorToolbar`, `PdfReaderChrome`, `ViewerOverlayBar`, `EditorMenuBar`, `ToolbarContextMenu`, `FilmstripBar`, `SettingsWidgets`)**:
  - Extracted all 67 UI vector icons out of `EditorTheme.cpp` into a dedicated `src/ui/VectorIcons.h/.cpp` engine authored on a normalized `24×24` optical grid with a shared round-cap/round-join Direct2D stroke style (`D2D1_CAP_STYLE_ROUND`, `D2D1_LINE_JOIN_ROUND`) and proportional stroke scaling.
  - Replaced polygonal straight-segment approximations with exact geometric `AddArc` and cubic `AddBezier` curves (`Moon` analytical twin-arc crescent, `Eye`/`EyeOff`, `Undo`/`Redo`, `RotateCW`/`RotateCCW`/`Rotate180`, `ResetTransform`, `Update`, `Lock`, continuous 8-tooth `Settings` gear, spacious `FitWidth`, `ZoomFit`, `ContinuousScroll`, `Print`, `Save`, `Copy`, `Sidebar`, and `Eraser`).
  - Standardized semantic icon sizing (`IconSize::kToolbar = 20 DIP`, `kButton = 18 DIP`, `kMenu = 16 DIP`, `kSmall = 14 DIP`) across every window, upgraded `PdfReaderChrome` top-bar icon buttons to match `EditorToolbar`'s `32×32` rhythm, added crisp vertical group dividers to `EditorToolbar`, and replaced ASCII `<`/`>` arrows in `FilmstripBar` with crisp vector chevrons.
- **Unified Docked Pane Chrome & Symmetrical Open/Hide Controls (`RecentCapturesPanel`, `LayersPanel`, `EditorToolbar`, `EditorMenuBar`, `ToolbarContextMenu`, `EditorWindow`, `PdfNavigationSidebar`, `PdfReaderWindow`)**:
  - Standardized docked pane headers across `RecentCapturesPanel` and `LayersPanel` (`34 DIP` `barBg` header over `subBarBg` body, `16 DIP` accent header icon, bold title, and a consistent `24×24` top-right `×` close button with hover tooltip); fixed `PdfNavigationSidebar`'s squished `×` close button to a crisp centered `24×24` square with tooltip.
  - Aligned docked pane toolbar toggles spatially with their docked edges (`Recents` at the far left above the left sidebar; `Layers` at the far right directly above the right Layers panel, beside Settings), separated from tools by vertical dividers.
  - Grouped **Recents Sidebar (`Ctrl+R`)** and **Layers Panel (`Ctrl+L`)** together in `View` and the toolbar customization context menu, and added checked **`Pages & Bookmarks Sidebar (Ctrl+B)`** and **`Find in PDF… (Ctrl+F)`** toggles to the PDF Reader right-click context menu.

## [2.4.1] - 2026-12-18

### Fixed
- **Light Mode Active Toggle Contrast & Clean PDF Window Titles (`PdfReaderChrome`, `PdfSearchBar`, `PdfDocument`)**:
  - Fixed active toggle buttons in the PDF Reader top bar (Sidebar, Fit Page Width, Fit Whole Page, Dark Paper, Search, Fullscreen) and active search chips (`Aa`, `W`) rendering blue `pal.accent` icons/labels on solid blue `pal.btnActive` backgrounds in Light mode (~1.05:1 contrast); active controls now use `pal.textOnAccent` (crisp white, `>= 5.8:1` WCAG AA contrast in Light mode and `>= 5.2:1` in Dark mode) matching `EditorToolbar` and `ViewerOverlayBar`.
  - Sanitized PDF `/Info /Title` metadata in `PdfMetadata::displayTitle()` so literal empty quotes (e.g. `""`), whitespace, or redundant filename titles never appear as `"" — filename.pdf` in the PDF Reader window title bar.

## [2.4.0] - 2026-12-18

### Added
- **Distinct Per-Document Windows Shell Icons (`ResourceIds`, `FastSnip.rc.in`, `ImageViewerRegistry`, `AppConfig`, `FastSnip.iss`)**:
  - Embedded 4 cohesive, multi-resolution (`16×16` through `256×256`) icons inside `FastSnip.exe` matching FastSnip's slate/cyan/red visual language:
    - **`-101` (`fastsnip.ico`)**: Main FastSnip application, tray, and Screenshot/Photo Editor window icon.
    - **`-102` (`fastsnip_image.ico`)**: Document-sheet **Image** icon (`IMG` cyan ribbon + slate mountain/sun frame) for `FastSnip.Image` (`.png`, `.jpg`, `.jpeg`, `.webp`, `.gif`, `.bmp`, `.tif`, `.ico`).
    - **`-103` (`fastsnip_pdf.ico`)**: Document-sheet **PDF** icon (crimson-red `PDF` ribbon + subtle FastSnip cyan corner mark) for `FastSnip.Pdf` (`.pdf`) **and** the `PdfReaderWindow` titlebar/taskbar icon so open PDFs stand out immediately from Editor windows in the Windows Taskbar and `Alt+Tab`.
    - **`-104` (`fastsnip_fsnip.ico`)**: Dark-slate **Layered `.fsnip`** document icon (stacked cyan/white/red isometric layers) for `FastSnip.Document` in Details/List views.
  - Existing per-user `HKCU` shell registrations automatically migrate `DefaultIcon` from `,0` to resource-ID syntax (`,-102` / `,-103` / `,-104`) on launch and notify Explorer via `SHChangeNotify(SHCNE_ASSOCCHANGED, ...)`.

## [2.3.0] - 2026-12-18

### Added
- **Ultra-Fast Native PDF Reader (`fastsnip_pdf`, `PdfReaderWindow`, `PdfCanvasRenderer`, `PdfTileCache`, `PdfNavigationSidebar`, `PdfSearchBar`, `PdfReaderChrome`, `PdfPrintPreviewDialog`)**:
  - Added a dedicated hardware-accelerated Direct2D **PDF Reader** powered by **delay-loaded PDFium (Apache-2.0)** (`PdfiumLibrary` resolves `pdfium.dll` dynamically via `LoadLibraryW` strictly on first `.pdf` open — **zero** `pdfium.dll` import in `FastSnip.exe`, `0 MB` idle tray RAM overhead, `0 ms` impact on `PrintScreen` capture, and zero VC++ redistributable dependencies).
  - **Instant Open & Progressive Two-Tier Tiled Rendering (`PdfDocument`, `PdfPageLayout`, `PdfTileCache`)**: Opens local PDFs via Win32 Unicode `CreateFileW` + demand-paged memory mapping, supports password-protected PDFs via a themed password prompt, handles heterogeneous page sizes and multi-thousand-page documents with `O(log N)` visible-page culling, eliminates scroll flashes with instant Tier-A page previews + razor-sharp `512×512` physical-pixel Tier-B viewport tiles + 1-behind/2-ahead prefetch, and releases all PDF handles, tiles, and worker threads immediately on close.
  - **Flexible Reading & Navigation**: Supports **Continuous Scroll**, **Single Page**, and **Two-Page Spread** view modes; **Fit Width (`Ctrl+0`)**, **Fit Page (`Ctrl+2`)**, **Actual Size (`Ctrl+1`)**, and cursor-anchored **`Ctrl+Wheel`** zoom (`25%–800%`); **Rotate 90° (`Ctrl+R` / `Ctrl+Shift+R`)**; eye-friendly **Dark Reading Paper (`Ctrl+I`)**; **`F11` Fullscreen** with floating bottom HUD pill; **`Ctrl+G`** Go to Page; **Back/Forward (`Alt+←`/`Alt+→`)** jump history; clickable internal document links and safe external web links (`http(s)://`/`mailto:`) with hover URL preview; and drag-and-drop `.pdf` opening.
  - **Text Selection & Non-Blocking Incremental Search (`PdfTextSelection`, `PdfSearchBar`)**: Drag to select text across single or multiple pages, double-click for word selection, triple-click for line selection, `Ctrl+A` / `Ctrl+C` clipboard copy, and a floating Light/Dark/System-themed **`Ctrl+F`** search bar with incremental background scanning, match counter, Case-Sensitive (`Aa`) & Whole-Word (`W`) toggles, and vivid orange/yellow match highlights (`Enter` / `Shift+Enter` / `F3`).
  - **Collapsible Pages & Bookmarks Sidebar (`PdfNavigationSidebar`)**: Toggleable (`Ctrl+B`) Light/Dark/System left panel with lazy virtualized **Page Thumbnails** and an interactive collapsible **PDF Outline / Bookmarks** tree.
  - **Multi-Page Vector PDF Printing (`PdfPrintService`, `PdfPrintPreviewDialog`) & 1-Click Markup Handoff (`E`)**: Preserves 100% of vendor printer `DEVMODEW` (`dmDriverExtra`) preferences via `PrinterDevModeSession`, adds **All / Current / Custom Page Range (`1-3, 5, 8-10`)**, live WYSIWYG sheet-by-sheet Direct2D preview, and native PDFium vector printing via `FPDF_RenderPage`; press **`E`** (or click **Markup**) anytime to render the current page at crisp 216 DPI straight into FastSnip's layered Editor.
  - **Optional Per-User Windows PDF Reader Registration (`ImageViewerRegistry`, `SettingsWindow`, `FastSnip.iss`)**: Independently toggle **`Register as Windows PDF Reader (.pdf)`** in **Settings → General & Capture** (or during Inno Setup install) with zero admin privileges required, plus **Open PDF Reader…** in the tray menu and `.pdf` support in `File → Open…`.

## [2.2.1] - 2026-12-17

### Fixed
- **Printer Preferences Preservation & Live WYSIWYG Print Preview (`PrintService`, `PrintPreviewDialog`)**:
  - Replaced the bare 220-byte stub `DEVMODEW` passed into `PrintDlgExW` (which had `dmDriverExtra = 0` and empty `dmDeviceName`, causing Canon IJ and other vendor printer drivers with large private `dmDriverExtra` blocks to lose Letter/Borderless preferences and revert to Legal/Fit-to-Page) with a dedicated **`PrinterDevModeSession`** that owns the printer's full driver-allocated `DEVMODEW` (`sizeof(DEVMODEW) + dmDriverExtra`), opens native **`Properties…`** directly via `DocumentPropertiesW(DM_IN_PROMPT | DM_IN_BUFFER | DM_OUT_BUFFER)`, and prints directly through `CreateDCW` without ever truncating vendor settings.
  - Added a Light/Dark/System-themed **Print Preview & Setup Dialog (`PrintPreviewDialog`)** with a live Direct2D WYSIWYG page preview displaying the printer's actual paper size (`Letter 8.5" × 11.0"`, `Legal 8.5" × 14.0"`, etc.), Borderless vs Standard printable margins, **Orientation** (`Auto` / `Portrait` / `Landscape`), **Copies**, **Page Sizing & Handling** (**Fit to Page**, **Fill Page** edge-to-edge crop, **Actual Size** 100% DPI, **Custom Scale %** with slider + presets + exact entry), and **Extra Margin** (defaulting to **`0.00"`** instead of the old hardcoded `0.25"` shrink) plus symmetric physical-paper centering.

## [2.2.0] - 2026-12-17

### Added
- **Clean Photo Viewer Mode & On-Demand Edit Mode Toggle (`ViewerOverlayBar`, `EditorWindow`, `EditorCommandController`, `EditorMenuBar`)**:
  - Opening any external image file (`.jpg`, `.png`, `.webp`, `.gif`, `.bmp`, `.tif`, `.ico` — from Explorer or `Ctrl+O`) now launches directly into a distraction-free **Clean Photo Viewer Mode**, hiding the top menu bar, 2-row annotation toolbar, Recents/Layers sidebars, status bar, and drawing overlays so the photo takes center stage.
  - Added a sleek Light/Dark/System-themed floating bottom **`ViewerOverlayBar`** pill (Previous/Next + folder counter, Zoom Out / `100%` / Zoom In / Fit, Rotate 90° ↺/↻, Copy, Print, Image Info & EXIF, Fullscreen, and an accent **`Edit`** button) plus subtle left/right edge chevrons for effortless mouse browsing.
  - Full Windows Photo Viewer navigation & ergonomics: **`←`/`→`**, **`PageUp`/`PageDown`**, **`Backspace`/`Space`** flip between neighboring photos (instant via 1-ahead/1-behind prefetch); **`Home`/`End`** jump to first/last photo; **left-drag** pans directly (zero accidental drawing); **double-click** toggles `100%` ↔ `Fit`; **mouse wheel** zooms centered on cursor; **`+`/`-`/`0`/`1`** zoom; **`I`** / **`Alt+Enter`** Image Info & EXIF; **`F11`** Fullscreen; **`Esc`** exits Fullscreen or closes. Single-key drawing tool shortcuts are suppressed while browsing.
  - Toggle full **Edit Mode** ON instantaneously on demand via **`E`**, **`Ctrl+E`**, or the **`Edit`** pill button — and switch back anytime via **`View → Clean Viewer Mode (Ctrl+E)`**.

### Fixed
- **Instant Opening of EXIF-Rotated Camera JPEGs (`ImageFileLoader`)**: Fixed a severe ~47-second stall when opening portrait camera photos with EXIF Orientation `5/6/7/8` (90°/270° rotation) caused by wrapping streaming WIC JPEG decoders directly in `IWICBitmapFlipRotator` (which forced Windows' JPEG decoder to re-decode the entire image from scanline 0 thousands of times). Images and thumbnails now decode sequentially in a single pass and apply EXIF orientation via L1-cache-tiled in-memory transforms (~20–30 ms instead of ~47,000 ms, nearly 2,000× faster).
- **Non-Blocking Asynchronous Folder Gallery Scan (`FolderGalleryService`, `RecentCapturesService`, `AppController`)**: Replaced `std::filesystem::directory_iterator` + per-comparison path allocations with Win32 `FindFirstFileExW(..., FIND_FIRST_EX_LARGE_FETCH)` and moved new-folder gallery scans off the UI thread so images display immediately even in massive local or SMB/NAS directories. Also prevents hidden Recents sidebar refreshes from contending with user image opens and preempts in-flight refreshes on urgent file opens.
- **Single-Draw-Call GPU Checkerboard (`CanvasRenderer`)**: Replaced the nested per-tile `FillRectangle` loop with a `2×2` wrapped `ID2D1BitmapBrush` for smooth zero-jank zooming on large high-resolution photos.

## [2.1.0] - 2026-12-16

### Added
- **Per-Sheet Multi-Sheet Visual Review Mode (`ReviewSession`, `ReviewBridge`, `ReviewOverlayController`, `CaptureDocument`)**:
  - Multi-sheet `--review` sessions (`mode: "sheets"` with 2+ images, or any non-`"compare"` session with 3+ images) now enable independent **per-sheet approval, per-sheet notes/preset tags, and progressive sheet closing**, while preserving 1-image `"single"`, 1-image `"grid"`, and 2-image Before/After `"compare"` sessions completely unchanged.
  - Clicking **Approve Sheet** (`Ctrl+Shift+Enter`) or **Submit Sheet** (`Ctrl+S` / `Ctrl+Enter`) renders and saves that sheet's annotated PNG (`<stem>_f<origIndex>.png`), removes the finished sheet from the open filmstrip (`CaptureDocument::removeFrameForReview`, remapping single-frame `Ctrl+Z`/`Ctrl+Y` history for remaining open sheets without ever resurrecting a closed sheet), and keeps FastSnip open until the final sheet is finished (**Approve & Finish** / **Finish & Send**).
  - Each sheet owns its own isolated **Sheet Note** (`Sheet Note...` / `Sheet Note *`), quick preset tag chips, and sheet-scoped Approve-with-Markup safeguard (markup on other open sheets never triggers false warnings).
  - Filmstrip thumbnails in multi-sheet review preserve original `#<index>` sheet numbers as sheets close, display subtle markup count pills and note indicator dots (themed for Light & Dark modes), and guard against accidental frame deletion via Trash.
  - Final `result.json` includes a sorted **`sheetResults`** array (`frameIndex`, `frameLabel`, `verdict`, `note`, `annotatedImagePath`, `annotationCount`) alongside backwards-compatible top-level `verdict`, aggregated `summaryComment` (`[<frameLabel>] <note>`), `annotatedImagePath` (copied to `annotated.png` for legacy callers), `annotatedFramePaths`, `tileFlags`, and `annotations` stamped with stable original `frameIndex`/`frameLabel`.
  - Full pause/resume persistence (`ReviewSessionSnapshot`) preserves completed and open sheets if the user pauses a multi-sheet review to take a quick PrintScreen snip.

## [2.0.0] - 2026-12-16

### Added
- **Default Windows Image Viewer & Instant Folder Gallery (`ImageFileLoader`, `FolderGalleryService`, `ImageViewerRegistry`)**:
  - Added per-user Windows Default Apps & Explorer **"Open with"** registration (`HKCU\Software\RegisteredApplications`, `Capabilities\FileAssociations`, `Applications\FastSnip.exe`, zero admin privileges required) for **`.png`, `.jpg`, `.jpeg`, `.jfif`, `.bmp`, `.gif`, `.webp`, `.tif`, `.tiff`, `.ico`**, and **`.fsnip`**, with a toggle and 1-click **`Set as Default Image Viewer...`** button in **Settings → General & Capture** (and matching default-checked Inno Setup installer task).
  - Added **EXIF Orientation (1–8) auto-rotation** via WIC `IWICBitmapFlipRotator`, full multi-frame **Animated GIF** canvas compositing (honoring logical canvas size, per-frame offsets, frame delays, and disposal modes), and **`Ctrl+V` Paste Image** (`PNG`, `CF_DIBV5`, `CF_DIB`).
  - Added instant **Folder Gallery** browsing (**`←` / `→` / `Home` / `End`** and inline menu-bar pager) using natural Windows Explorer filename sorting (`StrCmpLogicalW`) and a bounded 1-ahead/1-behind asynchronous prefetch cache running on the existing background worker thread (zero extra idle threads).
  - External disk images open in **viewer-safe mode** (never duplicated into the screenshot auto-save folder on close) with dedicated **Save (`Ctrl+S`)** vs **Save As (`Ctrl+Shift+S`)** and **`F11` Fullscreen** toggle.
- **Slim Custom-Themed Direct2D Menu Bar with Vector Icons (`EditorMenuBar`)**:
  - Added a `26 px` Light/Dark/System-themed top menu bar (**`File | Edit | Image | View | Help`**) with DirectWrite-measured non-wrapping single-line dropdown popups, crisp `14×14` vector icons on every menu item (plus accent-highlighted icon chips for active toggles), concise labels (`Rotate 90° ↻`, `Rotate 90° ↺`, `Delete Annotation`), keyboard shortcut hints, hover-switching, and inline folder-gallery position pager (`‹ 3 / 18 ›`).
- **Interactive Visual Free Transform Tool (`Q` / `Ctrl+T`, `FreeTransformController`, `TransformOverlayRenderer`, `AnnotationTransform`)**:
  - Select any region (or drag one directly on canvas, click **Transform Whole Image**, or double-click a previous transformed region) to open live **on-canvas rotate, translate, and 8-handle scale handles** for **arbitrary angles** (`Shift` snaps to 15° / aspect-lock; magnetic cardinal snaps at `0° / ±90° / 180°` unless `Alt` is held).
  - **Annotation-Aware Live Vector Transforms & Partial-Overlap Warnings:** **Transform Whole Image** transforms both the base image and every annotation live as editable vectors (including arbitrary rotation angles on Rectangles, Ellipses, Text, and Pixelate boxes, persisted in `.fsnip` v4 and undoable atomically via `Ctrl+Z`). During partial region selection, annotations completely inside the box highlight **cyan** and transform with the region, while partially crossing annotations highlight **amber** with a live on-canvas warning badge and remain safely untouched on top of the transformed image patch (never buried or sliced).
  - Floating Light/Dark-themed **editable numeric boxes (`∠°`, `X`, `Y`, `W`, `H`)** render right next to the handles for exact numerical entry (`Tab`/`Shift+Tab` cycle, `Up`/`Down` nudge, `Enter` apply, `Esc` cancel), complete with an interactive **`W ↔ H` chain-link icon** nestled directly between `W` and `H` (lighting up live in Amber when `Shift` temporarily links dimensions, or Accent Blue when `Lock Aspect` is pinned ON, while morphing corner handles into locked diamonds), plus Row 2 quick presets (`Cut & Move` / `Duplicate`, `Aspect: Lock/Free`, `-90°`, `0°`, `+90°`, `Reset`).
  - Stays 100% non-destructive (`AnnotationKind::TransformedRegion` preserving the untouched lossless `sourcePatch`, compatible with dynamic circular eraser masks, auto-expanding canvas, Undo/Redo, and **`.fsnip` v4** + `FastSnipShellExt.dll` v4 thumbnails).
- **Interactive Layers Panel (`Ctrl+L`, `LayersPanel`)**:
  - Added a collapsible Light/Dark/System-themed right-side **Layers Panel** (toggleable via **View → Layers Panel (`Ctrl+L`)** or the configurable Row 1 **Layers** toolbar icon) showing all annotation and transformed-region layers in top-to-bottom stacking order above a pinned **Background Image** base row.
  - Supports **drag-and-drop layer reordering** (with glowing insertion bar), **Move Up / Down (`Ctrl+]` / `Ctrl+[`)**, **per-layer visibility toggle** (Eye icon, persisted backwards-compatibly in `.fsnip` v4), **Duplicate**, **Delete**, canvas selection sync, double-click to reopen Free Transform on transformed patches, and full `Ctrl+Z` / `Ctrl+Y` undo support.
- **Per-Tool Independent Brush / Stroke Sizes (`CanvasToolController`)**:
  - Every drawing/editing tool (`Pen`, `Highlighter`, `Arrow`, `Line`, `Rectangle`, `Ellipse`, `Step Badge`, `Clone Stamp`, and `Eraser`) now stores its own independent size so resizing Clone Stamp or Eraser never alters your Pen or Arrow stroke width, and editing a selected annotation's width in `Select` mode never overwrites any drawing tool's saved size.
- **Live On-Screen Modifier Feedback Across All Tools (`ModifierFeedback`)**:
  - Holding **`Shift`**, **`Ctrl`**, **`Alt`**, or **`Space`** now renders instant Light/Dark-themed active modifier pills in the Editor status bar AND direct on-UI visual cues: `W ↔ H` chain-link + locked diamond corners / 15° radial snap ticks / axis-lock guide in Free Transform, live `45°` / `1:1` tags near the cursor for constrained Lines/Arrows/Shapes, an amber `PICK SOURCE` target reticle when holding `Alt` in Clone Stamp, highlighted brush resize cue when holding `Ctrl`, an amber `ALT • FREE SCALE (SNAP OFF)` pill inside the Resize drag bar, and live `SHIFT` / `CTRL` / `ALT` pills in the Capture Overlay.
- **Configurable Editor Toolbar Icons & Right-Click Toolbar Management (`Settings → Toolbar Icons`, `ToolbarConfig`, `ToolbarContextMenu`)**:
  - Added a dedicated **Toolbar Icons** category in Settings (with matching Direct2D toolbar icon chips — single and paired — next to every entry so each toggle correlates visually 1:1 with the toolbar, persisted under `[Toolbar]` in `config.ini` with live instant updates and **Restore Default Toolbar** / **Show All Editing Icons** presets) PLUS a themed **Right-Click Toolbar Context Menu** on any Row 1 button or toolbar space (`Hide "<Button>"`, inline editing/viewer icon toggles, `Show All Editing Icons`, `Restore Default Toolbar`, and `Customize Toolbar Icons…` jumping straight to Settings).
  - Properly disables and dims all document-dependent toolbar tools, export buttons, zoom controls, and Row 2 options when no image is open in the Editor (keeping Recents, Settings, Paste, Fullscreen, and Undo-swap active).
- **Non-Destructive Resize, Flip & Rotate Layer (`ImageTransform`, `ScaleSliderControl`)**:
  - Added **`Image → Resize Image…` (`Ctrl+Alt+I`)** featuring synchronized **Width/Height** and **Scale (%)** numeric inputs plus a custom-themed **Scale Drag Bar (`10%–400%`)** with clickable magnetic preset snaps (`25%`, `50%`, `75%`, `100%`, `150%`, `200%`, `300%`, `400%`; hold `Alt` for smooth un-snapped drag), plus **Rotate 90° ↻ (`Ctrl+Right`) / ↺ (`Ctrl+Left`) / 180°**, **Flip Horizontal (`Shift+H`) / Vertical (`Shift+V`)**, and **Reset Transforms**.
  - Transforms apply cleanly on top of the untouched original lossless `FrameBuffer` (zero generational resampling blur across repeated resizes or rotations), automatically remap existing vector annotations, eraser masks, transformed regions, and Clone Stamp offsets together as one unified canvas, support atomic Undo/Redo, and persist in **`.fsnip` v4** (backwards-compatible with v1–v3).
- **Non-Destructive Clone Stamp Tool (`S`)**:
  - Added **`AnnotationKind::CloneStamp`** with `Alt+Click` source picking, aligned painting with live circular brush + live tracking source crosshair overlay, selectable edge feathering (**Hard / Soft / Airbrush**), `Ctrl+Wheel` / `[` `]` diameter sizing, full compatibility with the non-destructive circular eraser mask, and `.fsnip` v4 persistence without mutating base pixels.
- **Native Windows Printing (`Ctrl+P`, `PrintService`) & Unified Light/Dark Modal Dialogs (`EditorFeatureDialogs`, `EditorDialogs`)**:
  - Added native Win32 `PrintDlgExW` + `StretchDIBits` printing for the full composited output (transforms, annotations, Clone Stamp, torn borders) with automatic portrait/landscape orientation suggestion and aspect-preserving page fit.
  - Unified Light and Dark semantic brushes across ALL modal dialogs (**Resize Image**, **Image Info & EXIF (`Alt+Enter`)**, **Keyboard Shortcuts (`F1`)**, **About FastSnip**, **Review Summary Note**, and **Approve Safeguard**) eliminating mismatched Light-mode `COLOR_3DFACE` gray label/checkbox boxes.

### Fixed
- **SettingsWindow Re-Entrant Click Stability (`SettingsWindow::dispatchClickAt`)**: Fixed a crash (`0xc0000409`) when clicking **Set as Default Image Viewer…** in Settings caused by `ShellExecuteW` triggering a re-entrant `WM_PAINT` that cleared `hits_` while the active button closure was still executing.
- **Explicit Default `open` Shell Verb Registration (`ImageViewerRegistry`, `AppConfig`)**: Explicitly writes `shell (Default) = "open"` on `FastSnip.Image`, `FastSnip.Document`, and `Applications\FastSnip.exe` (and auto-syncs existing installations on startup) so shell verb queries always resolve `open` unambiguously.

### Breaking / Format Notes
- `.fsnip` layered project files now write **format version 4** to persist non-destructive `ImageTransform` layers, `CloneStamp` strokes, and `TransformedRegion` visual free-transform patches (FastSnip v2.0.0 seamlessly reads legacy v1, v2, and v3 `.fsnip` files; `FastSnipShellExt.dll` supports v1–v4 Explorer thumbnails; older FastSnip `< 2.0.0` builds require upgrading to open v4 files).

## [1.10.0] - 2026-12-15

### Added
- **Capture Over Administrator Windows (`Run Elevated` + Silent Task Scheduler Auto-Start, `ElevationService`)**:
  - Added a **`Capture over Administrator windows (Run Elevated)`** toggle in **Settings → General & Capture → Behavior & File Association** so `PrintScreen` works even when elevated High-integrity windows (Task Manager, Raspberry Pi Imager, Admin terminals, installers, Device Manager) have foreground focus.
  - Seamlessly elevates via UAC once (`--replace-instance` mutex handoff), cleanly drops back to standard Medium integrity via desktop shell token duplication when turned off, and migrates **Start FastSnip with Windows** to a silent per-user Windows Task Scheduler logon task (`FastSnipElevatedAutoStart`, `RunLevel=HighestAvailable`, `ExecutionTimeLimit=PT0S`) so rebooting never shows a UAC prompt.
  - Added `ChangeWindowMessageFilterEx(WM_COPYDATA, MSGFLT_ALLOW)` on `FastSnipHost` so double-clicking `.fsnip` files in unelevated Windows Explorer and forwarding `--review` / `--url` CLI requests continue to work seamlessly while running elevated.
  - Displays a clear **`Admin`** indicator in the Settings sidebar and tray tooltip when elevated.

## [1.9.0] - 2026-12-15

### Added
- **Expanded `16×` Magnifier Loupe in `Alt` Precision Mode (`256×256`)**:
  - Holding **`Alt`** during region selection now dynamically expands the pixel-corner magnifier window from `128×128` at `8×` to **`256×256` at `16×` magnification** while keeping the exact same `16×16` source-pixel field of view around the cursor corner (rendering each source pixel as a crisp `16×16` block with zero disorientation on toggle), accompanied by an **`ALT • PRECISION 0.2× • 16× ZOOM`** footer badge and proportionally scaled grid-line corner crosshair.

## [1.8.1] - 2026-12-15

### Fixed
- **Restored Pixel-Corner Selection Alignment & `1×1` Single-Pixel Captures**:
  - Restored `OverlayHudRenderer::drawMagnifier` (`computeLoupeGeometry`) to strict **pixel-corner** centering (`srcRect = [cx-8..cx+8] × [cy-8..cy+8]`, removing the `+0.5 px` pixel-center shift and pixel-overlaying rectangle introduced in `v1.8.0`) and replaced the center square with a crisp grid-line corner crosshair + live cyan selection cut boundary inside the 8× loupe so **zero selected pixels are ever overlaid**.
  - Aligned the main selection border (`1.0 px` cyan + `1.0 px` outer shadow) strictly outside `[l, r) × [t, b)`, aligned pre-drag guide lines and the `Alt` precision crosshair to exact pixel corners, and lowered the minimum drag/Fine-Tune selection size from `4×4` to **`1×1`** so you can capture a single pixel whenever needed (while 0-drag clicks still cancel cleanly).

## [1.8.0] - 2026-12-15

### Added
- **Precision Slow-Mouse Selection (`Alt` Hold, `PrecisionCursorController`)**:
  - Hold **`Alt`** anywhere in the capture overlay (before clicking to aim the starting corner, while dragging a selection, or while resizing Fine-Tune handles) to smoothly slow mouse motion down to **`0.2×` (`5:1` precision)** via symmetric sub-pixel fractional accumulation — without ever modifying global Windows pointer speed settings.
  - Displays a jitter-free Direct2D amber precision crosshair (with open center pixel) and an **`ALT • PRECISION 0.2×`** footer badge + amber border on the 8× magnifier loupe, syncing the OS cursor seamlessly with `0 px` jump on `Alt` press/release.
  - Also upgraded the 8× magnifier loupe pixel grid and center target rectangle to exact `0.00 px` pixel-center alignment (even right up against monitor edges).

## [1.7.1] - 2026-12-14

### Fixed
- **Reliable `Esc` Cancel During Screenshot Taking**:
  - Extended `GlobalHotkeyHook` (`setOverlayActive`) to intercept `VK_ESCAPE` globally while the region-selection overlay is open—cancelling capture cleanly even over foreground-locked or elevated windows and mid-drag—and swallow the matching orphan `Esc` key-up so underlying applications never receive a stray `Esc`.
  - Added reliable `AttachThreadInput` foreground/focus handoff and `WM_SYSKEYDOWN` `Esc` handling in `OverlayWindow::beginSelection()`.
- **Auto-Dodging `"Drag to Snip & Edit"` Pill & Movable Multi-Frame Burst Bar**:
  - Updated `OverlayHudRenderer` (`computeHelpPillPlacement`) so the single-capture help pill automatically moves between the top and bottom of the primary monitor whenever the cursor (`48 px` buffer) or active selection (`18 px` buffer) approaches it—and hides completely if both edges are covered—so pixels under the bar are always freely selectable.
  - Added opposite-edge auto-dodging during burst drags plus a 1-click **`↓`/`↑`** dock toggle button (`Tab` shortcut) on the Multi-Frame Burst HUD bar.
- **Guaranteed 100% or Fit-to-Area Initial Editor Zoom (No More Random ~30% Zoom)**:
  - Fixed the root cause where minimizing the Editor (`IsIconic` / `WM_SIZE` with `SIZE_MINIMIZED`) left `clientW_` / `clientH_` at `1×1` and `presentDocumentWindow()` / `restoreDocumentSnapshot()` measured a `0×0` client rect before `ShowWindow(SW_RESTORE)`, collapsing `zoomToFit` to ~10–35% inside a full-sized window.
  - Guarded `EditorViewport::zoomToFit()` against degenerate (`<= 64 px`) viewports, added crisp 1:1 **100%** display whenever a capture fits comfortably inside the canvas (or smooth zoom-out to fit when larger), armed camera-owned auto-fit across deferred `WM_SIZE` / `SW_RESTORE` / `WM_DPICHANGED` / Recents-panel toggles (automatically disarmed by any manual zoom or pan), and used `AdjustWindowRectExForDpi` for exact high-DPI initial window sizing.

## [1.7.0] - 2026-12-12

### Added
- **Light / Dark / System Themes (`ui-theme-standards`, Live OS Tracking)**:
  - Added a **`Theme`** segmented selector (**`System`** *(default)* | **`Light`** | **`Dark`**) in **Settings → General & Capture → Appearance**, persisted to `config.ini` (`[Appearance] Theme`) before first paint with zero restart required.
  - Tracks Windows **`AppsUseLightTheme`** live via `WM_SETTINGCHANGE` (`"ImmersiveColorSet"`) and syncs native `DWMWA_USE_IMMERSIVE_DARK_MODE` titlebars and modal dialog chrome (`DarkMode_Explorer` / standard Light chrome) across the Editor, Settings, Burst HUD, Review Note dialog, and confirmation dialogs.
  - Replaced hardcoded single-theme colors with a unified semantic `UiPalette` (`EditorPalette::lightPalette()` / `darkPalette()`) verified by automated WCAG AA (`>= 4.5:1`) contrast and Direct2D luminance tests across every surface and control.
- **Burst Start+End Merge & Alternate Overlay (`BurstPreviewComposer`)**:
  - After a Rapid Burst (`Shift+PrintScreen`) or Multi-Tap (`Ctrl+PrintScreen`) capture, the region selector now opens by default in **`Start+End`** mode: a crisp 50/50 composite of the first and last frames overlaid with **Cyan (`#22D3EE`)** Start motion contours and **Amber (`#FB923C`)** End contours (with 1px contrast halos, speckle filtering, full-pan alpha dampening, and matching 8× magnifier loupe rendering).
  - Added **`Alternate`** mode (flips full-opacity Start ↔ End every 450 ms even while sizing/fine-tuning a selection), clickable top-bar mode/step/play controls (`Start+End`, `Alternate`, `Single`, `<`, `Play/Pause`, `>`), and hotkeys **`O`** (cycle) and **`1`/`2`/`3`**.
  - Also fixed **Onion-Skin** inside the Editor when on Frame #1 so it overlays the End frame instead of doing nothing.
- **Rectangular Image Region Selection & Partial Copy in Select (`V`) (`ImageRegionSelection`)**:
  - Dragging on empty canvas (or **`Shift+Drag`** over annotations) with the **Select (`V`)** tool draws a dashed selection marquee with 8 corner/edge resize handles, interior move, **`Ctrl+A`** select all, **`Esc`/`Ctrl+D`** clear, and persistent frame-switch clamping.
  - Pressing **`Ctrl+C`** (or clicking **Copy** / **Copy Selection**) copies only that cropped portion — including rendered annotations, pixelation, and tear borders inside it, without the marquee — to both `PNG` and `CF_DIB` clipboard formats. Row 2 also offers 1-click **Copy Selection**, **Crop to Selection**, and **Clear**.
- **Visual Review Approve Safeguard When Markup Exists**:
  - Clicking **Approve** or pressing **`Ctrl+Shift+Enter`** in Visual Review Mode now checks for drawn annotations, `FIX`/`MINOR`/noted tile flags, or non-empty summary notes (ignoring untouched AI pre-flags) and presents a clear warning modal (**`Approve with Markup?`**) defaulting focus safely to **Cancel**, with 1-click **Send to Agent** or explicit **Approve Anyway**.

### Fixed
- **Strict Mouse-Wheel Zoom & Live `Ctrl`-Only Control Sizing + Immediate Editor Focus**:
  - Plain mouse wheel over the canvas now **always zooms smoothly** (scrolling only the Recents sidebar or Filmstrip bar when hovered directly over them).
  - Control/brush/font/pixelate sizing via wheel or right-drag now activates **only** when **`Ctrl`** is actively held (verifying both `MK_CONTROL` and live hardware `GetAsyncKeyState(VK_CONTROL)`), preventing stuck modifier states after `Alt+Tab` or unfocused hover-scroll, and only on tools with an adjustable size.
  - Fixed Windows foreground focus handoff from `OverlayWindow` to `EditorWindow`, added `AllowSetForegroundWindow` for `WM_COPYDATA` launches, and cleared transient pan/sizing state on `WM_ACTIVATE`/`WM_CAPTURECHANGED` so wheel zoom works on the very first notch without needing to click in the window.

## [1.6.0] - 2026-12-11

### Added
- **Multiline Resizable Review Note Dialog**:
  - Upgraded the native **Review Summary Note** and **Tile Note** dialog (`EditorDialogs::promptReviewNote`) to a comfortable, resizable multiline editor with word wrap, vertical scrollbar, `Enter` for newlines, `Ctrl+Enter` to save, `Ctrl+A` to select all, `Esc` to cancel, and clean `\r\n` ↔ `\n` normalization for structured JSON output.
- **Reversible Document-Swap History (`Ctrl+Z` / `Ctrl+Y`) & Paused Review Protection (`EditorDocumentHistory`)**:
  - Taking a `PrintScreen` snapshot, opening a recent capture, or opening another file while editing or reviewing no longer cancels an active `--review` session or discards your previous document.
  - Pressing **`Ctrl+Z`** (when no in-document undo steps remain) cleanly restores the previous document or paused Review session with all annotations, tile flags, and multiline notes intact (**`Ctrl+Y`** toggles back).
  - Displays a compact amber **`PAUSED REVIEW`** banner whenever a review is paused in memory—with 1-click **`Resume Review (Ctrl+Z)`** and **`Cancel Review`** buttons—and pressing **`Esc`** on a temporary snip returns straight to the paused review instead of closing and cancelling it.

## [1.5.1] - 2026-12-11

### Fixed
- **Instant Windows Explorer `.fsnip` Thumbnail Rendering**:
  - Set `DisableProcessIsolation = 1` on `HKCU\Software\Classes\CLSID\{7A4E9C21-3B8D-4F62-9E15-2C8A6D4F1B30}` and granted `ALL APPLICATION PACKAGES` / `ALL RESTRICTED APPLICATION PACKAGES` Read & Execute ACLs on `FastSnipShellExt.dll` so Windows 11 Explorer loads the per-user `%LOCALAPPDATA%\Programs\FastSnip\FastSnipShellExt.dll` handler immediately without hitting AppContainer surrogate traversal walls.
  - Added `PerceivedType = image` and `Content Type = image/x-fastsnip` on `HKCU\Software\Classes\.fsnip`, added first-run shell registration sync (`AppConfig::ensureFsnipShellRegistrationSynced`) so Explorer on the active desktop receives `SHChangeNotify(SHCNE_ASSOCCHANGED)` cleanly after upgrades, and added non-blocking `SHChangeNotify(SHCNE_UPDATEITEM)` right after saving `.fsnip` files in `LayeredDocumentIO::save` so brand-new and edited snips render previews immediately.
- **Named Color Swatch Tooltips & Eyedropper Picker Icon**:
  - Updated color swatch hover tooltips in `EditorToolbar` to show each color's actual name (`Red`, `Yellow`, `Green`, `Cyan`, `Orange`, `Magenta`, `White`, `Black`) instead of generic `"Select Color"`.
  - Replaced the `...` custom color button with a dedicated Direct2D eyedropper vector icon (`IconId::ColorPicker`) that highlights active when a custom color is selected.

## [1.5.0] - 2026-12-11

### Added
- **Windows Explorer Thumbnail Preview Shell Extension (`FastSnipShellExt.dll`)**:
  - Added a lightweight (`~131 KB`, static `/MT`, zero external runtime DLLs) native x64 COM `IThumbnailProvider` + `IInitializeWithStream` shell extension so `.fsnip` layered capture files render crisp live image previews directly inside Windows Explorer (safely isolated inside `dllhost.exe`).
  - Registered strictly under per-user **`HKCU\Software\Classes`** (zero Administrator privileges required) by both the Inno Setup installer (`Tasks: associate`) and **Settings → General → Associate `.fsnip`**.
  - Upgraded `.fsnip` v2 embedded rendered preview thumbnails to `256×256` (fully backwards-compatible with existing `.fsnip` files; unannotated legacy files seamlessly decode Frame 0 PNG at full requested thumbnail size).
- **Auto-Expanding Canvas for Out-of-Bounds Annotations**:
  - Placing, dragging, reshaping, resizing, or typing any annotation outside the captured image boundaries automatically expands the canvas with transparent padding, shifts existing coordinates and masks cleanly when expanding top/left, and compensates viewport pan (`EditorViewport::compensateCanvasExpansion`) so the screenshot never jumps on screen. Fully atomic with `Ctrl+Z` Undo.
- **Recent Captures Sidebar: Direct Delete & Open Auto-Save Folder**:
  - Added a header **Open Folder** icon button right in the Recent Captures sidebar so you can open your auto-save folder in Explorer without opening Settings.
  - Added a per-card **Delete (Trash)** icon button that safely moves single captures or burst folders to the Windows **Recycle Bin** asynchronously on `RecentCapturesService`'s worker thread (zero UI stall even on SMB network shares), clears `backedFilePath_` if the currently open capture was deleted, and refreshes the sidebar automatically.
- **Automatic Sequential Step Marker (`StepBadge`) Renumbering**:
  - Deleting any step marker (via `Select + Delete` or `Whole Object` eraser) now automatically renumbers remaining markers sequentially (`1, 2, 3, 4...`) and updates `nextStepNumber` so the next placed badge continues cleanly (`Undo` restores exact original numbering).

### Changed
- **Non-Destructive Mask-Based Freehand Erasing**:
  - Replaced polyline/spline splitting on `Pen`, `Highlighter`, `Line`, and outline shapes with the same non-destructive dynamic geometric mask (`Annotation::maskStrokes`, rendered via Direct2D `D2D1_COMBINE_MODE_EXCLUDE`) used for Arrows, plus exact midpoint quadratic Bézier spline hit-testing — preserving 100% original curve smoothness with 0.00 px distortion.
- **Tool-Specific Contextual Sub-Toolbar Controls**:
  - Audited every `ToolKind` and `Select` annotation kind in `EditorToolbar` so only controls relevant to the active tool appear: hides color swatches in Eraser, Pixelate, Crop, Tear, and unselected Select modes; hides the stroke-width slider in Text mode (adding a live `pt` readout); exposes an interactive **Pixelate Block Size (`4–48 px`)** slider wired to `CanvasToolController`, `[`/`]`, and `Alt+Wheel`; and lets Select mode edit `Filled`, `Bold`, `Pill BG`, font size, and pixelate block size live on selected annotations.

## [1.4.0] - 2026-12-11

### Added
- **Open Image URLs & CLI `WM_COPYDATA` Forwarding**:
  - Pass local image paths, `file://` URLs (RFC 8089 percent-decoding + UNC support), or `http(s)://` image URLs on the command line (or via `--url <target>`). URLs are downloaded via native WinHTTP into `%TEMP%\FastSnipUrlCache\` (64 MB safety cap) on an on-demand worker thread and opened cleanly in the resident tray instance via `WM_COPYDATA`.
- **Universal Before/After Split-Wipe Comparison (`W`) & Blink Toggle (`Space`)**:
  - Works on any 2+ frame document (burst captures, multi-tap captures, or 2-image comparisons) with a smooth draggable Direct2D split divider (`IDC_SIZEWE`) and instant `Space` blink-toggle on 2-frame pairs.
- **Zero-Bloat Contextual Visual Review Mode (`--review <session.json>`)**:
  - Opens single images, contact-sheet grids, or Before/After comparison pairs with a compact 38 px contextual Review Action Bar (`0 px` height and zero idle threads in normal snipping mode): **Approve (`Ctrl+Shift+Enter`)**, **Send / Save (`Ctrl+S` / `Ctrl+Enter`)**, **Cancel (`Esc` / window close)**, native modal **Note** dialog, and configurable 1-click preset tag chips.
  - **Grid Tile-Flag Snap (`K`)**: Supports optional pre-populated external/AI flags (`AI` amber -> left-click cycles `FIX` / `MINOR` / `OK` / Clear, right-click clears, double-click or `Shift+Click` edits tile note). Selecting any drawing tool automatically exits Tile-Flag mode so vector markup works seamlessly over grids.
  - **Structured JSON + Flattened PNG Export & Zero-Polling Completion Event**: Atomically writes `result.json` (with exact vector annotation coordinates, anchor-aware grid `tileIndex`/`tileLabel`/`tileLocalBounds`, and active `tileFlags`) plus flattened `annotated.png` with baked tile badges, then signals `doneEventName` via Windows Named Event.
- **Formalized Workspace Dev & Release Skill**: Added `AGENTS.md` and `.agents/skills/fastsnip-dev-and-release/SKILL.md` documenting FastSnip's architecture invariants, build/test gate, Conventional Commit Semantic Release pipeline, SHA-256 installer verification, and interactive tray relaunch workflow.

## [1.3.3] - 2026-12-11

### Fixed
- **Recent Captures Sidebar Showing `RECENT (0)` Despite Existing Auto-Saved Files**:
  - Fixed a queued-message move race in `AppController` where back-to-back `WM_RECENTS_UPDATED` messages from `RecentCapturesService` caused the first handler to `std::move(latestRecents_)` empty and the immediately following queued message to overwrite the Editor sidebar with an empty list. Added coalesced pending-state guards across all 5 background-to-UI message channels (`WM_RECENTS_UPDATED`, `WM_RECENT_LOADED`, `WM_AUTOSAVE_DONE`, `WM_CLEANUP_DONE`, `WM_UPDATE_CHECK_DONE`).
  - Eliminated redundant duplicate callback firing in `RecentCapturesService` when all thumbnails hit the local SSD cache.
- **Freehand Pen / Highlighter Smoothing Preserved When Erasing**: Updated `FrameDocument::eraseDrawingSegment` to evaluate the exact midpoint quadratic Bézier spline rendered by `AnnotationPainter` (plus exact circle-boundary intersection endpoints) instead of linear straight chords, so partially erased freehand drawings retain 100% of their original smooth curvature.
- **Compact Multi-Frame Toolbar Layout**: Auto-compacts multi-frame export buttons when the Editor window is narrowed below `1040 px` so right-aligned controls stay clear of tool icons.

## [1.3.2] - 2026-12-11

### Fixed
- **Unified Settings UI Grid & Alignment Across All 4 Tabs**:
  - Replaced hardcoded card heights and mismatched `14px`/`18px` margins with a 2-pass auto-measuring card system (`SettingsWidgets::drawCard`) locked strictly to a unified `16px` inner horizontal grid (`innerX .. innerRight`) and consistent `8px` control gaps across **General & Capture**, **Auto-Save Queue**, **Retention & Cleanup**, and **Updates & About**.
  - Eliminated card bottom overflows on **General & Capture** and **Updates & About**, aligned the **Auto-Save** path box / `Browse...` / `Open` row flush with the segmented controls below, aligned the **Retention** usage summary vertically with `Run Cleanup Now`, aligned sidebar brand text with navigation labels on a single `24px` vertical rail, and added smooth vertical scrolling + a bottom-right resize grip to `SettingsWindow`.
  - Aligned Row 1 & Row 2 left/right rails in `EditorToolbar` and tightened primary tool spacing (`kMinWindowW = 900`) so multi-frame export buttons never crowd tool icons.

### Refactored
- **SOLID / OOP Modularity Decomposition**: Extracted `SettingsPageRenderer` from `SettingsWindow`, `AnnotationPainter` from `CanvasRenderer`, and `EditorCommandController` (via `IEditorCommandHost`) from `EditorWindow`, plus split domain unit tests into `test_eraser_and_masks.cpp`, `test_layered_and_recents.cpp`, and `test_settings_ui.cpp`.

## [1.3.1] - 2026-12-11

### Fixed
- **Selective Circular Eraser on Pen & Highlighter Strokes**: Fixed a move-semantics bug in `FrameDocument::eraseDrawingSegment` where moving unmodified annotations out of `state_.annotations` during an off-stroke drag pass (`modified == false`) wiped out surviving Pen/Highlighter points and existing Arrow masks.
- **Live Eraser Preview Over Arrows & Shapes**: Fixed stale `CanvasToolController::activeDraft()` painting the last drawn unmasked Arrow on top of the canvas during eraser drags (previously hiding mask changes until mouse release). Eraser edits now preview live on every pointer-move frame.
- **Multi-Stroke Dynamic Mask Accumulation**: Rebuilt Direct2D mask exclusion in `CanvasRenderer` to construct a fresh per-stroke geometry (splitting 180° hairpin scrubs into monotone widened runs and handling 1-point click dots as ellipses) and apply iterative `D2D1_COMBINE_MODE_EXCLUDE` so multiple eraser strokes, scrubs, and click-dots accumulate reliably without resetting earlier masks.
- **Fast Eraser Swipe Hit-Testing**: Added swept-segment hit-testing in `CanvasToolController` and `FrameDocument` so rapid mouse flicks across thin strokes or arrows never skip.

## [1.3.0] - 2026-12-11

### Added
- **Dedicated Native Direct2D Settings Window (`SettingsWindow`)**:
  - Clean category-tree navigation (**General & Capture**, **Auto-Save Queue**, **Retention & Cleanup** with live folder usage stats, **Updates & About**) launchable from both the streamlined **System Tray** menu and the **Editor** toolbar gear icon (`Ctrl+,`).
- **Snagit-Style Layered Capture Format (`.fsnip`) & Per-User Shell Association**:
  - Auto-Save Queue now saves layered `.fsnip` projects by default (configurable between `Layered .fsnip`, `Flattened PNG / Burst`, or `Both`), preserving all frames, lossless base pixels, torn-edge borders, and editable vector annotation layers (plus an embedded preview thumbnail for fast network-share browsing).
  - Registers per-user (`HKCU\Software\Classes\.fsnip`) Windows Explorer file association with **zero administrator privileges required** (available both in the Inno Setup installer and in Settings → General). Double-clicking a `.fsnip` file opens it directly in the resident Editor via `WM_COPYDATA`.
- **Asynchronous Recent Captures Sidebar (`RecentCapturesPanel` + `RecentCapturesService`)**:
  - Collapsible left thumbnail rail (`Ctrl+R`) that scans your auto-save folder (including SMB/network shares) asynchronously on a background thread after the Editor opens instantly, caching decoded thumbnails locally in `%LOCALAPPDATA%\FastSnip\thumb_cache\` so thumbnails never re-download unless files change.
- **Adobe-Style On-Canvas Circular Brush/Eraser Cursor & Live Resizing**:
  - Exact-scale dual-contrast circular cursor overlay on canvas for Pen, Highlighter, and Eraser tools (replacing the cross cursor).
  - Resize live right over the screenshot using **`Alt + Mouse Wheel`**, **`Alt + Right-Drag`** (horizontal), **`[` / `]`**, or the new interactive draggable **Brush Size Slider (`1–64 px`)** in the sub-toolbar.
- **Selective Circular Partial-Stroke Eraser & Dynamic Per-Object Vector Masks**:
  - Dragging the circular eraser across Pen, Highlighter, Line, or outline shapes selectively carves out only the touched circular portion by splitting strokes cleanly.
  - Dragging across structured vector objects (Arrows, filled shapes, Text, Step Badges) attaches a non-destructive dynamic geometric mask (`D2D1_COMBINE_MODE_EXCLUDE`) that automatically adapts to future moves, width/color edits, and `.fsnip` saves/reloads — plus draggable **endpoint & corner reshape handles** in Select mode (`V`) that drift-freely transform attached masks whenever an Arrow/Line/Shape is resized, rotated, or reshaped.
- **Editor Window Ergonomics**:
  - Enforces a comfortable minimum track size (`820×520`) via `WM_GETMINMAXINFO` and renders a crisp bottom-right **resize grip** with `WM_NCHITTEST` (`HTBOTTOMRIGHT`) drag support.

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
