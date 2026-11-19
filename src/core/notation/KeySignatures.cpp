// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/KeySignatures.h"

#include "core/notation/StaffPosition.h"

#include <algorithm>
#include <cstdlib>

namespace tss::core
{

namespace
{

constexpr int kSharpOrder[7] = {3, 0, 4, 1, 5, 2, 6}; // F C G D A E B
constexpr int kFlatOrder[7] = {6, 2, 5, 1, 4, 0, 3};  // B E A D G C F

// Staff positions of the signs in the order above, per clef (G2, F4, C3, C4).
constexpr int kSharpPositions[4][7] = {
    {8, 5, 9, 6, 3, 7, 4}, // G2: F5 C5 G5 D5 A4 E5 B4
    {6, 3, 7, 4, 1, 5, 2}, // F4: F3 C3 G3 D3 A2 E3 B2
    {7, 4, 8, 5, 2, 6, 3}, // C3: F4 C4 G4 D4 A3 E4 B3
    {2, 6, 3, 7, 4, 8, 5}, // C4: F3 C4 G3 D4 A3 E4 B3
};
constexpr int kFlatPositions[4][7] = {
    {4, 7, 3, 6, 2, 5, 1}, // G2: B4 E5 A4 D5 G4 C5 F4
    {2, 5, 1, 4, 0, 3, -1}, // F4: B2 E3 A2 D3 G2 C3 F2
    {3, 6, 2, 5, 1, 4, 0}, // C3: B3 E4 A3 D4 G3 C4 F3
    {5, 8, 4, 7, 3, 6, 2}, // C4: B3 E4 A3 D4 G3 C4 F3
};

int clefIndex(Clef clef) noexcept
{
    switch (effectiveClef(clef))
    {
        case Clef::F4:
            return 1;
        case Clef::C3:
            return 2;
        case Clef::C4:
            return 3;
        default:
            break;
    }
    return 0;
}

KeyAccidental signAt(int index, bool sharps, Clef clef, AccidentalKind kind)
{
    const int c = clefIndex(clef);
    KeyAccidental a;
    a.position = sharps ? kSharpPositions[c][index] : kFlatPositions[c][index];
    a.kind = kind;
    a.step = sharps ? kSharpOrder[index] : kFlatOrder[index];
    return a;
}

} // namespace

int transposeKeyCount(int accidentalCount, int semitones, KeySpelling tieBreak) noexcept
{
    const int count = std::clamp(accidentalCount, -7, 7);
    const int shift = semitones % 12;
    if (shift == 0)
        return count;
    // Moving up a semitone adds 7 fifths (a fifth is 7 semitones, and 7 * 7 = 49 = 1 mod 12).
    int r = (count + 7 * shift) % 12;
    if (r < 0)
        r += 12;
    // r (0..11) and r - 12 name the same key; the key with fewer accidentals is the simpler one.
    if (r == 6)
        return tieBreak == KeySpelling::Flats ? -6 : 6;
    return r <= 5 ? r : r - 12;
}

KeySignature writtenKey(const KeySignature& concertKey, const Track& track) noexcept
{
    KeySignature out = concertKey;
    out.accidentalCount =
        transposeKeyCount(concertKey.accidentalCount, track.writtenOffsetSemitones(), concertKey.transposeAs);
    return out;
}

std::vector<KeyAccidental> keySignatureAccidentals(int accidentalCount, Clef clef)
{
    const int count = std::clamp(accidentalCount, -7, 7);
    std::vector<KeyAccidental> out;
    out.reserve(static_cast<std::size_t>(std::abs(count)));
    for (int i = 0; i < std::abs(count); ++i)
        out.push_back(signAt(i, count > 0, clef, count > 0 ? AccidentalKind::Sharp : AccidentalKind::Flat));
    return out;
}

std::vector<KeyAccidental> keyCancellationNaturals(int previousCount, int newCount, Clef clef)
{
    const int previous = std::clamp(previousCount, -7, 7);
    const int next = std::clamp(newCount, -7, 7);
    std::vector<KeyAccidental> out;
    if (previous == 0 || next != 0)
        return out;
    for (int i = 0; i < std::abs(previous); ++i)
        out.push_back(signAt(i, previous > 0, clef, AccidentalKind::Natural));
    return out;
}

} // namespace tss::core
