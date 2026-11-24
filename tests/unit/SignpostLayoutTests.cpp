// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 7a: the signposts of the score drawn above the staff and on the bar lines: the navigation symbols (Segno, Coda, the
// jump instructions and Fine), the double bar lines of the file and the hidden tempo marks. The placement follows Guitar
// Pro 8 (ds_al_coda.gp and dc_al_fine.gp were compared with its page view).

#include "TestSupport.h"

#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/NotationText.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/TripletFeelMark.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <variant>
#include <vector>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();
constexpr double kUnit = LayoutSettings::kDefaultStaffSpacing;

LayoutSettings settingsFor(double width)
{
    LayoutSettings settings;
    settings.availableWidth = width;
    return settings;
}

LayoutResult mustLayout(const ScoreModel& score, const LayoutSettings& settings)
{
    auto result = layoutScore(score, settings, kMetrics);
    REQUIRE(result.has_value());
    return std::move(*result);
}

ScoreModel loadModel(const std::string& name)
{
    auto loaded = loadFixture(name);
    REQUIRE(loaded.ok());
    return std::move(*loaded.score);
}

/** A guitar score of `count` bars of four quarter notes each (4/4). */
ScoreModel quarterBars(std::size_t count)
{
    ScoreModel score;
    Track track;
    track.name = "Guitar";
    track.instrument = InstrumentKind::Guitar;
    track.tuningMidi = {64, 59, 55, 50, 45, 40};
    track.staves.emplace_back();
    for (std::size_t b = 0; b < count; ++b)
    {
        score.masterBars.emplace_back();
        Bar bar;
        Voice voice;
        for (int i = 0; i < 4; ++i)
        {
            Beat beat;
            beat.start = Rational(i, 4);
            beat.duration = Rational(1, 4);
            beat.noteValue = Rational(1, 4);
            Note note;
            note.string = 3;
            note.fret = i;
            beat.notes.push_back(note);
            voice.beats.push_back(beat);
        }
        bar.voices.push_back(std::move(voice));
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    return score;
}

struct PlacedText
{
    std::string utf8;
    float left = 0.0f;
    float right = 0.0f;
    float y = 0.0f;
    std::size_t system = 0;
};

std::vector<PlacedText> directionTexts(const LayoutResult& layout)
{
    std::vector<PlacedText> out;
    for (std::size_t s = 0; s < layout.systems.size(); ++s)
        for (const auto& primitive : layout.systems[s].primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == TextRole::Direction)
                {
                    REQUIRE(text->align == TextAlign::Left);
                    const float width = kMetrics.serifItalicTextAdvance(text->utf8) * text->size;
                    out.push_back({text->utf8, text->x, text->x + width, text->y, s});
                }
    return out;
}

std::vector<std::string> directionStrings(const LayoutResult& layout)
{
    std::vector<std::string> out;
    for (const auto& text : directionTexts(layout))
        out.push_back(text.utf8);
    return out;
}

std::vector<Glyph> glyphsOf(const LayoutResult& layout, std::uint32_t codepoint)
{
    std::vector<Glyph> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* glyph = std::get_if<Glyph>(&primitive))
                if (glyph->codepoint == codepoint)
                    out.push_back(*glyph);
    return out;
}

const BarLayout& barOf(const LayoutResult& layout, int masterBarIndex)
{
    for (const auto& system : layout.systems)
        for (const auto& bar : system.bars)
            if (bar.masterBarIndex == masterBarIndex)
                return bar;
    FAIL("bar not found");
    return layout.systems.front().bars.front();
}

std::size_t countLines(const LayoutResult& layout)
{
    std::size_t total = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            total += std::holds_alternative<Line>(primitive) ? 1 : 0;
    return total;
}

} // namespace

