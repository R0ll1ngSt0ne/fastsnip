#include "review/ReviewSession.h"
#include "ui/EditorDialogs.h"
#include "ui/EditorDocumentHistory.h"

#include <functional>
#include <stdexcept>
#include <string>

namespace fastsnip_test {
void registerTest(const char* name, std::function<void()> fn);
}

#define CHECK(cond)                                                                                   \
    do {                                                                                              \
        if (!(cond)) {                                                                                \
            throw std::runtime_error(std::string("Assertion failed at line ") + std::to_string(__LINE__) + ": " #cond); \
        }                                                                                             \
    } while (0)

namespace {

using namespace fastsnip;

FrameBuffer makeFrame(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    FrameBuffer fb;
    fb.allocate(w, h);
    fb.clear(b, g, r, 255);
    return fb;
}

EditorDocumentSnapshot makeSnipSnapshot(int width, const std::wstring& path = L"") {
    EditorDocumentSnapshot s;
    s.doc.loadFrames({makeFrame(width, 100, 40, 80, 120)}, 30);
    s.backedFilePath = path;
    s.initialRevisionSig = 1;
    s.lastManualSaveSig = 1;
    return s;
}

EditorDocumentSnapshot makeReviewSnapshot(const std::wstring& sessionId, const std::wstring& note) {
    EditorDocumentSnapshot s;
    s.doc.loadFrames({makeFrame(320, 240, 200, 100, 50)}, 30);
    Annotation a;
    a.kind = AnnotationKind::Arrow;
    a.start = {10.0f, 20.0f};
    a.end = {120.0f, 80.0f};
    s.doc.activeFrame().addAnnotation(a);
    s.showRecentsPanel = false;

    ReviewSessionSnapshot rs;
    rs.session.sessionId = sessionId;
    rs.session.title = L"Eye Alignment Review";
    rs.summaryComment = note;
    TileFlag tf;
    tf.tileIndex = 2;
    tf.tileLabel = L"Frame 3";
    tf.status = TileFlagStatus::Fix;
    tf.note = L"Line 1\nLine 2";
    rs.tileFlags.push_back(tf);
    s.review = std::move(rs);
    return s;
}

void testMultilineNoteNewlinesAndJsonEscaping() {
    const std::wstring domain = L"1) Top shadow too sharp\n2) Eye thinner than adjacent\n3) Gaze off-axis";
    const std::wstring editStr = EditorDialogs::toEditCrLf(domain);
    CHECK(editStr == L"1) Top shadow too sharp\r\n2) Eye thinner than adjacent\r\n3) Gaze off-axis");
    CHECK(EditorDialogs::toDomainLf(editStr) == domain);
    // Mixed CR/CRLF/LF input normalizes cleanly back to LF
    CHECK(EditorDialogs::toDomainLf(L"a\r\nb\rc\nd") == L"a\nb\nc\nd");

    ReviewSessionConfig cfg;
    cfg.sessionId = L"rev_multiline";
    CaptureDocument doc;
    doc.loadFrames({makeFrame(64, 64, 10, 20, 30)}, 30);
    const std::string json = serializeReviewResultJson(
        cfg, ReviewVerdict::NeedsFix, domain, doc, {}, L"out.png", {L"out.png"});
    CHECK(json.find("1) Top shadow too sharp\\n2) Eye thinner than adjacent\\n3) Gaze off-axis") != std::string::npos);
}

void testDocumentSwapUndoAndPausedReviewPreservation() {
    EditorDocumentHistory history;
    CHECK(!history.canUndoSwap());
    CHECK(!history.canRedoSwap());
    CHECK(!history.hasSuspendedReview());

    // 1. User is in a Review session, then takes a quick PrintScreen snip
    auto reviewSnap = makeReviewSnapshot(L"rev_001", L"Line A\nLine B");
    auto evicted = history.pushPrevious(std::move(reviewSnap));
    CHECK(evicted.empty());
    CHECK(history.canUndoSwap());
    CHECK(history.hasSuspendedReview());
    CHECK(history.suspendedReview()->session.sessionId == L"rev_001");
    CHECK(history.suspendedReview()->summaryComment == L"Line A\nLine B");

    // 2. Pressing Ctrl+Z (undoSwap) restores the exact Review session + annotations + multiline note!
    auto snip1 = makeSnipSnapshot(150, L"C:\\Captures\\snip1.fsnip");
    auto restored = history.undoSwap(std::move(snip1));
    CHECK(restored.has_value());
    CHECK(restored->hasReview());
    CHECK(restored->review->session.sessionId == L"rev_001");
    CHECK(restored->review->summaryComment == L"Line A\nLine B");
    CHECK(restored->doc.activeFrame().annotations().size() == 1);
    CHECK(history.canRedoSwap());
    CHECK(!history.hasSuspendedReview());

    // 3. Pressing Ctrl+Y (redoSwap) switches back to snip1 and pauses Review again
    auto backToSnip = history.redoSwap(std::move(*restored));
    CHECK(backToSnip.has_value() && !backToSnip->hasReview());
    CHECK(backToSnip->doc.activeFrame().image().width == 150);
    CHECK(history.hasSuspendedReview());

    // 4. Taking 10 more consecutive snips (> kMaxDepth = 8) MUST NEVER evict the paused Review!
    auto current = std::move(*backToSnip);
    for (int i = 0; i < 10; ++i) {
        auto ev = history.pushPrevious(std::move(current));
        for (const auto& e : ev) {
            CHECK(!e.hasReview());
        }
        current = makeSnipSnapshot(200 + i, L"C:\\Captures\\next.fsnip");
    }
    CHECK(history.hasSuspendedReview());
    CHECK(history.suspendedReview()->session.sessionId == L"rev_001");

    // 5. Clicking Resume Review (or pressing Esc) jumps straight back to the paused Review!
    auto resumed = history.resumeSuspendedReview(std::move(current));
    CHECK(resumed.has_value() && resumed->hasReview());
    CHECK(resumed->review->session.sessionId == L"rev_001");
    CHECK(resumed->review->tileFlags.size() == 1);
    CHECK(!history.hasSuspendedReview());

    // 6. If Review is sitting in redoStack_ when a new snip arrives, pushPrevious rescues it!
    auto pausedAgain = history.undoSwap(std::move(*resumed));
    CHECK(pausedAgain.has_value() && !pausedAgain->hasReview());
    CHECK(history.hasSuspendedReview()); // Currently in redoStack_
    auto ev2 = history.pushPrevious(std::move(*pausedAgain));
    for (const auto& e : ev2) CHECK(!e.hasReview());
    CHECK(history.hasSuspendedReview()); // Rescued into undoStack_!

    // 7. clearBackedFileIfMatches scrubs matching backed file paths across history
    history.clearBackedFileIfMatches(L"c:\\captures\\next.fsnip");
    auto drained = history.drainAll();
    bool sawReview = false;
    for (const auto& d : drained) {
        if (d.hasReview()) sawReview = true;
        CHECK(d.backedFilePath != L"C:\\Captures\\next.fsnip");
    }
    CHECK(sawReview);
    CHECK(!history.canUndoSwap() && !history.canRedoSwap() && !history.hasSuspendedReview());
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("Multiline Review Note newlines & JSON escaping", testMultilineNoteNewlinesAndJsonEscaping);
        fastsnip_test::registerTest("EditorDocumentHistory Ctrl+Z swap undo & paused Review safety", testDocumentSwapUndoAndPausedReviewPreservation);
    }
} gReg;

} // namespace
