# FastSnip Architecture

FastSnip is a zero-dependency native **C++20** Win32 desktop application structured strictly around **Single Responsibility (SRP)**, **Dependency Inversion**, and **pre-warmed GPU/window pipelines**.

---

## High-Level Data Flow

```mermaid
flowchart LR
    Key["GlobalHotkeyHook\n(WH_KEYBOARD_LL)"] -->|PostMessage| Ctrl["AppController"]
    Tray["TrayIcon"] -->|WM_COMMAND| Ctrl
    Ctrl --> Cap["CaptureEngine\n(Hybrid GDI + DXGI)"]
    Cap -->|Live Progress| Hud["BurstHudWindow\n(WDA_EXCLUDEFROMCAPTURE)"]
    Cap -->|CaptureSession| Ov["OverlayWindow\n(Pre-Warmed D2D)"]
    Ov -->|Crop PixelRect| Ctrl
    Ctrl -->|Auto-Copy Frame 0| Exp["Exporter\n(WIC + Clipboard)"]
    Ctrl -->|Non-Blocking Enqueue| ASQ["AutoSaveQueue\n(Background Thread + Cleaner)"]
    Ctrl -->|CaptureDocument| Ed["EditorWindow\n(Pre-Warmed D2D)"]
    Ed --> Tools["CanvasToolController"]
    Ed --> TB["EditorToolbar"]
    Ed --> FS["FilmstripBar"]
    Ed --> Ren["CanvasRenderer"]
    Ed --> Exp
```

---

## Bounded Domain Layers

| Layer | Directory | Responsibility | UI Coupling |
| :--- | :--- | :--- | :--- |
| **Core Model** (`fastsnip_core`) | `src/model/` | Pure value types (`Geometry`, `Annotation`), deterministic jagged-edge polygon & split-tear pixel stitcher (`TearEffect`), single-frame (`FrameDocument`) and multi-frame (`CaptureDocument`) state + atomic Undo/Redo history | **None** (100% unit-testable) |
| **Capture Engine** (`fastsnip_engine`) | `src/capture/` | `ICaptureBackend` abstraction with `GdiCaptureBackend` (pre-warmed top-down 32bpp DIBSection + 64-bit SIMD-friendly alpha fill), `DxgiCaptureBackend` (multi-adapter/multi-output `IDXGIOutputDuplication`), and `CaptureEngine` (single-shot, multi-tap, high-priority threaded burst recorder) | Headless Win32/DXGI |
| **Rendering & Export** (`fastsnip_engine`) | `src/render/` | Shared `D2DContext` (`ID2D1Factory1`, `IDWriteFactory`, `IWICImagingFactory`), `AnnotationPainter` (per-annotation vector primitives, dynamic multi-stroke mask exclusion, selection handles), `CanvasRenderer` (document compositor, torn-edge clipping, pixel grid), and `Exporter` (`PNG` + `CF_DIB` clipboard, PNG/JPG/BMP save, labeled Contact Sheet, looping WIC Animated GIF) | Headless D2D/WIC |
| **Background Storage** (`fastsnip_engine`) | `src/storage/` | `LayeredDocumentIO` (`.fsnip` v4 binary layered project serializer with embedded preview thumbnail + dynamic arrow masks), `AutoSaveQueue` (dedicated `THREAD_PRIORITY_BELOW_NORMAL` background writer + graceful exit drain), `AutoSaveCleaner` (safe age/count/size retention + usage inspector), and `RecentCapturesService` (async SMB-friendly scanner + `%LOCALAPPDATA%\FastSnip\thumb_cache\` local SSD cache + async document loader) | Headless D2D/WIC |
| **PDF Reader Engine** (`fastsnip_pdf`) | `src/pdf/` | `PdfiumLibrary` (delay-loaded `LoadLibraryW` wrapper for Apache-2.0 `pdfium.dll` with global API serialization), `PdfDocument` (Unicode memory-mapped I/O, LRU open-page cache, rendering, text/search, bookmarks, links), `PdfPageLayout` (`O(log N)` virtual multi-page layout), `PdfTextSelection`, `PdfTileCache` (on-demand two-tier preview/tile + incremental search worker), and `PdfPrintService` (multi-page vector printing via `PrinterDevModeSession`) | Headless PDFium/GDI |
| **Presentation UI** (`FastSnip`) | `src/ui/` & `src/ui/pdf/` | `BurstHudWindow`, `OverlayWindow`, `SettingsWindow`, `EditorWindow` + modular collaborators (`EditorViewport`, `CanvasToolController`, `FreeTransformController`, `LayersPanel`, `ViewerOverlayBar`, `PrintPreviewDialog`), and lazily-created `PdfReaderWindow` composing `PdfCanvasRenderer`, `PdfNavigationSidebar`, `PdfSearchBar`, `PdfReaderChrome`, `PdfDialogs`, and `PdfPrintPreviewDialog` | Win32 + Direct2D |
| **Application Shell** (`FastSnip`) | `src/app/` | `AppController` thin coordinator, `GlobalHotkeyHook`, `TrayIcon`, `UpdateChecker` (background WinHTTP `HEAD` redirect check, zero GitHub REST API quota), `AppConfig` (`%APPDATA%\FastSnip\config.ini` + startup & per-user `HKCU` `.fsnip`/ShellEx registry) | Win32 + WinHTTP |
| **Explorer Shell Extension** (`FastSnipShellExt.dll`) | `src/shellext/` | Minimalist static `/MT` x64 COM `IThumbnailProvider` + `IInitializeWithStream` DLL (`FsnipThumbnailProvider`, `DllMain`, `FsnipShellExtGuids`) rendering `.fsnip` live preview thumbnails inside Explorer's isolated `dllhost.exe` with zero admin privileges and zero third-party DLLs | COM / WIC / GDI |

---

## Why FastSnip Feels Instant

1. **Zero Process Cold-Start**: FastSnip stays resident in the tray (`~10 MB` idle RSS). Direct2D/DirectWrite/WIC factories, the `OverlayWindow` HWND + render target, `EditorWindow` HWND + render target, `BurstHudWindow`, and the virtual-desktop DIBSection are all created once at startup.
2. **Non-Blocking Low-Level Keyboard Hook**: `GlobalHotkeyHook::lowLevelKeyboardProc` performs only atomic flag checks + `PostMessageW` and returns immediately (`< 50 µs`), avoiding input lag and Windows `LowLevelHooksTimeout` eviction.
3. **Zero Idle GPU/MPO Overhead**: Idle single-shot captures use the pre-warmed DIBSection (avoiding persistent DXGI Desktop Duplication sessions that can interfere with MPO/DRM/G-Sync while gaming), and activate multi-monitor `IDXGIOutputDuplication` strictly during active rapid bursts (with automatic zero-motion monitor seeding from Frame 0 and seamless fallback if DXGI access is lost).
4. **Immediate Present & Bitmap Caching**: `OverlayWindow` uses `D2D1_PRESENT_OPTIONS_IMMEDIATELY` with an explicit `96 DPI` 1:1 physical-pixel render target and synchronously renders on show (zero fade-in animation). `EditorWindow` caches effective premultiplied bitmaps keyed by `(frameIndex, revision)` so pan/zoom/annotations run smoothly at native display refresh rates.
5. **Non-Destructive Pixel Erasing & Unified Undo/Redo**: `PixelErase` strokes live in the annotation list and carve soft-feathered alpha holes into the cached effective bitmap, keeping `baseImage` intact for instant Undo/Redo. `CaptureDocument` tracks both per-frame snapshots and full multi-frame snapshots (for batch crop, batch torn edges, split-tear, and frame deletion) in one unified history stack.
