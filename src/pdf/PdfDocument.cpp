#include "pdf/PdfDocument.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fastsnip {

namespace {

std::wstring utf8ToWide(const char* data, size_t len) {
    if (!data || len == 0) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, data, static_cast<int>(len), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, data, static_cast<int>(len), out.data(), needed);
    while (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

bool isWordChar(wchar_t ch) noexcept {
    return std::iswalnum(static_cast<wint_t>(ch)) != 0 || ch == L'_' || ch == L'\'' || ch == L'-';
}

bool isLineBreakChar(wchar_t ch) noexcept {
    return ch == L'\r' || ch == L'\n';
}

int normalizeTurns(int quarterTurns) noexcept {
    int r = quarterTurns % 4;
    if (r < 0) r += 4;
    return r;
}

} // namespace

std::wstring PdfMetadata::versionString() const {
    if (pdfVersion <= 0) return L"Unknown";
    const int major = pdfVersion / 10;
    const int minor = pdfVersion % 10;
    return std::to_wstring(major) + L"." + std::to_wstring(minor);
}

std::wstring PdfMetadata::displayTitle() const {
    auto trim = [](std::wstring s) {
        size_t a = 0;
        while (a < s.size() && std::iswspace(s[a])) ++a;
        size_t b = s.size();
        while (b > a && std::iswspace(s[b - 1])) --b;
        return s.substr(a, b - a);
    };

    std::wstring clean = trim(title);
    // Some PDF exporters emit literal empty quotes ("" or '') as /Info /Title.
    while (clean.size() >= 2 &&
           ((clean.front() == L'"' && clean.back() == L'"') ||
            (clean.front() == L'\'' && clean.back() == L'\''))) {
        clean = trim(clean.substr(1, clean.size() - 2));
    }

    if (clean.empty()) return fileName;
    if (fileName.empty()) return clean;

    const std::wstring stem = std::filesystem::path(fileName).stem().wstring();
    if (_wcsicmp(clean.c_str(), fileName.c_str()) == 0 ||
        _wcsicmp(clean.c_str(), stem.c_str()) == 0) {
        return fileName;
    }
    return clean + L" — " + fileName;
}

PdfDocument::~PdfDocument() {
    close();
}

bool PdfDocument::isPdfExtension(const std::wstring& path) {
    std::wstring ext = std::filesystem::path(path).extension().wstring();
    for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
    return ext == L".pdf";
}

bool PdfDocument::isOpen() const noexcept {
    return doc_ != nullptr;
}

void PdfDocument::close() {
    auto& lib = PdfiumLibrary::instance();
    if (doc_) {
        auto lock = lib.lockApi();
        clearPageCacheLocked();
        if (lib.closeDocument) {
            lib.closeDocument(doc_);
        }
        doc_ = nullptr;
    }

    if (mappedView_) {
        UnmapViewOfFile(mappedView_);
        mappedView_ = nullptr;
    }
    if (mapHandle_) {
        CloseHandle(mapHandle_);
        mapHandle_ = nullptr;
    }
    if (fileHandle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(fileHandle_);
        fileHandle_ = INVALID_HANDLE_VALUE;
    }
    mappedSize_ = 0;
    memoryBytes_.clear();
    memoryBytes_.shrink_to_fit();
    pageMetrics_.clear();
    bookmarks_.clear();
    metadata_ = {};
}

PdfOpenStatus PdfDocument::openFile(const std::wstring& path, const std::string& password) {
    close();

    auto& lib = PdfiumLibrary::instance();
    if (!lib.ensureLoaded()) {
        return PdfOpenStatus::LibraryUnavailable;
    }

    HANDLE hFile = CreateFileW(
        path.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS,
        nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return PdfOpenStatus::FileNotFound;
    }

    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(hFile, &fileSize) || fileSize.QuadPart <= 0) {
        CloseHandle(hFile);
        return PdfOpenStatus::InvalidFormat;
    }

    metadata_.filePath = path;
    metadata_.fileName = std::filesystem::path(path).filename().wstring();
    metadata_.fileSizeBytes = static_cast<uint64_t>(fileSize.QuadPart);

