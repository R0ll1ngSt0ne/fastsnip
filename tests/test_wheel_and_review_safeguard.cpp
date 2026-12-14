#include "app/GlobalHotkeyHook.h"
#include "model/CaptureDocument.h"
#include "render/D2DContext.h"
#include "ui/CanvasToolController.h"
#include "ui/EditorWheelRouter.h"
#include "ui/ReviewOverlayController.h"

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

struct WheelAndReviewSafeguardRegistrar {
    WheelAndReviewSafeguardRegistrar() {
        fastsnip_test::registerTest("WheelRouter: plain wheel always zooms, strict live Ctrl-only control sizing", testWheelRoutingStrictCtrlOnlyAndAlwaysZoom);
        fastsnip_test::registerTest("ReviewSafeguard: detects annotations, tile flags & notes before Approve", testReviewApproveMarkupDetectionAndSummaryFormatting);
        fastsnip_test::registerTest("GlobalHotkeyHook: Esc reliably cancels overlay & swallows orphan key-up", testGlobalEscCancelsOverlayAndSwallowsKeyUpCleanly);
    }
} g_wheelAndReviewSafeguardRegistrar;

} // namespace
