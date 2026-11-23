// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 6c: the percussion staff of the layout (a drum kit drawn on five lines with the heads of its articulations).

#include "TestSupport.h"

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