    // Demand-paged read-only file mapping gives instant O(1) opens even on 100+ MB PDFs.
    HANDLE hMap = CreateFileMappingW(hFile, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (hMap) {
        void* view = MapViewOfFile(hMap, FILE_MAP_READ, 0, 0, 0);
        if (view) {
            fileHandle_ = hFile;
            mapHandle_ = hMap;
            mappedView_ = view;
            mappedSize_ = static_cast<size_t>(fileSize.QuadPart);
            const PdfOpenStatus st = openMappedOrMemory(password);
            if (st != PdfOpenStatus::Ok) {
                close();
            }
            return st;
        }
        CloseHandle(hMap);
    }

    // Fallback: read file directly into memory if mapping is unavailable (e.g. certain virtual FS).
    memoryBytes_.resize(static_cast<size_t>(fileSize.QuadPart));
    size_t totalRead = 0;
    while (totalRead < memoryBytes_.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(memoryBytes_.size() - totalRead, 64u * 1024u * 1024u));
        DWORD bytesRead = 0;
        if (!ReadFile(hFile, memoryBytes_.data() + totalRead, chunk, &bytesRead, nullptr) || bytesRead == 0) {
            break;
        }
        totalRead += bytesRead;
    }
    CloseHandle(hFile);
    if (totalRead != memoryBytes_.size()) {
        close();
        return PdfOpenStatus::InvalidFormat;
    }

    const PdfOpenStatus st = openMappedOrMemory(password);
    if (st != PdfOpenStatus::Ok) {
        close();
    }
    return st;
}

PdfOpenStatus PdfDocument::openFromMemory(
    std::vector<uint8_t> bytes,
    const std::wstring& displayName,
    const std::string& password) {
    close();

    auto& lib = PdfiumLibrary::instance();
    if (!lib.ensureLoaded()) {
        return PdfOpenStatus::LibraryUnavailable;
    }
    if (bytes.empty()) {
        return PdfOpenStatus::InvalidFormat;
    }

    metadata_.filePath.clear();
    metadata_.fileName = displayName;
    metadata_.fileSizeBytes = bytes.size();
    memoryBytes_ = std::move(bytes);

    const PdfOpenStatus st = openMappedOrMemory(password);
    if (st != PdfOpenStatus::Ok) {
        close();
    }
    return st;
}

PdfOpenStatus PdfDocument::openMappedOrMemory(const std::string& password) {
    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();

    const void* buf = mappedView_ ? mappedView_ : static_cast<const void*>(memoryBytes_.data());
    const size_t size = mappedView_ ? mappedSize_ : memoryBytes_.size();
    const char* pwdPtr = password.empty() ? nullptr : password.c_str();

    doc_ = lib.loadMemDocument64(buf, size, pwdPtr);
    if (!doc_) {
        const unsigned long err = lib.getLastError();
        switch (err) {
            case FPDF_ERR_FILE:
                return PdfOpenStatus::FileNotFound;
            case FPDF_ERR_FORMAT:
                return PdfOpenStatus::InvalidFormat;
            case FPDF_ERR_PASSWORD:
                return password.empty() ? PdfOpenStatus::PasswordRequired : PdfOpenStatus::IncorrectPassword;
            case FPDF_ERR_SECURITY:
                return PdfOpenStatus::SecurityUnsupported;
            default:
                return PdfOpenStatus::UnknownError;
        }
    }

    populateMetadataAndPages();
    loadBookmarks();
    return PdfOpenStatus::Ok;
}

std::wstring PdfDocument::readMetaTag(const char* tag) const {
    auto& lib = PdfiumLibrary::instance();
    if (!doc_ || !lib.getMetaText) return {};
    const unsigned long bytes = lib.getMetaText(doc_, tag, nullptr, 0);
    if (bytes <= 2) return {};
    std::vector<uint16_t> buf(bytes / sizeof(uint16_t) + 1, 0);
    lib.getMetaText(doc_, tag, buf.data(), bytes);
    std::wstring out(reinterpret_cast<const wchar_t*>(buf.data()));
    return out;
}

std::wstring PdfDocument::readPageLabel(int pageIndex) const {
    auto& lib = PdfiumLibrary::instance();
    if (!doc_ || !lib.getPageLabel) return {};
    const unsigned long bytes = lib.getPageLabel(doc_, pageIndex, nullptr, 0);
    if (bytes <= 2) return {};
    std::vector<uint16_t> buf(bytes / sizeof(uint16_t) + 1, 0);
    lib.getPageLabel(doc_, pageIndex, buf.data(), bytes);
    return std::wstring(reinterpret_cast<const wchar_t*>(buf.data()));
}

