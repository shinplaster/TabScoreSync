// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/MarkShapes.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

namespace
{

PathSegment segment(PathSegmentKind kind, double unit, double x1, double y1, double x2 = 0.0, double y2 = 0.0)
{
    PathSegment s;
    s.kind = kind;
    s.x1 = static_cast<float>(x1 * unit);
    s.y1 = static_cast<float>(y1 * unit);
    s.x2 = static_cast<float>(x2 * unit);
    s.y2 = static_cast<float>(y2 * unit);
    return s;
}

PathSegment cubic(double unit, double x1, double y1, double x2, double y2, double x3, double y3)
{
    PathSegment s;
    s.kind = PathSegmentKind::CubicTo;
    s.x1 = static_cast<float>(x1 * unit);
    s.y1 = static_cast<float>(y1 * unit);
    s.x2 = static_cast<float>(x2 * unit);
    s.y2 = static_cast<float>(y2 * unit);
    s.x3 = static_cast<float>(x3 * unit);
    s.y3 = static_cast<float>(y3 * unit);
    return s;
}

} // namespace

void appendStrokeMark(std::vector<Primitive>& out, double unit, StrokeKind kind, double x, double yTop, double yBottom,
                      bool pointsDown, const StrokeStyle& style)
{
    if (!(yBottom > yTop + style.headLength))
        yBottom = yTop + style.headLength + style.headLength; // never shorter than the head and a stub of shaft
    const double tip = pointsDown ? yBottom : yTop;
    const double base = pointsDown ? yBottom - style.headLength : yTop + style.headLength;
    const double shaftTop = pointsDown ? yTop : base;
    const double shaftBottom = pointsDown ? base : yBottom;

    if (kind == StrokeKind::Brush)
    {
        out.emplace_back(Line{static_cast<float>(x * unit), static_cast<float>(shaftTop * unit), static_cast<float>(x * unit),
                              static_cast<float>(shaftBottom * unit), static_cast<float>(style.thickness * unit)});
    }
    else
    {
        Path wave;
        wave.thickness = static_cast<float>(style.thickness * unit);
        const double length = shaftBottom - shaftTop;
        const double count = std::ceil(length / std::max(style.halfPeriod, 1.0e-6));
        const int bulges = static_cast<int>(std::clamp(count, 1.0, static_cast<double>(kMaxArpeggioWaves)));
        const double step = length / static_cast<double>(bulges);
        wave.segments.push_back(segment(PathSegmentKind::MoveTo, unit, x, shaftTop));
        for (int i = 0; i < bulges; ++i)
        {
            const double side = i % 2 == 0 ? 1.0 : -1.0;
            wave.segments.push_back(segment(PathSegmentKind::QuadTo, unit, x + side * 2.0 * style.amplitude,
                                            shaftTop + (static_cast<double>(i) + 0.5) * step, x, shaftTop + static_cast<double>(i + 1) * step));
        }
        out.emplace_back(std::move(wave));
    }

    Path head;
    head.fill = true;
    head.thickness = 0.0f;
    head.segments.push_back(segment(PathSegmentKind::MoveTo, unit, x, tip));
    head.segments.push_back(segment(PathSegmentKind::LineTo, unit, x - style.headHalfWidth, base));
    head.segments.push_back(segment(PathSegmentKind::LineTo, unit, x + style.headHalfWidth, base));
    head.segments.push_back(segment(PathSegmentKind::Close, unit, 0.0, 0.0));
    out.emplace_back(std::move(head));
}

void appendTremoloSlashes(std::vector<Primitive>& out, double unit, int count, double cx, double cy, double width, double rise,
                          double thickness, double pitch)
{
    for (int i = 0; i < count; ++i)
    {
        const double yc = cy + (static_cast<double>(i) - 0.5 * static_cast<double>(count - 1)) * pitch;
        const double xl = cx - 0.5 * width;
        const double xr = cx + 0.5 * width;
        const double yl = yc + 0.5 * rise; // the left end is lower
        const double yr = yc - 0.5 * rise;
        Path slash;
        slash.fill = true;
        slash.thickness = 0.0f;
        slash.segments.push_back(segment(PathSegmentKind::MoveTo, unit, xl, yl - 0.5 * thickness));
        slash.segments.push_back(segment(PathSegmentKind::LineTo, unit, xr, yr - 0.5 * thickness));
        slash.segments.push_back(segment(PathSegmentKind::LineTo, unit, xr, yr + 0.5 * thickness));
        slash.segments.push_back(segment(PathSegmentKind::LineTo, unit, xl, yl + 0.5 * thickness));
        slash.segments.push_back(segment(PathSegmentKind::Close, unit, 0.0, 0.0));
        out.emplace_back(std::move(slash));
    }
}

