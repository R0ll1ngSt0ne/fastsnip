#include "app/GlobalHotkeyHook.h"
#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "ui/CanvasToolController.h"
#include "ui/EditorTheme.h"
#include "ui/EditorWheelRouter.h"
#include "ui/FilmstripBar.h"
#include "ui/ReviewOverlayController.h"

#include <wrl/client.h>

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

FrameBuffer makeDummyFrame(int w, int h) {
    FrameBuffer fb;
    fb.allocate(w, h);
    fb.clear(30, 30, 30, 255);
    return fb;
}

void testWheelRoutingStrictCtrlOnlyAndAlwaysZoom() {
    // 1. Plain wheel over canvas ALWAYS zooms
    EditorWheelInput in;
    in.hasDocument = true;
    in.toolHasControlSize = true;
    CHECK(resolveEditorWheelAction(in) == EditorWheelAction::ZoomCanvas);

    // 2. Stale wParam Ctrl WITHOUT live hardware Ctrl MUST still zoom (never hijack!)
    in.wParamCtrlDown = true;
    in.asyncCtrlDown = false;
    CHECK(resolveEditorWheelAction(in) == EditorWheelAction::ZoomCanvas);

    // 3. Hardware Ctrl WITHOUT event MK_CONTROL MUST still zoom (consistent event boundary)
    in.wParamCtrlDown = false;
    in.asyncCtrlDown = true;
    CHECK(resolveEditorWheelAction(in) == EditorWheelAction::ZoomCanvas);

    // 4. ONLY when BOTH MK_CONTROL and live hardware Ctrl are held AND tool has size -> ResizeControl
    in.wParamCtrlDown = true;
    in.asyncCtrlDown = true;
    CHECK(resolveEditorWheelAction(in) == EditorWheelAction::ResizeControl);

    // 5. Ctrl held on a tool WITHOUT control size (e.g. Crop / Tear / unselected Select) -> None (never mutates hidden size)
    in.toolHasControlSize = false;
    CHECK(resolveEditorWheelAction(in) == EditorWheelAction::None);

    // 6. Plain wheel over Recents or Filmstrip scrolls that panel; Ctrl+Wheel with resizable tool still resizes
    in.toolHasControlSize = true;
    in.wParamCtrlDown = false;
    in.asyncCtrlDown = false;
    in.inRecentsPanel = true;
    CHECK(resolveEditorWheelAction(in) == EditorWheelAction::ScrollRecents);
    in.inRecentsPanel = false;
    in.inFilmstripBar = true;
    CHECK(resolveEditorWheelAction(in) == EditorWheelAction::ScrollFilmstrip);

    // 7. Verify CanvasToolController::hasAdjustableControlSize matches each tool & selection accurately
    CaptureDocument doc;
    doc.loadFrames({makeDummyFrame(120, 90)}, 30);
    CanvasToolController tools;
    ToolEventOutcome out;

    for (ToolKind t : {ToolKind::Pen, ToolKind::Highlighter, ToolKind::Arrow, ToolKind::Line,
                       ToolKind::Rect, ToolKind::Ellipse, ToolKind::Text, ToolKind::StepBadge,
                       ToolKind::Pixelate, ToolKind::EraseAnnotation, ToolKind::ErasePixel,
                       ToolKind::EraseWholeObject}) {
        tools.setActiveTool(doc, t, out);
        CHECK(tools.hasAdjustableControlSize(doc));
    }
    for (ToolKind t : {ToolKind::Crop, ToolKind::Tear, ToolKind::Select}) {
        tools.setActiveTool(doc, t, out);
        CHECK(!tools.hasAdjustableControlSize(doc));
    }

    // Selecting an Arrow annotation in Select mode enables control sizing for it
    Annotation arr;
    arr.kind = AnnotationKind::Arrow;
    arr.start = {20.0f, 20.0f};
    arr.end = {80.0f, 20.0f};
    doc.activeFrame().addAnnotation(std::move(arr));
    tools.setActiveTool(doc, ToolKind::Select, out);
    tools.onPointerDown(doc, {50.0f, 20.0f}, 1.0f);
    tools.onPointerUp(doc, 1);
    CHECK(tools.hasAdjustableControlSize(doc));
}

