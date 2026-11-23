// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The pinned header of a row (one strip: clefs, tuning names, capo; no key and no time signature) and the capo label
// ("Capo 2" once above the first bar).

#include "TestSupport.h"

#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/PrimitiveBounds.h"
#include "core/layout/SmuflMetrics.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();
constexpr NotationMode kModes[] = {NotationMode::Tab, NotationMode::Standard, NotationMode::Both};

ScoreModel fixtureModel(const char* name)
{
    auto loaded = loadFixture(name);
    REQUIRE(loaded.ok());
    return *loaded.score;
}

LayoutResult layoutOf(const ScoreModel& score, NotationMode mode, LayoutMode layoutMode, int track = 0, double width = 900.0)
{
    LayoutSettings settings;
    settings.notation = mode;
    settings.mode = layoutMode;
    settings.availableWidth = width;
    settings.trackIndex = track;
    auto result = layoutScore(score, settings, kMetrics);
    REQUIRE(result.has_value());
    return std::move(*result);
}

std::vector<Glyph> glyphsOf(const SystemLayout& system)
{
    std::vector<Glyph> out;
    for (const auto& primitive : system.primitives)
        if (const auto* glyph = std::get_if<Glyph>(&primitive))
            out.push_back(*glyph);
    return out;
}

std::vector<Text> textsOf(const SystemLayout& system, TextRole role)
{
    std::vector<Text> out;
    for (const auto& primitive : system.primitives)
        if (const auto* text = std::get_if<Text>(&primitive))
            if (text->role == role)
                out.push_back(*text);
    return out;
}

/** The distinct capo labels of a layout, as (x, y) of the anchor (a row hands a label to every segment that it reaches). */
std::vector<Text> capoLabelsOf(const LayoutResult& layout)
{
    std::vector<Text> out;
    std::set<std::pair<float, float>> seen;
    for (const auto& system : layout.systems)
        for (const auto& text : textsOf(system, TextRole::Capo))
            if (seen.insert({text.x, text.y}).second)
                out.push_back(text);
    return out;
}

bool isTimeSigDigit(std::uint32_t codepoint)
{
    return codepoint >= smufl::kTimeSig0 && codepoint <= smufl::kTimeSig0 + 9;
}

std::size_t accidentalsIn(const SystemLayout& system)
{
    std::size_t count = 0;
    for (const auto& glyph : glyphsOf(system))
        count += glyph.codepoint == smufl::kAccidentalSharp || glyph.codepoint == smufl::kAccidentalFlat ? 1 : 0;
    return count;
}

std::size_t clefsIn(const SystemLayout& system)
{
    std::size_t count = 0;
    for (const auto& glyph : glyphsOf(system))
        count += glyph.codepoint == smufl::kGClef || glyph.codepoint == smufl::kFClef || glyph.codepoint == smufl::kTab6StringClef ||
                         glyph.codepoint == smufl::kTab4StringClef
                     ? 1
                     : 0;
    return count;
}

/** x of the left end of the staff lines of a system (the staff starts there, right of the tuning names). */
float staffLeftOf(const SystemLayout& system)
{
    float left = 1.0e9f;
    for (const auto& primitive : system.primitives)
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->y1 == line->y2)
                left = std::min(left, std::min(line->x1, line->x2));
    return left;
}

/** The box of the ink of a text, generously: the ascender above the baseline, the descender below. */
struct Box
{
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    bool intersects(const Box& other) const
    {
        return left < other.right && other.left < right && top < other.bottom && other.top < bottom;
    }
};

Box boxOfText(const Text& text)
{
    return {text.x, text.y - 0.8f * text.size, text.x + kMetrics.textAdvance(text.utf8) * text.size, text.y + 0.22f * text.size};
}

/** The top of the ink of a text (about: the ascender of the font is a bit under the em size). */
float textTop(const Text& text)
{
    return text.y - 0.9f * text.size;
}

