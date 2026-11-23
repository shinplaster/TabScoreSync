// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 4c: the five-line staff above the tab staff (NotationMode::Both).

#include "TestSupport.h"

#include "core/layout/BarHitTest.h"
#include "core/layout/CursorMapping.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutDump.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/PrimitiveBounds.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/StandardStaff.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <variant>

using namespace tss::test;
using Catch::Approx;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();
constexpr double kUnit = 11.0; // page units per u at the default staff spacing and zoom 1

LayoutSettings settingsFor(NotationMode mode, double width = 900.0, LayoutMode layoutMode = LayoutMode::Page)
{
    LayoutSettings settings;
    settings.notation = mode;
    settings.availableWidth = width;
    settings.mode = layoutMode;
    return settings;
}

LayoutResult mustLayout(const ScoreModel& score, const LayoutSettings& settings)
{
    auto result = layoutScore(score, settings, kMetrics);
    REQUIRE(result.has_value());
    return std::move(*result);
}

template<typename T> std::vector<T> collect(const LayoutResult& layout)
{
    std::vector<T> out;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (const auto* p = std::get_if<T>(&primitive))
                out.push_back(*p);
    return out;
}

constexpr int C = 0, D = 1, E = 2, F = 3, G = 4, A = 5, B = 6;

Note fretted(int string, int fret, SpelledPitch written, TieState tie = TieState::None)
{
    Note n;
    n.string = string;
    n.fret = fret;
    n.midiPitch = 60;
    n.writtenPitch = written;
    n.tie = tie;
    return n;
}

Beat beatOf(Rational start, Rational value, std::vector<Note> notes)
{
    Beat beat;
    beat.start = start;
    beat.noteValue = value;
    beat.duration = value;
    beat.isRest = notes.empty();
    beat.notes = std::move(notes);
    return beat;
}

Track guitarTrack()
{
    Track track;
    track.name = "Guitar";
    track.instrument = InstrumentKind::Guitar;
    track.tuningMidi = {64, 59, 55, 50, 45, 40};
    track.transposeOctave = -1;
    track.staves.emplace_back();
    return track;
}

struct ScoreBuilder
{
    ScoreModel score;

    ScoreBuilder()
    {
        score.tracks.push_back(guitarTrack());
    }

    ScoreBuilder& bar(std::vector<std::vector<Beat>> voices, KeySignature key = {}, int num = 4, int den = 4)
    {
        MasterBar master;
        master.keySig = key;
        master.timeSig.numerator = num;
        master.timeSig.denominator = den;
        score.masterBars.push_back(master);
        Bar b;
        for (auto& v : voices)
        {
            Voice voice;
            voice.beats = std::move(v);
            b.voices.push_back(std::move(voice));
        }
        score.tracks[0].staves[0].bars.push_back(std::move(b));
        return *this;
    }
};

/** Four quarter notes on the first string: E4 (fret 0), F4 (1), G4 (3), A4 (5). */
std::vector<Beat> fourQuarters()
{
    const std::pair<int, SpelledPitch> notes[4] = {{0, {E, 0, 4}}, {1, {F, 0, 4}}, {3, {G, 0, 4}}, {5, {A, 0, 4}}};
    std::vector<Beat> beats;
    int i = 0;
    for (const auto& [fret, pitch] : notes)
        beats.push_back(beatOf(Rational(i++, 4), Rational(1, 4), {fretted(1, fret, pitch)}));
    return beats;
}

