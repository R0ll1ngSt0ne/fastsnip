#pragma once

#include "capture/CapturedFrame.h"
#include "pdf/PdfiumLibrary.h"

#include <cstdint>
#include <list>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <windows.h>

namespace fastsnip {

enum class PdfOpenStatus {
    Ok = 0,
    LibraryUnavailable,
    FileNotFound,
    InvalidFormat,
    PasswordRequired,
    IncorrectPassword,
    SecurityUnsupported,
    UnknownError,
};

struct PdfPageMetrics {
    float widthPts = 612.0f;  // Standard US Letter fallback (8.5" * 72)
    float heightPts = 792.0f; // Standard US Letter fallback (11" * 72)
    std::wstring label;       // Custom PDF page label (e.g. "iv", "A-1") or empty for 1-based index
};

struct PdfMetadata {
    std::wstring filePath;
    std::wstring fileName;
    uint64_t fileSizeBytes = 0;
    int pdfVersion = 0; // e.g. 17 -> PDF 1.7
    int pageCount = 0;
    std::wstring title;
    std::wstring author;
    std::wstring subject;
    std::wstring keywords;
    std::wstring creator;
    std::wstring producer;
    std::wstring creationDate;
    std::wstring modDate;

    std::wstring versionString() const;
    // Returns a clean display title (ignoring blank/empty-quoted metadata like "\"\""), falling back to fileName.
    std::wstring displayTitle() const;
};

struct PdfBookmarkItem {
    std::wstring title;
    int depth = 0;
    int pageIndex = -1;
    bool hasY = false;
    float destY = 0.0f; // PDF points (bottom-left origin)
    std::wstring uri;
    int parentIndex = -1;
    bool hasChildren = false;
    bool initiallyOpen = false;
};

struct PdfRectPts {
    float left = 0.0f;
    float bottom = 0.0f;
    float right = 0.0f;
    float top = 0.0f;

    bool isValid() const noexcept { return right > left && top > bottom; }
};

enum class PdfLinkKind {
    None = 0,
    InternalDest,
    ExternalUri,
};

struct PdfLinkTarget {
    PdfLinkKind kind = PdfLinkKind::None;
    int pageIndex = -1;
    bool hasY = false;
    float destY = 0.0f;
    std::wstring uri;

    bool isValid() const noexcept { return kind != PdfLinkKind::None; }
};

struct PdfSearchMatch {
    int pageIndex = 0;
    int charIndex = 0;
    int charCount = 0;
    std::vector<PdfRectPts> rects;
};

struct PdfRenderOptions {
    int quarterTurns = 0;       // 0, 1 (90 CW), 2 (180), 3 (270 CW)
    bool invertColors = false;  // Eye-friendly dark-paper reading mode
    bool renderAnnotations = true;
    bool lcdText = true;
};

// Thread-safe (serialized via PdfiumLibrary::lockApi) PDF document model backed by
// demand-paged memory-mapped I/O (or in-memory bytes) and an internal LRU cache of open
// FPDF_PAGE + FPDF_TEXTPAGE handles for instant tile rendering, text selection, and search.
class PdfDocument {
public:
    PdfDocument() = default;
    ~PdfDocument();

    PdfDocument(const PdfDocument&) = delete;
    PdfDocument& operator=(const PdfDocument&) = delete;

    // Checks whether a file path ends with ".pdf" (case-insensitive).
    static bool isPdfExtension(const std::wstring& path);

    // Opens a PDF from disk (full Unicode path support via Win32 CreateFileW + memory mapping).
    PdfOpenStatus openFile(const std::wstring& path, const std::string& password = "");

    // Opens a PDF directly from an in-memory byte buffer (ideal for tests and streams).
    PdfOpenStatus openFromMemory(
        std::vector<uint8_t> bytes,
        const std::wstring& displayName = L"Untitled.pdf",
        const std::string& password = "");

    void close();

    bool isOpen() const noexcept;
    int pageCount() const noexcept { return static_cast<int>(pageMetrics_.size()); }
    const PdfMetadata& metadata() const noexcept { return metadata_; }
    const std::vector<PdfPageMetrics>& pages() const noexcept { return pageMetrics_; }
    PdfPageMetrics pageMetrics(int pageIndex) const noexcept;
    const std::vector<PdfBookmarkItem>& bookmarks() const noexcept { return bookmarks_; }

    // Renders a full page into a top-down 32bpp BGRA FrameBuffer (for thumbnails & fast previews).
    FrameBuffer renderFullPage(
        int pageIndex,
        int targetWidthPx,
        int targetHeightPx,
        const PdfRenderOptions& opts = {}) const;