TEST_CASE("Signposts: ds_al_coda.gp draws the Segno and the Coda over the first beat and the jumps at the end of the bar",
          "[layout][signposts]")
{
    for (const NotationMode notation : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        auto settings = settingsFor(1400.0);
        settings.notation = notation;
        const auto layout = mustLayout(loadModel("ds_al_coda"), settings);
        REQUIRE(layout.systems.size() == 1);

        // Guitar Pro 8 writes "Da Coda" for the jump To Coda.
        CHECK(directionStrings(layout) == std::vector<std::string>{"Da Coda", "D.S. al Coda"});
        const auto segno = glyphsOf(layout, smufl::kSegno);
        const auto coda = glyphsOf(layout, smufl::kCoda);
        REQUIRE(segno.size() == 1);
        REQUIRE(coda.size() == 1);

        // The glyphs stand at the start of their bar (bar 2 and bar 7), a little right of its start.
        const auto texts = directionTexts(layout);
        REQUIRE(texts.size() == 2);
        const auto& bar2 = barOf(layout, 1).rect;
        CHECK(segno[0].x > bar2.x);
        CHECK(segno[0].x < bar2.x + 2.0 * kUnit);
        const auto& bar7 = barOf(layout, 6).rect;
        // (Unless the text of the bar before it reaches there: then it stands right after that text.)
        CHECK(coda[0].x >= std::min(bar7.x + 0.5f * static_cast<float>(kUnit), texts[1].right));
        CHECK(coda[0].x < std::max(bar7.x + 2.0f * static_cast<float>(kUnit), texts[1].right + static_cast<float>(kUnit)));

        // The texts end right before the bar line of their bar (bar 4 and bar 6).
        const auto& bar4 = barOf(layout, 3).rect;
        const auto& bar6 = barOf(layout, 5).rect;
        CHECK(texts[0].right <= bar4.x + bar4.w);
        CHECK(texts[0].right > bar4.x + bar4.w - 0.5 * kUnit);
        CHECK(texts[1].right <= bar6.x + bar6.w);
        CHECK(texts[1].right > bar6.x + bar6.w - 0.5 * kUnit);

        // Glyphs and texts share one baseline, above the tempo mark, above the staff.
        CHECK(segno[0].y == Approx(texts[0].y));
        CHECK(coda[0].y == Approx(texts[1].y));
        const auto tempoNote = glyphsOf(layout, smufl::kMetNoteQuarterUp);
        REQUIRE(tempoNote.size() == 1);
        CHECK(segno[0].y < tempoNote[0].y - 0.5 * kUnit);
        CHECK(coda[0].y + smufl::kCodaBox.swY * -coda[0].size / 4.0f < layout.systems[0].staffTop);
    }
}

TEST_CASE("Signposts: directions.gp (Guitar Pro 8): the texts of all the jumps", "[layout][signposts][fixture]")
{
    // Guitar and bass, 21 bars. Guitar Pro 8 keeps one Segno and one Coda per score: they are both on bar 20.
    const auto score = loadModel("directions");
    REQUIRE(score.masterBars.size() == 21);
    const auto layout = mustLayout(score, settingsFor(1400.0));
    // The texts as Guitar Pro 8 wrote them in its page view.
    CHECK(directionStrings(layout) ==
          std::vector<std::string>{"fine", "Da Capo", "D.C. al Coda", "D.C. al Double Coda", "D.C. al Fine", "Dal Segno",
                                   "D.S. al Coda", "D.S. al Double Coda", "D.S. al Fine", "Dal Segno Segno",
                                   "D.S.S. al Coda", "D.S.S. al Double Coda", "D.S.S. al Fine", "Da Coda", "Da Double Coda"});
    CHECK(glyphsOf(layout, smufl::kSegno).size() == 3); // Segno Segno (bar 2) and Segno (bar 20)
    CHECK(glyphsOf(layout, smufl::kCoda).size() == 3);  // Double Coda (bar 4) and Coda (bar 20)
}

TEST_CASE("Signposts: dc_al_fine.gp writes fine and D.C. al Fine at the end of their bars", "[layout][signposts]")
{
    const auto layout = mustLayout(loadModel("dc_al_fine"), settingsFor(1400.0));
    CHECK(directionStrings(layout) == std::vector<std::string>{"fine", "D.C. al Fine"});
    const auto texts = directionTexts(layout);
    const auto& bar3 = barOf(layout, 2).rect;
    CHECK(texts[0].right <= bar3.x + bar3.w);
    CHECK(texts[0].left > bar3.x);
}

