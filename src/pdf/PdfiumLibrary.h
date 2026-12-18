#pragma once

#include <fpdf_doc.h>
#include <fpdf_edit.h>
#include <fpdf_save.h>
#include <fpdf_text.h>
#include <fpdfview.h>

#include <mutex>
#include <string>
#include <windows.h>

namespace fastsnip {

// Lazy, thread-safe dynamic loader for pdfium.dll.
// Guarantees zero runtime RAM and zero startup latency until the user actually opens a PDF.
// Also owns the serialization mutex required by PDFium's single-call-at-a-time API contract.
class PdfiumLibrary {
public:
    static PdfiumLibrary& instance() noexcept;

    // Loads pdfium.dll on demand (searching next to FastSnip.exe first) and initializes PDFium once.
    bool ensureLoaded(const std::wstring& customSearchDir = L"");

    bool isLoaded() const noexcept;
    std::wstring loadedDllPath() const;
    std::wstring lastErrorMessage() const;

    // Must be held whenever invoking any PDFium C API entry point.
    std::unique_lock<std::recursive_mutex> lockApi();

    // Clean shutdown (called from AppController::shutdown when process exits).
    void shutdown();

    // Lifecycle & errors
    decltype(FPDF_InitLibraryWithConfig)* initLibraryWithConfig = nullptr;
    decltype(FPDF_DestroyLibrary)* destroyLibrary = nullptr;
    decltype(FPDF_GetLastError)* getLastError = nullptr;

    // Document loading & metadata
    decltype(FPDF_LoadMemDocument64)* loadMemDocument64 = nullptr;
    decltype(FPDF_LoadCustomDocument)* loadCustomDocument = nullptr;
    decltype(FPDF_CloseDocument)* closeDocument = nullptr;
    decltype(FPDF_GetPageCount)* getPageCount = nullptr;
    decltype(FPDF_GetFileVersion)* getFileVersion = nullptr;
    decltype(FPDF_GetMetaText)* getMetaText = nullptr;
    decltype(FPDF_GetPageLabel)* getPageLabel = nullptr;
    decltype(FPDF_GetPageSizeByIndexF)* getPageSizeByIndexF = nullptr;

    // Page & rendering
    decltype(FPDF_LoadPage)* loadPage = nullptr;
    decltype(FPDF_ClosePage)* closePage = nullptr;
    decltype(FPDF_GetPageWidthF)* getPageWidthF = nullptr;
    decltype(FPDF_GetPageHeightF)* getPageHeightF = nullptr;
    decltype(FPDF_RenderPageBitmap)* renderPageBitmap = nullptr;
    decltype(FPDF_RenderPageBitmapWithMatrix)* renderPageBitmapWithMatrix = nullptr;
    decltype(FPDF_RenderPage)* renderPage = nullptr;
    decltype(FPDF_DeviceToPage)* deviceToPage = nullptr;
    decltype(FPDF_PageToDevice)* pageToDevice = nullptr;
    decltype(FPDFBitmap_CreateEx)* bitmapCreateEx = nullptr;
    decltype(FPDFBitmap_FillRect)* bitmapFillRect = nullptr;
    decltype(FPDFBitmap_Destroy)* bitmapDestroy = nullptr;

    // Text & search
    decltype(FPDFText_LoadPage)* textLoadPage = nullptr;
    decltype(FPDFText_ClosePage)* textClosePage = nullptr;
    decltype(FPDFText_CountChars)* textCountChars = nullptr;
    decltype(FPDFText_GetUnicode)* textGetUnicode = nullptr;
    decltype(FPDFText_GetCharBox)* textGetCharBox = nullptr;
    decltype(FPDFText_GetCharIndexAtPos)* textGetCharIndexAtPos = nullptr;
    decltype(FPDFText_GetText)* textGetText = nullptr;
    decltype(FPDFText_CountRects)* textCountRects = nullptr;
    decltype(FPDFText_GetRect)* textGetRect = nullptr;
    decltype(FPDFText_FindStart)* textFindStart = nullptr;
    decltype(FPDFText_FindNext)* textFindNext = nullptr;
    decltype(FPDFText_FindPrev)* textFindPrev = nullptr;
    decltype(FPDFText_GetSchResultIndex)* textGetSchResultIndex = nullptr;
    decltype(FPDFText_GetSchCount)* textGetSchCount = nullptr;
    decltype(FPDFText_FindClose)* textFindClose = nullptr;

