// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/TechniqueSpans.h"

#include <utility>

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace tss::core;

namespace
{

Beat beatWith(std::initializer_list<std::pair<int, int>> stringsAndFrets, GraceType grace = GraceType::None)
{
    Beat beat;
    beat.grace = grace;
    for (const auto& [string, fret] : stringsAndFrets)
    {
        Note note;
        note.string = string;
        note.fret = fret;
        beat.notes.push_back(note);
    }
    return beat;
}

} // namespace

TEST_CASE("Spans: the next beat of the same voice", "[layout][spans]")
{
    const std::vector<Beat> beats = {beatWith({{2, 5}}), beatWith({{2, 7}}), beatWith({{3, 9}})};

    const auto next = findNextBeat(beats, 0, {}, false);
    REQUIRE(next.found());
    CHECK_FALSE(next.inNextBar);
    CHECK(next.index == 1);
    CHECK(next.beat == &beats[1]);

    // The last beat of the bar has no successor without a next bar.
    CHECK_FALSE(findNextBeat(beats, 2, {}, false).found());
    CHECK_FALSE(findNextBeat(beats, 2, {}, true).found()); // a next bar without beats
}

TEST_CASE("Spans: the destination may be in the next bar", "[layout][spans]")
{
    const std::vector<Beat> beats = {beatWith({{2, 5}}), beatWith({{2, 7}})};
    const std::vector<Beat> nextBar = {beatWith({{2, 9}}), beatWith({{2, 4}})};

    const auto next = findNextBeat(beats, 1, nextBar, true);
    REQUIRE(next.found());
    CHECK(next.inNextBar);
    CHECK(next.index == 0);
    CHECK(next.beat == &nextBar[0]);
}

TEST_CASE("Spans: grace beats are skipped, within a bounded look ahead", "[layout][spans]")
{
    std::vector<Beat> beats = {beatWith({{2, 5}}), beatWith({{2, 1}}, GraceType::BeforeBeat), beatWith({{2, 7}})};
    const auto next = findNextBeat(beats, 0, {}, false);
    REQUIRE(next.found());
    CHECK(next.index == 2);

    // A flood of grace beats does not make the search long: nothing is found beyond the look ahead.
    std::vector<Beat> flood = {beatWith({{2, 5}})};
    for (int i = 0; i < 1000; ++i)
        flood.push_back(beatWith({{2, 1}}, GraceType::OnBeat));
    flood.push_back(beatWith({{2, 7}}));
    CHECK_FALSE(findNextBeat(flood, 0, {}, false).found());
    CHECK(kMaxDestinationLookahead <= 8);
}

TEST_CASE("Spans: the string index finds the first note on a string", "[layout][spans]")
{
    const Beat beat = beatWith({{3, 5}, {1, 2}, {3, 9}, {99, 1}, {-1, 4}, {0, 4}});
    const StringIndex index(beat);
    CHECK(index.noteOnString(3) == 0);
    CHECK(index.noteOnString(1) == 1);
    CHECK(index.noteOnString(2) == -1);
    CHECK(index.noteOnString(0) == -1);
    CHECK(index.noteOnString(-5) == -1);
    CHECK(index.noteOnString(99) == -1);
    CHECK(index.noteOnString(kMaxStringsForIndex + 1) == -1);
    CHECK(index.noteOnString(kMaxStringsForIndex) == -1);
}

TEST_CASE("Spans: the letter of a hammer-on or pull-off follows the frets", "[layout][spans]")
{
    CHECK(hammerLetterFor(5, 7) == HammerLetter::H);
    CHECK(hammerLetterFor(7, 5) == HammerLetter::P);
    CHECK(hammerLetterFor(5, 5) == HammerLetter::None);
    CHECK(hammerLetterFor(0, 3) == HammerLetter::H);
}

