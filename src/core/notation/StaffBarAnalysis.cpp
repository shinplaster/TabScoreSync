// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/StaffBarAnalysis.h"

#include <algorithm>
#include <cstddef>

namespace tss::core
{

namespace
{

struct BeatRef
{
    std::size_t voice = 0;
    std::size_t beat = 0;
};

} // namespace

StaffBar analyzeStaffBar(const Track& track, const Bar& bar, const KeySignature& writtenKey,
                         const std::optional<StaffBarPrevious>& previous)
{
    StaffBar out;
    out.clef = effectiveClef(bar.clef);
    out.keyAccidentalCount = std::clamp(writtenKey.accidentalCount, -7, 7);
    out.multiVoice = isMultiVoice(bar);
    if (previous)
    {
        out.hasPrevious = true;
        out.previousKeyAccidentalCount = std::clamp(previous->key.accidentalCount, -7, 7);
        out.previousClef = effectiveClef(previous->clef);
    }

    std::vector<BeatRef> order;
    out.voices.resize(bar.voices.size());
    for (std::size_t v = 0; v < bar.voices.size(); ++v)
    {
        out.voices[v].resize(bar.voices[v].beats.size());
        for (std::size_t b = 0; b < bar.voices[v].beats.size(); ++b)
            order.push_back({v, b});
    }

    // Time order for the accidentals: start, then grace beats first, then voice, then the order in the voice.
    std::stable_sort(order.begin(), order.end(),
                     [&](const BeatRef& a, const BeatRef& b)
                     {
                         const Beat& x = bar.voices[a.voice].beats[a.beat];
                         const Beat& y = bar.voices[b.voice].beats[b.beat];
                         if (const auto c = x.start <=> y.start; c != 0)
                             return c < 0;
                         const bool xGrace = x.grace != GraceType::None;
                         const bool yGrace = y.grace != GraceType::None;
                         if (xGrace != yGrace)
                             return xGrace;
                         if (a.voice != b.voice)
                             return a.voice < b.voice;
                         return a.beat < b.beat;
                     });

    BarAccidentals accidentals(out.keyAccidentalCount);
    for (const BeatRef& ref : order)
    {
        const Beat& beat = bar.voices[ref.voice].beats[ref.beat];
        StaffBeat& result = out.voices[ref.voice][ref.beat];
        result.notes.resize(beat.notes.size());
        for (std::size_t i = 0; i < beat.notes.size(); ++i)
        {
            const Note& note = beat.notes[i];
            StaffNote& sn = result.notes[i];
            sn.pitch = writtenPitchOf(track, note, writtenKey);
            sn.position = staffPosition(sn.pitch, out.clef);
            const bool tieDestination = note.tie == TieState::Destination || note.tie == TieState::Both;
            sn.accidental = accidentals.decide(sn.pitch, tieDestination);
        }
    }

    // Stems and notehead sides need only the positions of one beat.
    std::vector<int> positions;
    for (std::size_t v = 0; v < out.voices.size(); ++v)
    {
        for (StaffBeat& beat : out.voices[v])
        {
            if (out.multiVoice)
                beat.stem = voiceStemDirection(static_cast<int>(v)); // rests need the direction too
            if (beat.notes.empty())
                continue;
            positions.clear();
            for (const StaffNote& n : beat.notes)
                positions.push_back(n.position);
            const auto [lowest, highest] = std::minmax_element(positions.begin(), positions.end());
            beat.lowestPosition = *lowest;
            beat.highestPosition = *highest;
            beat.ledger = ledgerLinesFor(*lowest, *highest);
            beat.stem = out.multiVoice ? voiceStemDirection(static_cast<int>(v)) : stemDirectionFor(positions);
            const auto sides = noteheadSides(positions, beat.stem);
            for (std::size_t i = 0; i < beat.notes.size(); ++i)
                beat.notes[i].side = sides[i];
        }
    }
    return out;
}

} // namespace tss::core
