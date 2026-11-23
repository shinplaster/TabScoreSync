// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 6c: the percussion staff of the layout (a drum kit drawn on five lines with the heads of its articulations).

#include "TestSupport.h"

#include "core/layout/DynamicMarks.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutDump.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/SmuflMetrics.h"
#include "core/layout/StandardStaff.h"
#include "core/layout/StandardStaffInternal.h"
#include "core/layout/StaffSlots.h"
#include "core/layout/TrackSelection.h"
#include "core/notation/PercussionStaff.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <variant>

using namespace tss::test;
using Catch::Approx;
using namespace tss::core::stdimpl;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();
constexpr double kUnit = 11.0;
constexpr double kSpPx = kStdSpace * kUnit;

LayoutResult mustLayout(const ScoreModel& score, const LayoutSettings& settings)
{
    auto result = layoutScore(score, settings, kMetrics);
    REQUIRE(result.has_value());
    return std::move(*result);
}

LayoutSettings drumSettings(int track, double width = 900.0)
{
    LayoutSettings settings;
    settings.trackIndex = track;
    settings.notation = NotationMode::Standard;
    settings.availableWidth = width;
    return settings;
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

std::vector<Glyph> glyphsOf(const LayoutResult& layout, std::uint32_t codepoint)
{
    std::vector<Glyph> out;
    for (const auto& g : collect<Glyph>(layout))
        if (g.codepoint == codepoint)
            out.push_back(g);
    return out;
}

float yOf(const LayoutResult& layout, int position)
{
    return layout.systems.front().staffTop + static_cast<float>((8 - position) * 0.5 * kSpPx);
}

std::size_t countSlantedLines(const LayoutResult& layout)
{
    std::size_t n = 0;
    for (const auto& line : collect<Line>(layout))
        if (line.x1 != line.x2 && line.y1 != line.y2)
            ++n;
    return n;
}

std::size_t countHorizontalLines(const LayoutResult& layout)
{
    std::size_t n = 0;
    for (const auto& line : collect<Line>(layout))
        if (line.y1 == line.y2)
            ++n;
    return n;
}

std::size_t countRests(const LayoutResult& layout)
{
    std::size_t n = 0;
    for (const auto& g : collect<Glyph>(layout))
        if (g.codepoint >= smufl::kRestWhole && g.codepoint <= smufl::kRest128th)
            ++n;
    return n;
}

DrumArticulation articulation(int staffLine, DrumNotehead head, int midi)
{
    DrumArticulation a;
    a.elementType = "drum";
    a.staffLine = staffLine;
    a.noteheads = {head, head, head};
    a.outputMidi = midi;
    return a;
}

// Articulations of the test kit.
constexpr int kSnare = 0, kHatClosed = 1, kKick = 2, kCrash = 3, kHatOpen = 4, kChina = 5, kGolpe = 6;

/** A one-track score of a drum kit; bars are added with bar(). */
struct DrumScore
{
    ScoreModel score;

    DrumScore()
    {
        Track track;
        track.name = "Drums";
        track.shortName = "dr.";
        track.instrument = InstrumentKind::Drums;
        track.tabCapable = false;
        DrumArticulation snare = articulation(3, DrumNotehead::Black, 38);
        snare.noteheads = {DrumNotehead::Black, DrumNotehead::Half, DrumNotehead::Whole};
        DrumArticulation kick = articulation(7, DrumNotehead::Black, 36);
        kick.noteheads = {DrumNotehead::Black, DrumNotehead::Half, DrumNotehead::Whole};
        track.drumKit = {snare,
                         articulation(-1, DrumNotehead::XBlack, 42),
                         kick,
                         articulation(-2, DrumNotehead::HeavyX, 49),
                         articulation(-1, DrumNotehead::CircleX, 46),
                         articulation(-3, DrumNotehead::HeavyXHat, 52),
                         articulation(-21, DrumNotehead::Null, 62)};
        for (const DrumArticulation& a : track.drumKit)
            track.articulationMidi.push_back(a.outputMidi);
        track.staves.emplace_back();
        score.tracks.push_back(std::move(track));
    }

    DrumScore& bar(std::vector<std::vector<Beat>> voices)
    {
        MasterBar master;
        score.masterBars.push_back(master);
        Bar b;
        b.clef = Clef::Neutral; // (as Guitar Pro writes it for drums)
        for (auto& beats : voices)
        {
            Voice voice;
            voice.beats = std::move(beats);
            b.voices.push_back(std::move(voice));
        }
        score.tracks[0].staves[0].bars.push_back(std::move(b));
        return *this;
    }
};

Note hit(int articulationIndex, const ScoreModel& score)
{
    Note note;
    note.articulation = articulationIndex;
    note.midiPitch = score.tracks[0].drumKit[static_cast<std::size_t>(articulationIndex)].outputMidi;
    return note;
}

Beat quarter(int index, std::vector<Note> notes)
{
    Beat beat;
    beat.start = Rational(index, 4);
    beat.noteValue = Rational(1, 4);
    beat.duration = Rational(1, 4);
    beat.isRest = notes.empty();
    beat.notes = std::move(notes);
    return beat;
}

/** Measures bar `barIndex` of a drum track like the engine does. */
StdBar measureDrumBar(const ScoreModel& score, std::size_t trackIndex, std::size_t barIndex)
{
    const Track& track = score.tracks[trackIndex];
    const Bar& bar = track.staves[0].bars[barIndex];
    std::vector<Rational> starts{Rational(0)};
    for (const auto& voice : bar.voices)
        for (const auto& beat : voice.beats)
            if (beat.grace == GraceType::None && std::find(starts.begin(), starts.end(), beat.start) == starts.end())
                starts.push_back(beat.start);
    std::sort(starts.begin(), starts.end());
    std::vector<double> ppq;
    for (const auto& s : starts)
        ppq.push_back(s.toDouble() * 4.0);
    StdMeasureInput in;
    in.track = &track;
    in.bar = &bar;
    in.nextBar = barIndex + 1 < track.staves[0].bars.size() ? &track.staves[0].bars[barIndex + 1] : nullptr;
    in.master = &score.masterBars[barIndex];
    in.previousMaster = barIndex > 0 ? &score.masterBars[barIndex - 1] : nullptr;
    in.previousBar = barIndex > 0 ? &track.staves[0].bars[barIndex - 1] : nullptr;
    in.barDuration = score.masterBars[barIndex].duration();
    in.onsetStarts = starts;
    in.onsetPpq = ppq;
    in.percussion = true;
    return measureStdBar(in);
}

/** x where the lines of a staff start (the left end of its top line); a large number when the system has none. */
float staffLeftOf(const SystemLayout& system, const StaffExtent& staff)
{
    float left = 1.0e9f;
    for (const auto& primitive : system.primitives)
        if (const auto* line = std::get_if<Line>(&primitive))
            if (line->y1 == line->y2 && std::abs(line->y1 - staff.top) < 0.01f)
                left = std::min(left, std::min(line->x1, line->x2));
    return left;
}

/** The brace or bracket primitives (paths, and vertical lines) that stand left of a staff at its height. */
std::size_t bracketPrimitivesAt(const SystemLayout& system, const StaffExtent& staff)
{
    const float left = staffLeftOf(system, staff);
    std::size_t count = 0;
    for (const auto& primitive : system.primitives)
    {
        if (const auto* line = std::get_if<Line>(&primitive))
        {
            if (line->x1 == line->x2 && line->x1 < left - 0.01f && std::max(line->y1, line->y2) > staff.top &&
                std::min(line->y1, line->y2) < staff.bottom)
                ++count;
        }
        else if (const auto* path = std::get_if<Path>(&primitive))
        {
            // The box of the points of the path (the controls too: the box of a curve lies inside the box of its points).
            float low = 1.0e9f;
            float high = -1.0e9f;
            float right = -1.0e9f;
            const auto touch = [&](float x, float y)
            {
                low = std::min(low, y);
                high = std::max(high, y);
                right = std::max(right, x);
            };
            for (const auto& segment : path->segments)
            {
                if (segment.kind == PathSegmentKind::Close)
                    continue;
                touch(segment.x1, segment.y1);
                if (segment.kind == PathSegmentKind::QuadTo || segment.kind == PathSegmentKind::CubicTo)
                    touch(segment.x2, segment.y2);
                if (segment.kind == PathSegmentKind::CubicTo)
                    touch(segment.x3, segment.y3);
            }
            if (right < left && high > staff.top && low < staff.bottom)
                ++count;
        }
    }
    return count;
}

int drumTrackIndex(const ScoreModel& score)
{
    for (std::size_t t = 0; t < score.tracks.size(); ++t)
        if (score.tracks[t].instrument == InstrumentKind::Drums)
            return static_cast<int>(t);
    return -1;
}

} // namespace