float textRight(const Text& text)
{
    return text.x + kMetrics.textAdvance(text.utf8) * text.size;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// The capo label
// ---------------------------------------------------------------------------------------------

TEST_CASE("Capo: written once at the left edge of the first system of a track with a capo, in every notation and layout", "[capo]")
{
    const auto score = fixtureModel("multitrack");
    REQUIRE(score.tracks[0].capo == 2);

    for (const auto mode : kModes)
    {
        INFO(static_cast<int>(mode));
        // A page: once, in the first system only (a narrow page has several systems).
        const auto page = layoutOf(score, mode, LayoutMode::Page, 0, 260.0);
        REQUIRE(page.systems.size() >= 2);
        const auto labels = capoLabelsOf(page);
        REQUIRE(labels.size() == 1);
        CHECK(labels[0].utf8 == "Capo 2");
        CHECK(labels[0].align == TextAlign::Left);
        CHECK(textsOf(page.systems[0], TextRole::Capo).size() == 1);
        for (std::size_t s = 1; s < page.systems.size(); ++s)
            CHECK(textsOf(page.systems[s], TextRole::Capo).empty());
        // Above the top staff of the first system (Both: above the five-line staff), inside the system.
        CHECK(labels[0].y < page.systems[0].staves.front().top);
        CHECK(textTop(labels[0]) >= page.systems[0].bounds.y - 0.5f);
        // Left-aligned with the first beat of the first bar.
        // At the left edge of the staff (above the clef), not at the first beat.
        CHECK(labels[0].x == Approx(staffLeftOf(page.systems[0])).margin(0.01));
        CHECK(labels[0].x < page.systems[0].bars[0].rect.x);

        // A row: once as well (segments share the label only where it reaches over their edge).
        const auto row = layoutOf(score, mode, LayoutMode::Horizontal);
        const auto rowLabels = capoLabelsOf(row);
        REQUIRE(rowLabels.size() == 1);
        CHECK(rowLabels[0].utf8 == "Capo 2");
        CHECK(rowLabels[0].y < row.systems[0].staves.front().top);
        CHECK(rowLabels[0].x == Approx(staffLeftOf(row.systems[0])).margin(0.01));
        CHECK(rowLabels[0].x == Approx(labels[0].x).margin(0.01)); // the same place on the page and in the row
        CHECK(rowLabels[0].size == Approx(labels[0].size));
    }
}

TEST_CASE("Capo: no label without a capo, and none for a track that is not drawn", "[capo]")
{
    auto score = fixtureModel("multitrack");
    REQUIRE(score.tracks.size() == 3);
    for (const auto mode : kModes)
        for (const auto layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
        {
            INFO(static_cast<int>(mode));
            // The bass has no capo.
            REQUIRE(score.tracks[1].capo == 0);
            CHECK(capoLabelsOf(layoutOf(score, mode, layoutMode, 1)).empty());
            // The guitar with its capo taken off.
            auto without = score;
            without.tracks[0].capo = 0;
            CHECK(capoLabelsOf(layoutOf(without, mode, layoutMode, 0)).empty());
            // Drums have a staff of their own and no capo; a track without a staff is not drawn at all.
            LayoutSettings settings;
            settings.notation = mode;
            settings.mode = layoutMode;
            settings.trackIndex = 2;
            const auto drums = layoutScore(score, settings, kMetrics);
            REQUIRE(drums.has_value());
            CHECK(drums->status == LayoutStatus::Ok);
            CHECK(capoLabelsOf(*drums).empty());
            auto noStaff = score;
            noStaff.tracks[2].staves.clear();
            const auto none = layoutScore(noStaff, settings, kMetrics);
            REQUIRE(none.has_value());
            CHECK(none->status == LayoutStatus::UnsupportedTrack);
            CHECK(none->systems.empty());
            CHECK_FALSE(none->pinnedHeader.has_value());
        }
}

TEST_CASE("Capo: the label is as wide as its fret number says", "[capo]")
{
    auto score = fixtureModel("multitrack");
    for (const int capo : {1, 9, 24, 36})
    {
        score.tracks[0].capo = capo;
        const auto labels = capoLabelsOf(layoutOf(score, NotationMode::Tab, LayoutMode::Page));
        REQUIRE(labels.size() == 1);
        CHECK(labels[0].utf8 == "Capo " + std::to_string(capo));
    }
}

TEST_CASE("Capo: stacked under the tempo mark, never on top of the section, tempo or other rows", "[capo]")
{
    auto score = fixtureModel("multitrack");
    score.tempos = {{0, 0.0, 120.0, 2, false}, {0, 0.5, 90.0, 2, true}};
    score.masterBars[0].section = Section{"A", "Intro"};

    for (const auto mode : kModes)
        for (const auto layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
        {
            INFO(static_cast<int>(mode));
            INFO(static_cast<int>(layoutMode));
            const auto layout = layoutOf(score, mode, layoutMode);
            const auto labels = capoLabelsOf(layout);
            REQUIRE(labels.size() == 1);
            const Text& capo = labels[0];
            const float capoLeft = capo.x;
            const float capoRight = textRight(capo);
            const float capoTop = textTop(capo);

            std::size_t tempoTexts = 0;
            std::size_t sectionItems = 0;
            for (const auto& system : layout.systems)
                for (const auto& primitive : system.primitives)
                {
                    if (const auto* text = std::get_if<Text>(&primitive))
                    {
                        if (text->role == TextRole::TempoValue)
                        {
                            ++tempoTexts;
                            // Right under the tempo mark: the ink of the tempo text ends at its baseline.
                            CHECK(capoTop >= text->y - 0.01f);
                        }
                        else if (text->role == TextRole::SectionLetter || text->role == TextRole::SectionText)
                        {
                            ++sectionItems;
                            CHECK(capoTop >= text->y - 0.01f);
                        }
                    }
                    else if (const auto* glyph = std::get_if<Glyph>(&primitive))
                    {
                        // The note of the tempo mark: a quarter note from its baseline up.
                        if (glyph->codepoint == smufl::kMetNoteQuarterUp)
                            CHECK(capoTop >= glyph->y - 0.01f);
                    }
                    else if (const auto* path = std::get_if<Path>(&primitive))
                    {
                        if (!path->fill) // the box of the section name
                        {
                            const auto box = primitiveInkBounds(primitive);
                            if (box.x < capoRight && box.right() > capoLeft && box.y < capo.y)
                                CHECK(box.bottom() <= capoTop + 0.01f);
                        }
                    }
                }
            CHECK(tempoTexts >= 2); // (a row hands a mark to every segment that it reaches)
            CHECK(sectionItems >= 2);
        }
}

TEST_CASE("Capo: the label, which starts at the left edge of the staff and may reach over bar 1, is clear of everything", "[capo]")
{
    // notation.gp has sections, tempo marks, endings, text and spans on its bars; a synthetic section and tempo on bar 1 as well.
    for (const char* name : {"notation", "multitrack", "techniques"})
    {
        auto score = fixtureModel(name);
        score.tracks[0].capo = 36; // the widest label
        score.tempos.push_back({0, 0.0, 120.0, 2, false});
        score.tempos.push_back({0, 0.25, 100.0, 2, false});
        score.masterBars[0].section = Section{"A", "A long name of the section on the first bar"};
        for (const auto mode : kModes)
            for (const auto layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
            {
                INFO(name);
                INFO(static_cast<int>(mode));
                INFO(static_cast<int>(layoutMode));
                const auto layout = layoutOf(score, mode, layoutMode, 0, layoutMode == LayoutMode::Page ? 300.0 : 900.0);
                const auto labels = capoLabelsOf(layout);
                REQUIRE(labels.size() == 1);
                const Box capo = boxOfText(labels[0]);
                // It does reach over the first bar here (or at least the start of it).
                CHECK(capo.right > layout.systems[0].bars[0].rect.x);

                for (const auto& primitive : layout.systems[0].primitives)
                {
                    if (const auto* text = std::get_if<Text>(&primitive))
                    {
                        if (text->role != TextRole::Capo)
                            CHECK_FALSE(capo.intersects(boxOfText(*text)));
                    }
                    else if (const auto* line = std::get_if<Line>(&primitive))
                    {
                        const float half = 0.5f * line->thickness;
                        const Box box{std::min(line->x1, line->x2) - half, std::min(line->y1, line->y2) - half,
                                      std::max(line->x1, line->x2) + half, std::max(line->y1, line->y2) + half};
                        CHECK_FALSE(capo.intersects(box));
                    }
                    else if (std::holds_alternative<Path>(primitive))
                    {
                        const auto ink = primitiveInkBounds(primitive);
                        CHECK_FALSE(capo.intersects(Box{ink.x, ink.y, ink.right(), ink.bottom()}));
                    }
                    else if (const auto* glyph = std::get_if<Glyph>(&primitive))
                    {
                        // The note of a tempo mark rises from its baseline, which is at or above the top of the capo row.
                        // (A mark further right in a row can sit lower: a bar without a capo row stacks its rows from the staff.)
                        if (glyph->codepoint == smufl::kMetNoteQuarterUp && glyph->x < capo.right)
                            CHECK(capo.top >= glyph->y - 0.01f);
                    }
                }
            }
    }
}

TEST_CASE("Capo: the first system (or the row) gets the height of its row", "[capo]")
{
    const auto score = fixtureModel("multitrack");
    auto without = score;
    without.tracks[0].capo = 0;
    for (const auto mode : kModes)
        for (const auto layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
        {
            INFO(static_cast<int>(mode));
            const auto with = layoutOf(score, mode, layoutMode);
            const auto plain = layoutOf(without, mode, layoutMode);
            CHECK(with.systems[0].bounds.h > plain.systems[0].bounds.h);
            CHECK(with.totalHeight > plain.totalHeight);
            // The staves moved down by the same amount in both staves of Both.
            CHECK(with.systems[0].staffTop > plain.systems[0].staffTop);
        }
}

TEST_CASE("Capo: only the system with the first bar has the extra row", "[capo]")
{
    const auto score = fixtureModel("multitrack");
    auto without = score;
    without.tracks[0].capo = 0;
    const auto with = layoutOf(score, NotationMode::Tab, LayoutMode::Page, 0, 260.0);
    const auto plain = layoutOf(without, NotationMode::Tab, LayoutMode::Page, 0, 260.0);
    REQUIRE(with.systems.size() == plain.systems.size());
    REQUIRE(with.systems.size() >= 2);
    CHECK(with.systems[0].bounds.h > plain.systems[0].bounds.h);
    for (std::size_t s = 1; s < with.systems.size(); ++s)
        CHECK(with.systems[s].bounds.h == Approx(plain.systems[s].bounds.h));
}

// ---------------------------------------------------------------------------------------------
// The pinned header
// ---------------------------------------------------------------------------------------------

TEST_CASE("Pinned header: a page has none, a row has one strip with the width that it says", "[pinned]")
{
    const auto score = fixtureModel("staff");
    for (const auto mode : kModes)
    {
        INFO(static_cast<int>(mode));
        const auto page = layoutOf(score, mode, LayoutMode::Page, 0, 1000.0);
        CHECK_FALSE(page.pinnedHeader.has_value());
        CHECK(page.pinnedHeaderWidth == 0.0f);

        const auto row = layoutOf(score, mode, LayoutMode::Horizontal);
        REQUIRE(row.pinnedHeader.has_value());
        const auto& strip = *row.pinnedHeader;
        CHECK(row.pinnedHeaderWidth > 0.0f);
        CHECK(strip.bounds.x == 0.0f);
        CHECK(strip.bounds.w == Approx(row.pinnedHeaderWidth));
        CHECK(strip.bounds.y == Approx(row.systems[0].bounds.y));
        CHECK(strip.bounds.h == Approx(row.systems[0].bounds.h));
        CHECK(strip.primitives.size() <= strip.primitiveEstimate);
        // Not wider than the start of the row (it holds less: no key signature, no time signature).
        CHECK(row.pinnedHeaderWidth <= row.headerWidth + 0.01f);
    }
}

TEST_CASE("Pinned header: clefs, tuning names and bracket only; no key signature and no time signature", "[pinned]")
{
    auto score = fixtureModel("staff");
    // A key signature in the first bar, in the score that the header must not show it from.
    score.masterBars[0].keySig.accidentalCount = 3;
    for (const auto mode : kModes)
    {
        INFO(static_cast<int>(mode));
        const auto row = layoutOf(score, mode, LayoutMode::Horizontal);
        REQUIRE(row.pinnedHeader.has_value());
        const auto& strip = *row.pinnedHeader;

        // (The row itself has them at its start.)
        if (mode != NotationMode::Tab)
            CHECK(accidentalsIn(row.systems[0]) >= 3);
        std::size_t rowDigits = 0;
        for (const auto& glyph : glyphsOf(row.systems[0]))
            rowDigits += isTimeSigDigit(glyph.codepoint) ? 1 : 0;
        CHECK(rowDigits > 0);

        CHECK(accidentalsIn(strip) == 0);
        for (const auto& glyph : glyphsOf(strip))
            CHECK_FALSE(isTimeSigDigit(glyph.codepoint));

        CHECK(clefsIn(strip) == (mode == NotationMode::Both ? 2u : 1u));
        const auto names = textsOf(strip, TextRole::TuningName);
        CHECK(names.size() == (mode == NotationMode::Standard ? 0u : 6u));
        for (const auto& primitive : strip.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                CHECK((text->role == TextRole::TuningName || text->role == TextRole::Capo));
    }
}

TEST_CASE("Pinned header: the width does not depend on the key or the time signature of any bar", "[pinned]")
{
    const auto base = fixtureModel("staff");
    auto changed = base;
    changed.masterBars[0].keySig.accidentalCount = -5;
    changed.masterBars[0].timeSig.numerator = 12;
    changed.masterBars[0].timeSig.denominator = 8;
    for (std::size_t i = 1; i < changed.masterBars.size(); i += 3)
        changed.masterBars[i].keySig.accidentalCount = 6;
    for (const auto mode : kModes)
    {
        INFO(static_cast<int>(mode));
        const auto a = layoutOf(base, mode, LayoutMode::Horizontal);
        const auto b = layoutOf(changed, mode, LayoutMode::Horizontal);
        REQUIRE(a.pinnedHeader.has_value());
        REQUIRE(b.pinnedHeader.has_value());
        CHECK(a.pinnedHeaderWidth == Approx(b.pinnedHeaderWidth));
        CHECK(a.pinnedHeader->primitives.size() == b.pinnedHeader->primitives.size());
    }
}

TEST_CASE("Pinned header: Both has the bracket and the line that joins the two staves", "[both][pinned]")
{
    const auto row = layoutOf(fixtureModel("staff"), NotationMode::Both, LayoutMode::Horizontal);
    REQUIRE(row.pinnedHeader.has_value());
    const auto& strip = *row.pinnedHeader;
    REQUIRE(strip.staves.size() == 2);
    bool line = false;
    std::size_t hooks = 0;
    bool bracket = false;
    for (const auto& primitive : strip.primitives)
    {
        if (const auto* l = std::get_if<Line>(&primitive))
        {
            line = line || (l->x1 == l->x2 && std::abs(l->y1 - strip.staves[0].top) < 0.01f &&
                            std::abs(l->y2 - strip.staves[1].bottom) < 0.01f);
            bracket = bracket || (l->x1 == l->x2 && l->thickness > 2.0f); // the thick one
        }
        else if (const auto* path = std::get_if<Path>(&primitive))
            hooks += path->fill ? 1 : 0;
    }
    CHECK(line);
    CHECK(bracket);
    CHECK(hooks == 2);
}

TEST_CASE("Pinned header: the capo is written above the top staff, inside the strip", "[capo][pinned]")
{
    auto score = fixtureModel("multitrack");
    for (const auto mode : kModes)
    {
        INFO(static_cast<int>(mode));
        score.tracks[0].capo = 2;
        const auto row = layoutOf(score, mode, LayoutMode::Horizontal);
        REQUIRE(row.pinnedHeader.has_value());
        const auto& strip = *row.pinnedHeader;
        const auto labels = textsOf(strip, TextRole::Capo);
        REQUIRE(labels.size() == 1);
        const Text& label = labels[0];
        CHECK(label.utf8 == "Capo 2");
        CHECK(label.align == TextAlign::Left);
        // Exactly the label of the score (the same place, baseline and size), so nothing moves when the header takes over, and the
        // strip is wider than it, so that the opaque strip covers it completely while the row is scrolled a few pixels.
        const auto bar = capoLabelsOf(row);
        REQUIRE(bar.size() == 1);
        CHECK(label.size == Approx(bar[0].size));
        CHECK(label.x == Approx(bar[0].x));
        CHECK(label.y == Approx(bar[0].y));
        CHECK(label.y < strip.staves.front().top);
        CHECK(strip.bounds.right() > textRight(bar[0]));
        CHECK(strip.bounds.right() >= textRight(label) + 0.5f); // a margin
        CHECK(strip.bounds.w == Approx(row.pinnedHeaderWidth));
        CHECK(textTop(label) >= strip.bounds.y);
        CHECK(label.x >= 0.0f);

        // No capo: no label, and the strip is not wider than with one.
        auto without = score;
        without.tracks[0].capo = 0;
        const auto plain = layoutOf(without, mode, LayoutMode::Horizontal);
        REQUIRE(plain.pinnedHeader.has_value());
        CHECK(textsOf(*plain.pinnedHeader, TextRole::Capo).empty());
        CHECK(row.pinnedHeaderWidth >= plain.pinnedHeaderWidth);

        // A wide label widens the strip (the same width at every scroll position, so a constant) and still fits.
        score.tracks[0].capo = 36;
        const auto wide = layoutOf(score, mode, LayoutMode::Horizontal);
        REQUIRE(wide.pinnedHeader.has_value());
        const auto wideLabels = textsOf(*wide.pinnedHeader, TextRole::Capo);
        REQUIRE(wideLabels.size() == 1);
        CHECK(wide.pinnedHeader->bounds.right() > textRight(wideLabels[0]));
        CHECK(wide.pinnedHeader->bounds.w == Approx(wide.pinnedHeaderWidth));
        CHECK(wide.pinnedHeaderWidth >= row.pinnedHeaderWidth);
    }
}

TEST_CASE("Pinned header: every primitive of the strip lies inside it", "[pinned]")
{
    auto score = fixtureModel("multitrack");
    for (const auto mode : kModes)
    {
        INFO(static_cast<int>(mode));
        const auto row = layoutOf(score, mode, LayoutMode::Horizontal);
        REQUIRE(row.pinnedHeader.has_value());
        const auto& strip = *row.pinnedHeader;
        for (const auto& primitive : strip.primitives)
        {
            if (const auto* line = std::get_if<Line>(&primitive))
            {
                CHECK(std::max(line->x1, line->x2) <= strip.bounds.right() + 0.01f);
                CHECK(std::min(line->x1, line->x2) >= -0.01f);
            }
            else if (const auto* glyph = std::get_if<Glyph>(&primitive))
                CHECK(glyph->x <= strip.bounds.right());
            else if (const auto* text = std::get_if<Text>(&primitive))
                CHECK((text->role != TextRole::Capo || textRight(*text) <= strip.bounds.right() + 0.01f));
        }
    }
}
