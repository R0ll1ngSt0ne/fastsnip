#include "ui/FreeTransformController.h"

#include "render/CanvasRenderer.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace fastsnip {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;
constexpr float kMinDim = 4.0f;
constexpr float kMaxDim = 16384.0f;
constexpr float kRotateStemScreenPx = 30.0f;
constexpr float kHandleHitRadiusPx = 10.0f;
constexpr float kOuterCornerRotateMinPx = 9.0f;
constexpr float kOuterCornerRotateMaxPx = 26.0f;

void unpremultiplyToStraight(FrameBuffer& buf) noexcept {
    if (!buf.isValid()) return;
    const size_t n = static_cast<size_t>(buf.width) * static_cast<size_t>(buf.height);
    uint8_t* p = buf.pixels.data();
    for (size_t i = 0; i < n; ++i) {
        const uint8_t a = p[3];
        if (a > 0 && a < 255) {
            p[0] = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(p[0]) * 255u + a / 2u) / a));
            p[1] = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(p[1]) * 255u + a / 2u) / a));
            p[2] = static_cast<uint8_t>(std::min<uint32_t>(255u, (static_cast<uint32_t>(p[2]) * 255u + a / 2u) / a));
        }
        p += 4;
    }
}

} // namespace

float FreeTransformController::normalizeAngleDeg(float deg) noexcept {
    float a = std::fmod(deg, 360.0f);
    if (a > 180.0f) a -= 360.0f;
    if (a <= -180.0f) a += 360.0f;
    if (std::abs(a) < 0.005f) a = 0.0f;
    return a;
}

std::wstring FreeTransformController::formatNumber(float value, int maxDecimals) {
    if (std::abs(value) < 0.005f) value = 0.0f;
    std::wostringstream oss;
    if (maxDecimals <= 0) {
        oss << static_cast<int>(std::round(value));
        return oss.str();
    }
    oss << std::fixed << std::setprecision(maxDecimals) << value;
    std::wstring s = oss.str();
    if (s.find(L'.') != std::wstring::npos) {
        while (!s.empty() && s.back() == L'0') s.pop_back();
        if (!s.empty() && s.back() == L'.') s.pop_back();
    }
    if (s == L"-0") s = L"0";
    return s;
}

FreeTransformMapping FreeTransformController::currentMapping() const noexcept {
    FreeTransformMapping m;
    m.origCenter = origCenter_;
    m.origWidth = std::max(1.0f, origWidth_);
    m.origHeight = std::max(1.0f, origHeight_);
    m.dstCenter = draft_.transformCenter;
    m.dstWidth = std::max(1.0f, draft_.transformWidth);
    m.dstHeight = std::max(1.0f, draft_.transformHeight);
    m.deltaAngleDeg = draft_.transformAngleDeg;
    return m;
}

void FreeTransformController::syncLiveCompanions() {
    liveCompanions_.clear();
    if (origCompanions_.empty()) return;
    const FreeTransformMapping m = currentMapping();
    liveCompanions_.reserve(origCompanions_.size());
    for (const auto& orig : origCompanions_) {
        liveCompanions_.push_back(applyFreeTransformToAnnotation(orig, m));
    }
}

bool FreeTransformController::beginFromRegion(const FrameDocument& doc, const PixelRect& region, bool cutSource, bool wholeImageMode) {
    if (!doc.image().isValid()) return false;
    FrameBuffer eff = CanvasRenderer::buildEffectiveImage(doc);
    if (!eff.isValid()) return false;

    const PixelRect c = region.clampedTo(eff.width, eff.height);
    if (c.width < 2 || c.height < 2) return false;

    FrameBuffer patch = eff.crop(c);
    unpremultiplyToStraight(patch);
    if (!patch.isValid()) return false;

    active_ = true;
    wholeImageMode_ = wholeImageMode;
    pickingRegion_ = false;
    editingExistingId_.reset();
    activeHandle_ = TransformHandle::None;
    editingField_ = TransformField::None;
    editBuffer_.clear();

    draft_ = Annotation{};
    draft_.kind = AnnotationKind::TransformedRegion;
    draft_.sourcePatch = std::move(patch);
    draft_.sourceCutoutRect = c;
    draft_.eraseSourceCutout = cutSource;
    draft_.transformWidth = static_cast<float>(c.width);
    draft_.transformHeight = static_cast<float>(c.height);
    draft_.transformCenter = {
        static_cast<float>(c.x) + draft_.transformWidth * 0.5f,
        static_cast<float>(c.y) + draft_.transformHeight * 0.5f,
    };
    draft_.transformAngleDeg = 0.0f;

    origCenter_ = draft_.transformCenter;
    origWidth_ = draft_.transformWidth;
    origHeight_ = draft_.transformHeight;

    origCompanions_.clear();
    liveCompanions_.clear();
    partialOverlapIds_.clear();
    const RegionOverlapReport report = analyzeRegionOverlap(doc, c, wholeImageMode);
    for (uint64_t cid : report.fullyContainedIds) {
        if (const Annotation* a = doc.findAnnotation(cid)) {
            origCompanions_.push_back(*a);
        }
    }
    partialOverlapIds_ = report.partialOverlapIds;
    syncLiveCompanions();
    return true;
}