TEST_CASE("Signposts: every target and jump has its symbol", "[layout][signposts]")
{
    const std::vector<DirectionJump> jumps = {
        DirectionJump::DaCapo,         DirectionJump::DaCapoAlCoda,        DirectionJump::DaCapoAlDoubleCoda,
        DirectionJump::DaCapoAlFine,   DirectionJump::DaSegno,             DirectionJump::DaSegnoAlCoda,
        DirectionJump::DaSegnoAlDoubleCoda, DirectionJump::DaSegnoAlFine,  DirectionJump::DaSegnoSegno,
        DirectionJump::DaSegnoSegnoAlCoda, DirectionJump::DaSegnoSegnoAlDoubleCoda, DirectionJump::DaSegnoSegnoAlFine,
        DirectionJump::DaCoda,         DirectionJump::DaDoubleCoda};
    auto score = quarterBars(jumps.size() + 4);
    score.masterBars[0].targets = {DirectionTarget::Segno};
    score.masterBars[1].targets = {DirectionTarget::SegnoSegno};
    score.masterBars[2].targets = {DirectionTarget::Coda};
    score.masterBars[3].targets = {DirectionTarget::DoubleCoda, DirectionTarget::Fine};
    std::vector<std::string> expected = {"fine"};
    for (std::size_t j = 0; j < jumps.size(); ++j)
    {
        score.masterBars[4 + j].jumps = {jumps[j]};
        expected.push_back(jumpLabel(jumps[j]));
    }
    const auto layout = mustLayout(score, settingsFor(900.0));
    CHECK(directionStrings(layout) == expected);
    CHECK(glyphsOf(layout, smufl::kSegno).size() == 3); // Segno Segno is two segni
    CHECK(glyphsOf(layout, smufl::kCoda).size() == 3);  // and Double Coda two codas (as Guitar Pro 8 draws them)
    CHECK(layout.status == LayoutStatus::Ok);

    // Every label is distinct and none is empty.
    std::vector<std::string> labels;
    for (const auto jump : jumps)
        labels.emplace_back(jumpLabel(jump));
    std::sort(labels.begin(), labels.end());
    CHECK(std::adjacent_find(labels.begin(), labels.end()) == labels.end());
    CHECK(std::none_of(labels.begin(), labels.end(), [](const std::string& l) { return l.empty(); }));
}

TEST_CASE("Signposts: crowded symbols are stacked in lines and never overlap in a line", "[layout][signposts]")
{
    // Bars with two targets and two long jump texts each: the targets stack, the texts reach into the bars before them.
    auto score = quarterBars(24);
    for (std::size_t b = 0; b < score.masterBars.size(); ++b)
    {
        score.masterBars[b].targets = {DirectionTarget::Segno, DirectionTarget::Coda};
        score.masterBars[b].jumps = {DirectionJump::DaSegnoSegnoAlDoubleCoda, DirectionJump::DaCapoAlFine};
    }
    for (const double width : {300.0, 600.0, 1200.0})
    {
        CAPTURE(width);
        const auto layout = mustLayout(score, settingsFor(width));
        for (std::size_t s = 0; s < layout.systems.size(); ++s)
        {
            // All the symbols of the system (glyphs by their advance), by their baseline.
            struct Span
            {
                float y;
                float left;
                float right;
            };
            std::vector<Span> spans;
            for (const auto& primitive : layout.systems[s].primitives)
            {
                if (const auto* text = std::get_if<Text>(&primitive); text != nullptr && text->role == TextRole::Direction)
                    spans.push_back({text->y, text->x, text->x + kMetrics.serifItalicTextAdvance(text->utf8) * text->size});
                else if (const auto* glyph = std::get_if<Glyph>(&primitive))
                {
                    if (glyph->codepoint == smufl::kSegno)
                        spans.push_back({glyph->y, glyph->x, glyph->x + glyph->size / 4.0f * smufl::kSegnoBox.advance});
                    else if (glyph->codepoint == smufl::kCoda)
                        spans.push_back({glyph->y, glyph->x, glyph->x + glyph->size / 4.0f * smufl::kCodaBox.advance});
                }
            }
            REQUIRE_FALSE(spans.empty());
            std::vector<float> lines;
            for (const auto& span : spans)
            {
                CHECK(span.right <= layout.pageWidth + 0.01f);
                CHECK(span.left >= layout.systems[s].bars.front().rect.x - 0.01f);
                CHECK(span.y >= layout.systems[s].bounds.y);
                if (std::none_of(lines.begin(), lines.end(), [&](float y) { return std::abs(y - span.y) < 0.01f; }))
                    lines.push_back(span.y);
            }
            CHECK(lines.size() >= 2);
            CHECK(lines.size() <= 4);
            for (const float y : lines)
            {
                std::vector<Span> inLine;
                for (const auto& span : spans)
                    if (std::abs(span.y - y) < 0.01f)
                        inLine.push_back(span);
                std::sort(inLine.begin(), inLine.end(), [](const Span& a, const Span& b) { return a.left < b.left; });
                for (std::size_t i = 1; i < inLine.size(); ++i)
                    CHECK(inLine[i].left >= inLine[i - 1].right - 0.01f);
            }
        }
    }
}

