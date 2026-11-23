// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/TripletFeelMark.h"

#include "core/layout/SmuflMetrics.h"

#include <algorithm>
#include <array>

namespace tss::core
{

namespace
{

// The geometry of the small notes, in staff spaces of the notes (y UP from the baseline, as in SMuFL), compared with
// Guitar Pro 8's bar_marks.gp.
constexpr double kHeadWidth = 1.18;     // noteheadBlack
constexpr double kStemAnchorY = 0.168;  // where the stem of an up-stem meets the head (noteheadBlack stemUpSE)
constexpr double kStemTop = 2.9;        // the end of a stem
constexpr double kNoteGap = 0.75;       // from the right of a head to the next head
constexpr double kDotGap = 0.25;        // from the right of a head to its dot
constexpr double kDotRoom = 0.65;       // what a dot adds before the next note (the dot and a little air)
constexpr double kStubLength = 0.9;     // a partial beam
constexpr double kBracketRise = 0.65;   // from the top of the stems to the line of the bracket
constexpr double kBracketHook = 0.45;
constexpr double kDigitScale = 0.55;    // the triplet digit, relative to the em of the notes
constexpr double kBracketThickness = 0.1;
constexpr double kTextGap = 0.55;       // between "=" and a note (in staff spaces)
constexpr double kParenGap = 0.3;       // between a parenthesis and a note
constexpr double kTextBaseline = -0.6;  // the baseline of "(", "=" and ")" (staff spaces, y up)

struct NoteSpec
{
    int value = 8; // 4 = quarter, 8, 16, 32
    bool dotted = false;
};

struct Figure
{
    std::array<NoteSpec, 2> notes;
    bool beamed = true;
    bool triplet = false;
};

int beamLevels(int value) noexcept
{
    return value >= 32 ? 3 : value >= 16 ? 2 : value >= 8 ? 1 : 0;
}

constexpr Figure kEighths{{{{8, false}, {8, false}}}, true, false};
constexpr Figure kSixteenths{{{{16, false}, {16, false}}}, true, false};

/** The straight notes (left of "=") and the rhythm they are played in (right of it). */
void figuresOf(TripletFeel feel, Figure& straight, Figure& played)
{
    switch (feel)
    {
    case TripletFeel::Triplet8th:
        straight = kEighths;
        played = Figure{{{{4, false}, {8, false}}}, false, true};
        return;
    case TripletFeel::Triplet16th:
        straight = kSixteenths;
        played = Figure{{{{8, false}, {16, false}}}, true, true};
        return;
    case TripletFeel::Dotted8th:
        straight = kEighths;
        played = Figure{{{{8, true}, {16, false}}}, true, false};
        return;
    case TripletFeel::Dotted16th:
        straight = kSixteenths;
        played = Figure{{{{16, true}, {32, false}}}, true, false};
        return;
    case TripletFeel::Scottish8th:
        straight = kEighths;
        played = Figure{{{{16, false}, {8, true}}}, true, false};
        return;
    case TripletFeel::Scottish16th:
        straight = kSixteenths;
        played = Figure{{{{32, false}, {16, true}}}, true, false};
        return;
    case TripletFeel::None:
        break;
    }
    straight = kEighths;
    played = kEighths;
}

class Builder
{
public:
    Builder(double spaceU, double textSizeU, const FontMetrics& fm)
        : space(spaceU)
        , textSize(textSizeU)
        , metrics(fm)
    {
    }

    void text(const char* t)
    {
        shape.texts.push_back({t, cursor * space, -kTextBaseline * space, textSize});
        cursor += metrics.textAdvance(t) * textSize / space;
    }

    void gap(double spaces)
    {
        cursor += spaces;
    }