bool FreeTransformController::beginFromWholeImage(const FrameDocument& doc, bool cutSource) {
    if (!doc.image().isValid()) return false;
    return beginFromRegion(doc, PixelRect{0, 0, doc.displayWidth(), doc.displayHeight()}, cutSource, true);
}

bool FreeTransformController::beginFromExistingAnnotation(const FrameDocument& doc, uint64_t annId) {
    const Annotation* existing = doc.findAnnotation(annId);
    if (!existing || existing->kind != AnnotationKind::TransformedRegion || !existing->sourcePatch.isValid()) {
        return false;
    }

    active_ = true;
    wholeImageMode_ = false;
    pickingRegion_ = false;
    editingExistingId_ = annId;
    activeHandle_ = TransformHandle::None;
    editingField_ = TransformField::None;
    editBuffer_.clear();
    origCompanions_.clear();
    liveCompanions_.clear();
    partialOverlapIds_.clear();

    draft_ = *existing;
    origCenter_ = !existing->sourceCutoutRect.isEmpty()
        ? Vec2{static_cast<float>(existing->sourceCutoutRect.x) + static_cast<float>(existing->sourceCutoutRect.width) * 0.5f,
               static_cast<float>(existing->sourceCutoutRect.y) + static_cast<float>(existing->sourceCutoutRect.height) * 0.5f}
        : existing->transformCenter;
    origWidth_ = static_cast<float>(std::max(1, existing->sourcePatch.width));
    origHeight_ = static_cast<float>(std::max(1, existing->sourcePatch.height));
    return true;
}

void FreeTransformController::beginRegionPick(Vec2 canvasPt) {
    pickingRegion_ = true;
    pickStart_ = canvasPt;
    pickEnd_ = canvasPt;
}

void FreeTransformController::updateRegionPick(Vec2 canvasPt, int canvasW, int canvasH) {
    if (!pickingRegion_) return;
    pickEnd_ = {
        std::clamp(canvasPt.x, 0.0f, static_cast<float>(std::max(1, canvasW))),
        std::clamp(canvasPt.y, 0.0f, static_cast<float>(std::max(1, canvasH))),
    };
}

PixelRect FreeTransformController::pendingPickRect() const noexcept {
    if (!pickingRegion_) return {};
    const RectF r = RectF{pickStart_.x, pickStart_.y, pickEnd_.x, pickEnd_.y}.normalized();
    return PixelRect{
        static_cast<int>(std::floor(r.left)),
        static_cast<int>(std::floor(r.top)),
        static_cast<int>(std::ceil(r.right)) - static_cast<int>(std::floor(r.left)),
        static_cast<int>(std::ceil(r.bottom)) - static_cast<int>(std::floor(r.top)),
    };
}

bool FreeTransformController::finishRegionPick(const FrameDocument& doc) {
    if (!pickingRegion_) return false;
    const PixelRect rect = pendingPickRect();
    pickingRegion_ = false;
    if (rect.width < 4 || rect.height < 4) return false;
    return beginFromRegion(doc, rect, draft_.eraseSourceCutout);
}

