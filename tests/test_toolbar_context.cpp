#include "render/D2DContext.h"
#include "ui/EditorToolbar.h"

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

void testContextualSubToolbarControlsPerTool() {
    D2DContext d2d;
    CHECK(d2d.initialize());
    EditorToolbar tb(d2d);

    auto lay = [&](ToolKind tool, std::optional<AnnotationKind> sel = std::nullopt) {
        ToolbarState st;
        st.activeTool = tool;
        st.selectedAnnotationKind = sel;
        tb.layout(1200.0f, st);
    };

    // 1. Eraser modes MUST NOT show color swatches; MUST show size slider + mode selector
    for (ToolKind et : {ToolKind::EraseAnnotation, ToolKind::ErasePixel, ToolKind::EraseWholeObject}) {
        lay(et);
        CHECK(!tb.hasColorSwatches());
        CHECK(tb.hasSizeSlider());
        CHECK(!tb.hasPixelateSlider());
        CHECK(tb.hasButtonAction(ToolbarActionKind::CycleEraseMode));
        CHECK(!tb.hasButtonAction(ToolbarActionKind::ToggleFilled));
        CHECK(!tb.hasButtonAction(ToolbarActionKind::ToggleTextBold));
    }

    // 2. Pixelate MUST NOT show color swatches; MUST show Pixelate Block Size slider
    lay(ToolKind::Pixelate);
    CHECK(!tb.hasColorSwatches());
    CHECK(tb.hasSizeSlider());
    CHECK(tb.hasPixelateSlider());
    CHECK(!tb.hasButtonAction(ToolbarActionKind::ToggleFilled));

    // 3. Text MUST show colors + text formatting controls, and MUST NOT show stroke width slider
    lay(ToolKind::Text);
    CHECK(tb.hasColorSwatches());
    CHECK(!tb.hasSizeSlider());
    CHECK(tb.hasButtonAction(ToolbarActionKind::TextSizeDown));
    CHECK(tb.hasButtonAction(ToolbarActionKind::TextSizeUp));
    CHECK(tb.hasButtonAction(ToolbarActionKind::ToggleTextBold));
    CHECK(tb.hasButtonAction(ToolbarActionKind::ToggleTextBackdrop));

    // 4. Rect & Ellipse MUST show colors + stroke slider + Filled toggle
    for (ToolKind st : {ToolKind::Rect, ToolKind::Ellipse}) {
        lay(st);
        CHECK(tb.hasColorSwatches());
        CHECK(tb.hasSizeSlider());
        CHECK(!tb.hasPixelateSlider());
        CHECK(tb.hasButtonAction(ToolbarActionKind::ToggleFilled));
    }

    // 5. Pen / Highlighter / Arrow / Line / StepBadge MUST show colors + stroke slider, no Filled/Text/Eraser
    for (ToolKind dt : {ToolKind::Pen, ToolKind::Highlighter, ToolKind::Arrow, ToolKind::Line, ToolKind::StepBadge}) {
        lay(dt);
        CHECK(tb.hasColorSwatches());
        CHECK(tb.hasSizeSlider());
        CHECK(!tb.hasPixelateSlider());
        CHECK(!tb.hasButtonAction(ToolbarActionKind::ToggleFilled));
        CHECK(!tb.hasButtonAction(ToolbarActionKind::ToggleTextBold));
        CHECK(!tb.hasButtonAction(ToolbarActionKind::CycleEraseMode));
        // Each color swatch tooltip must show its exact color name and Custom Color Picker must use eyedropper icon
        for (size_t i = 0; i < EditorPalette::kSwatchNames.size(); ++i) {
            CHECK(tb.tooltipForSwatchIndex(i) == EditorPalette::kSwatchNames[i]);
        }
        CHECK(tb.customColorButtonHasIcon());
    }

    // 6. Crop & Tear MUST NOT show colors or size slider
    lay(ToolKind::Crop);
    CHECK(!tb.hasColorSwatches());
    CHECK(!tb.hasSizeSlider());
    CHECK(tb.hasButtonAction(ToolbarActionKind::CropApply));

    lay(ToolKind::Tear);
    CHECK(!tb.hasColorSwatches());
    CHECK(!tb.hasSizeSlider());
    CHECK(tb.hasButtonAction(ToolbarActionKind::TearToggleAll));

    // 7. Select mode adapts dynamically to selected annotation kind
    lay(ToolKind::Select, std::nullopt);
    CHECK(!tb.hasColorSwatches());
    CHECK(!tb.hasSizeSlider());

    lay(ToolKind::Select, AnnotationKind::Pixelate);
    CHECK(!tb.hasColorSwatches());
    CHECK(tb.hasPixelateSlider());

    lay(ToolKind::Select, AnnotationKind::Text);
    CHECK(tb.hasColorSwatches());
    CHECK(!tb.hasSizeSlider());
    CHECK(tb.hasButtonAction(ToolbarActionKind::ToggleTextBold));

    lay(ToolKind::Select, AnnotationKind::Rect);
    CHECK(tb.hasColorSwatches());
    CHECK(tb.hasSizeSlider());
    CHECK(tb.hasButtonAction(ToolbarActionKind::ToggleFilled));

    lay(ToolKind::Select, AnnotationKind::Arrow);
    CHECK(tb.hasColorSwatches());
    CHECK(tb.hasSizeSlider());
    CHECK(!tb.hasButtonAction(ToolbarActionKind::ToggleFilled));

    // 8. Select mode with active image region selection shows Copy/Crop/Clear and NO colors/sliders
    {
        ToolbarState st;
        st.activeTool = ToolKind::Select;
        st.hasRegionSelection = true;
        st.regionSelection = {10, 20, 120, 80};
        tb.layout(1200.0f, st);
        CHECK(!tb.hasColorSwatches());
        CHECK(!tb.hasSizeSlider());
        CHECK(tb.hasButtonAction(ToolbarActionKind::Copy));
        CHECK(tb.hasButtonAction(ToolbarActionKind::CropToSelection));
        CHECK(tb.hasButtonAction(ToolbarActionKind::ClearSelection));
    }
}

struct Registrar {
    Registrar() {
        fastsnip_test::registerTest("Contextual EditorToolbar controls per tool & selection", testContextualSubToolbarControlsPerTool);
    }
} gReg;

} // namespace
