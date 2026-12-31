#pragma once

#include "NotePlan.h"

#include <d2d1.h>
#include <wrl/client.h>
#include <array>

namespace nova_motion::stage {

// Glyphs are measured in ten-unit note heights. Each shape owns its particle
// targets, sampled once from the actual curves, including both noteheads.
struct NoteGlyph {
  static constexpr float kHalfSpacing = 3.04f;
  static float Rise(NotePlan::Form form) {
    return form == NotePlan::OpenPair ? 1.04f : form == NotePlan::SingleBeam ? -.78f : .5f;
  }
  Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
  std::array<D2D1_POINT_2F, 44> targets{};
  unsigned points = 0;

  static void Single(ID2D1GeometrySink* sink, unsigned flags) {
    using D2D1::Point2F;
    sink->BeginFigure(Point2F(1.f, -.96f), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(Point2F(1.f, -8.55f));
    sink->AddLine(Point2F(1.96f, -8.55f));
    if (flags == 2) {
      for (float y : {-8.55f, -5.84f}) {
        sink->AddLine(Point2F(1.96f, y));
        sink->AddBezier(D2D1::BezierSegment(Point2F(2.36f, y + 1.53f),
            Point2F(5.63f, y + 1.38f), Point2F(4.35f, y + 4.28f)));
        sink->AddBezier(D2D1::BezierSegment(Point2F(4.02f, y + 2.68f),
            Point2F(2.71f, y + 2.92f), Point2F(1.96f, y + 2.2f)));
      }
    } else if (flags == 1) {
      sink->AddBezier(D2D1::BezierSegment(Point2F(2.25f, -6.45f),
          Point2F(5.45f, -6.3f), Point2F(3.45f, -3.05f)));
      sink->AddBezier(D2D1::BezierSegment(Point2F(3.75f, -5.05f),
          Point2F(2.58f, -5.22f), Point2F(1.96f, -5.56f)));
    }
    sink->AddLine(Point2F(1.96f, -.48f));
    sink->AddBezier(D2D1::BezierSegment(Point2F(1.94f, 1.13f),
        Point2F(-1.65f, 2.26f), Point2F(-2.03f, .56f)));
    sink->AddBezier(D2D1::BezierSegment(Point2F(-2.32f, -.78f),
        Point2F(-.04f, -1.8f), Point2F(1.f, -.96f)));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
  }

  static void Pair(ID2D1GeometrySink* sink, NotePlan::Form form) {
    using D2D1::Point2F;
    // The top beam and the stems form one contour. Alternate fill cuts out
    // the narrow space between beams and the interiors of the open heads.
    const float rise = Rise(form);
    constexpr float dx = kHalfSpacing, left = 1.f - dx, right = 1.f + dx;
    const float yl = -7.5f + rise, yr = -7.5f - rise;
    const float bridge = form == NotePlan::SingleBeam ? 1.35f : 3.22f;
    auto head = [&](float x, float y) {
      sink->AddLine(Point2F(x + 1.96f, y - .48f));
      sink->AddBezier(D2D1::BezierSegment(Point2F(x + 1.94f, y + 1.13f),
          Point2F(x - 1.65f, y + 2.26f), Point2F(x - 2.03f, y + .56f)));
      sink->AddBezier(D2D1::BezierSegment(Point2F(x - 2.32f, y - .78f),
          Point2F(x - .04f, y - 1.8f), Point2F(x + 1.f, y - .96f)));
    };
    sink->BeginFigure(Point2F(left, yl), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(Point2F(right + .96f, yr));
    head(dx, -rise);
    sink->AddLine(Point2F(right, yr + bridge));
    sink->AddLine(Point2F(left + .96f, yl + bridge));
    head(-dx, rise);
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (form != NotePlan::SingleBeam) {
      sink->BeginFigure(Point2F(left + .96f, yl + .92f), D2D1_FIGURE_BEGIN_FILLED);
      sink->AddLine(Point2F(right, yr + 1.14f));
      sink->AddLine(Point2F(right, yr + 2.25f));
      sink->AddLine(Point2F(left + .96f, yl + 2.03f));
      sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    }
    if (form == NotePlan::OpenPair) {
      for (float side : {-1.f, 1.f}) {
        const float x = side * dx, y = -side * rise;
        sink->BeginFigure(Point2F(x - 1.16f, y + .29f), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddBezier(D2D1::BezierSegment(Point2F(x - 1.18f, y - .48f),
            Point2F(x + 1.12f, y - 1.05f), Point2F(x + 1.14f, y - .29f)));
        sink->AddBezier(D2D1::BezierSegment(Point2F(x + 1.16f, y + .5f),
            Point2F(x - 1.13f, y + 1.05f), Point2F(x - 1.16f, y + .29f)));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
      }
    }
  }

  bool Prepare(ID2D1Factory* factory, NotePlan::Form form) {
    if (path) return true;
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> next;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory->CreatePathGeometry(&next)) || FAILED(next->Open(&sink)))
      return false;
    if (form < NotePlan::OpenPair)
      Single(sink.Get(), form);
    else
      Pair(sink.Get(), form);
    if (FAILED(sink->Close())) return false;
    float length = 0;
    if (FAILED(next->ComputeLength(nullptr, .1f, &length))) return false;
    points = form < NotePlan::OpenPair ? 20u + 4u * form : unsigned(targets.size());
    for (unsigned i = 0; i < points; ++i) {
      if (FAILED(next->ComputePointAtLength(length * (i + .5f) / points,
                                           nullptr, .1f, &targets[i], nullptr)))
        return false;
    }
    path = next;
    return true;
  }
};

}  // namespace nova_motion::stage