void testReviewApproveMarkupDetectionAndSummaryFormatting() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    ReviewOverlayController review(d2d);

    CaptureDocument doc;
    doc.loadFrames({makeDummyFrame(200, 200)}, 30);

    ReviewSessionConfig cfg;
    cfg.sessionId = L"test-approve-guard";
    cfg.title = L"Sprite Audit";
    ReviewGridSpec grid;
    grid.cols = 2;
    grid.rows = 2;
    grid.tileW = 100;
    grid.tileH = 100;
    cfg.grid = grid;

    // Untouched AI pre-flag must NOT trigger markup warning if user approves clean
    TileFlag aiPre;
    aiPre.tileIndex = 0;
    aiPre.tileLabel = L"Tile 1";
    aiPre.status = TileFlagStatus::AiFlag;
    aiPre.note = L"AI suspected minor artifact";
    cfg.preFlags.push_back(aiPre);

    review.startSession(cfg);
    CHECK(!review.summarizeFeedback(doc).any());
    CHECK(!review.hasAnyFeedback(doc));

    // Whitespace-only summary note must NOT falsely trigger
    review.setSummaryComment(L"   \n\t  ");
    CHECK(!review.summarizeFeedback(doc).any());

    // 1 drawn annotation triggers safeguard with singular wording
    Annotation a1;
    a1.kind = AnnotationKind::Arrow;
    a1.start = {10.0f, 10.0f};
    a1.end = {60.0f, 60.0f};
    doc.activeFrame().addAnnotation(std::move(a1));
    {
        const ReviewFeedbackSummary s = review.summarizeFeedback(doc);
        CHECK(s.any());
        CHECK(s.annotationCount == 1);
        CHECK(s.flaggedTileCount == 0);
        CHECK(!s.hasSummaryNote);
        CHECK(ReviewOverlayController::formatFeedbackSummary(s) == L"1 annotation");
    }

    // Add second annotation, two user-flagged tiles (Fix + Minor), and a real summary note
    Annotation a2;
    a2.kind = AnnotationKind::Rect;
    a2.start = {110.0f, 20.0f};
    a2.end = {170.0f, 80.0f};
    doc.activeFrame().addAnnotation(std::move(a2));
    review.cycleTileFlag(0); // AiFlag -> Fix
    review.cycleTileFlag(1); // None -> Fix
    review.cycleTileFlag(1); // Fix -> Minor
    review.setSummaryComment(L"Left eye alignment needs polish");
    {
        const ReviewFeedbackSummary s = review.summarizeFeedback(doc);
        CHECK(s.any());
        CHECK(s.annotationCount == 2);
        CHECK(s.flaggedTileCount == 2);
        CHECK(s.hasSummaryNote);
        CHECK(ReviewOverlayController::formatFeedbackSummary(s) ==
              L"2 annotations, 2 flagged tiles, and a summary note");
    }
}