std::optional<uint64_t> FreeTransformController::commit(FrameDocument& doc) {
    if (!active_) return std::nullopt;
    if (editingField_ != TransformField::None) {
        applyFieldEdit();
    }
    syncLiveCompanions();

    // Update all included companion annotations in-place so vectors transform atomically with the image.
    for (const auto& updated : liveCompanions_) {
        if (Annotation* target = doc.findAnnotation(updated.id)) {
            const uint64_t keepId = target->id;
            *target = updated;
            target->id = keepId;
        }
    }

    uint64_t outId = 0;
    if (editingExistingId_.has_value()) {
        if (Annotation* target = doc.findAnnotation(*editingExistingId_)) {
            const uint64_t keepId = target->id;
            *target = draft_;
            target->id = keepId;
            outId = keepId;
            doc.bumpRevision();
        } else {
            outId = doc.insertAnnotationAt(0, draft_);
        }
    } else {
        // Place new transformed image patches below vector annotations so existing ink/shapes are never buried
        // (and users can still drag any layer up/down freely inside the Layers panel).
        size_t insertPos = 0;
        if (!wholeImageMode_) {
            const auto& anns = doc.annotations();
            while (insertPos < anns.size() && anns[insertPos].kind == AnnotationKind::TransformedRegion) {
                bool isCompanion = false;
                for (const auto& c : liveCompanions_) {
                    if (c.id == anns[insertPos].id) {
                        isCompanion = true;
                        break;
                    }
                }
                if (isCompanion) break;
                ++insertPos;
            }
        }
        outId = doc.insertAnnotationAt(insertPos, draft_);
    }

    active_ = false;
    wholeImageMode_ = false;
    pickingRegion_ = false;
    editingExistingId_.reset();
    origCompanions_.clear();
    liveCompanions_.clear();
    partialOverlapIds_.clear();
    activeHandle_ = TransformHandle::None;
    editingField_ = TransformField::None;
    editBuffer_.clear();
    return outId;
}

void FreeTransformController::cancel() {
    active_ = false;
    wholeImageMode_ = false;
    pickingRegion_ = false;
    editingExistingId_.reset();
    origCompanions_.clear();
    liveCompanions_.clear();
    partialOverlapIds_.clear();
    activeHandle_ = TransformHandle::None;
    hoveredHandle_ = TransformHandle::None;
    hoveredField_ = TransformField::None;
    hoveredAspectLink_ = false;
    editingField_ = TransformField::None;
    editBuffer_.clear();
}

void FreeTransformController::setCutSource(bool cut) noexcept {
    draft_.eraseSourceCutout = cut;
}

void FreeTransformController::setAngleDeg(float deg) noexcept {
    draft_.transformAngleDeg = normalizeAngleDeg(deg);
    syncLiveCompanions();
}

void FreeTransformController::nudgeAngleDeg(float deltaDeg) noexcept {
    setAngleDeg(draft_.transformAngleDeg + deltaDeg);
}

void FreeTransformController::setCenter(Vec2 c) noexcept {
    draft_.transformCenter = c;
    syncLiveCompanions();
}

void FreeTransformController::setSize(float w, float h, bool respectAspect) noexcept {
    const float clampedW = std::clamp(w, kMinDim, kMaxDim);
    const float clampedH = std::clamp(h, kMinDim, kMaxDim);
    if (respectAspect && origWidth_ > 1.0f && origHeight_ > 1.0f) {
        const float aspect = origWidth_ / origHeight_;
        if (std::abs(clampedW - draft_.transformWidth) >= std::abs(clampedH - draft_.transformHeight)) {
            draft_.transformWidth = clampedW;
            draft_.transformHeight = std::clamp(clampedW / aspect, kMinDim, kMaxDim);
        } else {
            draft_.transformHeight = clampedH;
            draft_.transformWidth = std::clamp(clampedH * aspect, kMinDim, kMaxDim);
        }
    } else {
        draft_.transformWidth = clampedW;
        draft_.transformHeight = clampedH;
    }
    syncLiveCompanions();
}

void FreeTransformController::resetTransformValues() noexcept {
    if (!active_) return;
    draft_.transformCenter = origCenter_;
    draft_.transformWidth = origWidth_;
    draft_.transformHeight = origHeight_;
    draft_.transformAngleDeg = 0.0f;
    cancelFieldEdit();
    syncLiveCompanions();
}

Vec2 FreeTransformController::localToCanvas(Vec2 local) const noexcept {
    const float rad = draft_.transformAngleDeg * kDegToRad;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    return {
        draft_.transformCenter.x + local.x * c - local.y * s,
        draft_.transformCenter.y + local.x * s + local.y * c,
    };
}

Vec2 FreeTransformController::canvasToLocal(Vec2 canvasPt) const noexcept {
    const Vec2 rel = canvasPt - draft_.transformCenter;
    const float rad = -draft_.transformAngleDeg * kDegToRad;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    return {
        rel.x * c - rel.y * s,
        rel.x * s + rel.y * c,
    };
}

std::array<Vec2, 4> FreeTransformController::cornersCanvas() const noexcept {
    const float hw = draft_.transformWidth * 0.5f;
    const float hh = draft_.transformHeight * 0.5f;
    return {
        localToCanvas({-hw, -hh}), // TL
        localToCanvas({+hw, -hh}), // TR
        localToCanvas({+hw, +hh}), // BR
        localToCanvas({-hw, +hh}), // BL
    };
}