TEST_CASE("Drums: the track can be selected and its layout is a percussion staff", "[drums][layout]")
{
    DrumScore d;
    d.bar({{quarter(0, {hit(kSnare, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    REQUIRE(isDrawableTrack(d.score.tracks[0]));
    const auto slots = staffSlotsFor(d.score, drumSettings(0));
    REQUIRE(slots.size() == 1);
    CHECK(slots[0].kind == StaffKind::Percussion);
    // Whatever the notation mode says there is no tablature of a drum kit.
    for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        LayoutSettings settings = drumSettings(0);
        settings.notation = mode;
        const auto layout = mustLayout(d.score, settings);
        REQUIRE(layout.ok());
        REQUIRE(layout.systems.size() == 1);
        REQUIRE(layout.systems[0].staves.size() == 1);
        CHECK(layout.systems[0].staves[0].kind == StaffKind::Percussion);
        CHECK(layout.stringCount == 0);
        CHECK(dumpLayout(layout).find("notation=percussion") != std::string::npos);
    }
}

TEST_CASE("Drums: the heads of the articulations sit on 8 - StaffLine", "[drums][layout]")
{
    DrumScore d;
    d.bar({{quarter(0, {hit(kSnare, d.score)}), quarter(1, {hit(kHatClosed, d.score)}), quarter(2, {hit(kKick, d.score)}),
            quarter(3, {hit(kHatOpen, d.score)})}});
    const auto layout = mustLayout(d.score, drumSettings(0));
    REQUIRE(layout.ok());

    const auto snare = glyphsOf(layout, smufl::kNoteheadBlack);
    REQUIRE(snare.size() == 2); // the snare and the kick
    CHECK(snare[0].y == Approx(yOf(layout, 5)));
    CHECK(snare[1].y == Approx(yOf(layout, 1)));
    const auto hat = glyphsOf(layout, smufl::kNoteheadXBlack);
    REQUIRE(hat.size() == 1);
    CHECK(hat[0].y == Approx(yOf(layout, 9)));
    const auto open = glyphsOf(layout, smufl::kNoteheadCircleX); // an open hi-hat is the head of the file, no "o"
    REQUIRE(open.size() == 1);
    CHECK(open[0].y == Approx(yOf(layout, 9)));
    // Only heads: no accidentals, no G clef.
    for (std::uint32_t cp = smufl::kAccidentalFlat; cp <= smufl::kAccidentalDoubleFlat; ++cp)
        CHECK(glyphsOf(layout, cp).empty());
    CHECK(glyphsOf(layout, smufl::kGClef).empty());
}

TEST_CASE("Drums: the percussion clef and no key signature at the start of every system", "[drums][layout]")
{
    DrumScore d;
    for (int bar = 0; bar < 12; ++bar)
        d.bar({{quarter(0, {hit(kSnare, d.score)}), quarter(1, {}), quarter(2, {hit(kKick, d.score)}), quarter(3, {})}});
    d.score.masterBars[3].keySig.accidentalCount = 3; // (a key of the file: a percussion staff shows none)
    const auto layout = mustLayout(d.score, drumSettings(0, 500.0));
    REQUIRE(layout.ok());
    REQUIRE(layout.systems.size() >= 2);
    CHECK(glyphsOf(layout, smufl::kUnpitchedPercussionClef1).size() == layout.systems.size());
    CHECK(glyphsOf(layout, smufl::kGClef).empty());
    CHECK(glyphsOf(layout, smufl::kFClef).empty());
    for (std::uint32_t cp = smufl::kAccidentalFlat; cp <= smufl::kAccidentalDoubleFlat; ++cp)
        CHECK(glyphsOf(layout, cp).empty());
    // The clef is centred on the middle line.
    for (const auto& clef : glyphsOf(layout, smufl::kUnpitchedPercussionClef1))
    {
        bool onMiddle = false;
        for (const auto& system : layout.systems)
            if (std::abs(clef.y - (system.staffTop + 2.0f * static_cast<float>(kSpPx))) < 0.01f)
                onMiddle = true;
        CHECK(onMiddle);
    }
}

TEST_CASE("Drums: ledger lines above the staff for a crash and a china", "[drums][layout]")
{
    DrumScore plain;
    plain.bar({{quarter(0, {hit(kSnare, plain.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    DrumScore crash;
    crash.bar({{quarter(0, {hit(kCrash, crash.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    DrumScore china;
    china.bar({{quarter(0, {hit(kChina, china.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const auto base = countHorizontalLines(mustLayout(plain.score, drumSettings(0)));
    const auto crashLayout = mustLayout(crash.score, drumSettings(0));
    const auto chinaLayout = mustLayout(china.score, drumSettings(0));
    CHECK(countHorizontalLines(crashLayout) == base + 1); // crash: position 10, the first ledger line
    CHECK(countHorizontalLines(chinaLayout) == base + 1); // china: position 11, the same line
    const auto heavy = glyphsOf(crashLayout, smufl::kNoteheadHeavyX);
    REQUIRE(heavy.size() == 1);
    CHECK(heavy[0].y == Approx(yOf(crashLayout, 10)));
    const auto hat = glyphsOf(chinaLayout, smufl::kNoteheadHeavyXHat);
    REQUIRE(hat.size() == 1);
    CHECK(hat[0].y == Approx(yOf(chinaLayout, 11)));
}

TEST_CASE("Drums: neighbouring cymbals are displaced to both sides of the stem", "[drums][layout]")
{
    DrumScore d;
    // The closed hi-hat (9) and the crash (10) in one chord.
    d.bar({{quarter(0, {hit(kHatClosed, d.score), hit(kCrash, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const auto layout = mustLayout(d.score, drumSettings(0));
    const auto hat = glyphsOf(layout, smufl::kNoteheadXBlack);
    const auto crash = glyphsOf(layout, smufl::kNoteheadHeavyX);
    REQUIRE(hat.size() == 1);
    REQUIRE(crash.size() == 1);
    CHECK(std::abs(hat[0].x - crash[0].x) > 0.5f * static_cast<float>(kSpPx)); // not on top of each other
    // The same chord with the notes a third apart has no such displacement.
    DrumScore far;
    far.bar({{quarter(0, {hit(kHatClosed, far.score), hit(kChina, far.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const auto farLayout = mustLayout(far.score, drumSettings(0));
    const auto farHat = glyphsOf(farLayout, smufl::kNoteheadXBlack);
    const auto farChina = glyphsOf(farLayout, smufl::kNoteheadHeavyXHat);
    REQUIRE(farHat.size() == 1);
    REQUIRE(farChina.size() == 1);
    // A third apart (9 and 11): the heads share the side of the stem; only their widths differ a little.
    CHECK(std::abs(farHat[0].x - farChina[0].x) < 0.5f * static_cast<float>(kSpPx));
}

TEST_CASE("Drums: a ghost note has parentheses, a flam a slashed grace note, a roll tremolo slashes", "[drums][layout]")
{
    DrumScore plain;
    plain.bar({{quarter(0, {hit(kSnare, plain.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const auto base = mustLayout(plain.score, drumSettings(0));

    DrumScore ghost;
    Note ghostNote = hit(kSnare, ghost.score);
    ghostNote.effects.ghost = true;
    ghost.bar({{quarter(0, {ghostNote}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const auto ghostLayout = mustLayout(ghost.score, drumSettings(0));
    CHECK(collect<Path>(ghostLayout).size() == collect<Path>(base).size() + 2); // the two parentheses

    DrumScore flam;
    Beat grace = quarter(0, {hit(kSnare, flam.score)});
    grace.grace = GraceType::BeforeBeat;
    grace.noteValue = Rational(1, 8);
    grace.duration = Rational(1, 8);
    flam.bar({{grace, quarter(0, {hit(kSnare, flam.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const auto flamLayout = mustLayout(flam.score, drumSettings(0));
    CHECK(countSlantedLines(flamLayout) > countSlantedLines(base)); // the slash across the stem of the grace note
    CHECK(glyphsOf(flamLayout, smufl::kNoteheadBlack).size() == 2);

    DrumScore roll;
    Beat rolled = quarter(0, {hit(kSnare, roll.score)});
    rolled.effects.tremoloSlashes = 2;
    roll.bar({{rolled, quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const auto rollLayout = mustLayout(roll.score, drumSettings(0));
    CHECK(collect<Path>(rollLayout).size() + countSlantedLines(rollLayout) > collect<Path>(base).size() + countSlantedLines(base));
}

TEST_CASE("Drums: a blank head (the golpe) is placed but not drawn", "[drums][layout]")
{
    DrumScore d;
    d.bar({{quarter(0, {hit(kGolpe, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const auto layout = mustLayout(d.score, drumSettings(0));
    REQUIRE(layout.ok());
    CHECK(glyphsOf(layout, smufl::kNoteheadNull).empty());
    // The beat has an onset all the same: the cursor can go there.
    REQUIRE_FALSE(layout.systems[0].bars.empty());
    CHECK(layout.systems[0].bars[0].beats.size() >= 1);
}

TEST_CASE("Drums: the rests of the second voice are not drawn, those of the first stay in the middle", "[drums][layout]")
{
    DrumScore d;
    d.bar({{quarter(0, {hit(kHatClosed, d.score)}), quarter(1, {}), quarter(2, {hit(kHatClosed, d.score)}), quarter(3, {hit(kHatClosed, d.score)})},
           {quarter(0, {hit(kKick, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const auto layout = mustLayout(d.score, drumSettings(0));
    REQUIRE(layout.ok());
    // Two rests of the first voice and two of the second: only the first voice's are drawn.
    CHECK(countRests(layout) == 1);
    const auto quarterRests = glyphsOf(layout, smufl::kRestQuarter);
    REQUIRE(quarterRests.size() == 1);
    CHECK(quarterRests[0].y == Approx(yOf(layout, restBaselinePosition(2, StemDirection::Up, false))));
}

TEST_CASE("Drums: the stem of every beat is the stem Guitar Pro wrote", "[drums][layout][fixture]")
{
    for (const std::string name : {"drums", "band", "multitrack"})
    {
        auto loaded = loadFixture(name);
        REQUIRE(loaded.ok());
        const ScoreModel& score = *loaded.score;
        const int t = drumTrackIndex(score);
        REQUIRE(t >= 0);
        const Track& track = score.tracks[static_cast<std::size_t>(t)];
        std::size_t compared = 0;
        for (std::size_t b = 0; b < track.staves[0].bars.size(); ++b)
        {
            const StdBar measured = measureDrumBar(score, static_cast<std::size_t>(t), b);
            const Bar& bar = track.staves[0].bars[b];
            std::size_t index = 0;
            for (std::size_t v = 0; v < bar.voices.size(); ++v)
                for (std::size_t k = 0; k < bar.voices[v].beats.size(); ++k, ++index)
                {
                    const Beat& beat = bar.voices[v].beats[k];
                    REQUIRE(index < measured.beats.size());
                    const StdBeat& stdBeat = measured.beats[index];
                    if (beat.fileStem == StemHint::None || beat.grace != GraceType::None)
                        continue;
                    ++compared;
                    CAPTURE(name, b, v, k);
                    CHECK(stdBeat.stem == (beat.fileStem == StemHint::Up ? StemDirection::Up : StemDirection::Down));
                }
        }
        CHECK(compared > 0);
    }
}

TEST_CASE("drums.gp lays out on a percussion staff in a page and in a row", "[drums][layout][fixture]")
{
    auto loaded = loadFixture("drums");
    REQUIRE(loaded.ok());
    const int t = drumTrackIndex(*loaded.score);
    REQUIRE(t >= 0);
    for (const bool row : {false, true})
        for (const double zoom : {1.0, 2.0})
        {
            LayoutSettings settings = drumSettings(t);
            settings.zoom = zoom;
            if (row)
                settings.mode = LayoutMode::Horizontal;
            const auto layout = mustLayout(*loaded.score, settings);
            INFO((row ? "row" : "page") << " zoom " << zoom);
            REQUIRE(layout.ok());
            CHECK_FALSE(layout.truncated);
            CHECK(dumpLayout(layout).find("notation=percussion") != std::string::npos);
            for (const auto& system : layout.systems)
            {
                REQUIRE(system.staves.size() == 1);
                CHECK(system.staves[0].kind == StaffKind::Percussion);
                CHECK(system.primitives.size() <= system.primitiveEstimate);
            }
            CHECK_FALSE(glyphsOf(layout, smufl::kUnpitchedPercussionClef1).empty());
            CHECK(glyphsOf(layout, smufl::kGClef).empty());
            if (row)
            {
                REQUIRE(layout.pinnedHeader.has_value());
                bool clef = false;
                for (const auto& primitive : layout.pinnedHeader->primitives)
                    if (const auto* g = std::get_if<Glyph>(&primitive))
                        clef = clef || g->codepoint == smufl::kUnpitchedPercussionClef1;
                CHECK(clef);
            }
        }
}

TEST_CASE("Drums: a drum kit in a drum-only score is the default track", "[drums][layout][fixture]")
{
    auto loaded = loadFixture("drums");
    REQUIRE(loaded.ok());
    const int t = drumTrackIndex(*loaded.score);
    REQUIRE(t >= 0);
    REQUIRE(loaded.score->tracks.size() == 1); // (drums.gp is a score of a drum kit alone)
    CHECK(firstTabTrackIndex(*loaded.score) == t);
    CHECK(resolveTrackIndex(*loaded.score, -1, juce::String()) == t);
    // A drum kit is a track like any other in the list of the tracks.
    CHECK(isDrawableTrackIndex(*loaded.score, t));

    // With a piano after it the piano is still the default (a drum kit is the default only when nothing else can be shown).
    ScoreModel kitThenPiano = *loaded.score;
    Track piano;
    piano.name = "Piano";
    piano.instrument = InstrumentKind::Other;
    piano.tabCapable = false;
    piano.staves.resize(2);
    kitThenPiano.tracks.push_back(piano);
    REQUIRE(kitThenPiano.tracks[static_cast<std::size_t>(t)].instrument == InstrumentKind::Drums);
    CHECK(firstTabTrackIndex(kitThenPiano) == static_cast<int>(kitThenPiano.tracks.size()) - 1);
    CHECK(resolveTrackIndex(kitThenPiano, -1, juce::String()) == static_cast<int>(kitThenPiano.tracks.size()) - 1);
}

TEST_CASE("band.gp: the drum kit is drawn with the other tracks, without a brace", "[drums][layout][fixture]")
{
    auto loaded = loadFixture("band");
    REQUIRE(loaded.ok());
    const ScoreModel& score = *loaded.score;
    const int drums = drumTrackIndex(score);
    REQUIRE(drums >= 0);
    int guitar = -1;
    for (std::size_t i = 0; i < score.tracks.size(); ++i)
        if (isTabTrackIndex(score, static_cast<int>(i)))
        {
            guitar = static_cast<int>(i);
            break;
        }
    REQUIRE(guitar >= 0);

    for (const bool row : {false, true})
    {
        LayoutSettings settings;
        settings.availableWidth = 900.0;
        settings.notation = NotationMode::Standard;
        if (row)
            settings.mode = LayoutMode::Horizontal;
        settings.tracks.push({std::min(guitar, drums), NotationMode::Standard});
        settings.tracks.push({std::max(guitar, drums), NotationMode::Standard});
        const auto layout = mustLayout(score, settings);
        INFO(std::string(row ? "row" : "page"));
        REQUIRE(layout.ok());
        REQUIRE(layout.shownTracks.size() == 2);
        REQUIRE_FALSE(layout.systems.empty());
        const auto& staves = layout.systems.front().staves;
        REQUIRE(staves.size() == 2);
        const std::size_t drumRow = drums < guitar ? 0 : 1;
        CHECK(staves[drumRow].kind == StaffKind::Percussion);
        CHECK(staves[1 - drumRow].kind == StaffKind::Standard);
        CHECK(staves[drumRow].trackIndex == drums);
        CHECK(dumpLayout(layout).find("staves=") != std::string::npos);
        // The short name of the kit is written left of its staff.
        bool named = false;
        for (const auto& primitive : layout.systems.front().primitives)
            if (const auto* text = std::get_if<Text>(&primitive))
                named = named || text->utf8 == score.tracks[static_cast<std::size_t>(drums)].shortName;
        CHECK(named);
        // A drum clef, and no brace or bracket at the height of the drum staff: that is for the grand staff of a piano.
        CHECK(glyphsOf(layout, smufl::kUnpitchedPercussionClef1).size() >= 1);
        CHECK(bracketPrimitivesAt(layout.systems.front(), staves[drumRow]) == 0);
        CHECK(bracketPrimitivesAt(layout.systems.front(), staves[1 - drumRow]) == 0);
    }

    // The method sees a brace where there is one: the piano of band.gp (a grand staff) has it, the drum kit among the same tracks has not.
    int piano = -1;
    for (std::size_t i = 0; i < score.tracks.size(); ++i)
        if (score.tracks[i].staves.size() == 2)
            piano = static_cast<int>(i);
    REQUIRE(piano >= 0);
    LayoutSettings all;
    all.availableWidth = 900.0;
    all.notation = NotationMode::Standard;
    for (std::size_t t = 0; t < score.tracks.size(); ++t)
        all.tracks.push({static_cast<int>(t), NotationMode::Standard});
    const auto layout = mustLayout(score, all);
    REQUIRE(layout.ok());
    const auto& system = layout.systems.front();
    std::size_t pianoBrackets = 0;
    std::size_t drumBrackets = 0;
    for (const StaffExtent& staff : system.staves)
    {
        if (staff.trackIndex == piano)
            pianoBrackets += bracketPrimitivesAt(system, staff);
        if (staff.trackIndex == drums)
            drumBrackets += bracketPrimitivesAt(system, staff);
    }
    CHECK(pianoBrackets > 0);
    CHECK(drumBrackets == 0);
}

TEST_CASE("band.gp: all the tracks at once, the drum kit among them", "[drums][layout][fixture]")
{
    auto loaded = loadFixture("band");
    REQUIRE(loaded.ok());
    const ScoreModel& score = *loaded.score;
    LayoutSettings settings;
    settings.availableWidth = 900.0;
    for (std::size_t t = 0; t < score.tracks.size(); ++t)
        settings.tracks.push({static_cast<int>(t), NotationMode::Standard});
    const auto layout = mustLayout(score, settings);
    REQUIRE(layout.ok());
    CHECK(layout.shownTracks.size() == score.tracks.size());
    std::size_t percussionStaves = 0;
    for (const auto& staff : layout.systems.front().staves)
        percussionStaves += staff.kind == StaffKind::Percussion ? 1 : 0;
    CHECK(percussionStaves == 1);
}

TEST_CASE("Drums: a hostile bar (all the voices, many notes, odd articulations) is bounded", "[drums][layout]")
{
    DrumScore d;
    std::vector<std::vector<Beat>> voices(6);
    for (std::size_t v = 0; v < voices.size(); ++v)
        for (int i = 0; i < 32; ++i)
        {
            Beat beat;
            beat.start = Rational(i, 32);
            beat.noteValue = Rational(1, 32);
            beat.duration = Rational(1, 32);
            for (int a = 0; a < 7; ++a)
                beat.notes.push_back(hit(a, d.score));
            Note odd;
            odd.articulation = 9999 + i; // not in the kit
            odd.midiPitch = i * 5;
            beat.notes.push_back(odd);
            voices[v].push_back(std::move(beat));
        }
    d.bar(std::move(voices));
    for (const bool row : {false, true})
    {
        LayoutSettings settings = drumSettings(0);
        if (row)
            settings.mode = LayoutMode::Horizontal;
        const auto layout = mustLayout(d.score, settings);
        REQUIRE(layout.ok());
        for (const auto& system : layout.systems)
            CHECK(system.primitives.size() <= system.primitiveEstimate);
    }
}

TEST_CASE("Drums: beams are level and a flam has one flag (as Guitar Pro 8 draws them)", "[drums][layout]")
{
    DrumScore d;
    const auto eighth = [&](int index, int articulationIndex)
    {
        Beat beat;
        beat.start = Rational(index, 8);
        beat.noteValue = Rational(1, 8);
        beat.duration = Rational(1, 8);
        beat.notes.push_back(hit(articulationIndex, d.score));
        return beat;
    };
    Beat grace = eighth(2, kSnare);
    grace.grace = GraceType::BeforeBeat;
    grace.noteValue = Rational(1, 32);
    grace.duration = Rational(1, 32);
    // The first voice: a snare (5) and a hi-hat (9) beamed together, then two hi-hats with a 32nd grace note; the second voice a kick.
    std::vector<Beat> upper{eighth(0, kSnare), eighth(1, kHatClosed), grace, eighth(2, kHatClosed), eighth(3, kHatClosed)};
    std::vector<Beat> lower{quarter(0, {hit(kKick, d.score)}), quarter(1, {hit(kKick, d.score)}), quarter(2, {}), quarter(3, {})};
    d.bar({upper, lower});
    const StdBar measured = measureDrumBar(d.score, 0, 0);
    REQUIRE(measured.percussion);
    REQUIRE(measured.beams.size() >= 1);
    for (const StdBeamGroup& group : measured.beams)
    {
        REQUIRE(group.members.size() >= 2);
        const double end = measured.beats[group.members.front()].stemEnd;
        for (const std::size_t m : group.members)
            CHECK(measured.beats[m].stemEnd == Approx(end)); // a level beam: every stem ends at the same height
    }
    bool sawGrace = false;
    for (const StdBeat& beat : measured.beats)
        if (beat.grace != GraceType::None)
        {
            sawGrace = true;
            CHECK(beat.level == 1);
        }
    CHECK(sawGrace);
}

TEST_CASE("Drums: the accent stands beyond the stem, above an up stem and below a down stem", "[drums][layout]")
{
    DrumScore d;
    const auto note = [&](int articulationIndex, bool accent, bool marcato = false)
    {
        Note n = hit(articulationIndex, d.score);
        n.effects.accent = accent;
        n.effects.heavyAccent = marcato;
        return n;
    };
    const auto sixteenth = [&](int index, Note n)
    {
        Beat beat;
        beat.start = Rational(index, 16);
        beat.noteValue = Rational(1, 16);
        beat.duration = Rational(1, 16);
        beat.notes.push_back(std::move(n));
        return beat;
    };
    // Voice 1: one beamed group of four 16ths with accents on two of them and a marcato on a third, then a quarter with an
    // accent (a flag-less stem); voice 2: a kick with an accent (the stem down).
    std::vector<Beat> upper{sixteenth(0, note(kHatClosed, true)), sixteenth(1, note(kHatClosed, false)),
                            sixteenth(2, note(kSnare, false, true)), sixteenth(3, note(kHatClosed, true)),
                            quarter(1, {note(kSnare, true)}), quarter(2, {}), quarter(3, {})};
    std::vector<Beat> lower{quarter(0, {note(kKick, true)}), quarter(1, {}), quarter(2, {}), quarter(3, {})};
    d.bar({upper, lower});
    const StdBar measured = measureDrumBar(d.score, 0, 0);
    std::size_t checked = 0;
    for (const StdBeat& beat : measured.beats)
    {
        ArticSymbol symbols[4];
        const std::size_t count = articulationSymbols(beat, symbols, true);
        for (std::size_t k = 0; k < count; ++k)
        {
            ++checked;
            if (beat.stem == StemDirection::Up)
                CHECK(symbols[k].bottom >= spOf(beat.stemEnd) + kStemAccentGapSp - 0.01); // above the end of the stem (the beam)
            else
                CHECK(symbols[k].top <= spOf(beat.stemEnd) - kStemAccentGapSp + 0.01);
        }
    }
    CHECK(checked == 5);
    // Every member of the beamed group has its accent at one height.
    REQUIRE(measured.beams.size() >= 1);
    double height = 0.0;
    bool first = true;
    for (const std::size_t m : measured.beams[0].members)
    {
        ArticSymbol symbols[4];
        if (articulationSymbols(measured.beats[m], symbols, true) == 0)
            continue;
        if (first)
            height = symbols[0].yBaseline;
        first = false;
        CHECK(symbols[0].yBaseline == Approx(height));
    }
    // The ink above and below is counted: the bar reaches as far as its highest accent.
    double highest = 0.0;
    for (const StdBeat& beat : measured.beats)
    {
        ArticSymbol symbols[4];
        const std::size_t count = articulationSymbols(beat, symbols, true);
        for (std::size_t k = 0; k < count; ++k)
            highest = std::max(highest, symbols[k].top);
    }
    CHECK(measured.inkAbove >= (highest - 4.0) * kStdSpace - 1.0e-6);

    // In the layout: no accent or marcato inside the staff (they used to sit on the kick, under the heads).
    const auto layout = mustLayout(d.score, drumSettings(0));
    REQUIRE(layout.ok());
    const float top = layout.systems[0].staffTop;
    const float bottom = layout.systems[0].staffBottom;
    std::size_t drawn = 0;
    for (const std::uint32_t cp : {smufl::kArticAccentAbove, smufl::kArticAccentBelow, smufl::kArticMarcatoAbove, smufl::kArticMarcatoBelow})
        for (const auto& glyph : glyphsOf(layout, cp))
        {
            ++drawn;
            CHECK((glyph.y < top || glyph.y > bottom));
        }
    CHECK(drawn == 5);
    // Down stem: the "below" form of the glyph.
    CHECK(glyphsOf(layout, smufl::kArticAccentBelow).size() == 1);
    CHECK(glyphsOf(layout, smufl::kArticMarcatoAbove).size() == 1);

    // Another staff keeps its accents where they were: opposite the stem, outside the staff. The same beat on a drum staff has it
    // beyond the stem.
    StdBeat beat;
    beat.hasStem = true;
    beat.stem = StemDirection::Up;
    beat.stemEnd = 16.0; // steps
    beat.articulations = StdArtic::kAccent;
    StdNote head;
    head.position = 5;
    head.headLeft = 0.0;
    head.headWidth = 1.0;
    beat.notes.push_back(head);
    ArticSymbol other[4];
    REQUIRE(articulationSymbols(beat, other, false) == 1);
    CHECK(other[0].codepoint == smufl::kArticAccentBelow); // (an up stem: the accent is below, outside the staff)
    CHECK(other[0].yBaseline == Approx(-kArticOutsideSp));
    ArticSymbol drum[4];
    REQUIRE(articulationSymbols(beat, drum, true) == 1);
    CHECK(drum[0].codepoint == smufl::kArticAccentAbove);
    CHECK(drum[0].yBaseline == Approx(spOf(beat.stemEnd) + kStemAccentGapSp));
    // The end of the stem that is drawn is what counts: a different value moves the accent with it.
    ArticSymbol moved[4];
    REQUIRE(articulationSymbols(beat, moved, true, 20.0) == 1);
    CHECK(moved[0].yBaseline == Approx(spOf(20.0) + kStemAccentGapSp));
}

TEST_CASE("Drums: a beam runs across the rests of its group, not across a longer note or a segment", "[drums][layout]")
{
    DrumScore d;
    const auto sixteenth = [&](int index, bool rest)
    {
        Beat beat;
        beat.start = Rational(index, 16);
        beat.noteValue = Rational(1, 16);
        beat.duration = Rational(1, 16);
        if (!rest)
            beat.notes.push_back(hit(kHatClosed, d.score));
        beat.isRest = rest;
        return beat;
    };
    // Beat 1: note, rest, note, note. Beat 2: rest, note, note, note. Beat 3: note, note, note, rest. Beat 4: a lone note and rests.
    std::vector<Beat> upper;
    const bool pattern[16] = {false, true, false, false, true, false, false, false, false, false, false, true, false, true, true, true};
    for (int i = 0; i < 16; ++i)
        upper.push_back(sixteenth(i, pattern[i]));
    std::vector<Beat> lower{quarter(0, {hit(kKick, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})};
    d.bar({upper, lower});
    const StdBar measured = measureDrumBar(d.score, 0, 0);
    // The groups: [note, (rest), note, note], [note, note, note], [note, note, note] and the lone note of beat 4 has a flag.
    REQUIRE(measured.beams.size() == 3);
    CHECK(measured.beams[0].members.size() == 3);
    CHECK(measured.beams[1].members.size() == 3);
    CHECK(measured.beams[2].members.size() == 3);
    for (const StdBeat& beat : measured.beats)
        if (beat.rest && beat.voice == 0)
            CHECK_FALSE(beat.beamed); // (a rest is never a member of a group)
    for (const StdBeamGroup& group : measured.beams)
        for (const std::size_t m : group.members)
            CHECK_FALSE(measured.beats[m].rest);
    // The first group spans the rest: its first and last members are 3 sixteenths apart.
    const StdBeat& a = measured.beats[measured.beams[0].members.front()];
    const StdBeat& b = measured.beats[measured.beams[0].members.back()];
    CHECK((b.start - a.start) == Rational(3, 16));
}

TEST_CASE("Drums: every member of a beamed group has one stem end (the level beam the accent is placed on)", "[drums][layout][fixture]")
{
    for (const std::string name : {"drums", "band", "multitrack"})
    {
        auto loaded = loadFixture(name);
        REQUIRE(loaded.ok());
        const int t = drumTrackIndex(*loaded.score);
        REQUIRE(t >= 0);
        const Track& track = loaded.score->tracks[static_cast<std::size_t>(t)];
        std::size_t groups = 0;
        for (std::size_t b = 0; b < track.staves[0].bars.size(); ++b)
        {
            const StdBar measured = measureDrumBar(*loaded.score, static_cast<std::size_t>(t), b);
            for (const StdBeamGroup& group : measured.beams)
            {
                ++groups;
                for (const std::size_t m : group.members)
                    CHECK(measured.beats[m].stemEnd == Approx(measured.beats[group.members.front()].stemEnd));
            }
        }
        CHECK(groups > 0);
    }
}

// ---------------------------------------------------------------------------------------------
// Dynamics of the voices of a drum staff
// ---------------------------------------------------------------------------------------------

namespace
{

/** The dynamic glyphs of a layout (the ppp ... fff of the SMuFL table) with their codepoint index (0 = ppp ... 7 = fff). */
struct DynamicGlyph
{
    int which = 0;
    float x = 0.0f;
    float y = 0.0f;
};

std::vector<DynamicGlyph> dynamicGlyphsOf(const LayoutResult& layout)
{
    std::vector<DynamicGlyph> out;
    for (const auto& g : collect<Glyph>(layout))
        for (std::size_t i = 0; i < smufl::kDynamicCodepoints.size(); ++i)
            if (g.codepoint == smufl::kDynamicCodepoints[i])
                out.push_back({static_cast<int>(i), g.x, g.y});
    return out;
}

Beat dynamicBeat(int index, int perBar, Dynamic dynamic, Note note)
{
    Beat beat;
    beat.start = Rational(index, perBar);
    beat.noteValue = Rational(1, perBar);
    beat.duration = Rational(1, perBar);
    beat.dynamic = dynamic;
    beat.notes.push_back(std::move(note));
    return beat;
}

} // namespace

TEST_CASE("Drums: the first voice's dynamic is above the staff and the second voice's below it where they differ", "[drums][layout][dynamics]")
{
    DrumScore d;
    // Bar 1: the voices differ at the first onset (MF over F) and at nothing else; bar 2: the voices agree (F) at the first onset, where
    // the first voice changes; bar 3: the second voice changes alone.
    std::vector<Beat> upper1{dynamicBeat(0, 4, Dynamic::MF, hit(kHatClosed, d.score)), dynamicBeat(1, 4, Dynamic::MF, hit(kHatClosed, d.score)),
                             dynamicBeat(2, 4, Dynamic::MF, hit(kHatClosed, d.score)), dynamicBeat(3, 4, Dynamic::MF, hit(kHatClosed, d.score))};
    std::vector<Beat> lower1{dynamicBeat(0, 2, Dynamic::F, hit(kKick, d.score)), dynamicBeat(1, 2, Dynamic::F, hit(kKick, d.score))};
    d.bar({upper1, lower1});
    std::vector<Beat> upper2{dynamicBeat(0, 4, Dynamic::F, hit(kHatClosed, d.score)), dynamicBeat(1, 4, Dynamic::F, hit(kHatClosed, d.score)),
                             dynamicBeat(2, 4, Dynamic::F, hit(kHatClosed, d.score)), dynamicBeat(3, 4, Dynamic::F, hit(kHatClosed, d.score))};
    std::vector<Beat> lower2{dynamicBeat(0, 2, Dynamic::F, hit(kKick, d.score)), dynamicBeat(1, 2, Dynamic::F, hit(kKick, d.score))};
    d.bar({upper2, lower2});
    std::vector<Beat> upper3{dynamicBeat(0, 4, Dynamic::F, hit(kHatClosed, d.score)), dynamicBeat(1, 4, Dynamic::F, hit(kHatClosed, d.score)),
                             dynamicBeat(2, 4, Dynamic::F, hit(kHatClosed, d.score)), dynamicBeat(3, 4, Dynamic::F, hit(kHatClosed, d.score))};
    std::vector<Beat> lower3{dynamicBeat(0, 2, Dynamic::P, hit(kKick, d.score)), dynamicBeat(1, 2, Dynamic::P, hit(kKick, d.score))};
    d.bar({upper3, lower3});

    const auto layout = mustLayout(d.score, drumSettings(0, 1500.0));
    REQUIRE(layout.ok());
    REQUIRE(layout.systems.size() == 1);
    const auto& system = layout.systems[0];
    const auto glyphs = dynamicGlyphsOf(layout);
    int above = 0;
    int below = 0;
    for (const DynamicGlyph& g : glyphs)
        (g.y < system.staffTop ? above : below) += 1;
    // Bar 1: mf above, f below. Bar 2: one f (the voices agree), below. Bar 3: p below (the first voice's f does not change and
    // the second voice's p shows alone).
    REQUIRE(glyphs.size() == 4);
    CHECK(above == 1);
    CHECK(below == 3);
    for (const DynamicGlyph& g : glyphs)
    {
        if (g.y < system.staffTop)
        {
            CHECK(g.which == static_cast<int>(Dynamic::MF));
            CHECK(g.x < system.bars[0].rect.x + system.bars[0].rect.w); // in the first bar
            CHECK(g.y >= system.bounds.y);                              // inside the band of its system
        }
        else
            CHECK(g.y > system.staffBottom);
    }
    // The two markings of the first onset are at one x (centred on the onset).
    const auto mf = std::find_if(glyphs.begin(), glyphs.end(), [](const DynamicGlyph& g) { return g.which == static_cast<int>(Dynamic::MF); });
    const auto f = std::find_if(glyphs.begin(), glyphs.end(), [&](const DynamicGlyph& g) { return g.which == static_cast<int>(Dynamic::F) && g.x < system.bars[0].rect.x + system.bars[0].rect.w; });
    REQUIRE(mf != glyphs.end());
    REQUIRE(f != glyphs.end());
    const float centreMf = mf->x + 0.5f * (smufl::kDynamicBoxes[static_cast<std::size_t>(Dynamic::MF)].width() + 2 * smufl::kDynamicBoxes[static_cast<std::size_t>(Dynamic::MF)].swX) * static_cast<float>(kStdSpace * kUnit);
    const float centreF = f->x + 0.5f * (smufl::kDynamicBoxes[static_cast<std::size_t>(Dynamic::F)].width() + 2 * smufl::kDynamicBoxes[static_cast<std::size_t>(Dynamic::F)].swX) * static_cast<float>(kStdSpace * kUnit);
    CHECK(centreMf == Approx(centreF).margin(0.5));

    // The same bar on a staff of another instrument (the voices of a guitar): the dynamics stay below, as they were.
    ScoreModel guitar;
    {
        Track track;
        track.name = "Guitar";
        track.instrument = InstrumentKind::Guitar;
        track.tuningMidi = {64, 59, 55, 50, 45, 40};
        track.staves.emplace_back();
        guitar.tracks.push_back(std::move(track));
        guitar.masterBars.emplace_back();
        Bar bar;
        Voice v1;
        Voice v2;
        const auto pitchedNote = [](int fret)
        {
            Note n;
            n.string = 3;
            n.fret = fret;
            n.midiPitch = 55 + fret;
            n.writtenPitch = SpelledPitch{4, 0, 4};
            return n;
        };
        for (int i = 0; i < 4; ++i)
            v1.beats.push_back(dynamicBeat(i, 4, Dynamic::MF, pitchedNote(i)));
        for (int i = 0; i < 2; ++i)
            v2.beats.push_back(dynamicBeat(i, 2, Dynamic::F, pitchedNote(5 + i)));
        bar.voices.push_back(std::move(v1));
        bar.voices.push_back(std::move(v2));
        guitar.tracks[0].staves[0].bars.push_back(std::move(bar));
    }
    LayoutSettings settings;
    settings.availableWidth = 900.0;
    settings.notation = NotationMode::Standard;
    const auto other = mustLayout(guitar, settings);
    REQUIRE(other.ok());
    const auto otherGlyphs = dynamicGlyphsOf(other);
    REQUIRE_FALSE(otherGlyphs.empty());
    for (const DynamicGlyph& g : otherGlyphs)
        CHECK(g.y > other.systems[0].staffBottom); // (the markings of every staff but a drum staff hang below it)
}

TEST_CASE("drums.gp: the dynamics of bar 1 are mf above the staff and f below it", "[drums][layout][fixture][dynamics]")
{
    auto loaded = loadFixture("drums");
    REQUIRE(loaded.ok());
    const int t = drumTrackIndex(*loaded.score);
    REQUIRE(t >= 0);
    const Track& track = loaded.score->tracks[static_cast<std::size_t>(t)];
    // The preconditions are in the file: two voices in the first bar that begin with different dynamics.
    const Bar& first = track.staves[0].bars[0];
    REQUIRE(first.voices.size() >= 2);
    REQUIRE_FALSE(first.voices[0].beats.empty());
    REQUIRE_FALSE(first.voices[1].beats.empty());
    const Dynamic upper = first.voices[0].beats.front().dynamic;
    const Dynamic lower = first.voices[1].beats.front().dynamic;
    REQUIRE(upper != lower);

    const auto layout = mustLayout(*loaded.score, drumSettings(t, 1500.0));
    REQUIRE(layout.ok());
    const auto& system = layout.systems[0];
    const auto& bar = system.bars[0];
    const float barRight = bar.rect.x + bar.rect.w;
    const DynamicGlyph* above = nullptr;
    const DynamicGlyph* below = nullptr;
    const auto glyphs = dynamicGlyphsOf(layout);
    for (const DynamicGlyph& g : glyphs)
    {
        if (g.x > barRight || g.y > system.bounds.bottom())
            continue;
        if (g.y < system.staffTop && g.which == static_cast<int>(upper))
            above = &g;
        if (g.y > system.staffBottom && g.which == static_cast<int>(lower))
            below = &g;
    }
    REQUIRE(above != nullptr);
    REQUIRE(below != nullptr);
    CHECK(above->y >= system.bounds.y);
    CHECK(above->y < system.staffTop);
    CHECK(below->y > system.staffBottom);

    // Everywhere in the score: what is above the staff is a first-voice marking at an onset where another voice has a different one.
    const auto marks = findShownDynamics(track);
    std::size_t expectedAbove = 0;
    for (std::size_t b = 0; b < track.staves[0].bars.size(); ++b)
    {
        const Bar& bb = track.staves[0].bars[b];
        if (bb.voices.empty())
            continue;
        for (std::size_t i = 0; i < bb.voices[0].beats.size(); ++i)
        {
            const Beat& beat = bb.voices[0].beats[i];
            if (beat.notes.empty() || !marks[b].isShown(0, i))
                continue;
            bool differs = false;
            for (std::size_t v = 1; v < bb.voices.size(); ++v)
                for (const Beat& other : bb.voices[v].beats)
                    if (other.start == beat.start && !other.notes.empty() && other.grace == GraceType::None)
                    {
                        differs = other.dynamic != beat.dynamic;
                        v = bb.voices.size();
                        break;
                    }
            expectedAbove += differs ? 1 : 0;
        }
    }
    std::size_t actualAbove = 0;
    for (const DynamicGlyph& g : glyphs)
        for (const auto& s : layout.systems)
            if (g.y >= s.bounds.y && g.y < s.staffTop)
                ++actualAbove;
    CHECK(actualAbove == expectedAbove);
    CHECK(expectedAbove >= 1);
}

TEST_CASE("Drums: the dynamics row above the staff makes room in a row layout and between the tracks", "[drums][layout][fixture][dynamics]")
{
    auto loaded = loadFixture("drums");
    REQUIRE(loaded.ok());
    const int t = drumTrackIndex(*loaded.score);
    REQUIRE(t >= 0);
    LayoutSettings settings = drumSettings(t, 1500.0);
    settings.mode = LayoutMode::Horizontal;
    const auto row = mustLayout(*loaded.score, settings);
    REQUIRE(row.ok());
    const auto glyphs = dynamicGlyphsOf(row);
    std::size_t above = 0;
    for (const DynamicGlyph& g : glyphs)
    {
        if (g.y < row.systems.front().staffTop)
        {
            ++above;
            CHECK(g.y >= row.systems.front().bounds.y);
        }
        else
            CHECK(g.y > row.systems.front().staffBottom);
    }
    CHECK(above >= 1);

    // band.gp: the guitar, the bass and the drum kit together: the mf above the drum staff does not run into the staff above it.
    auto band = loadFixture("band");
    REQUIRE(band.ok());
    LayoutSettings all;
    all.availableWidth = 900.0;
    all.notation = NotationMode::Standard;
    for (std::size_t i = 0; i < band.score->tracks.size(); ++i)
        all.tracks.push({static_cast<int>(i), NotationMode::Standard});
    const auto layout = mustLayout(*band.score, all);
    REQUIRE(layout.ok());
    const auto& system = layout.systems.front();
    // The staff above the drum staff and the drum staff itself.
    const int drums = drumTrackIndex(*band.score);
    REQUIRE(drums >= 1);
    float upperBottom = -1.0f;
    float drumTop = -1.0f;
    for (const StaffExtent& staff : system.staves)
    {
        if (staff.trackIndex == drums)
            drumTop = staff.top;
        else if (staff.trackIndex < drums)
            upperBottom = std::max(upperBottom, staff.bottom);
    }
    REQUIRE(upperBottom > 0.0f);
    REQUIRE(drumTop > upperBottom);
    // Markings that stand at one x between the two staves (the f under the staff above and the mf over the drum staff) are at least
    // a staff space and a half apart, glyph box to glyph box.
    const float spPx = static_cast<float>(kSpPx);
    std::vector<DynamicGlyph> between;
    for (const DynamicGlyph& g : dynamicGlyphsOf(layout))
        if (g.y > upperBottom && g.y < drumTop + 3.0f * spPx)
            between.push_back(g);
    std::size_t pairs = 0;
    for (const DynamicGlyph& a : between)
        for (const DynamicGlyph& b : between)
            if (b.y > a.y && std::abs(a.x - b.x) < 2.0f * spPx && a.y < drumTop - 4.0f * spPx)
            {
                ++pairs;
                const float aBottom = a.y - static_cast<float>(smufl::kDynamicBottom) * spPx;
                const float bTop = b.y - static_cast<float>(smufl::kDynamicTop) * spPx;
                CHECK(bTop - aBottom >= 1.5f * spPx);
            }
    CHECK(pairs >= 1);
}

TEST_CASE("Drums: the dynamics above the staff leave a staff space to the tempo mark", "[drums][layout][fixture][dynamics]")
{
    auto loaded = loadFixture("drums");
    REQUIRE(loaded.ok());
    const int t = drumTrackIndex(*loaded.score);
    REQUIRE(t >= 0);
    const auto layout = mustLayout(*loaded.score, drumSettings(t, 1500.0));
    REQUIRE(layout.ok());
    const auto& system = layout.systems[0];
    const float spPx = static_cast<float>(kSpPx);
    // The tempo mark of the first bar: the quarter note and its text (whose descenders are not counted: the baseline plus a quarter space).
    float tempoBottom = -1.0e9f;
    bool tempo = false;
    for (const auto& g : collect<Glyph>(layout))
        if (g.codepoint == smufl::kMetNoteQuarterUp)
        {
            tempo = true;
            tempoBottom = std::max(tempoBottom, g.y - static_cast<float>(smufl::kMetNoteQuarterUpBox.swY) * g.size / 4.0f);
        }
    for (const auto& text : collect<Text>(layout))
        if (text.role == TextRole::TempoValue)
            tempoBottom = std::max(tempoBottom, text.y);
    REQUIRE(tempo);
    float dynamicTop = 1.0e9f;
    for (const DynamicGlyph& g : dynamicGlyphsOf(layout))
        if (g.y < system.staffTop)
            dynamicTop = std::min(dynamicTop, g.y - static_cast<float>(smufl::kDynamicTop) * spPx);
    REQUIRE(dynamicTop < 1.0e8f);
    CHECK(dynamicTop - tempoBottom >= 0.8f * static_cast<float>(kUnit)); // (a staff space is 0.8 u)
    // ... and most of a staff space between the glyphs and the stems and beams of the first bar below them.
    const auto& bar = system.bars[0];
    float dynamicBottom = -1.0e9f;
    for (const DynamicGlyph& g : dynamicGlyphsOf(layout))
        if (g.y < system.staffTop && g.x < bar.rect.x + bar.rect.w)
            dynamicBottom = std::max(dynamicBottom, g.y - static_cast<float>(smufl::kDynamicBottom) * spPx);
    float inkTop = 1.0e9f; // the highest end of a stem in the bar
    for (const auto& line : collect<Line>(layout))
        if (line.x1 == line.x2 && line.x1 > bar.rect.x + 4.0f && line.x1 < bar.rect.x + bar.rect.w - 4.0f && line.y1 < system.staffTop + 2.0f * spPx &&
            std::min(line.y1, line.y2) > dynamicBottom - 1.0f)
            inkTop = std::min(inkTop, std::min(line.y1, line.y2));
    REQUIRE(inkTop < 1.0e8f);
    CHECK(inkTop - dynamicBottom >= 0.7f * static_cast<float>(kUnit) * 0.8f);
}

TEST_CASE("drums.gp matches the golden snapshot", "[drums][layout][golden][fixture]")
{
    auto loaded = loadFixture("drums");
    REQUIRE(loaded.ok());
    const int t = drumTrackIndex(*loaded.score);
    REQUIRE(t >= 0);
    const auto layout = mustLayout(*loaded.score, drumSettings(t, 700.0));
    const std::string actual = dumpLayout(layout);

    const auto golden = juce::File(juce::String::fromUTF8(TSS_FIXTURES_DIR)).getChildFile("drums.percussion.layout.txt");

    // Set TSS_UPDATE_GOLDEN=1 to rewrite the file after a deliberate layout change; review the diff.
    if (juce::SystemStats::getEnvironmentVariable("TSS_UPDATE_GOLDEN", {}) == "1")
    {
        std::ofstream out(golden.getFullPathName().toStdString(), std::ios::binary | std::ios::trunc);
        out << actual;
    }

    REQUIRE(golden.existsAsFile());
    std::ifstream in(golden.getFullPathName().toStdString(), std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    std::string expected = text.str();
    expected.erase(std::remove(expected.begin(), expected.end(), '\r'), expected.end());
    CHECK(expected == actual);
}

// ---- Technique symbols (Phase 6c, PR 2) ----

namespace
{

void setTechnique(DrumScore& d, int articulationIndex, DrumTechniqueSymbol symbol, DrumTechniquePlacement placement)
{
    auto& art = d.score.tracks[0].drumKit[static_cast<std::size_t>(articulationIndex)];
    art.technique = symbol;
    art.placement = placement;
}

/** The beat of `voice` at the onset `index` quarters (the first one found). */
const StdBeat& beatAt(const StdBar& bar, int voice, int quarterIndex)
{
    const StdBeat* found = nullptr;
    for (const StdBeat& beat : bar.beats)
        if (found == nullptr && beat.voice == voice && beat.start == Rational(quarterIndex, 4))
            found = &beat;
    REQUIRE(found != nullptr);
    return *found;
}

} // namespace

TEST_CASE("Drums: a choke (outside) is below an up stem, beyond the other voice's ink at that x", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kHatClosed, DrumTechniqueSymbol::StaccatoAbove, DrumTechniquePlacement::Outside);
    // Voice 1: the hat (stem up) on beats 1 and 2; voice 2: a kick (stem down) on beat 1 only.
    d.bar({{quarter(0, {hit(kHatClosed, d.score)}), quarter(1, {hit(kHatClosed, d.score)}), quarter(2, {}), quarter(3, {})},
           {quarter(0, {hit(kKick, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    const StdBeat& withKick = beatAt(bar, 0, 0);
    const StdBeat& alone = beatAt(bar, 0, 1);
    const StdBeat& kick = beatAt(bar, 1, 0);
    REQUIRE(withKick.techCount == 1);
    REQUIRE(alone.techCount == 1);
    CHECK(withKick.techMarks[0].codepoint == smufl::kArticStaccatoBelow);
    // Just below the staff where nothing else is; below the end of the kick's stem where the other voice has a note.
    CHECK(alone.techMarks[0].top <= -kTechniqueStaffGapSp + 1.0e-6);
    CHECK(alone.techMarks[0].top >= -kTechniqueStaffGapSp - 1.0e-6);
    CHECK(withKick.techMarks[0].top <= spOf(kick.stemEnd) - kTechniqueStemGapSp + 1.0e-6);
    CHECK(withKick.techMarks[0].bottom < alone.techMarks[0].bottom);
    // The ink of the bar includes it, and the layout draws it.
    CHECK(bar.inkBelow >= (-withKick.techMarks[0].bottom) * kStdSpace - 1.0e-6);
    const auto layout = mustLayout(d.score, drumSettings(0));
    CHECK(glyphsOf(layout, smufl::kArticStaccatoBelow).size() == 2);
}

TEST_CASE("Drums: the marks of a stem-down beat are mirrored (outside is above the staff)", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kKick, DrumTechniqueSymbol::UpBow, DrumTechniquePlacement::Outside);
    d.bar({{quarter(0, {hit(kHatClosed, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})},
           {quarter(0, {hit(kKick, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    const StdBeat& kick = beatAt(bar, 1, 0);
    REQUIRE(kick.stem == StemDirection::Down);
    REQUIRE(kick.techCount == 1);
    CHECK(kick.techMarks[0].codepoint == smufl::kStringsUpBow);
    // Above the staff and above the hat of voice 1 at that onset (its stem points up)
    const StdBeat& hat = beatAt(bar, 0, 0);
    CHECK(kick.techMarks[0].bottom >= 4.0 + kTechniqueStaffGapSp - 1.0e-6);
    CHECK(kick.techMarks[0].bottom >= spOf(hat.stemEnd) + kTechniqueStemGapSp - 1.0e-6);
    CHECK(bar.inkAbove >= (kick.techMarks[0].top - 4.0) * kStdSpace - 1.0e-6);
}

TEST_CASE("Drums: a mark above stands over the end of the stem and over the accent of the beat", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kCrash, DrumTechniqueSymbol::EdgeOfCymbal, DrumTechniquePlacement::Above);
    setTechnique(d, kHatOpen, DrumTechniqueSymbol::UpBow, DrumTechniquePlacement::Above);
    Note accented = hit(kHatOpen, d.score);
    accented.effects.accent = true;
    d.bar({{quarter(0, {accented}), quarter(1, {hit(kCrash, d.score)}), quarter(2, {}), quarter(3, {})},
           {quarter(0, {hit(kKick, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    const StdBeat& first = beatAt(bar, 0, 0);
    const StdBeat& second = beatAt(bar, 0, 1);
    REQUIRE(first.techCount == 1);
    REQUIRE(second.techCount == 1);
    ArticSymbol accent[4];
    REQUIRE(articulationSymbols(first, accent, true) == 1);
    CHECK(first.techMarks[0].bottom >= accent[0].top + kTechniqueStepSp - 1.0e-6);
    CHECK(second.techMarks[0].bottom >= spOf(second.stemEnd) + kTechniqueStemGapSp - 1.0e-6);
    CHECK(second.techMarks[0].codepoint == smufl::kPictEdgeOfCymbal);
    CHECK(second.techMarks[0].scale == Approx(kTechniqueScale));
}

TEST_CASE("Drums: a mark below stands under everything at its x, the other voice's stem included", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kSnare, DrumTechniqueSymbol::Golpe, DrumTechniquePlacement::Below);
    d.bar({{quarter(0, {hit(kSnare, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})},
           {quarter(0, {hit(kKick, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    const StdBeat& snare = beatAt(bar, 0, 0);
    const StdBeat& kick = beatAt(bar, 1, 0);
    REQUIRE(snare.techCount == 1);
    CHECK(snare.techMarks[0].codepoint == smufl::kGuitarGolpe);
    CHECK(snare.techMarks[0].top <= spOf(kick.stemEnd) - kTechniqueStemGapSp + 1.0e-6);
}

TEST_CASE("Drums: a mute is drawn in parentheses, one pair for a ghost mute, no mark", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kSnare, DrumTechniqueSymbol::Parenthesis, DrumTechniquePlacement::Inside);
    setTechnique(d, kCrash, DrumTechniqueSymbol::Parenthesis, DrumTechniquePlacement::Outside); // (placement does not matter)
    Note ghostMute = hit(kSnare, d.score);
    ghostMute.effects.ghost = true;
    d.bar({{quarter(0, {hit(kSnare, d.score)}), quarter(1, {ghostMute}), quarter(2, {hit(kCrash, d.score)}),
            quarter(3, {hit(kHatClosed, d.score)})},
           {quarter(0, {}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    for (int i = 0; i < 4; ++i)
        CHECK(beatAt(bar, 0, i).techCount == 0);
    GhostRun runs[kMaxGhostRuns];
    CHECK(ghostRuns(beatAt(bar, 0, 0), runs) == 1);
    CHECK(ghostRuns(beatAt(bar, 0, 1), runs) == 1);
    CHECK(ghostRuns(beatAt(bar, 0, 2), runs) == 1);
    CHECK(ghostRuns(beatAt(bar, 0, 3), runs) == 0);
    // The head of the mute has its parentheses in the layout: two arcs for each of the three mutes (and nothing else draws a path).
    const auto layout = mustLayout(d.score, drumSettings(0));
    std::size_t paths = 0;
    for (const auto& system : layout.systems)
        for (const auto& primitive : system.primitives)
            if (std::holds_alternative<Path>(primitive))
                ++paths;
    CHECK(paths >= 6);
}

TEST_CASE("Drums: at most two marks per beat, each (symbol, side) once, the lowest articulation numbers first", "[drums][layout][technique]")
{
    DrumScore d;
    // (kSnare = 0 and kHatClosed = 1 have the same mark: the same symbol on the same side counts once.)
    setTechnique(d, kSnare, DrumTechniqueSymbol::DownBow, DrumTechniquePlacement::Above);
    setTechnique(d, kHatClosed, DrumTechniqueSymbol::DownBow, DrumTechniquePlacement::Above);
    setTechnique(d, kKick, DrumTechniqueSymbol::Golpe, DrumTechniquePlacement::Above);
    setTechnique(d, kCrash, DrumTechniqueSymbol::UpBow, DrumTechniquePlacement::Above);
    setTechnique(d, kHatOpen, DrumTechniqueSymbol::EdgeOfCymbal, DrumTechniquePlacement::Above);
    d.bar({{quarter(0, {hit(kHatOpen, d.score), hit(kCrash, d.score), hit(kKick, d.score), hit(kHatClosed, d.score),
                        hit(kSnare, d.score)}),
            quarter(1, {hit(kSnare, d.score), hit(kHatClosed, d.score)}), quarter(2, {}), quarter(3, {})},
           {quarter(0, {}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    const StdBeat& chord = beatAt(bar, 0, 0);
    REQUIRE(chord.techCount == kMaxDrumTechniqueMarks);
    CHECK(chord.techMarks[0].codepoint == smufl::kStringsDownBow); // articulation 0 (and 1: the same mark)
    CHECK(chord.techMarks[1].codepoint == smufl::kGuitarGolpe);    // articulation 2
    CHECK(chord.techMarks[1].bottom >= chord.techMarks[0].top + kTechniqueStepSp - 1.0e-6);
    CHECK(beatAt(bar, 0, 1).techCount == 1);
}

TEST_CASE("Drums: a symbol that is not the parentheses is placed outside whatever Inside says", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kHatClosed, DrumTechniqueSymbol::DownBow, DrumTechniquePlacement::Inside);
    d.bar({{quarter(0, {hit(kHatClosed, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})},
           {quarter(0, {}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    const StdBeat& beat = beatAt(bar, 0, 0);
    REQUIRE(beat.techCount == 1);
    CHECK(beat.techMarks[0].top <= 0.0); // below the staff (up stem)
}

TEST_CASE("drums.gp: the last eighth of bar 9 has a ride edge above its beam, and nothing else has a technique mark",
          "[drums][layout][fixture][technique]")
{
    auto loaded = loadFixture("drums");
    REQUIRE(loaded.ok());
    const int t = drumTrackIndex(*loaded.score);
    REQUIRE(t >= 0);
    std::size_t marks = 0;
    for (std::size_t b = 0; b < loaded.score->masterBars.size(); ++b)
    {
        const StdBar bar = measureDrumBar(*loaded.score, static_cast<std::size_t>(t), b);
        for (const StdBeat& beat : bar.beats)
        {
            marks += beat.techCount;
            if (beat.techCount == 0)
                continue;
            CHECK(b == 8);
            CHECK(beat.techMarks[0].codepoint == smufl::kPictEdgeOfCymbal);
            CHECK(beat.stem == StemDirection::Up);
            CHECK(beat.techMarks[0].bottom >= spOf(beat.stemEnd) + kTechniqueStemGapSp - 1.0e-6);
            CHECK(bar.inkAbove >= (beat.techMarks[0].top - 4.0) * kStdSpace - 1.0e-6);
        }
    }
    CHECK(marks == 1);
    const auto layout = mustLayout(*loaded.score, drumSettings(t));
    CHECK(glyphsOf(layout, smufl::kPictEdgeOfCymbal).size() == 1);
}

TEST_CASE("drums_techniques.gp: every technique of the bars 4, 6 and 8 is drawn outside the staff and inside the ink of its bar",
          "[drums][layout][fixture][technique]")
{
    auto loaded = loadFixture("drums_techniques");
    REQUIRE(loaded.ok());
    const int t = drumTrackIndex(*loaded.score);
    REQUIRE(t >= 0);
    const ScoreModel& score = *loaded.score;
    std::size_t edge = 0, dots = 0, golpe = 0, up = 0, down = 0, mutes = 0;
    for (std::size_t b = 0; b < score.masterBars.size(); ++b)
    {
        const StdBar bar = measureDrumBar(score, static_cast<std::size_t>(t), b);
        for (const StdBeat& beat : bar.beats)
        {
            CHECK(beat.techCount <= kMaxDrumTechniqueMarks);
            for (const StdNote& n : beat.notes)
                if (n.articulation >= 0 &&
                    score.tracks[static_cast<std::size_t>(t)].drumKit[static_cast<std::size_t>(n.articulation)].technique ==
                        DrumTechniqueSymbol::Parenthesis)
                {
                    ++mutes;
                    CHECK(n.ghost); // (drawn in parentheses)
                }
            for (std::size_t k = 0; k < beat.techCount; ++k)
            {
                const StdTechMark& m = beat.techMarks[k];
                CHECK((m.bottom >= 4.0 || m.top <= 0.0));
                CHECK(bar.inkAbove >= (m.top - 4.0) * kStdSpace - 1.0e-6);
                CHECK(bar.inkBelow >= -m.bottom * kStdSpace - 1.0e-6);
                edge += m.codepoint == smufl::kPictEdgeOfCymbal;
                dots += m.codepoint == smufl::kArticStaccatoBelow || m.codepoint == smufl::kArticStaccatoAbove;
                golpe += m.codepoint == smufl::kGuitarGolpe;
                up += m.codepoint == smufl::kStringsUpBow;
                down += m.codepoint == smufl::kStringsDownBow;
            }
        }
    }
    CHECK(edge == 4);  // bar 4: ride edge (14), ride 2 edge (88), ride edge (14); bar 9: ride edge (14)
    CHECK(dots == 5);  // bar 4: the chokes 17, 19, 23, 25, 91
    CHECK(golpe == 2); // bar 8: thumb (below) and finger (above)
    CHECK(up == 2);    // bar 8: tambourine return, cabasa return
    CHECK(down == 1);  // bar 8: tambourine roll
    CHECK(mutes == 4); // bar 6: bongo, conga, triangle; bar 8: conga high mute
    const auto layout = mustLayout(score, drumSettings(t, 1400.0));
    CHECK(glyphsOf(layout, smufl::kPictEdgeOfCymbal).size() == edge);
}

TEST_CASE("drums_techniques.gp matches the golden snapshot", "[drums][layout][golden][fixture][technique]")
{
    auto loaded = loadFixture("drums_techniques");
    REQUIRE(loaded.ok());
    const int t = drumTrackIndex(*loaded.score);
    REQUIRE(t >= 0);
    const auto layout = mustLayout(*loaded.score, drumSettings(t, 700.0));
    const std::string actual = dumpLayout(layout);
    const auto golden = juce::File(juce::String::fromUTF8(TSS_FIXTURES_DIR)).getChildFile("drums_techniques.percussion.layout.txt");
    if (juce::SystemStats::getEnvironmentVariable("TSS_UPDATE_GOLDEN", {}) == "1")
    {
        std::ofstream out(golden.getFullPathName().toStdString(), std::ios::binary | std::ios::trunc);
        out << actual;
    }
    REQUIRE(golden.existsAsFile());
    std::ifstream in(golden.getFullPathName().toStdString(), std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    std::string expected = text.str();
    expected.erase(std::remove(expected.begin(), expected.end(), '\r'), expected.end());
    CHECK(expected == actual);
}

// ---- Technique symbols: review round 1 ----

namespace
{

struct Box
{
    float left = 1.0e9f, right = -1.0e9f, top = 1.0e9f, bottom = -1.0e9f;
};

Box pathBox(const Path& path)
{
    Box box;
    const auto touch = [&](float x, float y)
    {
        box.left = std::min(box.left, x);
        box.right = std::max(box.right, x);
        box.top = std::min(box.top, y);
        box.bottom = std::max(box.bottom, y);
    };
    for (const auto& segment : path.segments)
    {
        if (segment.kind == PathSegmentKind::Close)
            continue;
        touch(segment.x1, segment.y1);
        if (segment.kind == PathSegmentKind::QuadTo || segment.kind == PathSegmentKind::CubicTo)
            touch(segment.x2, segment.y2);
        if (segment.kind == PathSegmentKind::CubicTo)
            touch(segment.x3, segment.y3);
    }
    return box;
}

float pageY(const LayoutResult& layout, double staffSpacesAboveBottom)
{
    return layout.systems.front().staffTop + static_cast<float>((4.0 - staffSpacesAboveBottom) * kSpPx);
}

Beat eighthTriplet(int index, std::vector<Note> notes)
{
    Beat beat;
    beat.start = Rational(index, 12);
    beat.noteValue = Rational(1, 8);
    beat.duration = Rational(1, 12);
    beat.tupletNumerator = 3;
    beat.tupletDenominator = 2;
    beat.notes = std::move(notes);
    return beat;
}

} // namespace

TEST_CASE("Drums: the number of a tuplet clears the technique symbols above its notes", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kCrash, DrumTechniqueSymbol::EdgeOfCymbal, DrumTechniquePlacement::Above);
    d.bar({{eighthTriplet(0, {hit(kCrash, d.score)}), eighthTriplet(1, {hit(kCrash, d.score)}), eighthTriplet(2, {hit(kCrash, d.score)}),
            quarter(1, {}), quarter(2, {}), quarter(3, {})},
           {quarter(0, {}), quarter(1, {}), quarter(2, {}), quarter(3, {hit(kKick, d.score)})}}); // (two voices: the stems of voice 1 point up)
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    REQUIRE(bar.tuplets.size() == 1);
    REQUIRE(bar.beats[0].stem == StemDirection::Up);
    std::vector<double> ends;
    double markTop = -1.0e9;
    for (const StdBeat& beat : bar.beats)
    {
        ends.push_back(beat.stemEnd);
        for (std::size_t k = 0; k < beat.techCount; ++k)
            markTop = std::max(markTop, beat.techMarks[k].top);
    }
    REQUIRE(markTop > 4.0);
    CHECK(tupletExtreme(bar, bar.tuplets[0], StemDirection::Up, ends) >= 2.0 * markTop - 1.0e-9);
    CHECK(bar.inkAbove >= (markTop + kTupletRoomSp - 4.0) * kStdSpace - 1.0e-6);
    // In the layout the digit is above the marks.
    const auto layout = mustLayout(d.score, drumSettings(0));
    const auto digits = glyphsOf(layout, smufl::kTuplet0 + 3);
    REQUIRE(digits.size() == 1);
    CHECK(digits[0].y <= pageY(layout, markTop) + 1.0e-3f);
}

TEST_CASE("Drums: marks of two voices on one side at one onset stack, they do not overlap", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kHatClosed, DrumTechniqueSymbol::UpBow, DrumTechniquePlacement::Above);
    setTechnique(d, kKick, DrumTechniqueSymbol::Golpe, DrumTechniquePlacement::Above);
    d.bar({{quarter(0, {hit(kHatClosed, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})},
           {quarter(0, {hit(kKick, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    const StdBeat& first = beatAt(bar, 0, 0);
    const StdBeat& second = beatAt(bar, 1, 0);
    REQUIRE(first.techCount == 1);
    REQUIRE(second.techCount == 1);
    CHECK(second.techMarks[0].bottom >= first.techMarks[0].top + kTechniqueStepSp - 1.0e-6);
    CHECK(bar.inkAbove >= (second.techMarks[0].top - 4.0) * kStdSpace - 1.0e-6);
}

TEST_CASE("Drums: a head shared by two voices draws its technique symbol once", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kSnare, DrumTechniqueSymbol::Golpe, DrumTechniquePlacement::Below);
    d.bar({{quarter(0, {hit(kSnare, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})},
           {quarter(0, {hit(kSnare, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    std::size_t shared = 0;
    std::size_t marks = 0;
    for (const StdBeat& beat : bar.beats)
    {
        for (const StdNote& n : beat.notes)
            shared += n.shared ? 1 : 0;
        marks += beat.techCount;
    }
    REQUIRE(shared == 1);
    CHECK(marks == 1);
    const auto layout = mustLayout(d.score, drumSettings(0));
    CHECK(glyphsOf(layout, smufl::kGuitarGolpe).size() == 1);
}

TEST_CASE("Drums: the emitted glyph of a technique symbol is where and as big as the measure says", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kCrash, DrumTechniqueSymbol::EdgeOfCymbal, DrumTechniquePlacement::Above);
    setTechnique(d, kKick, DrumTechniqueSymbol::Golpe, DrumTechniquePlacement::Below);
    d.bar({{quarter(0, {hit(kCrash, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})},
           {quarter(0, {hit(kKick, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    const auto layout = mustLayout(d.score, drumSettings(0));
    const auto head = glyphsOf(layout, smufl::kDrumNoteheads[static_cast<std::size_t>(DrumNotehead::HeavyX)].codepoint);
    REQUIRE(head.size() == 1);
    const StdBeat& crash = beatAt(bar, 0, 0);
    REQUIRE(crash.techCount == 1);
    const auto edge = glyphsOf(layout, smufl::kPictEdgeOfCymbal);
    REQUIRE(edge.size() == 1);
    CHECK(edge[0].size == Approx(4.0 * kSpPx * kTechniqueScale));
    CHECK(edge[0].x - head[0].x == Approx((crash.techMarks[0].x - crash.notes[0].headLeft) * kUnit).margin(0.01));
    CHECK(edge[0].y == Approx(layout.systems.front().staffTop + (4.0 - crash.techMarks[0].yBaseline) * kSpPx).margin(0.01));
    // (the same for a mark below)
    const StdBeat& kick = beatAt(bar, 1, 0);
    REQUIRE(kick.techCount == 1);
    const auto golpe = glyphsOf(layout, smufl::kGuitarGolpe);
    REQUIRE(golpe.size() == 1);
    CHECK(golpe[0].size == Approx(4.0 * kSpPx * kTechniqueScale));
    CHECK(golpe[0].y == Approx(layout.systems.front().staffTop + (4.0 - kick.techMarks[0].yBaseline) * kSpPx).margin(0.01));
}

TEST_CASE("Drums: an articulation the kit does not have, or no kit, gives no mark and no crash", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kHatClosed, DrumTechniqueSymbol::DownBow, DrumTechniquePlacement::Above);
    Note odd;
    odd.articulation = 99;
    odd.midiPitch = 42;
    Note negative;
    negative.articulation = -1;
    d.bar({{quarter(0, {odd}), quarter(1, {negative}), quarter(2, {hit(kHatClosed, d.score)}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    CHECK(beatAt(bar, 0, 0).techCount == 0);
    CHECK(beatAt(bar, 0, 1).techCount == 0);
    CHECK(beatAt(bar, 0, 2).techCount == 1);
    CHECK(mustLayout(d.score, drumSettings(0)).ok());

    d.score.tracks[0].drumKit.clear();
    d.score.tracks[0].articulationMidi.clear();
    const StdBar empty = measureDrumBar(d.score, 0, 0);
    for (const StdBeat& beat : empty.beats)
        CHECK(beat.techCount == 0);
    CHECK(mustLayout(d.score, drumSettings(0)).ok());
}

TEST_CASE("Drums: a grace note and a rest have no technique symbol", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kCrash, DrumTechniqueSymbol::EdgeOfCymbal, DrumTechniquePlacement::Above);
    Beat grace = quarter(0, {hit(kCrash, d.score)});
    grace.grace = GraceType::BeforeBeat;
    grace.noteValue = Rational(1, 8);
    grace.duration = Rational(1, 8);
    d.bar({{grace, quarter(0, {hit(kCrash, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    std::size_t graces = 0;
    std::size_t rests = 0;
    std::size_t marks = 0;
    for (const StdBeat& beat : bar.beats)
    {
        graces += beat.grace != GraceType::None ? 1 : 0;
        rests += beat.rest ? 1 : 0;
        marks += beat.techCount;
        if (beat.grace != GraceType::None || beat.rest)
            CHECK(beat.techCount == 0);
    }
    CHECK(graces == 1);
    CHECK(rests == 3);
    CHECK(marks == 1);
}

TEST_CASE("Drums: a chord with an Above and a Below placement has a mark on each side", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kCrash, DrumTechniqueSymbol::EdgeOfCymbal, DrumTechniquePlacement::Above);
    setTechnique(d, kKick, DrumTechniqueSymbol::Golpe, DrumTechniquePlacement::Below);
    d.bar({{quarter(0, {hit(kKick, d.score), hit(kCrash, d.score)}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    const StdBeat& chord = beatAt(bar, 0, 0);
    REQUIRE(chord.techCount == 2);
    // (kKick = 2 < kCrash = 3: the golpe has the lower articulation number, so it is the first mark)
    CHECK(chord.techMarks[0].codepoint == smufl::kGuitarGolpe);
    CHECK(chord.techMarks[0].top <= -kTechniqueHeadGapSp + 1.0e-6);
    CHECK(chord.techMarks[1].codepoint == smufl::kPictEdgeOfCymbal);
    CHECK(chord.techMarks[1].bottom >= 4.0 + kTechniqueStaffGapSp - 1.0e-6);
    CHECK(bar.inkAbove >= (chord.techMarks[1].top - 4.0) * kStdSpace - 1.0e-6);
    CHECK(bar.inkBelow >= -chord.techMarks[0].bottom * kStdSpace - 1.0e-6);
}

TEST_CASE("Drums: marks of a beamed group stand over the beam, one height for the group", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kCrash, DrumTechniqueSymbol::EdgeOfCymbal, DrumTechniquePlacement::Above);
    const auto eighth = [&](int index, Note n)
    {
        Beat beat;
        beat.start = Rational(index, 8);
        beat.noteValue = Rational(1, 8);
        beat.duration = Rational(1, 8);
        beat.notes.push_back(std::move(n));
        return beat;
    };
    d.bar({{eighth(0, hit(kCrash, d.score)), eighth(1, hit(kSnare, d.score)), eighth(2, hit(kCrash, d.score)),
            eighth(3, hit(kHatClosed, d.score)), quarter(2, {}), quarter(3, {})},
           {quarter(0, {}), quarter(1, {}), quarter(2, {}), quarter(3, {hit(kKick, d.score)})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    REQUIRE(!bar.beams.empty());
    std::size_t marks = 0;
    for (const StdBeamGroup& group : bar.beams)
        for (const std::size_t m : group.members)
        {
            const StdBeat& beat = bar.beats[m];
            CHECK(beat.beamed);
            for (std::size_t k = 0; k < beat.techCount; ++k)
            {
                ++marks;
                CHECK(beat.techMarks[k].bottom >= spOf(beat.stemEnd) + kTechniqueStemGapSp - 1.0e-6);
            }
        }
    CHECK(marks == 2);
}

TEST_CASE("Drums: the parentheses of a mute are around its own head", "[drums][layout][technique]")
{
    DrumScore d;
    setTechnique(d, kSnare, DrumTechniqueSymbol::Parenthesis, DrumTechniquePlacement::Inside);
    d.bar({{quarter(0, {hit(kHatClosed, d.score)}), quarter(1, {hit(kSnare, d.score)}), quarter(2, {hit(kHatClosed, d.score)}),
            quarter(3, {})},
           {quarter(0, {}), quarter(1, {}), quarter(2, {}), quarter(3, {})}});
    const StdBar bar = measureDrumBar(d.score, 0, 0);
    const StdBeat& mute = beatAt(bar, 0, 1);
    REQUIRE(mute.notes.size() == 1);
    REQUIRE(mute.notes[0].ghost);
    const auto layout = mustLayout(d.score, drumSettings(0));
    const auto heads = glyphsOf(layout, smufl::kNoteheadBlack);
    REQUIRE(heads.size() == 1); // (the snare: the hat is an X)
    const auto paths = collect<Path>(layout);
    REQUIRE(paths.size() == 2);
    const float headRight = heads[0].x + static_cast<float>(mute.notes[0].headWidth * kUnit);
    const Box a = pathBox(paths[0]);
    const Box b = pathBox(paths[1]);
    const Box& left = a.left < b.left ? a : b;
    const Box& right = a.left < b.left ? b : a;
    CHECK(left.right <= heads[0].x + 0.01f);
    CHECK(left.left >= heads[0].x - 0.9f * static_cast<float>(kUnit));
    CHECK(right.left >= headRight - 0.01f);
    CHECK(right.right <= headRight + 0.9f * static_cast<float>(kUnit));
    for (const Box* box : {&left, &right})
    {
        CHECK(box->top <= heads[0].y);    // (page y grows downwards) the parenthesis spans the head vertically
        CHECK(box->bottom >= heads[0].y);
    }
}
