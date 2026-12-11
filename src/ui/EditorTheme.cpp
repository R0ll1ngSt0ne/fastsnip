#include "ui/EditorTheme.h"

#include <cmath>
#include <wrl/client.h>

namespace fastsnip {

using Microsoft::WRL::ComPtr;

void drawVectorIcon(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    IconId icon,
    D2D1_RECT_F box,
    ID2D1Brush* brush) {
    if (!rt || !factory || !brush) return;

    const float cx = (box.left + box.right) * 0.5f;
    const float cy = (box.top + box.bottom) * 0.5f;
    const float s = (box.right - box.left) * 0.5f;
    const float stroke = 1.65f;

    auto drawPath = [&](const D2D1_POINT_2F* pts, size_t count, bool closed, bool filled) {
        if (count < 2) return;
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(factory->CreatePathGeometry(&geo))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(&sink))) return;
        sink->BeginFigure(pts[0], filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        for (size_t i = 1; i < count; ++i) sink->AddLine(pts[i]);
        sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        sink->Close();
        if (filled) rt->FillGeometry(geo.Get(), brush);
        else rt->DrawGeometry(geo.Get(), brush, stroke);
    };

    switch (icon) {
        case IconId::Select: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.45f, cy - s * 0.65f},
                {cx - s * 0.45f, cy + s * 0.55f},
                {cx - s * 0.10f, cy + s * 0.24f},
                {cx + s * 0.16f, cy + s * 0.68f},
                {cx + s * 0.34f, cy + s * 0.56f},
                {cx + s * 0.08f, cy + s * 0.14f},
                {cx + s * 0.48f, cy + s * 0.10f},
            };
            drawPath(pts, 7, true, false);
            break;
        }
        case IconId::Pen: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.65f, cy + s * 0.65f},
                {cx - s * 0.45f, cy + s * 0.15f},
                {cx + s * 0.35f, cy - s * 0.65f},
                {cx + s * 0.65f, cy - s * 0.35f},
                {cx - s * 0.15f, cy + s * 0.45f},
            };
            drawPath(pts, 5, true, false);
            break;
        }
        case IconId::Highlighter: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.55f, cy + s * 0.35f},
                {cx + s * 0.25f, cy - s * 0.60f},
                {cx + s * 0.60f, cy - s * 0.25f},
                {cx - s * 0.20f, cy + s * 0.60f},
            };
            drawPath(pts, 4, true, false);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.65f, cy + s * 0.68f), D2D1::Point2F(cx + s * 0.45f, cy + s * 0.68f), brush, 2.5f);
            break;
        }
        case IconId::Arrow: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.62f, cy + s * 0.62f), D2D1::Point2F(cx + s * 0.55f, cy - s * 0.55f), brush, stroke + 0.2f);
            const D2D1_POINT_2F head[] = {
                {cx + s * 0.05f, cy - s * 0.58f},
                {cx + s * 0.58f, cy - s * 0.58f},
                {cx + s * 0.58f, cy - s * 0.05f},
            };
            drawPath(head, 3, false, false);
            break;
        }
        case IconId::Line: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.62f, cy + s * 0.62f), D2D1::Point2F(cx + s * 0.62f, cy - s * 0.62f), brush, stroke + 0.3f);
            break;
        }
        case IconId::Rect: {
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.62f, cy - s * 0.48f, cx + s * 0.62f, cy + s * 0.48f), brush, stroke);
            break;
        }
        case IconId::Ellipse: {
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), s * 0.62f, s * 0.48f), brush, stroke);
            break;
        }
        case IconId::Text: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.58f, cy - s * 0.56f), D2D1::Point2F(cx + s * 0.58f, cy - s * 0.56f), brush, stroke + 0.4f);
            rt->DrawLine(D2D1::Point2F(cx, cy - s * 0.56f), D2D1::Point2F(cx, cy + s * 0.62f), brush, stroke + 0.4f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.28f, cy + s * 0.62f), D2D1::Point2F(cx + s * 0.28f, cy + s * 0.62f), brush, stroke);
            break;
        }
        case IconId::StepBadge: {
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), s * 0.64f, s * 0.64f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx, cy - s * 0.32f), D2D1::Point2F(cx, cy + s * 0.34f), brush, stroke + 0.2f);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.16f, cy - s * 0.16f), D2D1::Point2F(cx, cy - s * 0.32f), brush, stroke);
            break;
        }
        case IconId::Pixelate: {
            const float cell = s * 0.42f;
            for (int r = -1; r <= 1; ++r) {
                for (int c = -1; c <= 1; ++c) {
                    if (((r + c) & 1) == 0) {
                        rt->FillRectangle(
                            D2D1::RectF(cx + c * cell - cell * 0.45f, cy + r * cell - cell * 0.45f,
                                        cx + c * cell + cell * 0.45f, cy + r * cell + cell * 0.45f),
                            brush);
                    }
                }
            }
            break;
        }
        case IconId::Eraser: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.60f, cy + s * 0.25f},
                {cx + s * 0.05f, cy - s * 0.55f},
                {cx + s * 0.65f, cy - s * 0.05f},
                {cx + s * 0.10f, cy + s * 0.58f},
                {cx - s * 0.35f, cy + s * 0.58f},
            };
            drawPath(pts, 5, true, false);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.45f, cy + s * 0.62f), D2D1::Point2F(cx + s * 0.62f, cy + s * 0.62f), brush, stroke);
            break;
        }
        case IconId::Crop: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.68f, cy - s * 0.35f), D2D1::Point2F(cx + s * 0.38f, cy - s * 0.35f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx + s * 0.38f, cy - s * 0.35f), D2D1::Point2F(cx + s * 0.38f, cy + s * 0.68f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.38f, cy - s * 0.68f), D2D1::Point2F(cx - s * 0.38f, cy + s * 0.35f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.38f, cy + s * 0.35f), D2D1::Point2F(cx + s * 0.68f, cy + s * 0.35f), brush, stroke);
            break;
        }
        case IconId::Tear: {
            // Torn-paper rectangle with jagged bottom edge
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.62f, cy - s * 0.55f},
                {cx + s * 0.62f, cy - s * 0.55f},
                {cx + s * 0.62f, cy + s * 0.25f},
                {cx + s * 0.36f, cy + s * 0.62f},
                {cx + s * 0.12f, cy + s * 0.25f},
                {cx - s * 0.12f, cy + s * 0.62f},
                {cx - s * 0.36f, cy + s * 0.25f},
                {cx - s * 0.62f, cy + s * 0.58f},
            };
            drawPath(pts, 8, true, false);
            break;
        }
        case IconId::Undo: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.22f, cy - s * 0.52f},
                {cx - s * 0.62f, cy - s * 0.18f},
                {cx - s * 0.22f, cy + s * 0.16f},
            };
            drawPath(pts, 3, false, false);
            const D2D1_POINT_2F arc[] = {
                {cx - s * 0.55f, cy - s * 0.18f},
                {cx + s * 0.32f, cy - s * 0.18f},
                {cx + s * 0.58f, cy + s * 0.08f},
                {cx + s * 0.58f, cy + s * 0.42f},
                {cx + s * 0.25f, cy + s * 0.58f},
            };
            drawPath(arc, 5, false, false);
            break;
        }
        case IconId::Redo: {
            const D2D1_POINT_2F pts[] = {
                {cx + s * 0.22f, cy - s * 0.52f},
                {cx + s * 0.62f, cy - s * 0.18f},
                {cx + s * 0.22f, cy + s * 0.16f},
            };
            drawPath(pts, 3, false, false);
            const D2D1_POINT_2F arc[] = {
                {cx + s * 0.55f, cy - s * 0.18f},
                {cx - s * 0.32f, cy - s * 0.18f},
                {cx - s * 0.58f, cy + s * 0.08f},
                {cx - s * 0.58f, cy + s * 0.42f},
                {cx - s * 0.25f, cy + s * 0.58f},
            };
            drawPath(arc, 5, false, false);
            break;
        }
        case IconId::Copy: {
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.22f, cy - s * 0.58f, cx + s * 0.58f, cy + s * 0.32f), brush, stroke);
            const D2D1_POINT_2F back[] = {
                {cx - s * 0.22f, cy - s * 0.28f},
                {cx - s * 0.55f, cy - s * 0.28f},
                {cx - s * 0.55f, cy + s * 0.60f},
                {cx + s * 0.25f, cy + s * 0.60f},
                {cx + s * 0.25f, cy + s * 0.32f},
            };
            drawPath(back, 5, false, false);
            break;
        }
        case IconId::Save: {
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.58f, cy - s * 0.58f},
                {cx + s * 0.32f, cy - s * 0.58f},
                {cx + s * 0.58f, cy - s * 0.32f},
                {cx + s * 0.58f, cy + s * 0.58f},
                {cx - s * 0.58f, cy + s * 0.58f},
            };
            drawPath(pts, 5, true, false);
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.32f, cy + s * 0.08f, cx + s * 0.32f, cy + s * 0.58f), brush, 1.3f);
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.32f, cy - s * 0.58f, cx + s * 0.16f, cy - s * 0.22f), brush, 1.3f);
            break;
        }
        case IconId::ContactSheet: {
            const float g = s * 0.10f;
            const float c = s * 0.52f;
            rt->DrawRectangle(D2D1::RectF(cx - c, cy - c, cx - g, cy - g), brush, 1.4f);
            rt->DrawRectangle(D2D1::RectF(cx + g, cy - c, cx + c, cy - g), brush, 1.4f);
            rt->DrawRectangle(D2D1::RectF(cx - c, cy + g, cx - g, cy + c), brush, 1.4f);
            rt->DrawRectangle(D2D1::RectF(cx + g, cy + g, cx + c, cy + c), brush, 1.4f);
            break;
        }
        case IconId::SaveAll: {
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.58f, cy - s * 0.35f, cx + s * 0.35f, cy + s * 0.58f), brush, 1.4f);
            const D2D1_POINT_2F top[] = {
                {cx - s * 0.32f, cy - s * 0.35f},
                {cx - s * 0.32f, cy - s * 0.58f},
                {cx + s * 0.58f, cy - s * 0.58f},
                {cx + s * 0.58f, cy + s * 0.32f},
                {cx + s * 0.35f, cy + s * 0.32f},
            };
            drawPath(top, 5, false, false);
            break;
        }
        case IconId::Gif: {
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - s * 0.65f, cy - s * 0.45f, cx + s * 0.65f, cy + s * 0.45f), 3.0f, 3.0f), brush, 1.5f);
            const D2D1_POINT_2F tri[] = {
                {cx - s * 0.16f, cy - s * 0.22f},
                {cx + s * 0.28f, cy},
                {cx - s * 0.16f, cy + s * 0.22f},
            };
            drawPath(tri, 3, true, true);
            break;
        }
        case IconId::Play: {
            const D2D1_POINT_2F tri[] = {
                {cx - s * 0.35f, cy - s * 0.52f},
                {cx + s * 0.52f, cy},
                {cx - s * 0.35f, cy + s * 0.52f},
            };
            drawPath(tri, 3, true, true);
            break;
        }
        case IconId::Pause: {
            rt->FillRectangle(D2D1::RectF(cx - s * 0.42f, cy - s * 0.48f, cx - s * 0.12f, cy + s * 0.48f), brush);
            rt->FillRectangle(D2D1::RectF(cx + s * 0.12f, cy - s * 0.48f, cx + s * 0.42f, cy + s * 0.48f), brush);
            break;
        }
        case IconId::Trash: {
            rt->DrawLine(D2D1::Point2F(cx - s * 0.55f, cy - s * 0.42f), D2D1::Point2F(cx + s * 0.55f, cy - s * 0.42f), brush, stroke);
            rt->DrawRectangle(D2D1::RectF(cx - s * 0.38f, cy - s * 0.42f, cx + s * 0.38f, cy + s * 0.60f), brush, stroke);
            rt->DrawLine(D2D1::Point2F(cx - s * 0.18f, cy - s * 0.60f), D2D1::Point2F(cx + s * 0.18f, cy - s * 0.60f), brush, stroke);
            break;
        }
        case IconId::Grid: {
            const float e = s * 0.58f;
            rt->DrawRectangle(D2D1::RectF(cx - e, cy - e, cx + e, cy + e), brush, 1.3f);
            rt->DrawLine(D2D1::Point2F(cx, cy - e), D2D1::Point2F(cx, cy + e), brush, 1.2f);
            rt->DrawLine(D2D1::Point2F(cx - e, cy), D2D1::Point2F(cx + e, cy), brush, 1.2f);
            break;
        }
        case IconId::Settings: {
            // Crisp geometric gear icon (outer ring + 8 radial teeth + inner hole)
            const float rIn = s * 0.25f;
            const float rMid = s * 0.52f;
            const float rOut = s * 0.72f;
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rIn, rIn), brush, 1.4f);
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rMid, rMid), brush, 1.5f);
            constexpr float kPi = 3.14159265f;
            for (int i = 0; i < 8; ++i) {
                const float a = static_cast<float>(i) * (kPi * 0.25f);
                const float ca = std::cos(a);
                const float sa = std::sin(a);
                rt->DrawLine(
                    D2D1::Point2F(cx + ca * rMid, cy + sa * rMid),
                    D2D1::Point2F(cx + ca * rOut, cy + sa * rOut),
                    brush,
                    2.0f);
            }
            break;
        }
        case IconId::Recents: {
            // Crisp history clock icon
            const float r = s * 0.62f;
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush, 1.5f);
            rt->DrawLine(D2D1::Point2F(cx, cy), D2D1::Point2F(cx, cy - r * 0.58f), brush, 1.6f);
            rt->DrawLine(D2D1::Point2F(cx, cy), D2D1::Point2F(cx + r * 0.48f, cy + r * 0.22f), brush, 1.6f);
            break;
        }
        case IconId::Folder: {
            // Crisp geometric folder silhouette
            const D2D1_POINT_2F pts[] = {
                {cx - s * 0.68f, cy - s * 0.48f},
                {cx - s * 0.18f, cy - s * 0.48f},
                {cx - s * 0.02f, cy - s * 0.28f},
                {cx + s * 0.68f, cy - s * 0.28f},
                {cx + s * 0.68f, cy + s * 0.52f},
                {cx - s * 0.68f, cy + s * 0.52f},
            };
            drawPath(pts, 6, true, false);
            break;
        }
        case IconId::ColorPicker: {
            // Crisp eyedropper / pipette silhouette (top-right bulb, collar, tapered tube, tip)
            const D2D1_POINT_2F bulb[] = {
                {cx + s * 0.08f, cy - s * 0.36f},
                {cx + s * 0.34f, cy - s * 0.62f},
                {cx + s * 0.62f, cy - s * 0.34f},
                {cx + s * 0.36f, cy - s * 0.08f},
            };
            drawPath(bulb, 4, true, true);
            // Collar bar perpendicular to shaft
            rt->DrawLine(
                D2D1::Point2F(cx - s * 0.04f, cy - s * 0.42f),
                D2D1::Point2F(cx + s * 0.42f, cy + s * 0.04f),
                brush,
                2.2f);
            // Tapered pipette glass barrel down to bottom-left tip
            const D2D1_POINT_2F barrel[] = {
                {cx + s * 0.02f, cy - s * 0.24f},
                {cx - s * 0.50f, cy + s * 0.28f},
                {cx - s * 0.64f, cy + s * 0.64f},
                {cx - s * 0.28f, cy + s * 0.50f},
                {cx + s * 0.24f, cy - s * 0.02f},
            };
            drawPath(barrel, 5, true, false);
            break;
        }
    }
}

} // namespace fastsnip