void PdfDocument::populateMetadataAndPages() {
    auto& lib = PdfiumLibrary::instance();
    int fileVer = 0;
    if (lib.getFileVersion(doc_, &fileVer)) {
        metadata_.pdfVersion = fileVer;
    }
    metadata_.title = readMetaTag("Title");
    metadata_.author = readMetaTag("Author");
    metadata_.subject = readMetaTag("Subject");
    metadata_.keywords = readMetaTag("Keywords");
    metadata_.creator = readMetaTag("Creator");
    metadata_.producer = readMetaTag("Producer");
    metadata_.creationDate = readMetaTag("CreationDate");
    metadata_.modDate = readMetaTag("ModDate");

    const int count = std::max(0, lib.getPageCount(doc_));
    metadata_.pageCount = count;
    pageMetrics_.clear();
    pageMetrics_.reserve(static_cast<size_t>(count));

    for (int i = 0; i < count; ++i) {
        PdfPageMetrics m{};
        FS_SIZEF sz{};
        if (lib.getPageSizeByIndexF(doc_, i, &sz) && sz.width > 1.0f && sz.height > 1.0f) {
            m.widthPts = sz.width;
            m.heightPts = sz.height;
        }
        // Only query custom page labels lazily for huge docs? Actually FPDF_GetPageLabel is O(log N)
        // in page label tree; still fast even for 2000 pages, cap eager label fetch at 500 pages.
        if (count <= 500) {
            m.label = readPageLabel(i);
        }
        pageMetrics_.push_back(std::move(m));
    }
}

PdfLinkTarget PdfDocument::resolveDestOrAction(FPDF_DEST dest, FPDF_ACTION action) const {
    auto& lib = PdfiumLibrary::instance();
    PdfLinkTarget out{};

    if (!dest && action) {
        const unsigned long type = lib.actionGetType(action);
        if (type == PDFACTION_GOTO) {
            dest = lib.actionGetDest(doc_, action);
        } else if (type == PDFACTION_URI) {
            const unsigned long bytes = lib.actionGetURIPath(doc_, action, nullptr, 0);
            if (bytes > 1) {
                std::vector<char> uriBuf(bytes + 1, '\0');
                lib.actionGetURIPath(doc_, action, uriBuf.data(), bytes);
                out.kind = PdfLinkKind::ExternalUri;
                out.uri = utf8ToWide(uriBuf.data(), strlen(uriBuf.data()));
                return out;
            }
        }
    }

    if (dest) {
        const int pageIdx = lib.destGetDestPageIndex(doc_, dest);
        if (pageIdx >= 0 && pageIdx < pageCount()) {
            out.kind = PdfLinkKind::InternalDest;
            out.pageIndex = pageIdx;
            FPDF_BOOL hasX = 0;
            FPDF_BOOL hasY = 0;
            FPDF_BOOL hasZoom = 0;
            FS_FLOAT x = 0.0f;
            FS_FLOAT y = 0.0f;
            FS_FLOAT zoom = 0.0f;
            if (lib.destGetLocationInPage(dest, &hasX, &hasY, &hasZoom, &x, &y, &zoom) && hasY) {
                out.hasY = true;
                out.destY = y;
            }
        }
    }
    return out;
}

void PdfDocument::loadBookmarks() {
    auto& lib = PdfiumLibrary::instance();
    bookmarks_.clear();
    if (!doc_) return;
    FPDF_BOOKMARK root = lib.bookmarkGetFirstChild(doc_, nullptr);
    if (!root) return;
    std::vector<const void*> visited;
    traverseBookmarks(root, 0, -1, visited);
}