void testGlobalEscCancelsOverlayAndSwallowsKeyUpCleanly() {
    bool escSwallowed = false;

    // 1. Idle (neither burst nor overlay active): Esc and Enter pass straight through untouched
    {
        auto dEsc = GlobalHotkeyHook::evaluateSessionOrOverlayKey(VK_ESCAPE, true, false, false, false, escSwallowed);
        CHECK(!dEsc.swallow);
        CHECK(!dEsc.action.has_value());
        CHECK(!escSwallowed);

        auto dRet = GlobalHotkeyHook::evaluateSessionOrOverlayKey(VK_RETURN, true, false, false, false, escSwallowed);
        CHECK(!dRet.swallow);
        CHECK(!dRet.action.has_value());
    }

    // 2. Active Region Selection overlay: Esc cancels immediately & swallows both key-down and matching key-up
    {
        auto dDown = GlobalHotkeyHook::evaluateSessionOrOverlayKey(VK_ESCAPE, true, false, false, true, escSwallowed);
        CHECK(dDown.swallow);
        CHECK(dDown.action.has_value() && *dDown.action == HotkeyAction::CancelActiveCapture);
        CHECK(escSwallowed);

        // Matching key-up is swallowed even after overlayActive flips false so underlying app never gets orphan key-up
        auto dUp = GlobalHotkeyHook::evaluateSessionOrOverlayKey(VK_ESCAPE, false, true, false, false, escSwallowed);
        CHECK(dUp.swallow);
        CHECK(!dUp.action.has_value());
        CHECK(!escSwallowed);

        // Next Esc passes through normally
        auto dNext = GlobalHotkeyHook::evaluateSessionOrOverlayKey(VK_ESCAPE, true, false, false, false, escSwallowed);
        CHECK(!dNext.swallow);
        CHECK(!dNext.action.has_value());
    }

    // 3. During overlay fine-tune, Enter is NOT swallowed globally (OverlayWindow handles Enter directly)
    {
        auto dRet = GlobalHotkeyHook::evaluateSessionOrOverlayKey(VK_RETURN, true, false, false, true, escSwallowed);
        CHECK(!dRet.swallow);
        CHECK(!dRet.action.has_value());
    }

    // 4. During active burst/multi-tap recording, both Enter (finish) and Esc (cancel) are intercepted globally
    {
        auto dRet = GlobalHotkeyHook::evaluateSessionOrOverlayKey(VK_RETURN, true, false, true, false, escSwallowed);
        CHECK(dRet.swallow);
        CHECK(dRet.action.has_value() && *dRet.action == HotkeyAction::FinishActiveCapture);

        auto dEsc = GlobalHotkeyHook::evaluateSessionOrOverlayKey(VK_ESCAPE, true, false, true, false, escSwallowed);
        CHECK(dEsc.swallow);
        CHECK(dEsc.action.has_value() && *dEsc.action == HotkeyAction::CancelActiveCapture);
    }
}