std::array<Vec2, 8> FreeTransformController::scaleHandlesCanvas() const noexcept {
    const float hw = draft_.transformWidth * 0.5f;
    const float hh = draft_.transformHeight * 0.5f;
    return {
        localToCanvas({-hw, -hh}), // TL
        localToCanvas({0.0f, -hh}), // T
        localToCanvas({+hw, -hh}), // TR
        localToCanvas({+hw, 0.0f}), // R
        localToCanvas({+hw, +hh}), // BR
        localToCanvas({0.0f, +hh}), // B
        localToCanvas({-hw, +hh}), // BL
        localToCanvas({-hw, 0.0f}), // L
    };
}

Vec2 FreeTransformController::topCenterCanvas() const noexcept {
    return localToCanvas({0.0f, -draft_.transformHeight * 0.5f});
}

Vec2 FreeTransformController::rotateKnobCanvas(float zoom) const noexcept {
    const float stemCanvas = kRotateStemScreenPx / std::max(0.15f, zoom);
    return localToCanvas({0.0f, -draft_.transformHeight * 0.5f - stemCanvas});
}

std::array<TransformFieldBox, 5> FreeTransformController::computeFieldBoxes(const TransformViewport& vp) const {
    const float pad = 8.0f;
    const float boxH = 24.0f;
    const float angleW = 76.0f;
    const float coordW = 68.0f;
    const float gap = 5.0f;

    const float minX = vp.viewportRect.left + pad;
    const float maxX = std::max(minX + 180.0f, vp.viewportRect.right - pad);
    const float minY = vp.viewportRect.top + pad;
    const float maxY = std::max(minY + 60.0f, vp.viewportRect.bottom - pad);

    auto rectsOverlap = [](D2D1_RECT_F a, D2D1_RECT_F b, float margin = 4.0f) noexcept {
        return a.left < b.right + margin && a.right + margin > b.left &&
               a.top < b.bottom + margin && a.bottom + margin > b.top;
    };
    auto clampBox = [&](float x, float y, float w, float h) -> D2D1_RECT_F {
        const float cx = std::clamp(x, minX, std::max(minX, maxX - w));
        const float cy = std::clamp(y, minY, std::max(minY, maxY - h));
        return D2D1::RectF(cx, cy, cx + w, cy + h);
    };

    // 1. Rotation knob exclusion zone + Angle box placed cleanly beside it
    const Vec2 rotScr = vp.canvasToScreen(rotateKnobCanvas(vp.zoom));
    const D2D1_RECT_F rotZone = D2D1::RectF(rotScr.x - 14.0f, rotScr.y - 14.0f, rotScr.x + 14.0f, rotScr.y + 14.0f);
    D2D1_RECT_F angleRect = clampBox(rotScr.x + 18.0f, rotScr.y - boxH * 0.5f, angleW, boxH);
    if (rectsOverlap(angleRect, rotZone, 2.0f)) {
        angleRect = clampBox(rotScr.x - 18.0f - angleW, rotScr.y - boxH * 0.5f, angleW, boxH);
    }

    // 2. Compute screen-space AABB of the 4 corners for clean non-overlapping X/Y (near TL) & W/H (near BR) placement
    const auto corners = cornersCanvas();
    float scrMinX = 1e9f, scrMinY = 1e9f, scrMaxX = -1e9f, scrMaxY = -1e9f;
    for (const auto& c : corners) {
        const Vec2 sc = vp.canvasToScreen(c);
        scrMinX = std::min(scrMinX, sc.x);
        scrMinY = std::min(scrMinY, sc.y);
        scrMaxX = std::max(scrMaxX, sc.x);
        scrMaxY = std::max(scrMaxY, sc.y);
    }

    const float xyPairW = coordW * 2.0f + gap;
    D2D1_RECT_F xyPair = clampBox(std::min(scrMinX, rotZone.left - xyPairW - 8.0f), scrMinY - boxH - 12.0f, xyPairW, boxH);
    if (rectsOverlap(xyPair, rotZone) || rectsOverlap(xyPair, angleRect)) {
        xyPair = clampBox(scrMinX, std::min(rotZone.top, angleRect.top) - boxH - 8.0f, xyPairW, boxH);
    }
    const D2D1_RECT_F xRect = D2D1::RectF(xyPair.left, xyPair.top, xyPair.left + coordW, xyPair.bottom);
    const D2D1_RECT_F yRect = D2D1::RectF(xyPair.left + coordW + gap, xyPair.top, xyPair.right, xyPair.bottom);

    const float linkW = 24.0f;
    const float linkGap = 3.0f;
    const float whPairW = coordW * 2.0f + linkW + linkGap * 2.0f;
    D2D1_RECT_F whPair = clampBox(scrMaxX - whPairW, scrMaxY + 14.0f, whPairW, boxH);
    if (rectsOverlap(whPair, rotZone) || rectsOverlap(whPair, angleRect)) {
        whPair = clampBox(scrMaxX - whPairW, std::max(rotZone.bottom, angleRect.bottom) + 8.0f, whPairW, boxH);
    }
    const D2D1_RECT_F wRect = D2D1::RectF(whPair.left, whPair.top, whPair.left + coordW, whPair.bottom);
    const D2D1_RECT_F hRect = D2D1::RectF(whPair.right - coordW, whPair.top, whPair.right, whPair.bottom);

    auto valText = [&](TransformField f, int decimals) -> std::wstring {
        if (editingField_ == f) return editBuffer_;
        return formatNumber(currentFieldValue(f), decimals);
    };

    return {{
        {TransformField::Angle, angleRect, L"∠", L"°", valText(TransformField::Angle, 1)},
        {TransformField::PosX, xRect, L"X", L"", valText(TransformField::PosX, 0)},
        {TransformField::PosY, yRect, L"Y", L"", valText(TransformField::PosY, 0)},
        {TransformField::Width, wRect, L"W", L"", valText(TransformField::Width, 0)},
        {TransformField::Height, hRect, L"H", L"", valText(TransformField::Height, 0)},
    }};
}