    // Renders a sub-tile of a rotated page at arbitrary zoom (device-space pixels).
    // `fullPageW` / `fullPageH` are the full rotated page dimensions in pixels;
    // `tileX` / `tileY` / `tileW` / `tileH` specify the sub-rectangle in top-left device pixels.
    FrameBuffer renderPageTile(
        int pageIndex,
        int fullPageW,
        int fullPageH,
        int tileX,
        int tileY,
        int tileW,
        int tileH,
        const PdfRenderOptions& opts = {}) const;

    // Renders a page natively to a Windows printer HDC at full vector resolution.
    bool renderPageToPrinterDc(
        HDC hdc,
        int pageIndex,
        int destX,
        int destY,
        int destW,
        int destH,
        int quarterTurns = 0) const;

    // Exact coordinate transforms using PDFium's page transform (honors /CropBox, /Rotate, and quarterTurns).
    // Device coordinates are relative to the page's top-left corner within [0..pageDipW] x [0..pageDipH].
    bool deviceToPagePoint(
        int pageIndex,
        float pageDipW,
        float pageDipH,
        int quarterTurns,
        float localDipX,
        float localDipY,
        float& outPdfX,
        float& outPdfY) const;
    bool pageRectToDeviceRect(
        int pageIndex,
        float pageDipW,
        float pageDipH,
        int quarterTurns,
        const PdfRectPts& pdfRect,
        float& outLeft,
        float& outTop,
        float& outRight,
        float& outBottom) const;

    // Text queries (coordinates in unrotated PDF page points, bottom-left origin).
    int charCount(int pageIndex) const;
    int charIndexAtPoint(int pageIndex, float pdfX, float pdfY, float tolerancePts = 8.0f) const;
    std::pair<int, int> wordRangeAtChar(int pageIndex, int charIndex) const;
    std::pair<int, int> lineRangeAtChar(int pageIndex, int charIndex) const;
    std::vector<PdfRectPts> textRectsForRange(int pageIndex, int startChar, int endCharInclusive) const;
    std::wstring extractTextRange(int pageIndex, int startChar, int endCharInclusive) const;
    std::wstring extractFullPageText(int pageIndex) const;

    // Link hit-testing (PDF link annotations + auto-detected web URLs).
    PdfLinkTarget hitTestLink(int pageIndex, float pdfX, float pdfY) const;

    // Page-level text search returning all matches and their PDF-space highlight rectangles.
    std::vector<PdfSearchMatch> searchPage(
        int pageIndex,
        const std::wstring& query,
        bool matchCase = false,
        bool wholeWord = false) const;

private:
    struct CachedPage {
        int pageIndex = -1;
        FPDF_PAGE page = nullptr;
        FPDF_TEXTPAGE textPage = nullptr;
        FPDF_PAGELINK webLinks = nullptr;
        bool webLinksLoaded = false;
    };

    static constexpr size_t kMaxCachedPages = 16;

    PdfOpenStatus openMappedOrMemory(const std::string& password);
    void populateMetadataAndPages();
    void loadBookmarks();
    void traverseBookmarks(FPDF_BOOKMARK first, int depth, int parentIndex, std::vector<const void*>& visited);
    std::wstring readMetaTag(const char* tag) const;
    std::wstring readPageLabel(int pageIndex) const;
    PdfLinkTarget resolveDestOrAction(FPDF_DEST dest, FPDF_ACTION action) const;

    // Must be called with PdfiumLibrary::lockApi() held.
    CachedPage* acquireCachedPageLocked(int pageIndex) const;
    FPDF_TEXTPAGE acquireTextPageLocked(CachedPage* entry) const;
    FPDF_PAGELINK acquireWebLinksLocked(CachedPage* entry) const;
    void clearPageCacheLocked() const;
    static void applyDarkReadingFilter(FrameBuffer& fb) noexcept;
    static void forceOpaqueAlpha(FrameBuffer& fb) noexcept;

    FPDF_DOCUMENT doc_ = nullptr;

    // Backing file mapping (for zero-copy on-disk PDFs) OR owned memory buffer.
    HANDLE fileHandle_ = INVALID_HANDLE_VALUE;
    HANDLE mapHandle_ = nullptr;
    const void* mappedView_ = nullptr;
    size_t mappedSize_ = 0;
    std::vector<uint8_t> memoryBytes_;

    PdfMetadata metadata_{};
    std::vector<PdfPageMetrics> pageMetrics_;
    std::vector<PdfBookmarkItem> bookmarks_;

    // Mutable LRU page handle cache (always guarded by PdfiumLibrary::lockApi()).
    mutable std::list<CachedPage> pageCache_;
    mutable std::unordered_map<int, std::list<CachedPage>::iterator> pageCacheIndex_;
};

} // namespace fastsnip