TEST_CASE("Signposts: two targets of one bar stack, the first in the lowest line", "[layout][signposts]")
{
    auto score = quarterBars(3);
    score.masterBars[1].targets = {DirectionTarget::Coda, DirectionTarget::Segno};
    const auto layout = mustLayout(score, settingsFor(900.0));
    const auto segno = glyphsOf(layout, smufl::kSegno);
    const auto coda = glyphsOf(layout, smufl::kCoda);
    REQUIRE(segno.size() == 1);
    REQUIRE(coda.size() == 1);
    CHECK(segno[0].x == Approx(coda[0].x));
    CHECK(segno[0].y < coda[0].y - kUnit); // the Segno above the Coda, as in Guitar Pro 8's directions.gp
}

TEST_CASE("Signposts: only the top track of several draws the navigation symbols", "[layout][signposts][multitrack]")
{
    auto score = loadModel("multitrack");
    REQUIRE(score.tracks.size() >= 2);
    REQUIRE(score.masterBars.size() >= 3);
    score.masterBars[1].targets = {DirectionTarget::Segno};
    score.masterBars[2].jumps = {DirectionJump::DaSegno};
    auto settings = settingsFor(1400.0);
    settings.tracks.push(TrackView{0, NotationMode::Tab});
    settings.tracks.push(TrackView{1, NotationMode::Tab});
    const auto layout = mustLayout(score, settings);
    CHECK(glyphsOf(layout, smufl::kSegno).size() == 1);
    CHECK(directionStrings(layout) == std::vector<std::string>{"Dal Segno"});
}

TEST_CASE("Signposts: the rows above the staff get room for the navigation symbols", "[layout][signposts]")
{
    auto score = quarterBars(2);
    const auto without = mustLayout(score, settingsFor(900.0));
    score.masterBars[0].targets = {DirectionTarget::Segno};
    const auto with = mustLayout(score, settingsFor(900.0));
    CHECK(with.systems[0].bounds.h > without.systems[0].bounds.h);
    // The segno stays inside the system.
    const auto segno = glyphsOf(with, smufl::kSegno);
    REQUIRE(segno.size() == 1);
    CHECK(segno[0].y - segno[0].size / 4.0f * smufl::kSegnoBox.neY >= with.systems[0].bounds.y - 0.01f);
}

TEST_CASE("Signposts: a double bar line of the file ends its bar with two lines", "[layout][signposts]")
{
    auto score = quarterBars(4);
    const auto plain = mustLayout(score, settingsFor(900.0));
    score.masterBars[1].doubleBar = true;
    const auto doubled = mustLayout(score, settingsFor(900.0));
    CHECK(countLines(doubled) == countLines(plain) + 1);

    // The final bar line and a repeat end keep their own look.
    auto last = quarterBars(4);
    last.masterBars[3].doubleBar = true;
    CHECK(countLines(mustLayout(last, settingsFor(900.0))) == countLines(plain));
    auto repeat = quarterBars(4);
    repeat.masterBars[1].repeatEndCount = 2;
    const auto repeatOnly = mustLayout(repeat, settingsFor(900.0));
    repeat.masterBars[1].doubleBar = true;
    CHECK(countLines(mustLayout(repeat, settingsFor(900.0))) == countLines(repeatOnly));
}