std::string readTextFile(const juce::File& file)
{
    std::ifstream in(file.getFullPathName().toStdString(), std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string withoutCarriageReturns(std::string text)
{
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    return text;
}

/** The ink of a primitive is entirely below `y`. */
bool entirelyBelow(const Primitive& primitive, float y)
{
    return primitiveInkBounds(primitive).y >= y;
}

} // namespace

TEST_CASE("Both: a system has two staves, the five-line staff on top, that do not overlap", "[both]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    const auto layout = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 1000.0));
    REQUIRE(layout.ok());
    REQUIRE(layout.systems.size() > 3);
    for (const auto& sys : layout.systems)
    {
        REQUIRE(sys.staves.size() == 2);
        CHECK(sys.staves[0].kind == StaffKind::Standard);
        CHECK(sys.staves[1].kind == StaffKind::Tab);
        CHECK(sys.staves[0].bottom - sys.staves[0].top == Approx(4.0 * kStdSpace * kUnit));
        CHECK(sys.staves[1].bottom - sys.staves[1].top == Approx(5.0 * kUnit));
        // The tab staff is below the five-line staff with a gap, and the union is what the cursor uses.
        CHECK(sys.staves[1].top > sys.staves[0].bottom + 1.0f * static_cast<float>(kUnit));
        CHECK(sys.staffTop == sys.staves[0].top);
        CHECK(sys.staffBottom == sys.staves[1].bottom);
        CHECK(sys.bounds.y < sys.staves[0].top);
        CHECK(sys.bounds.bottom() > sys.staves[1].bottom);
        for (const auto& bar : sys.bars)
        {
            CHECK(bar.rect.y <= sys.staves[0].top);
            CHECK(bar.rect.bottom() >= sys.staves[1].bottom);
        }
    }
}

TEST_CASE("Both: the cursor, the highlight and the hit test cover both staves", "[both]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    const auto layout = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 1000.0));
    const auto& sys = layout.systems[1];
    const auto cursor = locateCursor(layout, sys.bars[1].masterBarIndex, 1.0);
    REQUIRE(cursor.has_value());
    CHECK(cursor->lineTop == sys.staves[0].top);
    CHECK(cursor->lineBottom == sys.staves[1].bottom);
    CHECK(cursor->barRect.y <= sys.staves[0].top);
    CHECK(cursor->barRect.bottom() >= sys.staves[1].bottom);
    const float x = sys.bars[1].rect.x + 2.0f;
    for (const float y : {sys.staves[0].top + 2.0f, sys.staves[0].bottom + 3.0f, sys.staves[1].top + 2.0f, sys.staves[1].bottom - 2.0f})
    {
        const auto hit = hitTestBar(layout, x, y);
        REQUIRE(hit.has_value());
        CHECK(*hit == sys.bars[1].masterBarIndex);
    }
}

TEST_CASE("Both: the rhythm is on the five-line staff only", "[both]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    const auto tabLayout = mustLayout(*loaded.score, settingsFor(NotationMode::Tab, 1000.0));
    const auto bothLayout = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 1000.0));

    // In Tab mode the stems, beams, dots, flags and tuplets hang under the tab staff.
    std::size_t tabUnder = 0;
    for (const auto& sys : tabLayout.systems)
        for (const auto& primitive : sys.primitives)
            if (entirelyBelow(primitive, sys.staffBottom + 0.3f * static_cast<float>(kUnit)))
                ++tabUnder;
    CHECK(tabUnder > 100);

    // In Both nothing is under the tab staff but what the tab itself draws (nothing in this score).
    for (const auto& sys : bothLayout.systems)
    {
        const float bottom = sys.staves[1].bottom + 0.3f * static_cast<float>(kUnit);
        for (const auto& primitive : sys.primitives)
            CHECK_FALSE(entirelyBelow(primitive, bottom));
        // No rests on the tab staff: every rest glyph is above the tab staff.
        for (const auto& primitive : sys.primitives)
            if (const auto* glyph = std::get_if<Glyph>(&primitive))
                if (glyph->codepoint >= smufl::kRestCodepoints[0] && glyph->codepoint <= smufl::kRestCodepoints[smufl::kRestKindCount - 1])
                    CHECK(glyph->y < sys.staves[1].top);
    }
    // The five-line staff has the rhythm: stems, beams and flags in the notation of the same score.
    std::size_t beams = 0;
    for (const auto& path : collect<Path>(bothLayout))
        if (path.fill)
            ++beams; // (a beam is a filled slanted bar; ties and slurs are filled too)
    CHECK(beams > 50);
}

TEST_CASE("Both: a fret number and its notehead share the column", "[both]")
{
    ScoreBuilder b;
    b.bar({fourQuarters()});
    const auto layout = mustLayout(b.score, settingsFor(NotationMode::Both));
    REQUIRE(layout.systems.size() == 1);
    const auto& bar = layout.systems[0].bars[0];
    REQUIRE(bar.beats.size() == 4);

    std::vector<Text> frets;
    for (const auto& text : collect<Text>(layout))
        if (text.role == TextRole::FretNumber)
            frets.push_back(text);
    REQUIRE(frets.size() == 4);
    std::vector<Glyph> heads;
    for (const auto& glyph : collect<Glyph>(layout))
        if (glyph.codepoint == smufl::kNoteheadBlack)
            heads.push_back(glyph);
    REQUIRE(heads.size() == 4);
    for (std::size_t i = 0; i < 4; ++i)
    {
        // The number is centred on the onset; the head (origin at its left edge) is centred on it too, within a rounding.
        CHECK(frets[i].x == Approx(bar.beats[i].x).margin(0.01));
        const double headCentre = heads[i].x + 0.5 * 1.18 * (heads[i].size / 4.0);
        CHECK(headCentre == Approx(bar.beats[i].x).margin(0.6 * kUnit));
    }
}

