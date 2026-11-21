// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/ChordLayout.h"

#include "core/notation/StaffPosition.h"

#include <algorithm>
#include <cstdlib>
#include <numeric>

namespace tss::core
{

NoteheadKind noteheadKindOf(const Rational& noteValue) noexcept
{
    static const Rational kWhole(1, 1);
    static const Rational kHalf(1, 2);
    if (noteValue >= kWhole)
        return NoteheadKind::Whole;
    if (noteValue >= kHalf)
        return NoteheadKind::Half;
    return NoteheadKind::Black;
}

NoteheadStyle noteheadStyleOf(const NoteEffects& effects) noexcept
{
    if (effects.deadNote)
        return NoteheadStyle::Dead;
    if (effects.harmonic == HarmonicType::Natural)
        return NoteheadStyle::Diamond;
    return NoteheadStyle::Normal;
}

const smufl::NoteheadMetrics& noteheadMetrics(NoteheadKind kind, NoteheadStyle style) noexcept
{
    const auto index = static_cast<std::size_t>(kind);
    switch (style)
    {
        case NoteheadStyle::Dead:
            return smufl::kNoteheadX[index];
        case NoteheadStyle::Diamond:
            return smufl::kNoteheadDiamond[index];
        case NoteheadStyle::Normal:
            break;
    }
    return smufl::kNoteheadNormal[index];
}

StemDirection stemDirectionFor(std::span<const int> positions) noexcept
{
    if (positions.empty())
        return StemDirection::Down;
    const auto [lowest, highest] = std::minmax_element(positions.begin(), positions.end());
    const int below = kMiddleLinePosition - *lowest;
    const int above = *highest - kMiddleLinePosition;
    return below > above ? StemDirection::Up : StemDirection::Down;
}

std::vector<NoteheadSide> noteheadSides(std::span<const int> positions, StemDirection direction)
{
    const std::size_t n = positions.size();
    std::vector<NoteheadSide> sides(n, NoteheadSide::Normal);
    if (n < 2)
        return sides;

    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t{0});
    // From the base of the stem: upward for an up stem, downward for a down stem.
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b)
                     {
                         return direction == StemDirection::Up ? positions[a] < positions[b]
                                                               : positions[a] > positions[b];
                     });
    for (std::size_t k = 1; k < n; ++k)
    {
        const std::size_t previous = order[k - 1];
        const std::size_t current = order[k];
        if (std::abs(positions[current] - positions[previous]) <= 1 && sides[previous] == NoteheadSide::Normal)
            sides[current] = NoteheadSide::Flipped;
    }
    return sides;
}

int standardStemEndPosition(int lowestPosition, int highestPosition, StemDirection direction) noexcept
{
    constexpr int kStemLengthSteps = 7; // 3.5 staff spaces
    if (direction == StemDirection::Up)
        return std::max(highestPosition + kStemLengthSteps, kMiddleLinePosition);
    return std::min(lowestPosition - kStemLengthSteps, kMiddleLinePosition);
}

StemDirection voiceStemDirection(int voiceIndex) noexcept
{
    return voiceIndex % 2 == 0 ? StemDirection::Up : StemDirection::Down;
}

std::vector<StemDirection> voiceStemDirections(const Bar& bar)
{
    std::vector<StemDirection> directions(bar.voices.size());
    std::size_t active = 0;
    bool anyUp = false;
    bool anyDown = false;
    for (std::size_t v = 0; v < bar.voices.size(); ++v)
    {
        directions[v] = voiceStemDirection(static_cast<int>(v));
        if (bar.voices[v].beats.empty())
            continue;
        ++active;
        (directions[v] == StemDirection::Up ? anyUp : anyDown) = true;
    }
    if (active >= 2 && !(anyUp && anyDown))
    {
        // The voices that are there would all point the same way: the first is up, the next one down, and so on.
        std::size_t rank = 0;
        for (std::size_t v = 0; v < bar.voices.size(); ++v)
            if (!bar.voices[v].beats.empty())
                directions[v] = rank++ % 2 == 0 ? StemDirection::Up : StemDirection::Down;
    }
    return directions;
}

int activeVoiceCount(const Bar& bar) noexcept
{
    int count = 0;
    for (const auto& voice : bar.voices)
        if (!voice.beats.empty())
            ++count;
    return count;
}

bool isMultiVoice(const Bar& bar) noexcept
{
    return activeVoiceCount(bar) > 1;
}

int restBaselinePosition(int restKind, StemDirection voiceDirection, bool multiVoice) noexcept
{
    const int kind = std::clamp(restKind, 0, smufl::kRestKindCount - 1);
    const int base = kind == 0 ? 6 : kMiddleLinePosition;
    if (!multiVoice)
        return base;
    const int shift = kind <= 1 ? 2 : 4;
    return voiceDirection == StemDirection::Up ? base + shift : base - shift;
}

VoiceOverlap voiceOverlap(std::span<const int> upperVoice, NoteheadKind upperKind, std::span<const int> lowerVoice,
                          NoteheadKind lowerKind) noexcept
{
    if (upperVoice.empty() || lowerVoice.empty())
        return VoiceOverlap::None;
    const int upperLowest = *std::min_element(upperVoice.begin(), upperVoice.end());
    const int lowerHighest = *std::max_element(lowerVoice.begin(), lowerVoice.end());
    if (upperLowest > lowerHighest + 1)
        return VoiceOverlap::None;

    // Pairs of notes within a step of each other: counted over the sorted lower voice (n log n, and over as soon as there are
    // two of them).
    std::vector<int> lower(lowerVoice.begin(), lowerVoice.end());
    std::sort(lower.begin(), lower.end());
    int closePairs = 0;
    bool exactUnison = false;
    for (const int u : upperVoice)
    {
        const auto first = std::lower_bound(lower.begin(), lower.end(), u - 1);
        const auto last = std::upper_bound(first, lower.end(), u + 1);
        const auto count = last - first;
        if (count == 0)
            continue;
        closePairs += static_cast<int>(count);
        if (closePairs > 1)
            return VoiceOverlap::OffsetLowerVoice;
        exactUnison = *first == u;
    }
    if (closePairs == 1 && exactUnison && upperKind == lowerKind)
        return VoiceOverlap::SharedNotehead;
    return VoiceOverlap::OffsetLowerVoice;
}

} // namespace tss::core
