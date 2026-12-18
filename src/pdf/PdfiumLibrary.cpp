#include "pdf/PdfiumLibrary.h"

#include <filesystem>
#include <vector>

namespace fastsnip {

PdfiumLibrary& PdfiumLibrary::instance() noexcept {
    static PdfiumLibrary inst;
    return inst;
}

PdfiumLibrary::~PdfiumLibrary() {
    shutdown();
}

template <typename Fn>
bool PdfiumLibrary::resolveRequired(const char* name, Fn& out) {
    out = reinterpret_cast<Fn>(GetProcAddress(module_, name));
    if (!out) {
        lastError_ = L"Missing required pdfium.dll export: ";
        for (const char* p = name; p && *p; ++p) {
            lastError_.push_back(static_cast<wchar_t>(*p));
        }
        return false;
    }
    return true;
}

template <typename Fn>
void PdfiumLibrary::resolveOptional(const char* name, Fn& out) {
    out = reinterpret_cast<Fn>(GetProcAddress(module_, name));
}

void PdfiumLibrary::clearSymbols() noexcept {
    initLibraryWithConfig = nullptr;
    destroyLibrary = nullptr;
    getLastError = nullptr;
    loadMemDocument64 = nullptr;
    loadCustomDocument = nullptr;
    closeDocument = nullptr;
    getPageCount = nullptr;
    getFileVersion = nullptr;
    getMetaText = nullptr;
    getPageLabel = nullptr;
    getPageSizeByIndexF = nullptr;
    loadPage = nullptr;
    closePage = nullptr;
    getPageWidthF = nullptr;
    getPageHeightF = nullptr;
    renderPageBitmap = nullptr;
    renderPageBitmapWithMatrix = nullptr;
    renderPage = nullptr;
    deviceToPage = nullptr;
    pageToDevice = nullptr;
    bitmapCreateEx = nullptr;
    bitmapFillRect = nullptr;
    bitmapDestroy = nullptr;
    textLoadPage = nullptr;
    textClosePage = nullptr;
    textCountChars = nullptr;
    textGetUnicode = nullptr;
    textGetCharBox = nullptr;
    textGetCharIndexAtPos = nullptr;
    textGetText = nullptr;
    textCountRects = nullptr;
    textGetRect = nullptr;
    textFindStart = nullptr;
    textFindNext = nullptr;
    textFindPrev = nullptr;
    textGetSchResultIndex = nullptr;
    textGetSchCount = nullptr;
    textFindClose = nullptr;
    bookmarkGetFirstChild = nullptr;
    bookmarkGetNextSibling = nullptr;
    bookmarkGetTitle = nullptr;
    bookmarkGetCount = nullptr;
    bookmarkGetDest = nullptr;
    bookmarkGetAction = nullptr;
    actionGetType = nullptr;
    actionGetDest = nullptr;
    actionGetURIPath = nullptr;
    destGetDestPageIndex = nullptr;
    destGetLocationInPage = nullptr;
    linkGetLinkAtPoint = nullptr;
    linkGetDest = nullptr;
    linkGetAction = nullptr;
    linkLoadWebLinks = nullptr;
    linkCountWebLinks = nullptr;
    linkGetURL = nullptr;
    linkCountRects = nullptr;
    linkGetRect = nullptr;
    linkCloseWebLinks = nullptr;
    createNewDocument = nullptr;
    pageNew = nullptr;
    pageObjNewTextObj = nullptr;
    textSetText = nullptr;
    pageObjTransform = nullptr;
    pageObjSetFillColor = nullptr;
    pageObjCreateNewRect = nullptr;
    pathSetDrawMode = nullptr;
    pageInsertObject = nullptr;
    pageGenerateContent = nullptr;
    saveAsCopy = nullptr;
}

bool PdfiumLibrary::ensureLoaded(const std::wstring& customSearchDir) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    if (initialized_ && module_) return true;

    lastError_.clear();
    std::vector<std::wstring> candidates;
    if (!customSearchDir.empty()) {
        candidates.push_back((std::filesystem::path(customSearchDir) / L"pdfium.dll").wstring());
    }