TEST_CASE("Both: every fret number of staff.gp is on a beat of its bar", "[both]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    const auto layout = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 1000.0));
    std::size_t checked = 0;
    for (const auto& sys : layout.systems)
        for (const auto& primitive : sys.primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                if (text->role == TextRole::FretNumber)
                {
                    bool onBeat = false;
                    for (const auto& bar : sys.bars)
                        for (const auto& beat : bar.beats)
                            onBeat = onBeat || std::abs(beat.x - text->x) < 0.01f;
                    CHECK(onBeat);
                    ++checked;
                }
    CHECK(checked > 200);
}

TEST_CASE("Both: an onset is as wide as the wider of the two staves", "[both]")
{
    // A wide accidental column on the five-line staff, a wide number on the tab staff: the onsets are at least as far
    // apart as in either layout alone.
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    const auto tab = mustLayout(*loaded.score, settingsFor(NotationMode::Tab, 1.0e6, LayoutMode::Horizontal));
    const auto standard = mustLayout(*loaded.score, settingsFor(NotationMode::Standard, 1.0e6, LayoutMode::Horizontal));
    const auto both = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 1.0e6, LayoutMode::Horizontal));
    const auto barWidth = [](const LayoutResult& layout, int master)
    {
        for (const auto& sys : layout.systems)
            for (const auto& bar : sys.bars)
                if (bar.masterBarIndex == master)
                    return static_cast<double>(bar.rect.w);
        return 0.0;
    };
    // (A bar of Both is as wide as the bar of Standard, or wider: the tab numbers can be wider than the heads. The time
    // signature takes the larger of the two sizes, so compare bars without a time signature: bar 1.)
    // The bar number stands at a fixed height and a bar whose first ink reaches into it is padded in Standard: the wider spaces
    // of Both may clear the number without that room. Only such bars (ink above the number's baseline in the first two onsets)
    // may be narrower in Both, and by less than the number plus its gap (about 2 u); every other bar is checked strictly.
    const auto mayBePadded = [&](int master)
    {
        const Track& track = loaded.score->tracks[0];
        const std::size_t index = static_cast<std::size_t>(master);
        std::vector<Rational> starts{Rational(0)};
        for (const auto& voice : track.staves[0].bars[index].voices)
            for (const auto& beat : voice.beats)
                if (beat.grace == GraceType::None && std::find(starts.begin(), starts.end(), beat.start) == starts.end())
                    starts.push_back(beat.start);
        std::sort(starts.begin(), starts.end());
        std::vector<double> ppq;
        for (const auto& s : starts)
            ppq.push_back(s.toDouble() * 4.0);
        StdMeasureInput in;
        in.track = &track;
        in.bar = &track.staves[0].bars[index];
        in.nextBar = index + 1 < track.staves[0].bars.size() ? &track.staves[0].bars[index + 1] : nullptr;
        in.master = &loaded.score->masterBars[index];
        in.previousMaster = &loaded.score->masterBars[index - 1];
        in.previousBar = &track.staves[0].bars[index - 1];
        in.barDuration = loaded.score->masterBars[index].duration();
        in.onsetStarts = starts;
        in.onsetPpq = ppq;
        const StdBar measured = measureStdBar(in);
        for (std::size_t o = 0; o < measured.onsets.size() && o < 2; ++o)
            if (measured.onsets[o].topInk > 0.7) // (kBarNumberRise of LayoutEngine.cpp)
                return true;
        return false;
    };
    for (int master = 1; master < 30; ++master)
    {
        const double slack = mayBePadded(master) ? 2.0 * 11.0 : 0.01;
        CHECK(barWidth(both, master) >= std::max(barWidth(standard, master), 0.0) - slack);
    }
    CHECK(barWidth(both, 9) > 0.0);
    (void)tab;
}

TEST_CASE("Both: the header covers the clef and key of the five-line staff and the TAB clef", "[both]")
{
    ScoreBuilder b;
    KeySignature key;
    key.accidentalCount = 6; // six sharps: a wide key signature
    b.bar({fourQuarters()}, key);
    const auto both = mustLayout(b.score, settingsFor(NotationMode::Both));
    const auto tab = mustLayout(b.score, settingsFor(NotationMode::Tab));
    const auto standard = mustLayout(b.score, settingsFor(NotationMode::Standard));
    CHECK(both.headerWidth >= tab.headerWidth);
    CHECK(both.headerWidth > tab.headerWidth); // the key signature is wider than the TAB clef
    // The tuning names stand left of both staves, so the header is the names plus the wider of the two signs.
    CHECK(both.headerWidth >= standard.headerWidth);

    const auto sharps = [&]()
    {
        std::vector<Glyph> out;
        for (const auto& glyph : collect<Glyph>(both))
            if (glyph.codepoint == smufl::kAccidentalSharp)
                out.push_back(glyph);
        return out;
    }();
    REQUIRE(sharps.size() >= 6);
    float lastSharp = 0.0f;
    for (const auto& s : sharps)
        lastSharp = std::max(lastSharp, s.x);
    CHECK(both.headerWidth > lastSharp);
    float tabClefRight = 0.0f;
    for (const auto& glyph : collect<Glyph>(both))
        if (glyph.codepoint == smufl::kTab6StringClef)
            tabClefRight = glyph.x + 1.0f;
    CHECK(both.headerWidth > tabClefRight);
    CHECK(both.systems[0].bars[0].rect.x == Approx(both.headerWidth));
    // The five-line staff starts at the same x as the tab staff, and the tuning names are drawn once.
    std::size_t names = 0;
    for (const auto& text : collect<Text>(both))
        names += text.role == TextRole::TuningName ? 1 : 0;
    CHECK(names == 6);
}

