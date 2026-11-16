// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/TechniqueSpans.h"

namespace tss::core
{

NextBeat findNextBeat(std::span<const Beat> beats, std::size_t index, std::span<const Beat> nextBarBeats,
                      bool hasNextBar) noexcept
{
    std::size_t examined = 0;

    for (std::size_t i = index + 1; i < beats.size() && examined < kMaxDestinationLookahead; ++i, ++examined)
        if (beats[i].grace == GraceType::None)
            return {&beats[i], false, i};

    if (!hasNextBar)
        return {};
    for (std::size_t i = 0; i < nextBarBeats.size() && examined < kMaxDestinationLookahead; ++i, ++examined)
        if (nextBarBeats[i].grace == GraceType::None)
            return {&nextBarBeats[i], true, i};
    return {};
}

StringIndex::StringIndex(const Beat& beat) noexcept
{
    slots.fill(-1);
    for (std::size_t i = 0; i < beat.notes.size(); ++i)
    {
        const int string = beat.notes[i].string;
        if (string >= 1 && string <= kMaxStringsForIndex && slots[static_cast<std::size_t>(string)] < 0)
            slots[static_cast<std::size_t>(string)] = static_cast<int>(i);
    }
}

HammerLetter hammerLetterFor(int originFret, int destinationFret) noexcept
{
    if (destinationFret > originFret)
        return HammerLetter::H;
    if (destinationFret < originFret)
        return HammerLetter::P;
    return HammerLetter::None;
}

SlideKind slideKindOf(std::uint32_t slideFlags) noexcept
{
    if ((slideFlags & SlideFlag::kLegato) != 0)
        return SlideKind::Legato;
    if ((slideFlags & SlideFlag::kShift) != 0)
        return SlideKind::Shift;
    return SlideKind::None;
}

bool isTieOrigin(TieState state) noexcept
{
    return state == TieState::Origin || state == TieState::Both;
}

bool isTieDestination(TieState state) noexcept
{
    return state == TieState::Destination || state == TieState::Both;
}

int tieDestinationNote(const Beat& destination, const StringIndex& index, int string) noexcept
{
    const int note = index.noteOnString(string);
    if (note < 0 || static_cast<std::size_t>(note) >= destination.notes.size())
        return -1;
    return isTieDestination(destination.notes[static_cast<std::size_t>(note)].tie) ? note : -1;
}

int tieDestinationOf(const Note& origin, const NextBeat& next, const StringIndex& index) noexcept
{
    if (!isTieOrigin(origin.tie) || !next.found())
        return -1;
    return tieDestinationNote(*next.beat, index, origin.string);
}

std::vector<FlagRun> findFlagRuns(const OnsetFlagGrid& grid, std::uint32_t mask)
{
    std::vector<FlagRun> runs;
    bool open = false;
    FlagRun current;

    for (std::size_t bar = 0; bar < grid.barCount(); ++bar)
    {
        const std::size_t begin = grid.barStart[bar];
        const std::size_t end = grid.barStart[bar + 1];
        if (begin > end || end > grid.flags.size())
            continue; // malformed grid: skip the bar
        for (std::size_t i = begin; i < end; ++i)
        {
            const OnsetRef ref{bar, i - begin};
            const bool flagged = (grid.flags[i] & mask) != 0;
            if (flagged)
            {
                if (!open)
                {
                    current.first = ref;
                    open = true;
                }
                current.last = ref;
            }
            else if (open)
            {
                runs.push_back(current);
                open = false;
            }
        }
        // An empty bar would break the run: nothing is drawn there. (The engine gives every bar an onset.)
        if (begin == end && open)
        {
            runs.push_back(current);
            open = false;
        }
    }
    if (open)
        runs.push_back(current);
    return runs;
}

RunPiece pieceOfRunInBar(const FlagRun& run, std::size_t bar, std::size_t lastOnsetOfBar) noexcept
{
    RunPiece piece;
    piece.startsHere = bar == run.first.bar;
    piece.endsHere = bar == run.last.bar;
    piece.firstOnset = piece.startsHere ? run.first.onset : 0;
    piece.lastOnset = piece.endsHere ? run.last.onset : lastOnsetOfBar;
    return piece;
}

} // namespace tss::core