namespace
{

/** barSizes[b] onsets in bar b; `flagged` lists (bar, onset) pairs that carry the flag. */
OnsetFlagGrid makeGrid(const std::vector<std::size_t>& barSizes, const std::vector<std::pair<std::size_t, std::size_t>>& flagged)
{
    OnsetFlagGrid grid;
    for (const std::size_t size : barSizes)
    {
        grid.barStart.push_back(grid.flags.size());
        grid.flags.resize(grid.flags.size() + size, 0u);
    }
    grid.barStart.push_back(grid.flags.size());
    for (const auto& [bar, onset] : flagged)
        grid.flags[grid.barStart[bar] + onset] = 1u;
    return grid;
}

} // namespace

TEST_CASE("Runs: consecutive flagged onsets form one run", "[layout][spans]")
{
    const auto grid = makeGrid({4, 4}, {{0, 1}, {0, 2}, {1, 3}});
    const auto runs = findFlagRuns(grid, 1u);
    REQUIRE(runs.size() == 2);
    CHECK(runs[0] == FlagRun{{0, 1}, {0, 2}});
    CHECK(runs[1] == FlagRun{{1, 3}, {1, 3}});
}

TEST_CASE("Runs: a run continues across a bar line", "[layout][spans]")
{
    const auto grid = makeGrid({4, 4, 4}, {{0, 2}, {0, 3}, {1, 0}, {1, 1}, {2, 3}});
    const auto runs = findFlagRuns(grid, 1u);
    REQUIRE(runs.size() == 2);
    CHECK(runs[0] == FlagRun{{0, 2}, {1, 1}});
    CHECK(runs[1] == FlagRun{{2, 3}, {2, 3}});

    // The pieces of the first run: the end of bar 0 and the start of bar 1.
    const RunPiece first = pieceOfRunInBar(runs[0], 0, 3);
    CHECK(first.startsHere);
    CHECK_FALSE(first.endsHere);
    CHECK(first.firstOnset == 2);
    CHECK(first.lastOnset == 3);
    const RunPiece second = pieceOfRunInBar(runs[0], 1, 3);
    CHECK_FALSE(second.startsHere);
    CHECK(second.endsHere);
    CHECK(second.firstOnset == 0);
    CHECK(second.lastOnset == 1);
}

TEST_CASE("Runs: a run over three bars has a piece that covers the middle bar", "[layout][spans]")
{
    OnsetFlagGrid grid;
    grid.barStart = {0, 2, 4, 6};
    grid.flags = {0, 1, 1, 1, 1, 0};
    const auto runs = findFlagRuns(grid, 1u);
    REQUIRE(runs.size() == 1);
    const RunPiece middle = pieceOfRunInBar(runs[0], 1, 1);
    CHECK_FALSE(middle.startsHere);
    CHECK_FALSE(middle.endsHere);
    CHECK(middle.firstOnset == 0);
    CHECK(middle.lastOnset == 1);
}

TEST_CASE("Runs: an unflagged onset breaks the run, the mask selects the bits", "[layout][spans]")
{
    OnsetFlagGrid grid;
    grid.barStart = {0, 5};
    grid.flags = {1, 1, 0, 1, 2};
    CHECK(findFlagRuns(grid, 1u).size() == 2);
    CHECK(findFlagRuns(grid, 2u).size() == 1);
    CHECK(findFlagRuns(grid, 3u).size() == 2); // 1 1 _ 1 2 -> (0..1) and (3..4)
    CHECK(findFlagRuns(grid, 4u).empty());
}

TEST_CASE("Runs: empty and malformed grids", "[layout][spans]")
{
    CHECK(findFlagRuns({}, 1u).empty());
    OnsetFlagGrid broken;
    broken.barStart = {0, 10, 4}; // more onsets than flags, then decreasing
    broken.flags = {1, 1, 1};
    CHECK_NOTHROW(findFlagRuns(broken, 1u));
}

// ---------------------------------------------------------------------------------------------
// Slides and ties
// ---------------------------------------------------------------------------------------------