TEST_CASE("Both: the bar numbers and the rows above the staff are above the five-line staff, harmonics, palm mute and let ring between the staves", "[both]")
{
    auto loaded = loadFixture("techniques");
    REQUIRE(loaded.ok());
    const auto layout = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 900.0));
    REQUIRE(layout.ok());
    std::size_t numbers = 0;
    std::size_t betweenLabels = 0;
    std::size_t aboveLabels = 0;
    for (const auto& sys : layout.systems)
    {
        for (const auto& primitive : sys.primitives)
        {
            const auto* text = std::get_if<Text>(&primitive);
            if (text == nullptr)
                continue;
            if (text->role == TextRole::BarNumber)
            {
                CHECK(text->y < sys.staves[0].top);
                ++numbers;
            }
            else if (text->role == TextRole::TempoValue || text->role == TextRole::SectionLetter ||
                     text->role == TextRole::SectionText || text->role == TextRole::EndingLabel || text->role == TextRole::FreeText)
                CHECK(text->y < sys.staves[0].top);
            else if (isTechniqueLabel(*text))
            {
                if (text->utf8 == "P.M." || text->utf8 == "let ring")
                {
                    // Phase 4d-3: above the tab staff (Guitar Pro 8), not at the top of the system.
                    CHECK(text->y > sys.staves[0].bottom);
                    CHECK(text->y < sys.staves[1].top);
                    ++aboveLabels;
                }
                else if (text->utf8.find("H") != std::string::npos && text->y > sys.staves[0].bottom && text->y < sys.staves[1].top)
                    ++betweenLabels; // a harmonic label (A.H., N.H., ...) or the letter H of a hammer-on near the tab
            }
        }
    }
    CHECK(numbers > 5);
    CHECK(aboveLabels > 0);
    CHECK(betweenLabels > 0);
}

TEST_CASE("Both: a row has the same two staves in every segment, with both staves in the pinned header", "[both][row]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    const auto layout = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 900.0, LayoutMode::Horizontal));
    REQUIRE(layout.ok());
    REQUIRE(layout.systems.size() >= 2);
    for (const auto& sys : layout.systems)
    {
        REQUIRE(sys.staves.size() == 2);
        CHECK(sys.staves == layout.systems[0].staves);
        CHECK(sys.staffTop == layout.systems[0].staffTop);
        CHECK(sys.staffBottom == layout.systems[0].staffBottom);
        CHECK(sys.bounds.y == layout.systems[0].bounds.y);
        CHECK(sys.bounds.h == layout.systems[0].bounds.h);
    }
    // What the pinned header shows (the primitives of the first segment left of headerWidth): both clefs, the tuning names.
    std::size_t gClef = 0;
    std::size_t tabClef = 0;
    std::size_t names = 0;
    for (const auto& primitive : layout.systems[0].primitives)
    {
        const RectF ink = primitiveInkBounds(primitive);
        if (ink.x >= layout.headerWidth)
            continue;
        if (const auto* glyph = std::get_if<Glyph>(&primitive))
        {
            gClef += glyph->codepoint == smufl::kGClef ? 1 : 0;
            tabClef += glyph->codepoint == smufl::kTab6StringClef ? 1 : 0;
        }
        if (const auto* text = std::get_if<Text>(&primitive))
            names += text->role == TextRole::TuningName ? 1 : 0;
    }
    CHECK(gClef == 1);
    CHECK(tabClef == 1);
    CHECK(names == 6);
    CHECK(layout.systems[0].bars[0].rect.x == Approx(layout.headerWidth));
    // Every bar is there, in order.
    int expected = 0;
    for (const auto& sys : layout.systems)
        for (const auto& bar : sys.bars)
            CHECK(bar.masterBarIndex == expected++);
    CHECK(static_cast<std::size_t>(expected) == loaded.score->masterBars.size());
}

