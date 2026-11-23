// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/PercussionStaff.h"

#include "core/layout/SmuflMetrics.h"

#include <algorithm>
#include <cstddef>

namespace tss::core
{

static_assert(smufl::kDrumNoteheadGlyphCount == kDrumNoteheadCount, "smufl::kDrumNoteheads is indexed by DrumNotehead");

namespace
{

struct MidiLine
{
    int midi;
    int staffLine;
};

// The default kit of Guitar Pro 8 (what drums.gp lists), by the General MIDI number that sounds.
constexpr MidiLine kGeneralMidiLines[] = {
    {35, 8}, {36, 7}, {37, 3}, {38, 3}, {39, 3}, {40, 3}, {41, 5},  {42, -1}, {43, 6}, {44, 9},  {45, 5},
    {46, -1}, {47, 4}, {48, 2}, {49, -2}, {50, 1}, {51, 0}, {52, -3}, {53, 0},  {54, 3}, {55, -2}, {56, 0},
    {57, -1}, {59, 2},
};

constexpr int kDefaultStaffLine = 3;

/** The articulation the note names, or nullptr (a note of another track, or a number the kit does not have). */
const DrumArticulation* articulationOf(const Track& track, const Note& note) noexcept
{
    if (note.articulation < 0 || static_cast<std::size_t>(note.articulation) >= track.drumKit.size())
        return nullptr;
    return &track.drumKit[static_cast<std::size_t>(note.articulation)];
}

DrumNotehead normalNotehead(NoteheadKind kind) noexcept
{
    switch (kind)
    {
        case NoteheadKind::Whole:
            return DrumNotehead::Whole;
        case NoteheadKind::Half:
            return DrumNotehead::Half;
        case NoteheadKind::Black:
            break;
    }
    return DrumNotehead::Black;
}

} // namespace

int generalMidiStaffLine(int midi) noexcept
{
    for (const MidiLine& entry : kGeneralMidiLines)
        if (entry.midi == midi)
            return entry.staffLine;
    return kDefaultStaffLine;
}

int percussionPosition(const Track& track, const Note& note) noexcept
{
    const DrumArticulation* articulation = articulationOf(track, note);
    // (a hand-built model can hold any int: clamp the line before subtracting)
    constexpr int kMaxLine = 64;
    const int staffLine =
        articulation != nullptr ? std::clamp(articulation->staffLine, -kMaxLine, kMaxLine) : generalMidiStaffLine(note.midiPitch);
    return std::clamp(kTopLinePosition - staffLine, kMinStaffPosition, kMaxStaffPosition);
}

DrumNotehead percussionNotehead(const Track& track, const Note& note, NoteheadKind kind) noexcept
{
    const DrumArticulation* articulation = articulationOf(track, note);
    if (articulation == nullptr)
        return normalNotehead(kind);
    // (GPIF lists black, half, whole; NoteheadKind is whole, half, black.)
    const DrumNotehead head = articulation->noteheads[2 - static_cast<std::size_t>(kind)];
    return head == DrumNotehead::Unset ? normalNotehead(kind) : head;
}

StaffBar analyzePercussionBar(const Track& track, const Bar& bar)
{
    StaffBar out;
    out.clef = Clef::G2; // (drawn as the percussion clef by the layout; the clef plays no part in the positions)
    out.keyAccidentalCount = 0;
    out.multiVoice = isMultiVoice(bar);
    const std::vector<StemDirection> voiceStems = voiceStemDirections(bar);

    out.voices.resize(bar.voices.size());
    std::vector<int> positions;
    for (std::size_t v = 0; v < bar.voices.size(); ++v)
    {
        const auto& beats = bar.voices[v].beats;
        out.voices[v].resize(beats.size());
        for (std::size_t b = 0; b < beats.size(); ++b)
        {
            const Beat& beat = beats[b];
            StaffBeat& result = out.voices[v][b];
            result.notes.resize(beat.notes.size());
            if (out.multiVoice)
                result.stem = voiceStems[v]; // (rests need the direction too)
            if (beat.notes.empty())
                continue;
            positions.clear();
            for (std::size_t i = 0; i < beat.notes.size(); ++i)
            {
                result.notes[i].position = percussionPosition(track, beat.notes[i]);
                positions.push_back(result.notes[i].position);
            }
            const auto [lowest, highest] = std::minmax_element(positions.begin(), positions.end());
            result.lowestPosition = *lowest;
            result.highestPosition = *highest;
            result.ledger = ledgerLinesFor(*lowest, *highest);
            result.stem = out.multiVoice ? voiceStems[v] : stemDirectionFor(positions);
            const auto sides = noteheadSides(positions, result.stem);
            for (std::size_t i = 0; i < beat.notes.size(); ++i)
                result.notes[i].side = sides[i];
        }
    }
    return out;
}

} // namespace tss::core