TEST_CASE("Slides: legato wins over shift, in and out marks are no slide to the next note", "[layout][spans][slide]")
{
    CHECK(slideKindOf(0) == SlideKind::None);
    CHECK(slideKindOf(SlideFlag::kShift) == SlideKind::Shift);
    CHECK(slideKindOf(SlideFlag::kLegato) == SlideKind::Legato);
    CHECK(slideKindOf(SlideFlag::kShift | SlideFlag::kLegato) == SlideKind::Legato);
    for (const auto flag : {SlideFlag::kOutDown, SlideFlag::kOutUp, SlideFlag::kInFromBelow, SlideFlag::kInFromAbove})
        CHECK(slideKindOf(flag) == SlideKind::None);
    CHECK(slideKindOf(SlideFlag::kInFromBelow | SlideFlag::kLegato) == SlideKind::Legato);
    CHECK(slideKindOf(SlideFlag::kAll) == SlideKind::Legato);
}

TEST_CASE("Ties: origin and destination flags", "[layout][spans][tie]")
{
    CHECK_FALSE(isTieOrigin(TieState::None));
    CHECK(isTieOrigin(TieState::Origin));
    CHECK_FALSE(isTieOrigin(TieState::Destination));
    CHECK(isTieOrigin(TieState::Both));

    CHECK_FALSE(isTieDestination(TieState::None));
    CHECK_FALSE(isTieDestination(TieState::Origin));
    CHECK(isTieDestination(TieState::Destination));
    CHECK(isTieDestination(TieState::Both));
}

namespace
{

Beat tiedBeat(int string, int fret, TieState tie)
{
    Beat beat = beatWith({{string, fret}});
    beat.notes[0].tie = tie;
    return beat;
}

/** The pairs (beat index, destination beat index) of all ties of a voice, found with the layout's own pairing functions. */
std::vector<std::pair<std::size_t, std::size_t>> tiePairs(const std::vector<Beat>& beats, const std::vector<Beat>& nextBar,
                                                          bool hasNextBar, std::size_t barOffset = 0)
{
    std::vector<std::pair<std::size_t, std::size_t>> out;
    for (std::size_t i = 0; i < beats.size(); ++i)
        for (const Note& note : beats[i].notes)
        {
            // The same two calls as the layout engine makes for every note.
            const NextBeat next = findNextBeat(beats, i, nextBar, hasNextBar);
            const StringIndex index(next.found() ? *next.beat : Beat{});
            if (tieDestinationOf(note, next, index) >= 0)
                out.emplace_back(i, next.index + (next.inNextBar ? barOffset : 0));
        }
    return out;
}

} // namespace

TEST_CASE("Ties: a tie leads to the note on the same string of the next beat", "[layout][spans][tie]")
{
    const std::vector<Beat> beats = {tiedBeat(2, 5, TieState::Origin), tiedBeat(2, 5, TieState::Destination), beatWith({{2, 7}})};
    const auto pairs = tiePairs(beats, {}, false);
    REQUIRE(pairs.size() == 1);
    CHECK(pairs[0] == std::make_pair<std::size_t, std::size_t>(0, 1));

    const StringIndex index(beats[1]);
    CHECK(tieDestinationNote(beats[1], index, 2) == 0);
    CHECK(tieDestinationNote(beats[1], index, 3) == -1); // no note on that string
    CHECK(tieDestinationNote(beats[1], index, 0) == -1);
    CHECK(tieDestinationNote(beats[1], index, 99) == -1);
}

TEST_CASE("Ties: a chain has a pair for every link", "[layout][spans][tie]")
{
    const std::vector<Beat> beats = {tiedBeat(4, 3, TieState::Origin), tiedBeat(4, 3, TieState::Both),
                                     tiedBeat(4, 3, TieState::Both), tiedBeat(4, 3, TieState::Destination)};
    const auto pairs = tiePairs(beats, {}, false);
    REQUIRE(pairs.size() == 3);
    CHECK(pairs[0] == std::make_pair<std::size_t, std::size_t>(0, 1));
    CHECK(pairs[1] == std::make_pair<std::size_t, std::size_t>(1, 2));
    CHECK(pairs[2] == std::make_pair<std::size_t, std::size_t>(2, 3));
}