void PdfDocument::traverseBookmarks(
    FPDF_BOOKMARK first,
    int depth,
    int parentIndex,
    std::vector<const void*>& visited) {
    auto& lib = PdfiumLibrary::instance();
    constexpr int kMaxDepth = 24;
    constexpr size_t kMaxBookmarks = 4096;
    if (!first || depth > kMaxDepth || bookmarks_.size() >= kMaxBookmarks) return;

    for (FPDF_BOOKMARK cur = first; cur && bookmarks_.size() < kMaxBookmarks;
         cur = lib.bookmarkGetNextSibling(doc_, cur)) {
        // Guard against circular bookmark trees in malformed PDFs.
        if (std::find(visited.begin(), visited.end(), static_cast<const void*>(cur)) != visited.end()) {
            break;
        }
        visited.push_back(static_cast<const void*>(cur));

        PdfBookmarkItem item{};
        item.depth = depth;
        item.parentIndex = parentIndex;

        const unsigned long titleBytes = lib.bookmarkGetTitle(cur, nullptr, 0);
        if (titleBytes > 2) {
            std::vector<uint16_t> buf(titleBytes / sizeof(uint16_t) + 1, 0);
            lib.bookmarkGetTitle(cur, buf.data(), titleBytes);
            item.title = reinterpret_cast<const wchar_t*>(buf.data());
        }
        if (item.title.empty()) {
            item.title = L"(Untitled)";
        }

        FPDF_DEST dest = lib.bookmarkGetDest(doc_, cur);
        FPDF_ACTION action = dest ? nullptr : lib.bookmarkGetAction(cur);
        const PdfLinkTarget target = resolveDestOrAction(dest, action);
        if (target.kind == PdfLinkKind::InternalDest) {
            item.pageIndex = target.pageIndex;
            item.hasY = target.hasY;
            item.destY = target.destY;
        } else if (target.kind == PdfLinkKind::ExternalUri) {
            item.uri = target.uri;
        }

        FPDF_BOOKMARK child = lib.bookmarkGetFirstChild(doc_, cur);
        item.hasChildren = (child != nullptr);
        item.initiallyOpen = (lib.bookmarkGetCount(cur) > 0);

        const int myIndex = static_cast<int>(bookmarks_.size());
        bookmarks_.push_back(std::move(item));

        if (child) {
            traverseBookmarks(child, depth + 1, myIndex, visited);
        }
    }
}

PdfPageMetrics PdfDocument::pageMetrics(int pageIndex) const noexcept {
    if (pageIndex < 0 || pageIndex >= pageCount()) return {};
    return pageMetrics_[static_cast<size_t>(pageIndex)];
}

PdfDocument::CachedPage* PdfDocument::acquireCachedPageLocked(int pageIndex) const {
    auto& lib = PdfiumLibrary::instance();
    if (!doc_ || pageIndex < 0 || pageIndex >= pageCount()) return nullptr;

    auto it = pageCacheIndex_.find(pageIndex);
    if (it != pageCacheIndex_.end()) {
        pageCache_.splice(pageCache_.begin(), pageCache_, it->second);
        return &(*it->second);
    }

    FPDF_PAGE page = lib.loadPage(doc_, pageIndex);
    if (!page) return nullptr;

    if (pageCache_.size() >= kMaxCachedPages) {
        CachedPage& evict = pageCache_.back();
        if (evict.webLinks) lib.linkCloseWebLinks(evict.webLinks);
        if (evict.textPage) lib.textClosePage(evict.textPage);
        if (evict.page) lib.closePage(evict.page);
        pageCacheIndex_.erase(evict.pageIndex);
        pageCache_.pop_back();
    }

    CachedPage entry{};
    entry.pageIndex = pageIndex;
    entry.page = page;
    pageCache_.push_front(entry);
    pageCacheIndex_[pageIndex] = pageCache_.begin();
    return &pageCache_.front();
}

FPDF_TEXTPAGE PdfDocument::acquireTextPageLocked(CachedPage* entry) const {
    if (!entry || !entry->page) return nullptr;
    if (!entry->textPage) {
        entry->textPage = PdfiumLibrary::instance().textLoadPage(entry->page);
    }
    return entry->textPage;
}

FPDF_PAGELINK PdfDocument::acquireWebLinksLocked(CachedPage* entry) const {
    if (!entry) return nullptr;
    if (!entry->webLinksLoaded) {
        entry->webLinksLoaded = true;
        if (FPDF_TEXTPAGE tp = acquireTextPageLocked(entry)) {
            entry->webLinks = PdfiumLibrary::instance().linkLoadWebLinks(tp);
        }
    }
    return entry->webLinks;
}