void testPerSheetNotesTagsSafeguardClosingAndPauseResume() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    ReviewOverlayController review(d2d);

    CaptureDocument doc;
    doc.loadFrames({makeDummyFrame(200, 200), makeDummyFrame(240, 180), makeDummyFrame(160, 160)}, 12);

    ReviewSessionConfig cfg;
    cfg.sessionId = L"test-per-sheet-ctrl";
    cfg.title = L"Multi-Sheet Sprite Audit";
    cfg.mode = L"sheets";
    cfg.images = {L"a.png", L"b.png", L"c.png"};
    cfg.frameLabels = {L"Sheet A", L"Sheet B", L"Sheet C"};
    ReviewGridSpec grid;
    grid.cols = 2;
    grid.rows = 1;
    grid.tileW = 100;
    grid.tileH = 100;
    grid.labels = {L"T0", L"T1"};
    cfg.grid = grid;

    review.startSession(cfg, doc.frameCount());
    CHECK(review.isPerSheetMode());
    CHECK(review.totalSheetCount() == 3);
    CHECK(review.remainingSheetCount() == 3);
    CHECK(review.openSheetIndices().size() == 3);
    CHECK(review.openSheetIndices()[0] == 0 && review.openSheetIndices()[1] == 1 && review.openSheetIndices()[2] == 2);
    CHECK(review.hasGridForFrame(0));
    CHECK(!review.hasGridForFrame(1));
    CHECK(!review.hasGridForFrame(2));

    // Per-sheet notes & preset tag isolation
    review.setSheetNoteAt(2, L"Check boots");
    CHECK(review.sheetNoteAt(0).empty());
    CHECK(review.sheetNoteAt(1).empty());
    CHECK(review.sheetNoteAt(2) == L"Check boots");

    const std::wstring tagTarget = review.applyPresetTag(L"Edge/Halo", 2);
    CHECK(tagTarget.find(L"Sheet C") != std::wstring::npos);
    CHECK(review.sheetNoteAt(2) == L"Check boots, Edge/Halo");
    CHECK(review.sheetNoteAt(0).empty());
    CHECK(review.sheetNoteAt(1).empty());

    // Push single-frame edits on all 3 sheets + a full-document undo entry to test CaptureDocument::removeFrameForReview
    doc.pushUndoAllFrames();
    doc.setActiveIndex(0);
    doc.pushUndoSingleFrame(0);
    Annotation a0;
    a0.id = 101;
    a0.kind = AnnotationKind::Rect;
    a0.start = {10.0f, 10.0f};
    a0.end = {50.0f, 50.0f};
    doc.frameAt(0).addAnnotation(a0);

    doc.setActiveIndex(1);
    doc.pushUndoSingleFrame(1);
    Annotation a1;
    a1.id = 202;
    a1.kind = AnnotationKind::Line;
    a1.start = {15.0f, 15.0f};
    a1.end = {65.0f, 65.0f};
    doc.frameAt(1).addAnnotation(a1);
    // Undo a1 so Sheet B is currently clean, then push a clean state & redo later; wait: keep a1 removed so Sheet B is clean for safeguard check!
    CHECK(doc.undo());
    CHECK(doc.frameAt(1).annotations().empty());

    doc.setActiveIndex(2);
    doc.pushUndoSingleFrame(2);
    Annotation a2;
    a2.id = 303;
    a2.kind = AnnotationKind::Arrow;
    a2.start = {20.0f, 20.0f};
    a2.end = {80.0f, 80.0f};
    doc.frameAt(2).addAnnotation(a2);

    // Flag tile 0 on sheet 0 (grid sheet)
    review.cycleTileFlag(0); // None -> Fix

    // Per-sheet markup safeguard isolation:
    // Sheet 1 (Sheet B) is completely clean -> MUST NOT trigger safeguard despite markup on sheets 0 and 2!
    CHECK(!review.hasSheetFeedback(doc, 1));
    CHECK(!review.summarizeSheetFeedback(doc, 1).any());

    // Sheet 0 has 1 annotation + 1 flagged tile, no sheet note
    const auto fb0 = review.summarizeSheetFeedback(doc, 0);
    CHECK(fb0.annotationCount == 1 && fb0.flaggedTileCount == 1 && !fb0.hasSummaryNote);

    // Sheet 2 has 1 annotation + sheet note, 0 flagged tiles (grid belongs to sheet 0 only!)
    const auto fb2 = review.summarizeSheetFeedback(doc, 2);
    CHECK(fb2.annotationCount == 1 && fb2.flaggedTileCount == 0 && fb2.hasSummaryNote);
    CHECK(ReviewOverlayController::formatFeedbackSummary(fb2, true) == L"1 annotation and a sheet note");

    // Re-add an undoable annotation on Sheet B (frame 1) so we can verify Ctrl+Z survival across closing sheets 2 and 0
    doc.setActiveIndex(1);
    doc.pushUndoSingleFrame(1);
    doc.frameAt(1).addAnnotation(a1);
    CHECK(doc.frameAt(1).annotations().size() == 1);

    // 1. Out-of-order close sheet 2 ("Sheet C") as NeedsFix
    const bool doneAfter2 = review.completeActiveSheet(
        2, ReviewVerdict::NeedsFix, L"ann_f2.png", doc.frameAt(2).annotations(), {});
    CHECK(!doneAfter2);
    CHECK(doc.removeFrameForReview(2));
    CHECK(doc.frameCount() == 2);
    CHECK(review.remainingSheetCount() == 2);
    CHECK(review.openSheetIndices().size() == 2);
    CHECK(review.openSheetIndices()[0] == 0 && review.openSheetIndices()[1] == 1);

    // 2. Close sheet 0 ("Sheet A") as Approve
    const bool doneAfter0 = review.completeActiveSheet(
        0, ReviewVerdict::Approve, L"ann_f0.png", doc.frameAt(0).annotations(), review.tileFlags());
    CHECK(!doneAfter0);
    CHECK(doc.removeFrameForReview(0));
    CHECK(doc.frameCount() == 1);
    CHECK(doc.activeIndex() == 0);
    CHECK(review.remainingSheetCount() == 1);
    CHECK(review.sheetOrigIndexAt(0) == 1);
    CHECK(review.sheetLabelAt(0) == L"Sheet B");
    CHECK(!review.hasGridForFrame(0)); // grid sheet (orig 0) is closed!

    // Ctrl+Z on remaining Sheet B (now live index 0) MUST undo a1 without resurrecting closed sheets!
    CHECK(doc.frameAt(0).annotations().size() == 1);
    CHECK(doc.undo());
    CHECK(doc.frameCount() == 1);
    CHECK(doc.frameAt(0).annotations().empty());
    // Full-doc undo entry and closed-sheet entries were pruned, so no further undo can resurrect closed sheets!
    CHECK(!doc.undo());
    CHECK(doc.frameCount() == 1);
    CHECK(doc.redo());
    CHECK(doc.frameAt(0).annotations().size() == 1);

    // 3. Pause / Resume snapshot preservation
    const auto snap = review.captureSnapshot();
    CHECK(snap.has_value());
    review.clearSession();
    CHECK(!review.isActive());
    review.restoreSnapshot(*snap);
    CHECK(review.isActive());
    CHECK(review.isPerSheetMode());
    CHECK(review.totalSheetCount() == 3);
    CHECK(review.remainingSheetCount() == 1);
    CHECK(review.sheetOrigIndexAt(0) == 1);
    CHECK(review.sheetLabelAt(0) == L"Sheet B");

    // 4. Close final remaining sheet ("Sheet B") as Approve
    const bool allDone = review.completeActiveSheet(
        0, ReviewVerdict::Approve, L"ann_f1.png", doc.frameAt(0).annotations(), {});
    CHECK(allDone);
    CHECK(review.remainingSheetCount() == 0);
    CHECK(review.computeCompletedOverallVerdict() == ReviewVerdict::NeedsFix);

    auto completed = review.takeCompletedSheets();
    CHECK(completed.size() == 3);
    const std::string json = serializeMultiSheetReviewResultJson(
        cfg, ReviewVerdict::NeedsFix, std::move(completed), L"ann_f2.png");
    CHECK(json.find("\"verdict\": \"needs_fix\"") != std::string::npos);
    CHECK(json.find("[Sheet C] Check boots, Edge/Halo") != std::string::npos);
    CHECK(json.find("\"frameIndex\": 0, \"frameLabel\": \"Sheet A\", \"verdict\": \"approve\"") != std::string::npos);
    CHECK(json.find("\"frameIndex\": 1, \"frameLabel\": \"Sheet B\", \"verdict\": \"approve\"") != std::string::npos);
    CHECK(json.find("\"frameIndex\": 2, \"frameLabel\": \"Sheet C\", \"verdict\": \"needs_fix\"") != std::string::npos);
}