D2D1_RECT_F FreeTransformController::computeAspectLinkRect(const TransformViewport& vp) const {
    const auto boxes = computeFieldBoxes(vp);
    const auto& wRect = boxes[3].rect;
    const auto& hRect = boxes[4].rect;
    return D2D1::RectF(wRect.right + 3.0f, wRect.top, hRect.left - 3.0f, wRect.bottom);
}

bool FreeTransformController::hitTestAspectLink(Vec2 screenPt, const TransformViewport& vp) const {
    if (!active_) return false;
    const D2D1_RECT_F r = computeAspectLinkRect(vp);
    return screenPt.x >= r.left && screenPt.x <= r.right && screenPt.y >= r.top && screenPt.y <= r.bottom;
}

TransformField FreeTransformController::hitTestFieldBox(Vec2 screenPt, const TransformViewport& vp) const {
    if (!active_) return TransformField::None;
    for (const auto& box : computeFieldBoxes(vp)) {
        if (screenPt.x >= box.rect.left && screenPt.x <= box.rect.right &&
            screenPt.y >= box.rect.top && screenPt.y <= box.rect.bottom) {
            return box.field;
        }
    }
    return TransformField::None;
}

TransformHandle FreeTransformController::hitTestHandle(Vec2 screenPt, const TransformViewport& vp) const {
    if (!active_) return TransformHandle::None;

    // 1. Rotation knob on top stem
    const Vec2 rotScr = vp.canvasToScreen(rotateKnobCanvas(vp.zoom));
    if ((screenPt - rotScr).length() <= kHandleHitRadiusPx + 3.0f) {
        return TransformHandle::Rotate;
    }

    // 2. 8 Scale handles (corners + edge midpoints)
    static constexpr TransformHandle kHandleOrder[8] = {
        TransformHandle::ScaleTL,
        TransformHandle::ScaleT,
        TransformHandle::ScaleTR,
        TransformHandle::ScaleR,
        TransformHandle::ScaleBR,
        TransformHandle::ScaleB,
        TransformHandle::ScaleBL,
        TransformHandle::ScaleL,
    };
    const auto handles = scaleHandlesCanvas();
    for (size_t i = 0; i < 8; ++i) {
        const Vec2 hs = vp.canvasToScreen(handles[i]);
        if ((screenPt - hs).length() <= kHandleHitRadiusPx) {
            return kHandleOrder[i];
        }
    }

    // 3. Outer corner rotation ring (Figma/Photoshop feel!)
    const Vec2 canvasPt = vp.screenToCanvas(screenPt);
    const Vec2 local = canvasToLocal(canvasPt);
    const float hw = draft_.transformWidth * 0.5f;
    const float hh = draft_.transformHeight * 0.5f;
    const bool insideBox = (std::abs(local.x) <= hw && std::abs(local.y) <= hh);
    if (!insideBox) {
        for (const auto& c : cornersCanvas()) {
            const float d = (screenPt - vp.canvasToScreen(c)).length();
            if (d >= kOuterCornerRotateMinPx && d <= kOuterCornerRotateMaxPx) {
                return TransformHandle::Rotate;
            }
        }
        return TransformHandle::None;
    }

    return TransformHandle::Move;
}