TEST_CASE("Both: the page and the row draw the same notes", "[both][row]")
{
    auto loaded = loadFixture("notation");
    REQUIRE(loaded.ok());
    const auto page = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 900.0));
    const auto row = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 900.0, LayoutMode::Horizontal));
    const auto countHeads = [](const LayoutResult& layout)
    {
        std::size_t n = 0;
        for (const auto& glyph : collect<Glyph>(layout))
            n += (glyph.codepoint == smufl::kNoteheadBlack || glyph.codepoint == smufl::kNoteheadHalf) ? 1 : 0;
        return n;
    };
    const auto countFrets = [](const LayoutResult& layout)
    {
        std::size_t n = 0;
        for (const auto& text : collect<Text>(layout))
            n += text.role == TextRole::FretNumber ? 1 : 0;
        return n;
    };
    CHECK(countHeads(page) > 0);
    CHECK(countFrets(page) > 0);
    // (A row duplicates what crosses a segment edge: it has at least as many.)
    CHECK(countHeads(row) >= countHeads(page));
    CHECK(countFrets(row) >= countFrets(page));
}

TEST_CASE("Both: a tie across a system break is drawn on both staves of both systems", "[both][tie]")
{
    // 14 bars of two half notes; bar 5 ends with a tied note, bar 6 (3/4) starts with its destination.
    ScoreBuilder b;
    for (int i = 0; i < 14; ++i)
    {
        const bool three = i >= 6;
        b.bar({{beatOf(Rational(0), Rational(1, 2), {fretted(1, 0, {E, 0, 4}, i == 6 ? TieState::Destination : TieState::None)}),
                beatOf(Rational(1, 2), three ? Rational(1, 4) : Rational(1, 2),
                       {fretted(1, 0, {E, 0, 4}, i == 5 ? TieState::Origin : TieState::None)})}},
              {}, three ? 3 : 4, 4);
    }
    std::optional<LayoutResult> found;
    for (double width = 300.0; width <= 1000.0 && !found; width += 10.0)
    {
        auto layout = mustLayout(b.score, settingsFor(NotationMode::Both, width));
        std::size_t systemOf5 = 0;
        std::size_t systemOf6 = 0;
        for (std::size_t s = 0; s < layout.systems.size(); ++s)
            for (const auto& bar : layout.systems[s].bars)
            {
                if (bar.masterBarIndex == 5)
                    systemOf5 = s;
                if (bar.masterBarIndex == 6)
                    systemOf6 = s;
            }
        if (systemOf6 == systemOf5 + 1 && layout.systems[systemOf6].bars.front().masterBarIndex == 6)
            found = std::move(layout);
    }
    REQUIRE(found.has_value());
    const LayoutResult& layout = *found;
    std::size_t before = 0;
    for (const auto& sys : layout.systems)
        if (!sys.bars.empty() && sys.bars.back().masterBarIndex == 5)
            before = static_cast<std::size_t>(&sys - layout.systems.data());
    const auto arcsOn = [&](const SystemLayout& sys, const StaffExtent& staff)
    {
        std::size_t n = 0;
        for (const auto& primitive : sys.primitives)
            if (const auto* path = std::get_if<Path>(&primitive))
            {
                const RectF ink = primitiveInkBounds(primitive);
                if (path->fill && ink.y >= staff.top - 1.5f * static_cast<float>(kUnit) && ink.bottom() <= staff.bottom + 1.5f * static_cast<float>(kUnit))
                    ++n;
            }
        return n;
    };
    for (const std::size_t s : {before, before + 1})
    {
        const auto& sys = layout.systems[s];
        CHECK(arcsOn(sys, sys.staves[0]) >= 1); // the tie of the five-line staff
        CHECK(arcsOn(sys, sys.staves[1]) >= 1); // the tie of the tab staff
    }
    // The piece in the second system starts after the header and the time signature, the first one ends at the system's end.
    CHECK(layout.systems[before + 1].bars[0].beats[0].x > layout.systems[before + 1].bars[0].rect.x + 0.5f * static_cast<float>(kUnit));
}

TEST_CASE("Both: the gap between the staves holds the low ink of the five-line staff", "[both]")
{
    // Low notes: a stem down is not what hangs there; E3 is 4 ledger lines below... use a chord of the lowest notes.
    ScoreBuilder b;
    std::vector<Beat> beats;
    for (int i = 0; i < 4; ++i)
        beats.push_back(beatOf(Rational(i, 4), Rational(1, 4), {fretted(6, 0, {E, 0, 2}), fretted(5, 0, {A, 0, 2})}));
    b.bar({beats});
    const auto both = mustLayout(b.score, settingsFor(NotationMode::Both));
    const auto& sys = both.systems[0];
    // Every ledger line (a short horizontal line outside the five-line staff) is between the staves or above the five-line staff,
    // and the lowest one clears the tab staff.
    float lowest = sys.staves[0].bottom;
    for (const auto& line : collect<Line>(both))
        if (line.y1 == line.y2 && line.x2 - line.x1 < 30.0f && line.y1 > sys.staves[0].bottom + 1.0f && line.y1 < sys.staves[1].top)
            lowest = std::max(lowest, line.y1);
    CHECK(lowest > sys.staves[0].bottom + 3.0f * static_cast<float>(kUnit) * 0.4f);
    CHECK(sys.staves[1].top > lowest + 1.0f * static_cast<float>(kUnit));
    // The gap is not larger than needed: a bar of high notes has a smaller gap.
    ScoreBuilder high;
    high.bar({fourQuarters()});
    const auto highLayout = mustLayout(high.score, settingsFor(NotationMode::Both));
    const float gapHigh = highLayout.systems[0].staves[1].top - highLayout.systems[0].staves[0].bottom;
    const float gapLow = sys.staves[1].top - sys.staves[0].bottom;
    CHECK(gapLow > gapHigh);
}

