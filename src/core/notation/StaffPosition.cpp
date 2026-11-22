// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/StaffPosition.h"

#include <algorithm>

namespace tss::core
{

namespace
{

constexpr int kSemitonesOfStep[7] = {0, 2, 4, 5, 7, 9, 11};
constexpr char kStepLetters[7] = {'C', 'D', 'E', 'F', 'G', 'A', 'B'};

constexpr int kMinOctave = -2;
constexpr int kMaxOctave = 12;
constexpr int kMinSpellMidi = 12 * (kMinOctave + 1);
constexpr int kMaxSpellMidi = 12 * (kMaxOctave + 1) + 11;

int floorDiv(int a, int b) noexcept
{
    int q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0)))
        --q;
    return q;
}

struct StepAlter
{
    int step;
    int alter;
};

// Semitone above C -> spelling.
constexpr StepAlter kSharpSpelling[12] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}, {2, 0}, {3, 0},
                                          {3, 1}, {4, 0}, {4, 1}, {5, 0}, {5, 1}, {6, 0}};
constexpr StepAlter kFlatSpelling[12] = {{0, 0}, {1, -1}, {1, 0}, {2, -1}, {2, 0}, {3, 0},
                                         {4, -1}, {4, 0}, {5, -1}, {5, 0}, {6, -1}, {6, 0}};

} // namespace

Clef effectiveClef(Clef clef) noexcept
{
    return clef == Clef::Neutral ? Clef::G2 : clef;
}

int semitonesOfStep(int step) noexcept
{
    return kSemitonesOfStep[std::clamp(step, 0, 6)];
}

SpelledPitch sanitized(const SpelledPitch& pitch) noexcept
{
    SpelledPitch out;
    out.step = std::clamp(pitch.step, 0, 6);
    out.alter = std::clamp(pitch.alter, -2, 2);
    out.octave = std::clamp(pitch.octave, kMinOctave, kMaxOctave);
    return out;
}

int diatonicIndex(const SpelledPitch& pitch) noexcept
{
    const SpelledPitch p = sanitized(pitch);
    return 7 * p.octave + p.step;
}

int midiOf(const SpelledPitch& pitch) noexcept
{
    const SpelledPitch p = sanitized(pitch);
    return 12 * (p.octave + 1) + kSemitonesOfStep[p.step] + p.alter;
}

std::string spelledPitchName(const SpelledPitch& pitch)
{
    const SpelledPitch p = sanitized(pitch);
    std::string out(1, kStepLetters[p.step]);
    switch (p.alter)
    {
        case 1:
            out += '#';
            break;
        case 2:
            out += 'x';
            break;
        case -1:
            out += 'b';
            break;
        case -2:
            out += "bb";
            break;
        default:
            break;
    }
    return out + std::to_string(p.octave);
}

int bottomLineDiatonicIndex(Clef clef) noexcept
{
    switch (effectiveClef(clef))
    {
        case Clef::F4:
            return 7 * 2 + 4; // G2
        case Clef::C3:
            return 7 * 3 + 3; // F3 (middle C on the middle line)
        case Clef::C4:
            return 7 * 3 + 1; // D3 (middle C on the fourth line)
        case Clef::G2:
        case Clef::Neutral:
            break;
    }
    return 7 * 4 + 2; // E4
}

int staffPositionOfIndex(int diatonicIdx, Clef clef) noexcept
{
    // The index is bounded by the callers (sanitized pitches), but stay total for any int.
    const long long position = static_cast<long long>(diatonicIdx) - bottomLineDiatonicIndex(clef);
    return static_cast<int>(std::clamp<long long>(position, kMinStaffPosition, kMaxStaffPosition));
}

int staffPosition(const SpelledPitch& pitch, Clef clef) noexcept
{
    return staffPositionOfIndex(diatonicIndex(pitch), clef);
}

LedgerLines ledgerLinesFor(int position) noexcept
{
    LedgerLines out;
    if (position > kTopLinePosition)
        out.above = std::min((position - kTopLinePosition) / 2, kMaxLedgerLines);
    else if (position < kBottomLinePosition)
        out.below = static_cast<int>(
            std::min<long long>((static_cast<long long>(kBottomLinePosition) - position) / 2, kMaxLedgerLines));
    return out;
}

LedgerLines ledgerLinesFor(int lowestPosition, int highestPosition) noexcept
{
    const LedgerLines low = ledgerLinesFor(lowestPosition);
    const LedgerLines high = ledgerLinesFor(highestPosition);
    return {std::max(low.above, high.above), std::max(low.below, high.below)};
}

SpelledPitch spellMidi(int midi, int keyAccidentalCount, KeySpelling preference) noexcept
{
    const int m = std::clamp(midi, kMinSpellMidi, kMaxSpellMidi);
    const int semitone = m - 12 * floorDiv(m, 12);
    const int octave = floorDiv(m, 12) - 1;

    const int count = std::clamp(keyAccidentalCount, -7, 7);
    const bool flats = count < 0 || (count == 0 && preference == KeySpelling::Flats);

    SpelledPitch out;
    const StepAlter s = flats ? kFlatSpelling[semitone] : kSharpSpelling[semitone];
    out.step = s.step;
    out.alter = s.alter;
    out.octave = octave;

    // Notes that the key itself spells with an unusual name.
    if (count >= 6 && semitone == 5)
        out = {2, 1, octave}; // E#
    else if (count == 7 && semitone == 0)
        out = {6, 1, octave - 1}; // B#
    else if (count <= -6 && semitone == 11)
        out = {0, -1, octave + 1}; // Cb
    else if (count == -7 && semitone == 4)
        out = {3, -1, octave}; // Fb
    return sanitized(out);
}

int frettedMidi(const Track& track, const Note& note) noexcept
{
    // (An instrument that is not fretted has no strings: the pitch of a note is its Midi pitch, whatever string it names.)
    if (track.tabCapable && note.string >= 1 && note.string <= track.stringCount() && note.fret >= 0)
    {
        const int pitch = track.tuningMidi[static_cast<std::size_t>(note.string - 1)] + track.capo + note.fret;
        return std::clamp(pitch, 0, 127);
    }
    return note.midiPitch;
}

SpelledPitch writtenPitchOf(const Track& track, const Note& note, const KeySignature& writtenKey) noexcept
{
    if (note.writtenPitch)
        return sanitized(*note.writtenPitch);
    const int written = frettedMidi(track, note) + track.writtenOffsetSemitones();
    // The spelling preference of the file is only taken for a track that is transposed by semitones: Guitar Pro
    // writes "Flats" in every file, including guitars whose notes it spells with sharps.
    const KeySpelling preference = track.transposeChromatic != 0 ? writtenKey.transposeAs : KeySpelling::Unspecified;
    return spellMidi(written, writtenKey.accidentalCount, preference);
}

} // namespace tss::core