TEST_CASE("Signposts: a hidden tempo change has no mark", "[layout][signposts]")
{
    auto score = quarterBars(3);
    score.tempos = {{0, 0.0, 120.0, 2, false, true}, {1, 0.0, 100.0, 2, false, false}, {2, 0.0, 90.0, 2, false, true}};
    const auto layout = mustLayout(score, settingsFor(900.0));
    std::vector<std::string> values;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive); text != nullptr && text->role == TextRole::TempoValue)
                values.push_back(text->utf8);
    CHECK(values == std::vector<std::string>{"= 120", "= 90"});
}

TEST_CASE("Signposts: a tempo mark is written in the unit of the file", "[layout][signposts]")
{
    // Codes 1..5: eighth, quarter, dotted quarter, half, dotted half (bpmQuarter is the tempo in quarter notes).
    auto score = quarterBars(6);
    score.tempos = {{0, 0.0, 70.0, 1, false},  {1, 0.0, 100.0, 2, false}, {2, 0.0, 120.0, 3, false},
                    {3, 0.0, 120.0, 4, false}, {4, 0.0, 120.0, 5, false}, {5, 0.0, 90.0, 9, false}};
    const auto layout = mustLayout(score, settingsFor(1400.0));
    std::vector<std::string> values;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive); text != nullptr && text->role == TextRole::TempoValue)
                values.push_back(text->utf8);
    CHECK(values == std::vector<std::string>{"= 140", "= 100", "= 80", "= 60", "= 40", "= 90"});
    CHECK(glyphsOf(layout, smufl::kMetNote8thUp).size() == 1);
    CHECK(glyphsOf(layout, smufl::kMetNoteQuarterUp).size() == 3); // the quarter, the dotted quarter and the unknown code
    CHECK(glyphsOf(layout, smufl::kMetNoteHalfUp).size() == 2);
    CHECK(glyphsOf(layout, smufl::kMetAugmentationDot).size() == 2);
}

TEST_CASE("Signposts: bar_marks.gp (Guitar Pro 8): triplet feels, double bars and tempo marks", "[layout][signposts][fixture]")
{
    const auto score = loadModel("bar_marks");
    REQUIRE(score.masterBars.size() == 14);
    using F = TripletFeel;
    const std::vector<F> feels = {F::None, F::Triplet8th, F::Triplet16th, F::Dotted8th, F::Dotted16th, F::Scottish8th,
                                  F::Scottish16th, F::None, F::None, F::None, F::None, F::None, F::None, F::None};
    for (std::size_t b = 0; b < 14; ++b)
    {
        CAPTURE(b);
        CHECK(score.masterBars[b].tripletFeel == feels[b]);
        // Guitar Pro 8 stores the double bar line on the bar that it ends (bars 3 and 10).
        CHECK(score.masterBars[b].doubleBar == (b == 2 || b == 9));
    }
    REQUIRE(score.tempos.size() == 7);
    CHECK(score.tempos[5].barIndex == 12);
    CHECK_FALSE(score.tempos[5].visible);

    const auto layout = mustLayout(score, settingsFor(1100.0));
    // A mark where the feel changes: bars 2..7, and bar 8 where it ends; each has "(", "=" and ")".
    std::vector<int> markedBars;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive); text != nullptr && text->role == TextRole::TripletFeel &&
                                                                  text->utf8 == "(")
            {
                for (const auto& bar : system.bars)
                    if (text->x >= bar.rect.x - 0.01f && text->x < bar.rect.x + bar.rect.w)
                        markedBars.push_back(bar.masterBarIndex + 1);
            }
    CHECK(markedBars == std::vector<int>{2, 3, 4, 5, 6, 7, 8});
    // The tempo marks as Guitar Pro 8 shows them; the hidden one of bar 13 is left out.
    std::vector<std::string> values;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* text = std::get_if<Text>(&primitive); text != nullptr && text->role == TextRole::TempoValue)
                values.push_back(text->utf8);
    CHECK(values == std::vector<std::string>{"= 120", "= 140", "= 80", "= 60", "= 40", "= 90"});
}

