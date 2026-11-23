// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

namespace tss::core
{

inline constexpr double kDefaultMetronomeVolume = 0.7;

/**
 * The metronome of the standalone app (Phase 6d): on or off and the volume. Persisted in the plugin state (and
 * harmless in the plugin build, which never plays a click).
 */
struct MetronomeSettings
{
    bool enabled = false;
    /** The position of the volume control, in [0, 1]; 0 is silent (see metronomeGain()). */
    double volume = kDefaultMetronomeVolume;

    bool operator==(const MetronomeSettings& other) const noexcept = default;
};

/** The settings with the volume forced into [0, 1] (NaN gives the default). */
MetronomeSettings sanitizedMetronome(MetronomeSettings settings) noexcept;

/**
 * The linear amplitude factor of a volume control position: a perceptual curve that is linear in dB between
 * -40 dB (just above 0) and 0 dB (1.0), and exactly 0 for 0 (and for anything at or below 0.001 or NaN). The
 * volume is forced into [0, 1] first.
 */
float metronomeGain(double volume) noexcept;

} // namespace tss::core