void PdfDocument::clearPageCacheLocked() const {
    auto& lib = PdfiumLibrary::instance();
    for (auto& entry : pageCache_) {
        if (entry.webLinks && lib.linkCloseWebLinks) lib.linkCloseWebLinks(entry.webLinks);
        if (entry.textPage && lib.textClosePage) lib.textClosePage(entry.textPage);
        if (entry.page && lib.closePage) lib.closePage(entry.page);
    }
    pageCache_.clear();
    pageCacheIndex_.clear();
}

void PdfDocument::forceOpaqueAlpha(FrameBuffer& fb) noexcept {
    const size_t pixelCount = static_cast<size_t>(fb.width) * static_cast<size_t>(fb.height);
    uint32_t* p = reinterpret_cast<uint32_t*>(fb.pixels.data());
    constexpr uint32_t kAlphaMask = 0xFF000000u;
    for (size_t i = 0; i < pixelCount; ++i) {
        p[i] |= kAlphaMask;
    }
}

void PdfDocument::applyDarkReadingFilter(FrameBuffer& fb) noexcept {
    // Eye-friendly dark-paper transform: maps pure white (255) -> warm dark slate (~28)
    // and pure black (0) -> crisp readable off-white (~228), reducing eye strain at night.
    const size_t pixelCount = static_cast<size_t>(fb.width) * static_cast<size_t>(fb.height);
    uint8_t* p = fb.pixels.data();
    for (size_t i = 0; i < pixelCount; ++i) {
        const uint8_t b = p[0];
        const uint8_t g = p[1];
        const uint8_t r = p[2];
        // Map [0..255] linearly into [228..26] per channel (inverted) with subtle cool slate tint.
        const int nr = 26 + ((255 - static_cast<int>(r)) * 202) / 255;
        const int ng = 28 + ((255 - static_cast<int>(g)) * 202) / 255;
        const int nb = 34 + ((255 - static_cast<int>(b)) * 204) / 255;
        p[0] = static_cast<uint8_t>(std::clamp(nb, 0, 255));
        p[1] = static_cast<uint8_t>(std::clamp(ng, 0, 255));
        p[2] = static_cast<uint8_t>(std::clamp(nr, 0, 255));
        p[3] = 255;
        p += 4;
    }
}

FrameBuffer PdfDocument::renderFullPage(
    int pageIndex,
    int targetWidthPx,
    int targetHeightPx,
    const PdfRenderOptions& opts) const {
    return renderPageTile(
        pageIndex,
        targetWidthPx,
        targetHeightPx,
        0,
        0,
        targetWidthPx,
        targetHeightPx,
        opts);
}

FrameBuffer PdfDocument::renderPageTile(
    int pageIndex,
    int fullPageW,
    int fullPageH,
    int tileX,
    int tileY,
    int tileW,
    int tileH,
    const PdfRenderOptions& opts) const {
    FrameBuffer fb;
    if (!doc_ || fullPageW <= 0 || fullPageH <= 0 || tileW <= 0 || tileH <= 0) {
        return fb;
    }

    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();

    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    if (!cached || !cached->page) return fb;

    fb.width = tileW;
    fb.height = tileH;
    fb.stride = tileW * 4;
    fb.pixels.resize(static_cast<size_t>(fb.stride) * static_cast<size_t>(fb.height));

    FPDF_BITMAP bmp = lib.bitmapCreateEx(tileW, tileH, FPDFBitmap_BGRx, fb.pixels.data(), fb.stride);
    if (!bmp) {
        return {};
    }

    lib.bitmapFillRect(bmp, 0, 0, tileW, tileH, 0xFFFFFFFFu);

    int flags = 0;
    if (opts.renderAnnotations) flags |= FPDF_ANNOT;
    if (opts.lcdText && !opts.invertColors) flags |= FPDF_LCD_TEXT;

    lib.renderPageBitmap(
        bmp,
        cached->page,
        -tileX,
        -tileY,
        fullPageW,
        fullPageH,
        normalizeTurns(opts.quarterTurns),
        flags);

    lib.bitmapDestroy(bmp);

    if (opts.invertColors) {
        applyDarkReadingFilter(fb);
    } else {
        forceOpaqueAlpha(fb);
    }
    return fb;
}

