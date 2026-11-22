// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"

#include <cstdint>
#include <vector>

namespace tss::core
{

/**
 * Which beats show a dynamic marking (ppp ... fff).
 *
 * Guitar Pro writes the dynamic on every beat, so a marking is drawn only where the value changes: a beat shows one when its
 * value differs from that of the previous beat IN THE SAME VOICE (the voice slot of the bar, followed from bar to bar), and the
 * first beat of every voice in the piece always shows one (Guitar Pro 8 does the same, so every score has an "f" in bar 1).
 * Rests and grace beats neither show a marking nor take part in the comparison. Each staff has its own: the markings of the staves of
 * a grand staff are found one staff at a time (a voice slot of one staff is not the voice slot of another).
 */
struct BarDynamicMarks
{
    /** [voice][beat index in the voice]: 1 = the beat shows its dynamic. Same shape as the bar's voices. */
    std::vector<std::vector<std::uint8_t>> shown;

    bool isShown(std::size_t voice, std::size_t beat) const noexcept
    {
        return voice < shown.size() && beat < shown[voice].size() && shown[voice][beat] != 0;
    }
};

/** One entry per bar of staff `staffIndex` of the track (empty for a track without that staff). Never throws. */
std::vector<BarDynamicMarks> findShownDynamics(const Track& track, std::size_t staffIndex = 0);

} // namespace tss::core
