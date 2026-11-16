// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tss::core
{

// ---------------------------------------------------------------------------------------------
// Next note on the same string (hammer-on / pull-off, slides)
// ---------------------------------------------------------------------------------------------

/** How many beats after a note are examined when looking for its destination. */
inline constexpr std::size_t kMaxDestinationLookahead = 4;

/** The beat a legato technique of a note leads to. */
struct NextBeat
{
    const Beat* beat = nullptr;
    /** True when the beat belongs to the next bar. */
    bool inNextBar = false;
    std::size_t index = 0;

    bool found() const noexcept
    {
        return beat != nullptr;
    }
};

/**
 * The beat that follows beats[index] in the same voice: the next beat that is not a grace beat, looked
 * for among at most kMaxDestinationLookahead beats after the given one, continuing at the start of
 * `nextBarBeats` (the same voice of the next bar; may be null) when the bar ends. Not found when the
 * lookahead runs out or no bar follows. Constant time per call.
 */
NextBeat findNextBeat(std::span<const Beat> beats, std::size_t index, std::span<const Beat> nextBarBeats,
                      bool hasNextBar) noexcept;

/** Maps a string (1..kMaxStringsForIndex) of a beat to the index of its first note, or -1. */
inline constexpr int kMaxStringsForIndex = 14;

class StringIndex
{
public:
    /** Index of beat's notes by string; strings outside 1..14 are ignored. Linear in the number of notes. */
    explicit StringIndex(const Beat& beat) noexcept;

    /** Index into Beat::notes of the first note on the string, or -1. */
    int noteOnString(int string) const noexcept
    {
        return string >= 1 && string <= kMaxStringsForIndex ? slots[static_cast<std::size_t>(string)] : -1;
    }

private:
    std::array<int, kMaxStringsForIndex + 1> slots{};
};

/** What the letter of a hammer-on / pull-off arc says. */
enum class HammerLetter : std::uint8_t
{
    None, // same fret: the arc is drawn without a letter
    H,    // hammer-on: the destination is higher
    P     // pull-off: the destination is lower
};

HammerLetter hammerLetterFor(int originFret, int destinationFret) noexcept;

// ---------------------------------------------------------------------------------------------
// Slides and ties
// ---------------------------------------------------------------------------------------------

/** How a slide from a note to the next note on its string is drawn. */
enum class SlideKind : std::uint8_t
{
    None,   // no slide to the next note (slides into and out of a note are separate marks)
    Shift,  // a diagonal line between the numbers
    Legato  // the diagonal line, an arc over the numbers and the label "sl."
};

/** The slide of the SlideFlag bits: Legato when kLegato is set (also when kShift is set too), else Shift, else None. */
SlideKind slideKindOf(std::uint32_t slideFlags) noexcept;

/** True when the note is tied to the following note (it is the origin of a tie; a middle note is both). */
bool isTieOrigin(TieState state) noexcept;

/** True when the note continues the preceding note (it is drawn as "(5)"; a middle note is both). */
bool isTieDestination(TieState state) noexcept;

/**
 * The note of `destination` that a tie from a note on `string` leads to: the note on the same string
 * (found through `index`, which must have been built from `destination`) when it is flagged as a tie
 * destination; -1 when the beat has no note on the string or the note there is not a tie destination.
 * Together with findNextBeat() this pairs the origin of a tie with its destination; a destination
 * without a flagged origin never gets paired (nothing looks backwards), and a chain of ties is a pair
 * for every link.
 */
int tieDestinationNote(const Beat& destination, const StringIndex& index, int string) noexcept;

/**
 * The pairing of one tie as the layout does it: the index (into next.beat->notes) of the destination of
 * `origin`, whose destination beat is `next` (findNextBeat of its beat) and whose notes are indexed by
 * `index`; -1 when the note is not a tie origin, no beat was found, or its string has no tie destination.
 */
int tieDestinationOf(const Note& origin, const NextBeat& next, const StringIndex& index) noexcept;

// ---------------------------------------------------------------------------------------------
// Runs of flagged onsets (palm mute, let ring, vibrato) across bars
// ---------------------------------------------------------------------------------------------

/**
 * Flags of the onsets of a track in score order: bars[b] holds the flag word of every onset of bar b.
 * A run is a maximal sequence of consecutive onsets with the flag set; it continues from the last onset
 * of a bar to the first onset of the next bar when both are flagged.
 */
struct OnsetFlagGrid
{
    std::vector<std::size_t> barStart; // barStart[b] = index of the first onset of bar b in `flags`; size = bars + 1
    std::vector<std::uint32_t> flags;

    std::size_t barCount() const noexcept
    {
        return barStart.empty() ? 0 : barStart.size() - 1;
    }
};

struct OnsetRef
{
    std::size_t bar = 0;
    std::size_t onset = 0; // index within the bar

    bool operator==(const OnsetRef&) const noexcept = default;
};

struct FlagRun
{
    OnsetRef first;
    OnsetRef last;

    bool operator==(const FlagRun&) const noexcept = default;
};

/** All runs of onsets whose flag word has any bit of `mask` set, in score order. Linear time. */
std::vector<FlagRun> findFlagRuns(const OnsetFlagGrid& grid, std::uint32_t mask);

/** The part of a run that lies in one bar. */
struct RunPiece
{
    std::size_t firstOnset = 0;
    std::size_t lastOnset = 0;
    bool startsHere = false; // the run begins in this bar (at firstOnset)
    bool endsHere = false;   // the run ends in this bar (at lastOnset)
};

/** The piece of `run` in bar `bar` (the bar must be between run.first.bar and run.last.bar); `lastOnsetOfBar` is the last onset index of that bar. */
RunPiece pieceOfRunInBar(const FlagRun& run, std::size_t bar, std::size_t lastOnsetOfBar) noexcept;

} // namespace tss::core
