// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

namespace tss::core
{

inline constexpr double kDefaultAudioTrackVolume = 0.8;

/**
 * The audio track of the standalone app (embedded audio, PR 6): on or off and the volume. Persisted in the plugin state
 * (<AudioTrack>); the plugin build reads and writes it but never plays audio. "On" means: play the audio of a score
 * that has one (a score whose BackingTrack/Enabled is false still opens with it on; the switch is the user's).
 */
struct AudioTrackSettings
{
    bool enabled = true;
    /** The position of the volume control, in [0, 1]; 0 is silent (see audioTrackGain()). */
    double volume = kDefaultAudioTrackVolume;

    bool operator==(const AudioTrackSettings& other) const noexcept = default;
};

/** The settings with the volume forced into [0, 1] (NaN gives the default). */
AudioTrackSettings sanitizedAudioTrack(AudioTrackSettings settings) noexcept;

/** The linear gain of a volume position: the same perceptual curve as the metronome (metronomeGain). */
float audioTrackGain(double volume) noexcept;

} // namespace tss::core