bool FreeTransformController::updateHover(Vec2 screenPt, const TransformViewport& vp) {
    if (!active_) return false;
    const bool linkHov = hitTestAspectLink(screenPt, vp);
    const TransformField f = linkHov ? TransformField::None : hitTestFieldBox(screenPt, vp);
    const TransformHandle h = (!linkHov && f == TransformField::None) ? hitTestHandle(screenPt, vp) : TransformHandle::None;
    const bool changed = (linkHov != hoveredAspectLink_) || (f != hoveredField_) || (h != hoveredHandle_);
    hoveredAspectLink_ = linkHov;
    hoveredField_ = f;
    hoveredHandle_ = h;
    return changed;
}

bool FreeTransformController::onMouseDown(Vec2 screenPt, const TransformViewport& vp, bool /*shiftHeld*/) {
    if (!active_) return false;

    // 0. Clicking the W↔H chain-link icon toggles persistent Aspect Ratio Lock right on canvas!
    if (hitTestAspectLink(screenPt, vp)) {
        lockAspect_ = !lockAspect_;
        return true;
    }

    // 1. Clicking an editable numeric box focuses it for direct keyboard entry
    const TransformField hitField = hitTestFieldBox(screenPt, vp);
    if (hitField != TransformField::None) {
        if (editingField_ != TransformField::None && editingField_ != hitField) {
            applyFieldEdit();
        }
        focusField(hitField);
        return true;
    }

    // Commit any active field edit when clicking onto canvas handles
    if (editingField_ != TransformField::None) {
        applyFieldEdit();
    }

    const TransformHandle handle = hitTestHandle(screenPt, vp);
    if (handle == TransformHandle::None) return false;

    activeHandle_ = handle;
    dragStartCanvas_ = vp.screenToCanvas(screenPt);
    dragStartCenter_ = draft_.transformCenter;
    dragStartWidth_ = draft_.transformWidth;
    dragStartHeight_ = draft_.transformHeight;
    dragStartAngleDeg_ = draft_.transformAngleDeg;
    const Vec2 d = dragStartCanvas_ - dragStartCenter_;
    dragStartPointerAngleRad_ = std::atan2(d.y, d.x);
    return true;
}

bool FreeTransformController::onMouseMove(Vec2 screenPt, const TransformViewport& vp, bool shiftHeld, bool altHeld) {
    if (!active_ || activeHandle_ == TransformHandle::None) return false;

    const Vec2 curCanvas = vp.screenToCanvas(screenPt);

    if (activeHandle_ == TransformHandle::Move) {
        Vec2 delta = curCanvas - dragStartCanvas_;
        if (shiftHeld) {
            if (std::abs(delta.x) >= std::abs(delta.y)) delta.y = 0.0f;
            else delta.x = 0.0f;
        }
        draft_.transformCenter = dragStartCenter_ + delta;
        syncLiveCompanions();
        return true;
    }

    if (activeHandle_ == TransformHandle::Rotate) {
        const Vec2 d = curCanvas - dragStartCenter_;
        if (d.length() < 2.0f) return false;
        const float curRad = std::atan2(d.y, d.x);
        float deg = dragStartAngleDeg_ + (curRad - dragStartPointerAngleRad_) * kRadToDeg;
        deg = normalizeAngleDeg(deg);
        if (shiftHeld) {
            deg = std::round(deg / 15.0f) * 15.0f;
        } else if (!altHeld) {
            // Subtle magnetic snap onto cardinal 0° / ±90° / 180° within ±1.5°
            static constexpr float kCardinals[] = {-180.0f, -90.0f, 0.0f, 90.0f, 180.0f};
            for (float c : kCardinals) {
                if (std::abs(deg - c) <= 1.5f) {
                    deg = c;
                    break;
                }
            }
        }
        draft_.transformAngleDeg = normalizeAngleDeg(deg);
        syncLiveCompanions();
        return true;
    }

    // 8-Handle Oriented Scaling with Opposite-Edge/Opposite-Corner Anchor Lock
    const float rad = dragStartAngleDeg_ * kDegToRad;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    const Vec2 ux{c, s};
    const Vec2 uy{-s, c};

    // Express pointer in the drag-start oriented local frame centered at dragStartCenter_
    const Vec2 rel = curCanvas - dragStartCanvas_;
    const float dLocalX = rel.x * ux.x + rel.y * ux.y;
    const float dLocalY = rel.x * uy.x + rel.y * uy.y;

    float signX = 0.0f;
    float signY = 0.0f;
    switch (activeHandle_) {
        case TransformHandle::ScaleTL: signX = -1.0f; signY = -1.0f; break;
        case TransformHandle::ScaleT:  signX =  0.0f; signY = -1.0f; break;
        case TransformHandle::ScaleTR: signX = +1.0f; signY = -1.0f; break;
        case TransformHandle::ScaleR:  signX = +1.0f; signY =  0.0f; break;
        case TransformHandle::ScaleBR: signX = +1.0f; signY = +1.0f; break;
        case TransformHandle::ScaleB:  signX =  0.0f; signY = +1.0f; break;
        case TransformHandle::ScaleBL: signX = -1.0f; signY = +1.0f; break;
        case TransformHandle::ScaleL:  signX = -1.0f; signY =  0.0f; break;
        default: return false;
    }

    float newW = dragStartWidth_ + signX * dLocalX;
    float newH = dragStartHeight_ + signY * dLocalY;
    newW = std::clamp(newW, kMinDim, kMaxDim);
    newH = std::clamp(newH, kMinDim, kMaxDim);

    const bool keepAspect = (lockAspect_ || shiftHeld) && (signX != 0.0f && signY != 0.0f) && dragStartHeight_ > 1.0f;
    if (keepAspect) {
        const float aspect = dragStartWidth_ / dragStartHeight_;
        const float scaleX = newW / std::max(1.0f, dragStartWidth_);
        const float scaleY = newH / std::max(1.0f, dragStartHeight_);
        const float uniform = (std::abs(scaleX - 1.0f) >= std::abs(scaleY - 1.0f)) ? scaleX : scaleY;
        newW = std::clamp(dragStartWidth_ * uniform, kMinDim, kMaxDim);
        newH = std::clamp(newW / aspect, kMinDim, kMaxDim);
    }

    // Keep opposite edge/corner rock-solid anchored in canvas coordinates
    const float shiftLocalX = signX * (newW - dragStartWidth_) * 0.5f;
    const float shiftLocalY = signY * (newH - dragStartHeight_) * 0.5f;
    draft_.transformWidth = newW;
    draft_.transformHeight = newH;
    draft_.transformCenter = {
        dragStartCenter_.x + ux.x * shiftLocalX + uy.x * shiftLocalY,
        dragStartCenter_.y + ux.y * shiftLocalX + uy.y * shiftLocalY,
    };
    syncLiveCompanions();
    return true;
}

