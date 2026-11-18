// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/PrimitiveBounds.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

RectF primitiveInkBounds(const Primitive& primitive) noexcept
{
    if (const auto* line = std::get_if<Line>(&primitive))
    {
        const float half = line->thickness * 0.5f + 1.0f;
        return {std::min(line->x1, line->x2) - half, std::min(line->y1, line->y2) - half,
                std::abs(line->x2 - line->x1) + 2.0f * half, std::abs(line->y2 - line->y1) + 2.0f * half};
    }
    if (const auto* rect = std::get_if<Rect>(&primitive))
        return {rect->rect.x - 1.0f, rect->rect.y - 1.0f, rect->rect.w + 2.0f, rect->rect.h + 2.0f};
    if (const auto* ellipse = std::get_if<Ellipse>(&primitive))
    {
        const float pad = ellipse->thickness * 0.5f + 1.0f;
        return {ellipse->rect.x - pad, ellipse->rect.y - pad, ellipse->rect.w + 2.0f * pad, ellipse->rect.h + 2.0f * pad};
    }
    if (const auto* glyph = std::get_if<Glyph>(&primitive))
        return {glyph->x - glyph->size, glyph->y - glyph->size * 1.5f,
                glyph->size * 3.0f + glyph->step * static_cast<float>(glyph->repeat), glyph->size * 3.0f};
    if (const auto* path = std::get_if<Path>(&primitive))
    {
        // The control points enclose the curve: a conservative box.
        float minX = 1.0e30f;
        float minY = 1.0e30f;
        float maxX = -1.0e30f;
        float maxY = -1.0e30f;
        const auto grow = [&](float x, float y)
        {
            minX = std::min(minX, x);
            maxX = std::max(maxX, x);
            minY = std::min(minY, y);
            maxY = std::max(maxY, y);
        };
        for (const auto& s : path->segments)
        {
            if (s.kind == PathSegmentKind::Close)
                continue;
            grow(s.x1, s.y1);
            if (s.kind == PathSegmentKind::QuadTo || s.kind == PathSegmentKind::CubicTo)
                grow(s.x2, s.y2);
            if (s.kind == PathSegmentKind::CubicTo)
                grow(s.x3, s.y3);
        }
        if (minX > maxX)
            return {};
        const float pad = path->thickness * 0.5f + 1.0f;
        return {minX - pad, minY - pad, maxX - minX + 2.0f * pad, maxY - minY + 2.0f * pad};
    }

    const auto& text = std::get<Text>(primitive);
    const float width = text.size * static_cast<float>(text.utf8.size() + 1);
    float left = text.x;
    if (text.align == TextAlign::Centre)
        left -= width * 0.5f;
    else if (text.align == TextAlign::Right)
        left -= width;
    return {left, text.y - text.size * 1.5f, width, text.size * 2.5f};
}

} // namespace tss::core