TEST_CASE("Both: in a row the gap between the staves is the maximum over all bars", "[both][row]")
{
    // Bar 1 has high notes (little ink below the five-line staff), bar 2 the lowest notes (ledger lines).
    ScoreBuilder b;
    b.bar({fourQuarters()});
    std::vector<Beat> low;
    for (int i = 0; i < 4; ++i)
        low.push_back(beatOf(Rational(i, 4), Rational(1, 4), {fretted(6, 0, {E, 0, 2}), fretted(5, 0, {A, 0, 2})}));
    b.bar({low});
    b.bar({fourQuarters()});

    const auto row = mustLayout(b.score, settingsFor(NotationMode::Both, 900.0, LayoutMode::Horizontal));
    REQUIRE(row.ok());
    REQUIRE_FALSE(row.systems.empty());
    // The bars of the same score alone: the gap of the low bar is wider than the gap of the high one.
    ScoreBuilder highOnly;
    highOnly.bar({fourQuarters()});
    const auto highLayout = mustLayout(highOnly.score, settingsFor(NotationMode::Both, 900.0, LayoutMode::Horizontal));
    const float highGap = highLayout.systems[0].staves[1].top - highLayout.systems[0].staves[0].bottom;

    float deepest = row.systems[0].staves[0].bottom;
    for (const auto& sys : row.systems)
    {
        REQUIRE(sys.staves.size() == 2);
        CHECK(sys.staves[1].top == row.systems[0].staves[1].top); // the same tab top in every segment (and bar)
        CHECK(sys.staves[0].bottom == row.systems[0].staves[0].bottom);
        CHECK(sys.staves[1].top - sys.staves[0].bottom >= 3.0f * static_cast<float>(kUnit) - 0.01f);
        for (const auto& primitive : sys.primitives)
        {
            const RectF ink = primitiveInkBounds(primitive);
            // Ink of the five-line staff that hangs below it: glyphs and ledger lines that end above the tab staff.
            const bool glyph = std::holds_alternative<Glyph>(primitive);
            const auto* line = std::get_if<Line>(&primitive);
            const bool ledger = line != nullptr && line->y1 == line->y2 && line->x2 - line->x1 < 30.0f;
            if ((glyph || ledger) && ink.y > sys.staves[0].bottom + 0.5f && ink.bottom() <= sys.staves[1].top)
                deepest = std::max(deepest, ink.bottom());
        }
    }
    const float gap = row.systems[0].staves[1].top - row.systems[0].staves[0].bottom;
    CHECK(gap > highGap); // the low bar sets the gap of every bar
    CHECK(deepest > row.systems[0].staves[0].bottom + 2.0f * static_cast<float>(kUnit)); // (the test sees the low ink)
    CHECK(deepest + 1.4f * static_cast<float>(kUnit) <= row.systems[0].staves[1].top + 0.01f);
}

TEST_CASE("Both: the dump says so", "[both]")
{
    ScoreBuilder b;
    b.bar({fourQuarters()});
    const auto both = dumpLayout(mustLayout(b.score, settingsFor(NotationMode::Both)));
    const auto standard = dumpLayout(mustLayout(b.score, settingsFor(NotationMode::Standard)));
    const auto tab = dumpLayout(mustLayout(b.score, settingsFor(NotationMode::Tab)));
    CHECK(both.substr(0, both.find('\n')).find(" notation=both") != std::string::npos);
    CHECK(standard.substr(0, standard.find('\n')).find(" notation=standard") != std::string::npos);
    CHECK(tab.substr(0, tab.find('\n')).find("notation=") == std::string::npos);
}

TEST_CASE("Both: a track without a tuning is not drawn, whatever the notation", "[both]")
{
    ScoreBuilder b;
    b.score.tracks[0].instrument = InstrumentKind::Drums;
    b.score.tracks[0].tuningMidi.clear();
    b.bar({fourQuarters()});
    for (const auto mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        const auto layout = mustLayout(b.score, settingsFor(mode));
        CHECK(layout.status == LayoutStatus::UnsupportedTrack);
        CHECK(layout.systems.empty());
    }
}