TEST_CASE("Signposts: the triplet feel marks", "[layout][signposts]")
{
    const auto beamsOf = [](TripletFeel feel) { return tripletFeelMark(feel, 0.55, 1.5, kMetrics).rects.size(); };
    // (straight beams) + (played beams): eighths have one beam, sixteenths two; a stub counts as one.
    CHECK(beamsOf(TripletFeel::None) == 2);
    CHECK(beamsOf(TripletFeel::Triplet8th) == 1);   // a quarter and a flagged eighth: no beam on the right
    CHECK(beamsOf(TripletFeel::Triplet16th) == 4);  // 2 + (1 + a stub)
    CHECK(beamsOf(TripletFeel::Dotted8th) == 3);    // 1 + (1 + a stub)
    CHECK(beamsOf(TripletFeel::Dotted16th) == 5);   // 2 + (2 + a stub)
    CHECK(beamsOf(TripletFeel::Scottish8th) == 3);
    CHECK(beamsOf(TripletFeel::Scottish16th) == 5);
    for (const auto feel : {TripletFeel::None, TripletFeel::Triplet8th, TripletFeel::Triplet16th, TripletFeel::Dotted8th,
                            TripletFeel::Dotted16th, TripletFeel::Scottish8th, TripletFeel::Scottish16th})
    {
        CAPTURE(static_cast<int>(feel));
        const auto mark = tripletFeelMark(feel, 0.55, 1.5, kMetrics);
        REQUIRE(mark.texts.size() == 3);
        CHECK(mark.texts[0].text == "(");
        CHECK(mark.texts[1].text == "=");
        CHECK(mark.texts[2].text == ")");
        CHECK(mark.width > 0.0);
        CHECK(mark.texts[2].x < mark.width);
        // Everything stays inside [0, width] and within the ascent and descent.
        for (const auto& line : mark.lines)
        {
            CHECK(line.x1 >= 0.0);
            CHECK(line.x2 <= mark.width);
            CHECK(std::min(line.y1, line.y2) >= -mark.ascent - 1e-9);
            CHECK(std::max(line.y1, line.y2) <= mark.descent + 1e-9);
        }
        const bool triplet = feel == TripletFeel::Triplet8th || feel == TripletFeel::Triplet16th;
        std::size_t digits = 0;
        for (const auto& glyph : mark.glyphs)
            digits += glyph.codepoint == smufl::kTuplet0 + 3 ? 1 : 0;
        CHECK(digits == (triplet ? 1u : 0u));
    }
}

TEST_CASE("Signposts: the jump texts are measured in the serif italic face", "[layout][signposts]")
{
    FontMetrics metrics = FontMetrics::nominal();
    metrics.serifItalicAdvance.fill(0.4f);
    CHECK(metrics.serifItalicTextAdvance("fine") == Approx(1.6f));
    CHECK(metrics.textAdvance("fine") == Approx(2.0f)); // (the regular face is not affected)
    // Outside printable ASCII the regular face measures.
    CHECK(metrics.serifItalicTextAdvance("\xC3\xA9") == Approx(metrics.textAdvance("\xC3\xA9")));
    // A garbage value is replaced.
    metrics.serifItalicAdvance[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(std::isfinite(metrics.sanitized().serifItalicAdvance[0]));

    // The layout uses those widths: a wider face moves a right-aligned text further left.
    auto score = quarterBars(2);
    score.masterBars[0].jumps = {DirectionJump::DaCapo};
    LayoutSettings settings;
    settings.availableWidth = 900.0;
    const auto narrow = layoutScore(score, settings, metrics);
    metrics.serifItalicAdvance.fill(0.6f);
    const auto wide = layoutScore(score, settings, metrics);
    REQUIRE(narrow.has_value());
    REQUIRE(wide.has_value());
    const auto leftOf = [](const LayoutResult& layout)
    {
        for (const auto& primitive : layout.systems.front().primitives)
            if (const auto* text = std::get_if<Text>(&primitive); text != nullptr && text->role == TextRole::Direction)
                return text->x;
        return 0.0f;
    };
    CHECK(leftOf(*wide) < leftOf(*narrow));
}
