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
    Failed,
    /**
     * Standalone: the score has an embedded audio track, but it is not decoded because the trial has ended (owner's
     * decision D1 of the standalone polish: the audio track is part of the full version).
     */
    NeedsLicense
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

/** What the Audio track section of the practice panel shows (design 6.4). */
struct AudioPanelText
{
    /** There is audio to switch on or off and to set the volume of (loading or loaded); false dims the section. */
    bool available = false;
    /** Nothing but the switch keeps it silent: the waveform icon (dimmed while switched off). False: the crossed-out
        icon. */
    bool playable = false;
    /** What the loaded audio is, "WAV · 48 kHz · 3:58 · 14 sync points"; empty until it is loaded. */
    std::string format;
    /** What stands in the way or what happens ("Audio needs Tempo: Score", "Loading the audio track…", "This file has
        no audio track"); empty when there is nothing to say. */
    std::string state;
    /** `state` is a problem (shown in the warning colour). */
    bool warning = false;

    bool operator==(const AudioPanelText& other) const noexcept = default;
};

/** The Audio track section's text for the loaded score's audio (the same words as audioStatusLine). A `rate` other
    than 1 says "Time-stretched to 70% (pitch kept)" for audio that plays. */
AudioPanelText audioPanelText(const AudioLoadStatus& status, AudioBlocker blocker, std::size_t syncPoints,
                              double rate = 1.0);

} // namespace tss::core