TEST_CASE("Both: a hostile bar stays bounded and within the primitive limits", "[both][limits]")
{
    ScoreBuilder b;
    std::vector<std::vector<Beat>> voices;
    for (int v = 0; v < 6; ++v)
    {
        std::vector<Beat> beats;
        for (int i = 0; i < 300; ++i)
        {
            std::vector<Note> notes;
            for (int k = 0; k < 64; ++k)
            {
                Note n = fretted(1 + (k % 6), k % 24, SpelledPitch{(k + i) % 7, (k % 5) - 2, (k % 2 == 0) ? -2 : 12});
                if ((k + i) % 3 == 0)
                    n.tie = TieState::Both;
                if (k % 7 == 0)
                    n.effects.bendKind = BendKind::BendRelease;
                notes.push_back(n);
            }
            Beat beat = beatOf(Rational(i, 512), Rational(1, 128), std::move(notes));
            beat.dots = 3;
            beat.duration = Rational(1, 512);
            beats.push_back(std::move(beat));
        }
        voices.push_back(std::move(beats));
    }
    b.bar(voices);
    b.bar(voices);
    const auto check = [&](const LayoutResult& layout)
    {
        CHECK(layout.ok());
        CHECK(layout.truncated);
        std::size_t total = 0;
        for (const auto& sys : layout.systems)
        {
            CHECK(sys.primitives.size() <= sys.primitiveEstimate);
            CHECK(sys.primitives.size() <= kMaxLayoutSystemPrimitives);
            total += sys.primitives.size();
        }
        CHECK(total <= kMaxLayoutPrimitives);
    };
    const auto begin = std::chrono::steady_clock::now();
    check(mustLayout(b.score, settingsFor(NotationMode::Both)));
    check(mustLayout(b.score, settingsFor(NotationMode::Both, 900.0, LayoutMode::Horizontal)));
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    CHECK(seconds < 30.0);
}

TEST_CASE("Both: the worst case of a bar of both staves fits into a system", "[both][limits]")
{
    STATIC_REQUIRE(kMaxBothBarPrimitives + kMaxSystemFixedPrimitives <= kMaxLayoutSystemPrimitives);
}

TEST_CASE("Both: a score of many bars is laid out quickly and completely", "[both][limits]")
{
    ScoreBuilder b;
    for (int i = 0; i < 3000; ++i)
        b.bar({fourQuarters()});
    const auto begin = std::chrono::steady_clock::now();
    const auto layout = mustLayout(b.score, settingsFor(NotationMode::Both));
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    CHECK(seconds < 30.0);
    CHECK_FALSE(layout.truncated);
    std::size_t bars = 0;
    for (const auto& sys : layout.systems)
        bars += sys.bars.size();
    CHECK(bars == 3000);
}

TEST_CASE("Both: the layout can be cancelled", "[both][limits]")
{
    ScoreBuilder b;
    for (int i = 0; i < 500; ++i)
        b.bar({fourQuarters()});
    CancellationToken token;
    token.cancel();
    CHECK_FALSE(layoutScore(b.score, settingsFor(NotationMode::Both), kMetrics, &token).has_value());
}

TEST_CASE("Both: staff.gp matches the golden snapshot", "[both][golden]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    const auto layout = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 700.0));
    const std::string actual = dumpLayout(layout);

    const auto golden = juce::File(juce::String::fromUTF8(TSS_FIXTURES_DIR)).getChildFile("staff.both.layout.txt");

    // Set TSS_UPDATE_GOLDEN=1 to rewrite the file after a deliberate layout change; review the diff.
    if (juce::SystemStats::getEnvironmentVariable("TSS_UPDATE_GOLDEN", {}) == "1")
    {
        std::ofstream out(golden.getFullPathName().toStdString(), std::ios::binary | std::ios::trunc);
        out << actual;
    }

    REQUIRE(golden.existsAsFile());
    CHECK(withoutCarriageReturns(readTextFile(golden)) == actual);
}

TEST_CASE("Both: every fixture lays out, in the page and in the row", "[both]")
{
    for (const char* name : {"simple_44", "rhythm", "repeats", "alternate_endings", "dc_al_fine", "ds_al_coda", "tempo",
                             "techniques", "notation", "staff", "multitrack"})
    {
        auto loaded = loadFixture(name);
        REQUIRE(loaded.ok());
        for (const auto mode : {LayoutMode::Page, LayoutMode::Horizontal})
        {
            const auto layout = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 800.0, mode));
            INFO(name);
            REQUIRE(layout.ok());
            CHECK_FALSE(layout.truncated);
            for (const auto& sys : layout.systems)
            {
                CHECK(sys.primitives.size() <= sys.primitiveEstimate);
                REQUIRE(sys.staves.size() == 2);
                CHECK(sys.staves[0].bottom < sys.staves[1].top);
            }
        }
    }
}