void appendParentheses(std::vector<Primitive>& out, double unit, double xLeft, double xRight, double yTop, double yBottom,
                       double bulge, double thickness)
{
    const double mid = 0.5 * (yTop + yBottom);
    for (const double side : {-1.0, 1.0})
    {
        const double x = side < 0.0 ? xLeft : xRight;
        Path arc;
        arc.thickness = static_cast<float>(thickness * unit);
        arc.segments.push_back(segment(PathSegmentKind::MoveTo, unit, x, yTop));
        // A quadratic curve reaches half of the control offset: twice the bulge puts the middle `bulge` outside the line.
        arc.segments.push_back(segment(PathSegmentKind::QuadTo, unit, x + side * 2.0 * bulge, mid, x, yBottom));
        out.emplace_back(std::move(arc));
    }
}

void appendBrace(std::vector<Primitive>& out, double unit, double xRight, double yTop, double yBottom, double width,
                 double thickness)
{
    if (!std::isfinite(unit) || !std::isfinite(xRight) || !std::isfinite(yTop) || !std::isfinite(yBottom) ||
        !std::isfinite(width) || !std::isfinite(thickness) || !(yBottom > yTop))
        return;
    const double xl = xRight - width;
    const double mid = 0.5 * (yTop + yBottom);
    const double half = 0.5 * (yBottom - yTop);
    // A point of the left edge of the brace: `d` is its distance from the middle in halves of the height (positive: up, towards
    // the top end), `x` its distance from the cusp in widths. The right edge is the left one pushed right by `shift` thicknesses.
    const auto px = [&](double x, double shift) { return xl + x * width + shift * thickness; };
    const auto py = [&](double d) { return mid - d * half; };

    Path brace;
    brace.fill = true;
    brace.thickness = 0.0f;
    auto& s = brace.segments;
    // The left edge from the top end down to the bottom end: a sweep to the stem, the stem, the hook into the cusp, and the same
    // mirrored below.
    s.push_back(segment(PathSegmentKind::MoveTo, unit, xRight, py(1.0)));
    s.push_back(cubic(unit, px(0.45, 0.0), py(0.98), px(0.5, 0.0), py(0.75), px(0.5, 0.0), py(0.5)));
    s.push_back(cubic(unit, px(0.5, 0.0), py(0.2), px(0.15, 0.0), py(0.1), xl, py(0.0)));
    s.push_back(cubic(unit, px(0.15, 0.0), py(-0.1), px(0.5, 0.0), py(-0.2), px(0.5, 0.0), py(-0.5)));
    s.push_back(cubic(unit, px(0.5, 0.0), py(-0.75), px(0.45, 0.0), py(-0.98), xRight, py(-1.0)));
    // The right edge back up, thicker over the stem and meeting the left edge at both ends and at the cusp.
    s.push_back(cubic(unit, px(0.45, 0.5), py(-0.98), px(0.5, 1.0), py(-0.75), px(0.5, 1.0), py(-0.5)));
    s.push_back(cubic(unit, px(0.5, 1.0), py(-0.2), px(0.15, 0.3), py(-0.1), xl, py(0.0)));
    s.push_back(cubic(unit, px(0.15, 0.3), py(0.1), px(0.5, 1.0), py(0.2), px(0.5, 1.0), py(0.5)));
    s.push_back(cubic(unit, px(0.5, 1.0), py(0.75), px(0.45, 0.5), py(0.98), xRight, py(1.0)));
    s.push_back(segment(PathSegmentKind::Close, unit, 0.0, 0.0));
    out.emplace_back(std::move(brace));
}

void appendZigzag(std::vector<Primitive>& out, double unit, double x0, double y0, double x1, double y1, double amplitude,
                  double halfPeriod, double thickness)
{
    if (!std::isfinite(unit) || !std::isfinite(x0) || !std::isfinite(y0) || !std::isfinite(x1) || !std::isfinite(y1) ||
        !std::isfinite(amplitude) || !std::isfinite(halfPeriod) || !std::isfinite(thickness))
        return;
    const double length = std::hypot(x1 - x0, y1 - y0);
    const double count = std::ceil(length / std::max(halfPeriod, 1.0e-6));
    // (A tooth is two segments; the polyline starts and ends on the line, so the last point has no offset.)
    const int segments = static_cast<int>(std::clamp(count, 1.0, static_cast<double>(2 * kMaxZigzagTeeth)));
    Path path;
    path.thickness = static_cast<float>(thickness * unit);
    path.segments.push_back(segment(PathSegmentKind::MoveTo, unit, x0, y0));
    for (int i = 1; i <= segments; ++i)
    {
        const double t = static_cast<double>(i) / static_cast<double>(segments);
        const double side = i == segments ? 0.0 : (i % 2 == 1 ? -1.0 : 1.0);
        path.segments.push_back(segment(PathSegmentKind::LineTo, unit, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t + side * amplitude));
    }
    out.emplace_back(std::move(path));
}

} // namespace tss::core
