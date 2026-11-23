// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/FontMetrics.h"
#include "core/model/ScoreModel.h"

#include <cstdint>
#include <string>
#include <vector>

namespace tss::core
{

/**
 * The mark of a triplet feel (Phase 7a) as Guitar Pro 8 writes it above a bar: "(" two straight notes "=" the rhythm they are
 * played in ")", for example "(two beamed eighths = a quarter and an eighth under a triplet bracket)". The figure is made of
 * small notes drawn from primitives (note heads, stems, beams, flags, dots, the bracket and its digit) and the texts "(",
 * "=" and ")".
 *
 * All coordinates are in layout units (u) relative to the origin of the mark: x from its left end, y DOWN from the baseline
 * (the line through the centres of the note heads).
 */
struct FeelMarkShape
{
    struct GlyphItem
    {
        std::uint32_t codepoint = 0;
        double x = 0.0;
        double y = 0.0;
        double em = 0.0;
    };
    struct LineItem
    {
        double x1 = 0.0;
        double y1 = 0.0;
        double x2 = 0.0;
        double y2 = 0.0;
        double thickness = 0.0;
    };
    struct RectItem
    {
        double x = 0.0;
        double y = 0.0;
        double w = 0.0;
        double h = 0.0;
    };
    struct TextItem
    {
        std::string text;
        double x = 0.0;
        double y = 0.0; // the baseline of the text
        double size = 0.0;
    };

    std::vector<GlyphItem> glyphs;
    std::vector<LineItem> lines;
    std::vector<RectItem> rects; // filled (the beams)
    std::vector<TextItem> texts;
    double width = 0.0;  // from the origin to the right end of ")"
    double ascent = 0.0; // how far the ink reaches above the baseline (u, positive)
    double descent = 0.0; // how far it reaches below it (u, positive)

    std::size_t primitiveCount() const noexcept
    {
        return glyphs.size() + lines.size() + rects.size() + texts.size();
    }
};

/**
 * The mark of `feel`. TripletFeel::None gives the mark of straight notes "(two eighths = two eighths)", which Guitar Pro 8
 * writes where a triplet feel ends. `space` is the size of a staff space of the small notes (u), `textSize` the font size of
 * "(", "=" and ")".
 */
FeelMarkShape tripletFeelMark(TripletFeel feel, double space, double textSize, const FontMetrics& metrics);

} // namespace tss::core