TEST_CASE("Ties: across a bar line the destination is in the next bar", "[layout][spans][tie]")
{
    const std::vector<Beat> beats = {beatWith({{2, 1}}), tiedBeat(2, 5, TieState::Origin)};
    const std::vector<Beat> nextBar = {tiedBeat(2, 5, TieState::Destination), beatWith({{2, 9}})};
    const auto pairs = tiePairs(beats, nextBar, true, 100);
    REQUIRE(pairs.size() == 1);
    CHECK(pairs[0].first == 1);
    CHECK(pairs[0].second == 100); // beat 0 of the next bar

    // No next bar: no destination, nothing is paired (and nothing breaks).
    CHECK(tiePairs(beats, nextBar, false).empty());
}

TEST_CASE("Ties: a destination without an origin, or an origin without a destination, gives no pair", "[layout][spans][tie]")
{
    // The destination is flagged but the note before it is not an origin: nothing looks backwards.
    CHECK(tiePairs({beatWith({{2, 5}}), tiedBeat(2, 5, TieState::Destination)}, {}, false).empty());
    // The origin is flagged but the next note on the string is not a destination.
    CHECK(tiePairs({tiedBeat(2, 5, TieState::Origin), beatWith({{2, 5}})}, {}, false).empty());
    // ... or it is on another string, or the next beat is empty (a rest).
    CHECK(tiePairs({tiedBeat(2, 5, TieState::Origin), tiedBeat(3, 5, TieState::Destination)}, {}, false).empty());
    CHECK(tiePairs({tiedBeat(2, 5, TieState::Origin), Beat{}}, {}, false).empty());
    // An origin on the last beat of the last bar.
    CHECK(tiePairs({tiedBeat(2, 5, TieState::Origin)}, {}, false).empty());
}

TEST_CASE("Ties: grace beats between the notes are skipped", "[layout][spans][tie]")
{
    std::vector<Beat> beats = {tiedBeat(2, 5, TieState::Origin), beatWith({{2, 1}}, GraceType::BeforeBeat),
                               tiedBeat(2, 5, TieState::Destination)};
    const auto pairs = tiePairs(beats, {}, false);
    REQUIRE(pairs.size() == 1);
    CHECK(pairs[0].second == 2);
}

TEST_CASE("Ties: several strings tie independently", "[layout][spans][tie]")
{
    Beat first = beatWith({{1, 5}, {2, 7}, {3, 9}});
    first.notes[0].tie = TieState::Origin;
    first.notes[2].tie = TieState::Origin;
    Beat second = beatWith({{1, 5}, {2, 7}, {3, 9}});
    second.notes[0].tie = TieState::Destination;
    second.notes[1].tie = TieState::Destination; // flagged destination but the origin (string 2) is not an origin
    // string 3 of the second beat is not a destination: that origin has no partner
    const std::vector<Beat> beats = {first, second};
    const auto pairs = tiePairs(beats, {}, false);
    REQUIRE(pairs.size() == 1);
    CHECK(pairs[0] == std::make_pair<std::size_t, std::size_t>(0, 1));
}

TEST_CASE("Ties: the pairing of one note needs an origin, a destination beat and a tie destination on its string", "[layout][spans][tie]")
{
    const std::vector<Beat> beats = {tiedBeat(2, 5, TieState::Origin), tiedBeat(2, 5, TieState::Destination)};
    const NextBeat next = findNextBeat(beats, 0, {}, false);
    const StringIndex index(*next.beat);
    CHECK(tieDestinationOf(beats[0].notes[0], next, index) == 0);
    CHECK(tieDestinationOf(beats[1].notes[0], next, index) == -1); // not an origin
    CHECK(tieDestinationOf(beats[0].notes[0], NextBeat{}, index) == -1); // no destination beat
    Note other = beats[0].notes[0];
    other.string = 3;
    CHECK(tieDestinationOf(other, next, index) == -1); // nothing on that string
}