bool FreeTransformController::onMouseUp() {
    if (activeHandle_ == TransformHandle::None) return false;
    activeHandle_ = TransformHandle::None;
    return true;
}

float FreeTransformController::currentFieldValue(TransformField f) const noexcept {
    switch (f) {
        case TransformField::Angle: return draft_.transformAngleDeg;
        case TransformField::PosX: return draft_.transformCenter.x - draft_.transformWidth * 0.5f;
        case TransformField::PosY: return draft_.transformCenter.y - draft_.transformHeight * 0.5f;
        case TransformField::Width: return draft_.transformWidth;
        case TransformField::Height: return draft_.transformHeight;
        default: return 0.0f;
    }
}

void FreeTransformController::setFieldValue(TransformField f, float val) noexcept {
    switch (f) {
        case TransformField::Angle:
            setAngleDeg(val);
            break;
        case TransformField::PosX:
            draft_.transformCenter.x = val + draft_.transformWidth * 0.5f;
            break;
        case TransformField::PosY:
            draft_.transformCenter.y = val + draft_.transformHeight * 0.5f;
            break;
        case TransformField::Width: {
            const float clampedW = std::clamp(val, kMinDim, kMaxDim);
            if (lockAspect_ && origWidth_ > 1.0f && origHeight_ > 1.0f) {
                draft_.transformWidth = clampedW;
                draft_.transformHeight = std::clamp(clampedW * (origHeight_ / origWidth_), kMinDim, kMaxDim);
            } else {
                draft_.transformWidth = clampedW;
            }
            break;
        }
        case TransformField::Height: {
            const float clampedH = std::clamp(val, kMinDim, kMaxDim);
            if (lockAspect_ && origWidth_ > 1.0f && origHeight_ > 1.0f) {
                draft_.transformHeight = clampedH;
                draft_.transformWidth = std::clamp(clampedH * (origWidth_ / origHeight_), kMinDim, kMaxDim);
            } else {
                draft_.transformHeight = clampedH;
            }
            break;
        }
        default:
            break;
    }
    syncLiveCompanions();
}

void FreeTransformController::focusField(TransformField field) {
    if (!active_ || field == TransformField::None) return;
    editingField_ = field;
    editBuffer_ = formatNumber(currentFieldValue(field), (field == TransformField::Angle) ? 1 : 0);
    editSelectAll_ = true;
}