void testPerSheetBannerAndFilmstripRenderLightAndDark() {
    D2DContext d2d;
    CHECK(d2d.initialize());

    ReviewOverlayController review(d2d);
    FilmstripBar filmstrip(d2d);

    CaptureDocument doc;
    doc.loadFrames({makeDummyFrame(200, 140), makeDummyFrame(200, 140), makeDummyFrame(200, 140)}, 12);
    Annotation a;
    a.kind = AnnotationKind::Rect;
    a.start = {20.0f, 20.0f};
    a.end = {80.0f, 80.0f};
    doc.frameAt(1).addAnnotation(a);

    ReviewSessionConfig cfg;
    cfg.sessionId = L"render-ut";
    cfg.mode = L"sheets";
    cfg.images = {L"s0.png", L"s1.png", L"s2.png"};
    cfg.frameLabels = {L"Idle", L"Walk", L"Talk"};
    cfg.presetTags = {L"Artifact", L"Edge/Halo", L"Alignment"};
    review.startSession(cfg, doc.frameCount());
    review.setSheetNoteAt(0, L"Soften shoulder seam");
    review.setSheetNoteAt(1, L"Check boots");

    Microsoft::WRL::ComPtr<IWICBitmap> wicBmp;
    CHECK(SUCCEEDED(d2d.wicFactory()->CreateBitmap(1100, 160, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wicBmp)));
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt;
    CHECK(SUCCEEDED(d2d.d2dFactory()->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &rt)));

    const ThemeMode prevTheme = EditorPalette::activeThemeMode();
    for (ThemeMode mode : {ThemeMode::Dark, ThemeMode::Light}) {
        EditorPalette::setActiveThemeMode(mode);
        const D2D1_RECT_F bannerR = D2D1::RectF(0.0f, 0.0f, 1100.0f, ReviewOverlayController::kBannerH);
        const D2D1_RECT_F filmR = D2D1::RectF(0.0f, 60.0f, 1100.0f, 60.0f + FilmstripBar::kHeight);
        review.layoutBanner(bannerR, doc.frameCount(), 0, nullptr);
        // Verify Cancel, Submit Sheet, Approve Sheet, and Sheet Note * are hit-testable
        const auto cancelHit = review.onBannerMouseDown(1100.0f - 25.0f, 19.0f);
        CHECK(cancelHit.has_value() && cancelHit->kind == ReviewBannerActionKind::Cancel);
        const auto submitHit = review.onBannerMouseDown(1100.0f - 10.0f - 66.0f - 6.0f - 50.0f, 19.0f);
        CHECK(submitHit.has_value() && submitHit->kind == ReviewBannerActionKind::SendFeedback);

        const std::vector<int> displayIndices = {0, 11, 2}; // exercises 2-digit #12 pill width
        const std::vector<bool> noteFlags = {true, true, false};
        rt->BeginDraw();
        rt->Clear(EditorPalette::current().windowBg);
        review.renderBanner(rt.Get(), bannerR, doc.frameCount(), 0, nullptr);
        filmstrip.render(rt.Get(), doc, filmR, false, false, &displayIndices, &noteFlags);
        CHECK(SUCCEEDED(rt->EndDraw()));
    }
    EditorPalette::setActiveThemeMode(prevTheme);
}

struct WheelAndReviewSafeguardRegistrar {
    WheelAndReviewSafeguardRegistrar() {
        fastsnip_test::registerTest("WheelRouter: plain wheel always zooms, strict live Ctrl-only control sizing", testWheelRoutingStrictCtrlOnlyAndAlwaysZoom);
        fastsnip_test::registerTest("ReviewSafeguard: detects annotations, tile flags & notes before Approve", testReviewApproveMarkupDetectionAndSummaryFormatting);
        fastsnip_test::registerTest("GlobalHotkeyHook: Esc reliably cancels overlay & swallows orphan key-up", testGlobalEscCancelsOverlayAndSwallowsKeyUpCleanly);
        fastsnip_test::registerTest("ReviewOverlayController: per-sheet notes, safeguard isolation, progressive closing & pause/resume", testPerSheetNotesTagsSafeguardClosingAndPauseResume);
        fastsnip_test::registerTest("ReviewOverlayController & FilmstripBar: per-sheet banner & badges render cleanly in Light and Dark", testPerSheetBannerAndFilmstripRenderLightAndDark);
    }
} g_wheelAndReviewSafeguardRegistrar;

} // namespace