bool PdfDocument::renderPageToPrinterDc(
    HDC hdc,
    int pageIndex,
    int destX,
    int destY,
    int destW,
    int destH,
    int quarterTurns) const {
    if (!doc_ || !hdc || destW <= 0 || destH <= 0) return false;
    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();
    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    if (!cached || !cached->page) return false;
    return lib.renderPage(
               hdc,
               cached->page,
               destX,
               destY,
               destW,
               destH,
               normalizeTurns(quarterTurns),
               FPDF_PRINTING | FPDF_ANNOT) != 0;
}

bool PdfDocument::deviceToPagePoint(
    int pageIndex,
    float pageDipW,
    float pageDipH,
    int quarterTurns,
    float localDipX,
    float localDipY,
    float& outPdfX,
    float& outPdfY) const {
    if (!doc_ || pageDipW <= 1.0f || pageDipH <= 1.0f) return false;
    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();
    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    if (!cached || !cached->page) return false;

    constexpr float kSub = 16.0f;
    const int szX = std::max(1, static_cast<int>(std::lround(pageDipW * kSub)));
    const int szY = std::max(1, static_cast<int>(std::lround(pageDipH * kSub)));
    const int devX = static_cast<int>(std::lround(localDipX * kSub));
    const int devY = static_cast<int>(std::lround(localDipY * kSub));
    double px = 0.0;
    double py = 0.0;
    if (!lib.deviceToPage(cached->page, 0, 0, szX, szY, normalizeTurns(quarterTurns), devX, devY, &px, &py)) {
        return false;
    }
    outPdfX = static_cast<float>(px);
    outPdfY = static_cast<float>(py);
    return true;
}

bool PdfDocument::pageRectToDeviceRect(
    int pageIndex,
    float pageDipW,
    float pageDipH,
    int quarterTurns,
    const PdfRectPts& pdfRect,
    float& outLeft,
    float& outTop,
    float& outRight,
    float& outBottom) const {
    if (!doc_ || !pdfRect.isValid() || pageDipW <= 1.0f || pageDipH <= 1.0f) return false;
    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();
    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    if (!cached || !cached->page) return false;

    constexpr float kSub = 16.0f;
    const int szX = std::max(1, static_cast<int>(std::lround(pageDipW * kSub)));
    const int szY = std::max(1, static_cast<int>(std::lround(pageDipH * kSub)));
    const int rot = normalizeTurns(quarterTurns);

    int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    if (!lib.pageToDevice(cached->page, 0, 0, szX, szY, rot, pdfRect.left, pdfRect.top, &x1, &y1) ||
        !lib.pageToDevice(cached->page, 0, 0, szX, szY, rot, pdfRect.right, pdfRect.bottom, &x2, &y2)) {
        return false;
    }
    const float fx1 = static_cast<float>(x1) / kSub;
    const float fy1 = static_cast<float>(y1) / kSub;
    const float fx2 = static_cast<float>(x2) / kSub;
    const float fy2 = static_cast<float>(y2) / kSub;
    outLeft = std::min(fx1, fx2);
    outRight = std::max(fx1, fx2);
    outTop = std::min(fy1, fy2);
    outBottom = std::max(fy1, fy2);
    return outRight > outLeft && outBottom > outTop;
}

int PdfDocument::charCount(int pageIndex) const {
    if (!doc_) return 0;
    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();
    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    FPDF_TEXTPAGE tp = acquireTextPageLocked(cached);
    if (!tp) return 0;
    return std::max(0, lib.textCountChars(tp));
}

int PdfDocument::charIndexAtPoint(int pageIndex, float pdfX, float pdfY, float tolerancePts) const {
    if (!doc_) return -1;
    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();
    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    FPDF_TEXTPAGE tp = acquireTextPageLocked(cached);
    if (!tp) return -1;
    const int idx = lib.textGetCharIndexAtPos(tp, pdfX, pdfY, tolerancePts, tolerancePts);
    return idx >= 0 ? idx : -1;
}

