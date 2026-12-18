cmake_minimum_required(VERSION 3.24)

set(FASTSNIP_VERSION "2.5.0" CACHE STRING "FastSnip semantic version (MAJOR.MINOR.PATCH)")
project(FastSnip VERSION ${FASTSNIP_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Link MSVC runtime statically so FastSnip.exe runs on any Windows 10/11 PC with zero VC++ redist dependencies
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8 /EHsc /MP)
    add_compile_definitions(
        UNICODE
        _UNICODE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
endif()

include(cmake/FetchPdfium.cmake)

# Core pure model library (UI-free, unit-testable)
add_library(fastsnip_core STATIC
    src/model/Annotation.cpp
    src/model/AnnotationTransform.cpp
    src/model/ImageTransform.cpp
    src/model/TearEffect.cpp
    src/model/FrameDocument.cpp
    src/model/CaptureDocument.cpp
    src/review/ReviewSession.cpp
)
target_include_directories(fastsnip_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Capture, rendering & background storage engine library (Windows/DXGI/D2D/WIC, testable headless)
add_library(fastsnip_engine STATIC
    src/capture/GdiCaptureBackend.cpp
    src/capture/DxgiCaptureBackend.cpp
    src/capture/CaptureEngine.cpp
    src/render/D2DContext.cpp
    src/render/AnnotationPainter.cpp
    src/render/CanvasRenderer.cpp
    src/render/Exporter.cpp
    src/render/PrintService.cpp
    src/storage/ImageFileLoader.cpp
    src/storage/FolderGalleryService.cpp
    src/storage/LayeredDocumentIO.cpp
    src/storage/AutoSaveCleaner.cpp
    src/storage/AutoSaveQueue.cpp
    src/storage/RecentCapturesService.cpp
    src/review/ReviewBridge.cpp
)
target_include_directories(fastsnip_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(fastsnip_engine PUBLIC
    fastsnip_core
    d3d11
    dxgi
    d2d1
    dwrite
    windowscodecs
    gdi32
    user32
    ole32
    shell32
    comdlg32
    shlwapi
    winhttp
    winspool
)

# Delay-loaded PDF reader/rendering engine library (loads pdfium.dll on-demand via LoadLibraryW; testable headless)
add_library(fastsnip_pdf STATIC
    src/pdf/PdfiumLibrary.cpp
    src/pdf/PdfDocument.cpp
    src/pdf/PdfPageLayout.cpp
    src/pdf/PdfTextSelection.cpp
    src/pdf/PdfTileCache.cpp
    src/pdf/PdfPrintService.cpp
)
target_include_directories(fastsnip_pdf PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(fastsnip_pdf PUBLIC
    fastsnip_engine
    pdfium_headers
)

# Configure Windows version info & multi-document application icon resources
set(FASTSNIP_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/fastsnip.ico")
set(FASTSNIP_IMAGE_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/fastsnip_image.ico")
set(FASTSNIP_PDF_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/fastsnip_pdf.ico")
set(FASTSNIP_FSNIP_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/fastsnip_fsnip.ico")
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/FastSnip.rc.in
    ${CMAKE_CURRENT_BINARY_DIR}/FastSnip.rc
    @ONLY
)

# Main Windows GUI executable
add_executable(FastSnip WIN32
    src/main.cpp
    src/app/AppConfig.cpp
    src/app/ElevationService.cpp
    src/app/ImageViewerRegistry.cpp
    src/app/GlobalHotkeyHook.cpp
    src/app/TrayIcon.cpp
    src/app/UpdateChecker.cpp
    src/app/AppController.cpp
    src/ui/BurstHudWindow.cpp
    src/ui/BurstPreviewComposer.cpp
    src/ui/OverlayHudRenderer.cpp
    src/ui/OverlayWindow.cpp
    src/ui/EditorTheme.cpp
    src/ui/VectorIcons.cpp
    src/ui/EditorDialogs.cpp
    src/ui/ScaleSliderControl.cpp
    src/ui/EditorFeatureDialogs.cpp
    src/ui/PrintPreviewDialog.cpp
    src/ui/EditorChromeRenderer.cpp
    src/ui/EditorCommandController.cpp
    src/ui/EditorDocumentHistory.cpp
    src/ui/EditorViewport.cpp
    src/ui/ImageRegionSelection.cpp
    src/ui/CanvasToolController.cpp
    src/ui/FreeTransformController.cpp
    src/ui/TransformOverlayRenderer.cpp
    src/ui/ReviewOverlayController.cpp
    src/ui/EditorMenuBar.cpp
    src/ui/EditorToolbar.cpp
    src/ui/ViewerOverlayBar.cpp
    src/ui/ToolbarContextMenu.cpp
    src/ui/FilmstripBar.cpp
    src/ui/RecentCapturesPanel.cpp
    src/ui/LayersPanel.cpp
    src/ui/SettingsWidgets.cpp
    src/ui/SettingsPageRenderer.cpp
    src/ui/SettingsWindow.cpp
    src/ui/EditorWindow.cpp
    src/ui/pdf/PdfCanvasRenderer.cpp
    src/ui/pdf/PdfNavigationSidebar.cpp
    src/ui/pdf/PdfSearchBar.cpp
    src/ui/pdf/PdfReaderChrome.cpp
    src/ui/pdf/PdfDialogs.cpp
    src/ui/pdf/PdfPrintPreviewDialog.cpp
    src/ui/pdf/PdfReaderWindow.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/FastSnip.rc
    src/FastSnip.manifest
)
target_include_directories(FastSnip PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(FastSnip PRIVATE FASTSNIP_VERSION_W=L"${PROJECT_VERSION}")
target_link_libraries(FastSnip PRIVATE
    fastsnip_pdf
    dwmapi
    shell32
    comdlg32
    comctl32
    advapi32
    shlwapi
    uxtheme
    winmm
    winhttp
)
add_dependencies(FastSnip fastsnip_stage_pdfium)

# Enable Per-Monitor DPI Awareness V2 via embedded manifest
if(MSVC)
    set_target_properties(FastSnip PROPERTIES
        LINK_FLAGS "/MANIFEST:EMBED /MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/src/FastSnip.manifest"
    )
    set_source_files_properties(src/FastSnip.manifest PROPERTIES HEADER_FILE_ONLY TRUE)
endif()

# Native Windows Explorer COM IThumbnailProvider shell extension for .fsnip previews
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/shellext/FastSnipShellExt.rc.in
    ${CMAKE_CURRENT_BINARY_DIR}/FastSnipShellExt.rc
    @ONLY
)
add_library(FastSnipShellExt SHARED
    src/shellext/DllMain.cpp
    src/shellext/FsnipThumbnailProvider.cpp
    src/shellext/FastSnipShellExt.def
    ${CMAKE_CURRENT_BINARY_DIR}/FastSnipShellExt.rc
)
target_include_directories(FastSnipShellExt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(FastSnipShellExt PRIVATE
    ole32
    windowscodecs
    gdi32
    advapi32
    shell32
    uuid
)

enable_testing()

add_executable(fastsnip_tests
    src/app/AppConfig.cpp
    src/app/ElevationService.cpp
    src/app/ImageViewerRegistry.cpp
    src/app/GlobalHotkeyHook.cpp
    src/ui/BurstPreviewComposer.cpp
    src/ui/OverlayHudRenderer.cpp
    src/ui/EditorTheme.cpp
    src/ui/VectorIcons.cpp
    src/ui/EditorDialogs.cpp
    src/ui/ScaleSliderControl.cpp
    src/ui/EditorFeatureDialogs.cpp
    src/ui/PrintPreviewDialog.cpp
    src/ui/EditorChromeRenderer.cpp
    src/ui/EditorCommandController.cpp
    src/ui/EditorDocumentHistory.cpp
    src/ui/EditorViewport.cpp
    src/ui/EditorMenuBar.cpp
    src/ui/EditorToolbar.cpp
    src/ui/ViewerOverlayBar.cpp
    src/ui/ToolbarContextMenu.cpp
    src/ui/RecentCapturesPanel.cpp
    src/ui/LayersPanel.cpp
    src/ui/SettingsWidgets.cpp
    src/ui/SettingsPageRenderer.cpp
    src/ui/SettingsWindow.cpp
    src/ui/ImageRegionSelection.cpp
    src/ui/CanvasToolController.cpp
    src/ui/FreeTransformController.cpp
    src/ui/TransformOverlayRenderer.cpp
    src/ui/FilmstripBar.cpp
    src/ui/ReviewOverlayController.cpp
    src/ui/pdf/PdfCanvasRenderer.cpp
    src/ui/pdf/PdfNavigationSidebar.cpp
    src/ui/pdf/PdfSearchBar.cpp
    src/ui/pdf/PdfReaderChrome.cpp
    tests/test_main.cpp
    tests/test_geometry_and_tear.cpp
    tests/test_document_and_undo.cpp
    tests/test_semver_and_update.cpp
    tests/test_autosave_queue_and_cleaner.cpp
    tests/test_eraser_and_masks.cpp
    tests/test_layered_and_recents.cpp
    tests/test_settings_ui.cpp
    tests/test_toolbar_context.cpp
    tests/test_shell_thumbnail.cpp
    tests/test_exporter_and_capture.cpp
    tests/test_review_session.cpp
    tests/test_document_history.cpp
    tests/test_burst_preview.cpp
    tests/test_region_selection.cpp
    tests/test_wheel_and_review_safeguard.cpp
    tests/test_ui_theme.cpp
    tests/test_viewport_zoom.cpp
    tests/test_precision_cursor.cpp
    tests/test_elevation_service.cpp
    tests/test_image_transform_and_clone.cpp
    tests/test_viewer_gallery_and_menu.cpp
    tests/test_free_transform_and_toolbar_config.cpp
    tests/test_annotation_transform_and_layers.cpp
    tests/test_pdf_layout_and_print.cpp
    tests/test_pdf_document_and_cache.cpp
)
target_link_libraries(fastsnip_tests PRIVATE fastsnip_pdf dwmapi shell32 comdlg32 comctl32 advapi32 shlwapi uxtheme)
add_dependencies(fastsnip_tests FastSnip FastSnipShellExt fastsnip_stage_pdfium)
add_test(NAME FastSnipUnitTests COMMAND fastsnip_tests)