    // Bookmarks & links
    decltype(FPDFBookmark_GetFirstChild)* bookmarkGetFirstChild = nullptr;
    decltype(FPDFBookmark_GetNextSibling)* bookmarkGetNextSibling = nullptr;
    decltype(FPDFBookmark_GetTitle)* bookmarkGetTitle = nullptr;
    decltype(FPDFBookmark_GetCount)* bookmarkGetCount = nullptr;
    decltype(FPDFBookmark_GetDest)* bookmarkGetDest = nullptr;
    decltype(FPDFBookmark_GetAction)* bookmarkGetAction = nullptr;
    decltype(FPDFAction_GetType)* actionGetType = nullptr;
    decltype(FPDFAction_GetDest)* actionGetDest = nullptr;
    decltype(FPDFAction_GetURIPath)* actionGetURIPath = nullptr;
    decltype(FPDFDest_GetDestPageIndex)* destGetDestPageIndex = nullptr;
    decltype(FPDFDest_GetLocationInPage)* destGetLocationInPage = nullptr;
    decltype(FPDFLink_GetLinkAtPoint)* linkGetLinkAtPoint = nullptr;
    decltype(FPDFLink_GetDest)* linkGetDest = nullptr;
    decltype(FPDFLink_GetAction)* linkGetAction = nullptr;
    decltype(FPDFLink_LoadWebLinks)* linkLoadWebLinks = nullptr;
    decltype(FPDFLink_CountWebLinks)* linkCountWebLinks = nullptr;
    decltype(FPDFLink_GetURL)* linkGetURL = nullptr;
    decltype(FPDFLink_CountRects)* linkCountRects = nullptr;
    decltype(FPDFLink_GetRect)* linkGetRect = nullptr;
    decltype(FPDFLink_CloseWebLinks)* linkCloseWebLinks = nullptr;

    // Document creation & editing primitives (used by headless tests & Phase 2 PDF editor)
    decltype(FPDF_CreateNewDocument)* createNewDocument = nullptr;
    decltype(FPDFPage_New)* pageNew = nullptr;
    decltype(FPDFPageObj_NewTextObj)* pageObjNewTextObj = nullptr;
    decltype(FPDFText_SetText)* textSetText = nullptr;
    decltype(FPDFPageObj_Transform)* pageObjTransform = nullptr;
    decltype(FPDFPageObj_SetFillColor)* pageObjSetFillColor = nullptr;
    decltype(FPDFPageObj_CreateNewRect)* pageObjCreateNewRect = nullptr;
    decltype(FPDFPath_SetDrawMode)* pathSetDrawMode = nullptr;
    decltype(FPDFPage_InsertObject)* pageInsertObject = nullptr;
    decltype(FPDFPage_GenerateContent)* pageGenerateContent = nullptr;
    decltype(FPDF_SaveAsCopy)* saveAsCopy = nullptr;

private:
    PdfiumLibrary() = default;
    ~PdfiumLibrary();

    PdfiumLibrary(const PdfiumLibrary&) = delete;
    PdfiumLibrary& operator=(const PdfiumLibrary&) = delete;

    template <typename Fn>
    bool resolveRequired(const char* name, Fn& out);
    template <typename Fn>
    void resolveOptional(const char* name, Fn& out);

    void clearSymbols() noexcept;

    mutable std::recursive_mutex apiMutex_;
    HMODULE module_ = nullptr;
    bool initialized_ = false;
    std::wstring loadedPath_;
    std::wstring lastError_;
};

} // namespace fastsnip