std::pair<int, int> PdfDocument::wordRangeAtChar(int pageIndex, int charIndex) const {
    if (!doc_ || charIndex < 0) return {-1, -1};
    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();
    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    FPDF_TEXTPAGE tp = acquireTextPageLocked(cached);
    if (!tp) return {-1, -1};

    const int count = lib.textCountChars(tp);
    if (charIndex >= count) return {-1, -1};

    const wchar_t seed = static_cast<wchar_t>(lib.textGetUnicode(tp, charIndex));
    if (isLineBreakChar(seed)) return {charIndex, charIndex};
    const bool wantWord = isWordChar(seed);

    int lo = charIndex;
    while (lo > 0) {
        const wchar_t ch = static_cast<wchar_t>(lib.textGetUnicode(tp, lo - 1));
        if (isLineBreakChar(ch) || (isWordChar(ch) != wantWord)) break;
        --lo;
    }
    int hi = charIndex;
    while (hi + 1 < count) {
        const wchar_t ch = static_cast<wchar_t>(lib.textGetUnicode(tp, hi + 1));
        if (isLineBreakChar(ch) || (isWordChar(ch) != wantWord)) break;
        ++hi;
    }
    return {lo, hi};
}

std::pair<int, int> PdfDocument::lineRangeAtChar(int pageIndex, int charIndex) const {
    if (!doc_ || charIndex < 0) return {-1, -1};
    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();
    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    FPDF_TEXTPAGE tp = acquireTextPageLocked(cached);
    if (!tp) return {-1, -1};

    const int count = lib.textCountChars(tp);
    if (charIndex >= count) return {-1, -1};

    int lo = charIndex;
    while (lo > 0) {
        const wchar_t ch = static_cast<wchar_t>(lib.textGetUnicode(tp, lo - 1));
        if (isLineBreakChar(ch)) break;
        --lo;
    }
    int hi = charIndex;
    while (hi + 1 < count) {
        const wchar_t ch = static_cast<wchar_t>(lib.textGetUnicode(tp, hi + 1));
        if (isLineBreakChar(ch)) break;
        ++hi;
    }
    return {lo, hi};
}

std::vector<PdfRectPts> PdfDocument::textRectsForRange(int pageIndex, int startChar, int endCharInclusive) const {
    std::vector<PdfRectPts> out;
    if (!doc_ || startChar < 0 || endCharInclusive < startChar) return out;
    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();
    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    FPDF_TEXTPAGE tp = acquireTextPageLocked(cached);
    if (!tp) return out;

    const int total = lib.textCountChars(tp);
    if (total <= 0) return out;
    const int s = std::clamp(startChar, 0, total - 1);
    const int e = std::clamp(endCharInclusive, s, total - 1);
    const int len = e - s + 1;

    const int rectCount = lib.textCountRects(tp, s, len);
    if (rectCount <= 0) return out;

    out.reserve(static_cast<size_t>(rectCount));
    for (int i = 0; i < rectCount; ++i) {
        double l = 0, t = 0, r = 0, b = 0;
        if (lib.textGetRect(tp, i, &l, &t, &r, &b)) {
            PdfRectPts rc{
                static_cast<float>(std::min(l, r)),
                static_cast<float>(std::min(b, t)),
                static_cast<float>(std::max(l, r)),
                static_cast<float>(std::max(b, t)),
            };
            if (rc.isValid()) out.push_back(rc);
        }
    }
    return out;
}

std::wstring PdfDocument::extractTextRange(int pageIndex, int startChar, int endCharInclusive) const {
    if (!doc_ || startChar < 0 || endCharInclusive < startChar) return {};
    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();
    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    FPDF_TEXTPAGE tp = acquireTextPageLocked(cached);
    if (!tp) return {};

    const int total = lib.textCountChars(tp);
    if (total <= 0) return {};
    const int s = std::clamp(startChar, 0, total - 1);
    const int e = std::clamp(endCharInclusive, s, total - 1);
    const int len = e - s + 1;

    std::vector<unsigned short> buf(static_cast<size_t>(len) + 2, 0);
    const int written = lib.textGetText(tp, s, len, buf.data());
    if (written <= 1) return {};
    return std::wstring(reinterpret_cast<const wchar_t*>(buf.data()), static_cast<size_t>(written - 1));
}

std::wstring PdfDocument::extractFullPageText(int pageIndex) const {
    const int count = charCount(pageIndex);
    if (count <= 0) return {};
    return extractTextRange(pageIndex, 0, count - 1);
}