    wchar_t exeBuf[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exeBuf, MAX_PATH) > 0) {
        const auto exeDir = std::filesystem::path(exeBuf).parent_path();
        candidates.push_back((exeDir / L"pdfium.dll").wstring());
    }
    candidates.push_back(L"pdfium.dll");

    for (const auto& path : candidates) {
        HMODULE h = LoadLibraryW(path.c_str());
        if (h) {
            module_ = h;
            wchar_t resolved[MAX_PATH] = {};
            if (GetModuleFileNameW(h, resolved, MAX_PATH) > 0) {
                loadedPath_ = resolved;
            } else {
                loadedPath_ = path;
            }
            break;
        }
    }

    if (!module_) {
        lastError_ = L"Could not load pdfium.dll. Ensure pdfium.dll is located beside FastSnip.exe.";
        return false;
    }

    const bool ok =
        resolveRequired("FPDF_InitLibraryWithConfig", initLibraryWithConfig) &&
        resolveRequired("FPDF_DestroyLibrary", destroyLibrary) &&
        resolveRequired("FPDF_GetLastError", getLastError) &&
        resolveRequired("FPDF_LoadMemDocument64", loadMemDocument64) &&
        resolveRequired("FPDF_LoadCustomDocument", loadCustomDocument) &&
        resolveRequired("FPDF_CloseDocument", closeDocument) &&
        resolveRequired("FPDF_GetPageCount", getPageCount) &&
        resolveRequired("FPDF_GetFileVersion", getFileVersion) &&
        resolveRequired("FPDF_GetMetaText", getMetaText) &&
        resolveRequired("FPDF_GetPageLabel", getPageLabel) &&
        resolveRequired("FPDF_GetPageSizeByIndexF", getPageSizeByIndexF) &&
        resolveRequired("FPDF_LoadPage", loadPage) &&
        resolveRequired("FPDF_ClosePage", closePage) &&
        resolveRequired("FPDF_GetPageWidthF", getPageWidthF) &&
        resolveRequired("FPDF_GetPageHeightF", getPageHeightF) &&
        resolveRequired("FPDF_RenderPageBitmap", renderPageBitmap) &&
        resolveRequired("FPDF_RenderPageBitmapWithMatrix", renderPageBitmapWithMatrix) &&
        resolveRequired("FPDF_RenderPage", renderPage) &&
        resolveRequired("FPDF_DeviceToPage", deviceToPage) &&
        resolveRequired("FPDF_PageToDevice", pageToDevice) &&
        resolveRequired("FPDFBitmap_CreateEx", bitmapCreateEx) &&
        resolveRequired("FPDFBitmap_FillRect", bitmapFillRect) &&
        resolveRequired("FPDFBitmap_Destroy", bitmapDestroy) &&
        resolveRequired("FPDFText_LoadPage", textLoadPage) &&
        resolveRequired("FPDFText_ClosePage", textClosePage) &&
        resolveRequired("FPDFText_CountChars", textCountChars) &&
        resolveRequired("FPDFText_GetUnicode", textGetUnicode) &&
        resolveRequired("FPDFText_GetCharBox", textGetCharBox) &&
        resolveRequired("FPDFText_GetCharIndexAtPos", textGetCharIndexAtPos) &&
        resolveRequired("FPDFText_GetText", textGetText) &&
        resolveRequired("FPDFText_CountRects", textCountRects) &&
        resolveRequired("FPDFText_GetRect", textGetRect) &&
        resolveRequired("FPDFText_FindStart", textFindStart) &&
        resolveRequired("FPDFText_FindNext", textFindNext) &&
        resolveRequired("FPDFText_FindPrev", textFindPrev) &&
        resolveRequired("FPDFText_GetSchResultIndex", textGetSchResultIndex) &&
        resolveRequired("FPDFText_GetSchCount", textGetSchCount) &&
        resolveRequired("FPDFText_FindClose", textFindClose) &&
        resolveRequired("FPDFBookmark_GetFirstChild", bookmarkGetFirstChild) &&
        resolveRequired("FPDFBookmark_GetNextSibling", bookmarkGetNextSibling) &&
        resolveRequired("FPDFBookmark_GetTitle", bookmarkGetTitle) &&
        resolveRequired("FPDFBookmark_GetCount", bookmarkGetCount) &&
        resolveRequired("FPDFBookmark_GetDest", bookmarkGetDest) &&
        resolveRequired("FPDFBookmark_GetAction", bookmarkGetAction) &&
        resolveRequired("FPDFAction_GetType", actionGetType) &&
        resolveRequired("FPDFAction_GetDest", actionGetDest) &&
        resolveRequired("FPDFAction_GetURIPath", actionGetURIPath) &&
        resolveRequired("FPDFDest_GetDestPageIndex", destGetDestPageIndex) &&
        resolveRequired("FPDFDest_GetLocationInPage", destGetLocationInPage) &&
        resolveRequired("FPDFLink_GetLinkAtPoint", linkGetLinkAtPoint) &&
        resolveRequired("FPDFLink_GetDest", linkGetDest) &&
        resolveRequired("FPDFLink_GetAction", linkGetAction) &&
        resolveRequired("FPDFLink_LoadWebLinks", linkLoadWebLinks) &&
        resolveRequired("FPDFLink_CountWebLinks", linkCountWebLinks) &&
        resolveRequired("FPDFLink_GetURL", linkGetURL) &&
        resolveRequired("FPDFLink_CountRects", linkCountRects) &&
        resolveRequired("FPDFLink_GetRect", linkGetRect) &&
        resolveRequired("FPDFLink_CloseWebLinks", linkCloseWebLinks);

    if (!ok) {
        clearSymbols();
        FreeLibrary(module_);
        module_ = nullptr;
        loadedPath_.clear();
        return false;
    }

    // Optional creation/edit symbols (present in standard pdfium-win-x64 builds).
    resolveOptional("FPDF_CreateNewDocument", createNewDocument);
    resolveOptional("FPDFPage_New", pageNew);
    resolveOptional("FPDFPageObj_NewTextObj", pageObjNewTextObj);
    resolveOptional("FPDFText_SetText", textSetText);
    resolveOptional("FPDFPageObj_Transform", pageObjTransform);
    resolveOptional("FPDFPageObj_SetFillColor", pageObjSetFillColor);
    resolveOptional("FPDFPageObj_CreateNewRect", pageObjCreateNewRect);
    resolveOptional("FPDFPath_SetDrawMode", pathSetDrawMode);
    resolveOptional("FPDFPage_InsertObject", pageInsertObject);
    resolveOptional("FPDFPage_GenerateContent", pageGenerateContent);
    resolveOptional("FPDF_SaveAsCopy", saveAsCopy);

    FPDF_LIBRARY_CONFIG cfg{};
    cfg.version = 2;
    cfg.m_pUserFontPaths = nullptr;
    cfg.m_pIsolate = nullptr;
    cfg.m_v8EmbedderSlot = 0;
    initLibraryWithConfig(&cfg);
    initialized_ = true;
    return true;
}

bool PdfiumLibrary::isLoaded() const noexcept {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return initialized_ && module_ != nullptr;
}

std::wstring PdfiumLibrary::loadedDllPath() const {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return loadedPath_;
}

std::wstring PdfiumLibrary::lastErrorMessage() const {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return lastError_;
}

std::unique_lock<std::recursive_mutex> PdfiumLibrary::lockApi() {
    return std::unique_lock<std::recursive_mutex>(apiMutex_);
}

void PdfiumLibrary::shutdown() {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    if (initialized_ && destroyLibrary) {
        destroyLibrary();
    }
    initialized_ = false;
    clearSymbols();
    if (module_) {
        FreeLibrary(module_);
        module_ = nullptr;
    }
    loadedPath_.clear();
}

} // namespace fastsnip