bool FreeTransformController::onChar(wchar_t ch) {
    if (!active_ || editingField_ == TransformField::None) return false;
    if (ch < 32) return false;

    const bool allowNeg = (editingField_ == TransformField::Angle ||
                           editingField_ == TransformField::PosX ||
                           editingField_ == TransformField::PosY);
    const bool allowDot = (editingField_ == TransformField::Angle);
    const bool isDigit = (ch >= L'0' && ch <= L'9');
    if (!isDigit && !(allowNeg && ch == L'-') && !(allowDot && ch == L'.')) {
        return true; // Consume stray characters cleanly while editing a number box
    }

    if (editSelectAll_) {
        editBuffer_.clear();
        editSelectAll_ = false;
    }
    if (ch == L'-' && !editBuffer_.empty()) return true;
    if (ch == L'.' && editBuffer_.find(L'.') != std::wstring::npos) return true;
    if (editBuffer_.size() < 10) {
        editBuffer_.push_back(ch);
    }
    return true;
}

bool FreeTransformController::applyFieldEdit() {
    if (editingField_ == TransformField::None) return false;
    const TransformField target = editingField_;
    bool parsed = false;
    if (!editBuffer_.empty() && editBuffer_ != L"-" && editBuffer_ != L"." && editBuffer_ != L"-.") {
        try {
            const float val = std::stof(editBuffer_);
            if (std::isfinite(val)) {
                setFieldValue(target, val);
                parsed = true;
            }
        } catch (...) {
            parsed = false;
        }
    }
    editingField_ = TransformField::None;
    editBuffer_.clear();
    editSelectAll_ = false;
    return parsed;
}

void FreeTransformController::cancelFieldEdit() noexcept {
    editingField_ = TransformField::None;
    editBuffer_.clear();
    editSelectAll_ = false;
}

bool FreeTransformController::onKeyDown(
    WPARAM vk,
    bool shiftHeld,
    bool ctrlHeld,
    bool& outRequestCommitAll,
    bool& outRequestCancelAll) {
    outRequestCommitAll = false;
    outRequestCancelAll = false;
    if (!active_) return false;

    if (editingField_ != TransformField::None) {
        if (vk == VK_RETURN) {
            applyFieldEdit();
            return true;
        }
        if (vk == VK_ESCAPE) {
            cancelFieldEdit();
            return true;
        }
        if (vk == VK_BACK) {
            if (editSelectAll_) {
                editBuffer_.clear();
                editSelectAll_ = false;
            } else if (!editBuffer_.empty()) {
                editBuffer_.pop_back();
            }
            return true;
        }
        if (vk == VK_TAB) {
            static constexpr TransformField kOrder[5] = {
                TransformField::Angle,
                TransformField::PosX,
                TransformField::PosY,
                TransformField::Width,
                TransformField::Height,
            };
            int idx = 0;
            for (int i = 0; i < 5; ++i) {
                if (kOrder[i] == editingField_) {
                    idx = i;
                    break;
                }
            }
            applyFieldEdit();
            const int next = (idx + (shiftHeld ? 4 : 1)) % 5;
            focusField(kOrder[next]);
            return true;
        }
        if (vk == VK_UP || vk == VK_DOWN) {
            const TransformField f = editingField_;
            applyFieldEdit();
            const float step = (f == TransformField::Angle && shiftHeld)
                ? 0.1f
                : (ctrlHeld ? 10.0f : (shiftHeld ? 5.0f : 1.0f));
            const float dir = (vk == VK_UP) ? 1.0f : -1.0f;
            setFieldValue(f, currentFieldValue(f) + dir * step);
            focusField(f);
            return true;
        }
        return true;
    }

    // No numeric field focused: keyboard shortcuts operate directly on the active transform
    if (vk == VK_RETURN) {
        outRequestCommitAll = true;
        return true;
    }
    if (vk == VK_ESCAPE) {
        outRequestCancelAll = true;
        return true;
    }
    if (vk == VK_TAB) {
        focusField(TransformField::Angle);
        return true;
    }
    if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN) {
        const float step = shiftHeld ? 10.0f : 1.0f;
        Vec2 d{};
        if (vk == VK_LEFT) d.x = -step;
        else if (vk == VK_RIGHT) d.x = step;
        else if (vk == VK_UP) d.y = -step;
        else if (vk == VK_DOWN) d.y = step;
        draft_.transformCenter = draft_.transformCenter + d;
        syncLiveCompanions();
        return true;
    }
    return false;
}

} // namespace fastsnip
