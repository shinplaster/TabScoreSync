// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/notation/Accidentals.h"

#include "core/notation/StaffPosition.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace tss::core
{

namespace
{

constexpr int kSharpOrder[7] = {3, 0, 4, 1, 5, 2, 6}; // F C G D A E B
constexpr int kFlatOrder[7] = {6, 2, 5, 1, 4, 0, 3};  // B E A D G C F

} // namespace

AccidentalKind accidentalKindForAlter(int alter) noexcept
{
    switch (std::clamp(alter, -2, 2))
    {
        case -2:
            return AccidentalKind::DoubleFlat;
        case -1:
            return AccidentalKind::Flat;
        case 1:
            return AccidentalKind::Sharp;
        case 2:
            return AccidentalKind::DoubleSharp;
        default:
            break;
    }
    return AccidentalKind::Natural;
}

int keyAlterOfStep(int keyAccidentalCount, int step) noexcept
{
    const int count = std::clamp(keyAccidentalCount, -7, 7);
    const int clampedStep = std::clamp(step, 0, 6);
    const int* order = count >= 0 ? kSharpOrder : kFlatOrder;
    for (int i = 0; i < std::abs(count); ++i)
        if (order[i] == clampedStep)
            return count > 0 ? 1 : -1;
    return 0;
}

BarAccidentals::BarAccidentals(int keyAccidentalCount) noexcept
    : keyCount(std::clamp(keyAccidentalCount, -7, 7))
{
    overridden.fill(kUnset);
}

int BarAccidentals::currentAlter(int step, int octave) const noexcept
{
    const int s = std::clamp(step, 0, 6);
    const int o = std::clamp(octave, kMinOctave, kMaxOctave);
    const std::int8_t value = overridden[static_cast<std::size_t>((o - kMinOctave) * 7 + s)];
    return value == kUnset ? keyAlterOfStep(keyCount, s) : value;
}

AccidentalKind BarAccidentals::decide(const SpelledPitch& pitch, bool tieDestination) noexcept
{
    const SpelledPitch p = sanitized(pitch);
    const bool differs = currentAlter(p.step, p.octave) != p.alter;
    if (differs)
        overridden[static_cast<std::size_t>((p.octave - kMinOctave) * 7 + p.step)] = static_cast<std::int8_t>(p.alter);
    // A tie destination sets the state but shows no sign.
    return differs && !tieDestination ? accidentalKindForAlter(p.alter) : AccidentalKind::None;
}

bool accidentalsCollide(int higherPosition, AccidentalKind higher, int lowerPosition, AccidentalKind lower) noexcept
{
    if (higher == AccidentalKind::None || lower == AccidentalKind::None)
        return false;
    const auto& upperBox = smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(higher))];
    const auto& lowerBox = smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(lower))];
    // Room needed between the two note positions, in staff spaces; one step is half a space.
    const float needed = -upperBox.swY + lowerBox.neY;
    const int neededSteps = static_cast<int>(std::ceil(needed * 2.0f - 1.0e-3f));
    return higherPosition - lowerPosition < neededSteps;
}

std::vector<AccidentalPlacement> placeAccidentals(std::span<const AccidentalItem> items, float noteGap,
                                                  float columnGap)
{
    const std::size_t n = items.size();
    std::vector<AccidentalPlacement> result(n);
    if (n == 0)
        return result;

    // Signs with the same position and the same kind are the same sign (several voices on one note): they share one entry,
    // so the work is bounded by the number of positions and kinds, not by the number of notes. Highest first.
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b)
                     {
                         if (items[a].position != items[b].position)
                             return items[a].position > items[b].position;
                         return static_cast<int>(items[a].kind) < static_cast<int>(items[b].kind);
                     });
    std::vector<std::size_t> reps;       // the first item of every distinct (position, kind), highest first
    std::vector<std::size_t> repOf(n);   // item -> index into reps
    for (const std::size_t k : order)
    {
        if (reps.empty() || items[reps.back()].position != items[k].position || items[reps.back()].kind != items[k].kind)
            reps.push_back(k);
        repOf[k] = reps.size() - 1;
    }
    const std::size_t m = reps.size();

    // At most kMaxAccidentalColumns columns: a sign that fits in none of them goes into the last one (overlapping), without
    // scanning, so that a hostile chord costs m * kMaxAccidentalColumns collision tests per column member at the most.
    std::vector<std::vector<std::size_t>> columns; // of indices into reps
    std::vector<std::size_t> columnOf(m, 0);
    const auto collides = [&](std::size_t candidate, const std::vector<std::size_t>& column)
    {
        const AccidentalItem& c = items[reps[candidate]];
        for (const std::size_t other : column)
        {
            const AccidentalItem& o = items[reps[other]];
            const bool candidateHigher = c.position >= o.position;
            if (candidateHigher ? accidentalsCollide(c.position, c.kind, o.position, o.kind)
                                : accidentalsCollide(o.position, o.kind, c.position, c.kind))
                return true;
        }
        return false;
    };

    std::size_t front = 0;
    std::size_t back = m; // exclusive
    bool takeFront = true;
    while (front < back)
    {
        const std::size_t index = takeFront ? front++ : --back; // reps are sorted from the top
        takeFront = !takeFront;

        std::size_t column = 0;
        while (column < columns.size() && collides(index, columns[column]))
            ++column;
        if (column == columns.size())
        {
            if (columns.size() < kMaxAccidentalColumns)
                columns.emplace_back();
            else
                column = columns.size() - 1;
        }
        columns[column].push_back(index);
        columnOf[index] = column;
    }

    // Column offsets: every column is as wide as its widest glyph.
    std::vector<float> columnRight(columns.size());
    float edge = noteGap;
    for (std::size_t c = 0; c < columns.size(); ++c)
    {
        columnRight[c] = edge;
        float width = 0.0f;
        for (const std::size_t r : columns[c])
        {
            const AccidentalKind kind = items[reps[r]].kind;
            if (kind != AccidentalKind::None)
                width = std::max(width, smufl::kAccidentalBoxes[static_cast<std::size_t>(accidentalGlyphIndex(kind))].neX);
        }
        edge += width + columnGap;
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::size_t column = columnOf[repOf[i]];
        result[i].column = static_cast<int>(column);
        result[i].rightEdgeOffset = columnRight[column];
    }
    return result;
}

} // namespace tss::core
