# Reproducible, SHA-256-verified acquisition of prebuilt PDFium (Apache-2.0, x64 Windows, no-V8).
# FastSnip only uses PDFium headers at compile time and loads pdfium.dll lazily on-demand via
# LoadLibraryW when a PDF is actually opened (0 MB idle tray overhead, 0 ms PrintScreen impact).

set(FASTSNIP_PDFIUM_DIR "" CACHE PATH "Optional local path to extracted pdfium-win-x64 directory (skips download)")
set(FASTSNIP_PDFIUM_TAG "chromium/8206" CACHE STRING "Pinned bblanchon/pdfium-binaries release tag")
set(FASTSNIP_PDFIUM_URL
    "https://github.com/bblanchon/pdfium-binaries/releases/download/${FASTSNIP_PDFIUM_TAG}/pdfium-win-x64.tgz"
    CACHE STRING "PDFium Windows x64 tarball URL")
set(FASTSNIP_PDFIUM_SHA256
    "6b24b1d1247e2471ef90042546ec8500bffc3d6948b03c367bc148e87dd45489"
    CACHE STRING "Expected SHA-256 hash of pdfium-win-x64.tgz")

if(FASTSNIP_PDFIUM_DIR AND EXISTS "${FASTSNIP_PDFIUM_DIR}/include/fpdfview.h")
    set(PDFIUM_ROOT_DIR "${FASTSNIP_PDFIUM_DIR}")
    message(STATUS "FastSnip PDFium: using local directory ${PDFIUM_ROOT_DIR}")
else()
    include(FetchContent)
    FetchContent_Declare(
        fastsnip_pdfium
        URL "${FASTSNIP_PDFIUM_URL}"
        URL_HASH "SHA256=${FASTSNIP_PDFIUM_SHA256}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    message(STATUS "FastSnip PDFium: ensuring ${FASTSNIP_PDFIUM_TAG} (SHA-256 verified)...")
    FetchContent_MakeAvailable(fastsnip_pdfium)
    set(PDFIUM_ROOT_DIR "${fastsnip_pdfium_SOURCE_DIR}")
endif()

set(PDFIUM_INCLUDE_DIR "${PDFIUM_ROOT_DIR}/include")
set(PDFIUM_DLL_PATH "${PDFIUM_ROOT_DIR}/bin/pdfium.dll")
set(PDFIUM_LICENSE_PATH "${PDFIUM_ROOT_DIR}/LICENSE")

if(NOT EXISTS "${PDFIUM_INCLUDE_DIR}/fpdfview.h")
    message(FATAL_ERROR "PDFium header not found at ${PDFIUM_INCLUDE_DIR}/fpdfview.h")
endif()
if(NOT EXISTS "${PDFIUM_DLL_PATH}")
    message(FATAL_ERROR "PDFium runtime DLL not found at ${PDFIUM_DLL_PATH}")
endif()

# Header-only INTERFACE target: FastSnip loads pdfium.dll dynamically at runtime via LoadLibraryW.
add_library(pdfium_headers INTERFACE)
target_include_directories(pdfium_headers SYSTEM INTERFACE "${PDFIUM_INCLUDE_DIR}")

# Stage pdfium.dll + PDFIUM_LICENSE.txt next to FastSnip.exe and fastsnip_tests.exe in CMAKE_BINARY_DIR.
set(PDFIUM_STAGED_DLL "${CMAKE_BINARY_DIR}/pdfium.dll")
set(PDFIUM_STAGED_LICENSE "${CMAKE_BINARY_DIR}/PDFIUM_LICENSE.txt")

add_custom_command(
    OUTPUT "${PDFIUM_STAGED_DLL}" "${PDFIUM_STAGED_LICENSE}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PDFIUM_DLL_PATH}" "${PDFIUM_STAGED_DLL}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PDFIUM_LICENSE_PATH}" "${PDFIUM_STAGED_LICENSE}"
    DEPENDS "${PDFIUM_DLL_PATH}" "${PDFIUM_LICENSE_PATH}"
    COMMENT "Staging delay-loaded pdfium.dll and PDFIUM_LICENSE.txt"
)

add_custom_target(fastsnip_stage_pdfium ALL
    DEPENDS "${PDFIUM_STAGED_DLL}" "${PDFIUM_STAGED_LICENSE}"
)