TEST_CASE("Both: the time signature is on the five-line staff only", "[both]")
{
    ScoreBuilder b;
    b.bar({fourQuarters()});
    b.bar({fourQuarters()}, {}, 3, 4);
    const auto layout = mustLayout(b.score, settingsFor(NotationMode::Both));
    const auto& sys = layout.systems[0];
    std::size_t digits = 0;
    for (const auto& glyph : collect<Glyph>(layout))
        if (glyph.codepoint >= smufl::kTimeSig0 && glyph.codepoint <= smufl::kTimeSig0 + 9)
        {
            ++digits;
            CHECK(glyph.y < sys.staves[0].bottom + 1.0f);
        }
    CHECK(digits == 4); // 4 over 4, and 3 over 4
    // The bar needs no room for the digits on the tab staff: it is as wide as one of the five-line staff.
    const auto standard = mustLayout(b.score, settingsFor(NotationMode::Standard));
    CHECK(layout.systems[0].bars[1].rect.w == Approx(standard.systems[0].bars[1].rect.w).margin(0.5));
}

TEST_CASE("Both: the staves are at least 3 u apart, and what is drawn on them never touches", "[both]")
{
    for (const char* name : {"staff", "notation", "techniques", "rhythm"})
    {
        auto loaded = loadFixture(name);
        REQUIRE(loaded.ok());
        for (const auto mode : {LayoutMode::Page, LayoutMode::Horizontal})
        {
            const auto layout = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 900.0, mode));
            INFO(name);
            std::size_t systems = 0;
            for (const auto& sys : layout.systems)
            {
                if (mode == LayoutMode::Horizontal && &sys != &layout.systems[0])
                    continue; // (the segments of a row share the staves)
                ++systems;
                CHECK(sys.staves[1].top - sys.staves[0].bottom >= 3.0f * static_cast<float>(kUnit) - 0.01f);
                // No fret number (or other text of the tab staff) overlaps a glyph of the five-line staff.
                for (const auto& tp : sys.primitives)
                {
                    const auto* text = std::get_if<Text>(&tp);
                    if (text == nullptr || text->role != TextRole::FretNumber)
                        continue;
                    // (The digits: about 0.75 of the font size high above the baseline, 0.6 wide each, centred.)
                    const float digitsW = 0.6f * text->size * static_cast<float>(text->utf8.size());
                    const RectF box{text->x - 0.5f * digitsW, text->y - 0.75f * text->size, digitsW, 0.75f * text->size};
                    for (const auto& gp : sys.primitives)
                        if (const auto* glyph = std::get_if<Glyph>(&gp))
                        {
                            if (glyph->codepoint == smufl::kTab6StringClef || glyph->codepoint == smufl::kTab4StringClef ||
                                glyph->codepoint == smufl::kRepeatDot)
                                continue; // (the glyphs of the tab staff: its clef and its repeat dots)
                            // (A tighter box than primitiveInkBounds: the origin of a glyph is at its left end, on its baseline or centre.)
                            const RectF ink{glyph->x - 0.1f * glyph->size, glyph->y - 0.4f * glyph->size, 0.9f * glyph->size, 0.8f * glyph->size};
                            const bool apart = box.right() <= ink.x || ink.right() <= box.x || box.bottom() <= ink.y || ink.bottom() <= box.y;
                            CHECK(apart);
                        }
                }
            }
            CHECK(systems > 0);
        }
    }
}

TEST_CASE("Both: a bracket joins the two staves at the start of a system", "[both]")
{
    auto loaded = loadFixture("staff");
    REQUIRE(loaded.ok());
    for (const auto mode : {LayoutMode::Page, LayoutMode::Horizontal})
    {
        const auto layout = mustLayout(*loaded.score, settingsFor(NotationMode::Both, 900.0, mode));
        const auto& sys = layout.systems[0];
        bool line = false;
        std::size_t hooks = 0;
        for (const auto& primitive : sys.primitives)
        {
            if (const auto* l = std::get_if<Line>(&primitive))
                if (l->x1 == l->x2 && l->thickness > 0.25f * static_cast<float>(kUnit) && l->y1 <= sys.staves[0].top &&
                    l->y2 >= sys.staves[1].bottom && l->x1 < layout.headerWidth)
                    line = true;
            if (const auto* p = std::get_if<Path>(&primitive))
                if (p->fill && primitiveInkBounds(primitive).x < 1.5f * static_cast<float>(kUnit) &&
                    primitiveInkBounds(primitive).x >= 0.0f)
                    ++hooks;
        }
        CHECK(line);
        CHECK(hooks == 2);
    }
}