PdfLinkTarget PdfDocument::hitTestLink(int pageIndex, float pdfX, float pdfY) const {
    if (!doc_) return {};
    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();
    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    if (!cached || !cached->page) return {};

    // 1. Explicit PDF Link annotations first.
    if (FPDF_LINK link = lib.linkGetLinkAtPoint(cached->page, pdfX, pdfY)) {
        FPDF_DEST dest = lib.linkGetDest(doc_, link);
        FPDF_ACTION action = dest ? nullptr : lib.linkGetAction(link);
        PdfLinkTarget resolved = resolveDestOrAction(dest, action);
        if (resolved.isValid()) return resolved;
    }

    // 2. Fallback: auto-detected URLs embedded in plain page text.
    if (FPDF_PAGELINK webLinks = acquireWebLinksLocked(cached)) {
        const int linkCount = lib.linkCountWebLinks(webLinks);
        for (int i = 0; i < linkCount; ++i) {
            const int rectCount = lib.linkCountRects(webLinks, i);
            for (int r = 0; r < rectCount; ++r) {
                double left = 0, top = 0, right = 0, bottom = 0;
                if (lib.linkGetRect(webLinks, i, r, &left, &top, &right, &bottom)) {
                    const double minX = std::min(left, right);
                    const double maxX = std::max(left, right);
                    const double minY = std::min(bottom, top);
                    const double maxY = std::max(bottom, top);
                    if (pdfX >= minX && pdfX <= maxX && pdfY >= minY && pdfY <= maxY) {
                        const int urlLen = lib.linkGetURL(webLinks, i, nullptr, 0);
                        if (urlLen > 1) {
                            std::vector<unsigned short> buf(static_cast<size_t>(urlLen) + 1, 0);
                            lib.linkGetURL(webLinks, i, buf.data(), urlLen);
                            PdfLinkTarget out{};
                            out.kind = PdfLinkKind::ExternalUri;
                            out.uri = reinterpret_cast<const wchar_t*>(buf.data());
                            return out;
                        }
                    }
                }
            }
        }
    }
    return {};
}

std::vector<PdfSearchMatch> PdfDocument::searchPage(
    int pageIndex,
    const std::wstring& query,
    bool matchCase,
    bool wholeWord) const {
    std::vector<PdfSearchMatch> matches;
    if (!doc_ || query.empty()) return matches;

    auto& lib = PdfiumLibrary::instance();
    auto lock = lib.lockApi();
    CachedPage* cached = acquireCachedPageLocked(pageIndex);
    FPDF_TEXTPAGE tp = acquireTextPageLocked(cached);
    if (!tp) return matches;

    unsigned long flags = 0;
    if (matchCase) flags |= FPDF_MATCHCASE;
    if (wholeWord) flags |= FPDF_MATCHWHOLEWORD;

    const auto* queryPtr = reinterpret_cast<FPDF_WIDESTRING>(query.c_str());
    FPDF_SCHHANDLE sch = lib.textFindStart(tp, queryPtr, flags, 0);
    if (!sch) return matches;

    constexpr size_t kMaxMatchesPerPage = 500;
    while (matches.size() < kMaxMatchesPerPage && lib.textFindNext(sch)) {
        const int startIdx = lib.textGetSchResultIndex(sch);
        const int count = lib.textGetSchCount(sch);
        if (startIdx >= 0 && count > 0) {
            PdfSearchMatch m{};
            m.pageIndex = pageIndex;
            m.charIndex = startIdx;
            m.charCount = count;
            const int rectCount = lib.textCountRects(tp, startIdx, count);
            for (int r = 0; r < rectCount; ++r) {
                double l = 0, t = 0, right = 0, b = 0;
                if (lib.textGetRect(tp, r, &l, &t, &right, &b)) {
                    PdfRectPts rc{
                        static_cast<float>(std::min(l, right)),
                        static_cast<float>(std::min(b, t)),
                        static_cast<float>(std::max(l, right)),
                        static_cast<float>(std::max(b, t)),
                    };
                    if (rc.isValid()) m.rects.push_back(rc);
                }
            }
            matches.push_back(std::move(m));
        }
    }

    lib.textFindClose(sch);
    return matches;
}

} // namespace fastsnip