    void figure(const Figure& figure)
    {
        const double em = 4.0 * space;
        std::array<double, 2> stemX{};
        const double left = cursor;
        for (std::size_t i = 0; i < 2; ++i)
        {
            const NoteSpec& note = figure.notes[i];
            const double headX = cursor;
            shape.glyphs.push_back({smufl::kNoteheadBlack, headX * space, 0.0, em});
            const double stemThickness = smufl::kStemThickness;
            stemX[i] = headX + kHeadWidth - 0.5 * stemThickness;
            line(stemX[i], kStemAnchorY, stemX[i], kStemTop, stemThickness);
            if (!figure.beamed && note.value >= 8)
                shape.glyphs.push_back({smufl::kFlag8thUp, (stemX[i] - 0.5 * stemThickness) * space, -kStemTop * space, em});
            double advance = kHeadWidth;
            if (note.dotted)
            {
                shape.glyphs.push_back({smufl::kAugmentationDot, (headX + kHeadWidth + kDotGap) * space, 0.0, em});
                advance += kDotRoom;
            }
            cursor = headX + advance + (i == 0 ? kNoteGap : 0.0);
        }
        const double right = cursor;

        if (figure.beamed)
        {
            const int l0 = beamLevels(figure.notes[0].value);
            const int l1 = beamLevels(figure.notes[1].value);
            const double halfStem = 0.5 * smufl::kStemThickness;
            for (int level = 1; level <= std::max(l0, l1); ++level)
            {
                const double top = kStemTop - (level - 1) * (smufl::kBeamThickness + smufl::kBeamSpacing);
                double x0 = stemX[0] - halfStem;
                double x1 = stemX[1] + halfStem;
                if (level > l0)
                    x0 = x1 - kStubLength; // a stub on the right note
                else if (level > l1)
                    x1 = x0 + kStubLength; // a stub on the left note
                rect(x0, top, x1 - x0, smufl::kBeamThickness);
            }
        }

        double top = kStemTop;
        if (figure.triplet)
        {
            const double y = kStemTop + kBracketRise;
            const double digitEm = kDigitScale * em;
            const auto& box = smufl::kTupletDigitBoxes[3];
            const double digitWidth = static_cast<double>(box.advance) * kDigitScale;
            const double centre = 0.5 * (left + right);
            const double digitLeft = centre - 0.5 * digitWidth;
            shape.glyphs.push_back({smufl::kTuplet0 + 3, digitLeft * space,
                                    -(y - 0.5 * static_cast<double>(box.neY) * kDigitScale) * space, digitEm});
            line(left, y - kBracketHook, left, y, kBracketThickness);
            line(left, y, digitLeft - 0.15, y, kBracketThickness);
            line(digitLeft + digitWidth + 0.15, y, right, y, kBracketThickness);
            line(right, y, right, y - kBracketHook, kBracketThickness);
            top = y + 0.5 * static_cast<double>(box.neY) * kDigitScale;
        }
        else if (!figure.beamed)
        {
            top = kStemTop + 0.3; // (the flag)
        }
        ascent = std::max(ascent, top);
    }

    FeelMarkShape finish()
    {
        shape.width = cursor * space;
        shape.ascent = std::max(ascent, 1.6) * space;
        shape.descent = 0.6 * space + 0.25 * textSize;
        return std::move(shape);
    }

private:
    double space;
    double textSize;
    const FontMetrics& metrics;
    FeelMarkShape shape;
    double cursor = 0.0; // staff spaces
    double ascent = 0.0; // staff spaces

    void line(double x1, double y1, double x2, double y2, double thickness)
    {
        shape.lines.push_back({x1 * space, -y1 * space, x2 * space, -y2 * space, thickness * space});
    }

    void rect(double x, double top, double w, double h)
    {
        shape.rects.push_back({x * space, -top * space, w * space, h * space});
    }
};

} // namespace

FeelMarkShape tripletFeelMark(TripletFeel feel, double space, double textSize, const FontMetrics& metrics)
{
    Figure straight;
    Figure played;
    figuresOf(feel, straight, played);

    Builder builder(space, textSize, metrics);
    builder.text("(");
    builder.gap(kParenGap);
    builder.figure(straight);
    builder.gap(kTextGap);
    builder.text("=");
    builder.gap(kTextGap);
    builder.figure(played);
    // (A flag reaches right of its stem: the parenthesis keeps clear of it.)
    builder.gap(played.beamed ? kParenGap : kParenGap + 0.9);
    builder.text(")");
    return builder.finish();
}

} // namespace tss::core
