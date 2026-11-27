// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstddef>
#include <string>

namespace tss::core
{

/** Where the audio of the loaded score stands (standalone app; the loading itself is src/plugin/AudioTrackService). */
enum class AudioLoadState
{
    /** The score has no BackingTrack. */
    NoTrack,
    /** A BackingTrack whose audio is not in the file (an empty or refused EmbeddedFilePath). */
    NotEmbedded,
    /** A BackingTrack that is not an embedded file (Guitar Pro 8 also knows a YouTube video). */
    NotLocal,
    Loading,
    Ready,
    Failed
};

struct AudioLoadStatus
{
    AudioLoadState state = AudioLoadState::NoTrack;
    /** Ready: what it is ("WAV · 48 kHz · 3:58"); Failed: why (a short English sentence); Loading: what it waits for
        (empty while decoding). Empty otherwise. */
    std::string detail;

    bool operator==(const AudioLoadStatus& other) const noexcept = default;
};

/** Why loaded audio does not play (in the order they are checked). */
enum class AudioBlocker
{
    None,
    /** The user switched the audio track off. */
    SwitchedOff,
    /** Tempo: Manual (a constant tempo cannot follow the audio). */
    NeedsTempoScore,
    /** Expand repeats off (the audio is recorded in the play order). */
    NeedsExpandRepeats,
    /** No sync point could be placed on the play order. */
    NoSyncPoints
};

struct AudioConditions
{
    bool enabled = true;
    bool tempoFromScore = true;
    bool expandRepeats = true;
    /** AudioSyncMap::audioAligned() of the play order. */
    bool aligned = false;
};

/** The first reason in the order of AudioBlocker that keeps the audio silent; None when it may play. */
AudioBlocker audioBlocker(const AudioConditions& conditions) noexcept;

/** "m:ss" (or "h:mm:ss") of a length in seconds; "0:00" for anything unusable. */
std::string formatAudioDuration(double seconds);

/**
 * One line for the user about the audio track: what it is and whether it plays, e.g. "WAV · 48 kHz · 3:58 · 14 sync
 * points", "Audio needs Tempo: Score", "This file has no audio track", "Loading the audio track…". A `rate` other than
 * 1 adds "time-stretched to 70% (pitch kept)" to a line of audio that plays.
 */
std::string audioStatusLine(const AudioLoadStatus& status, AudioBlocker blocker, std::size_t syncPoints,
                            double rate = 1.0);

} // namespace tss::core
