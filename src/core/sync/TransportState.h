// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstdint>

namespace tss::core
{

/**
 * What the audio thread learned about the host transport in one processBlock call. A plain value
 * type: the audio thread fills it and publishes it through TransportSnapshot.
 */
struct TransportState
{
    /** Position at the start of the block, in quarter notes. Meaningful only when hasPosition. */
    double ppq = 0.0;
    /** Start of the bar that contains ppq, in quarter notes. Meaningful only when hasLastBarStart. */
    double ppqLastBarStart = 0.0;
    bool hasLastBarStart = false;
    double bpm = 120.0;
    int timeSigNum = 4;
    int timeSigDen = 4;
    bool isPlaying = false;
    bool isLooping = false;
    /** False when the host provides neither a PPQ position nor a time in seconds. */
    bool hasPosition = false;
    /** PositionInfo::getHostTimeNs() when the host provides it, otherwise 0. */
    std::int64_t hostTimeNs = 0;
    /** Monotonic clock (steady_clock) in nanoseconds at the moment the state was written. */
    std::int64_t wallTimeNs = 0;
    /** Incremented by the writer on every processBlock call. */
    std::uint64_t blockCounter = 0;

    // ---- Standalone internal transport only (see StandaloneTransport); false/0 for a host transport. ----

    /**
     * True when this state comes from the internal transport of the standalone app: `seconds` is the position
     * (score seconds, at the tempo of the score or the manual tempo, rate NOT applied) and `ppq` / `bpm` mean
     * nothing. The message thread turns the seconds into PPQ with a TempoMap.
     */
    bool hasSeconds = false;
    /** Position at the start of the block in score seconds. Meaningful only when hasSeconds. */
    double seconds = 0.0;
    /** Score seconds that pass per second of audio (the playback rate). Meaningful only when hasSeconds. */
    double rate = 1.0;
    /** Number of the last seek command the audio thread has applied (0: none yet). Only when hasSeconds. */
    std::uint64_t seekGeneration = 0;
    /**
     * Number of times the play head has wrapped at the end of the repeat range since the transport was created (never
     * reset; see "Repeat" in StandaloneTransport), counted up to the start of this block. Only when hasSeconds.
     */
    std::uint64_t wrapCount = 0;
    /**
     * A count-in was running at the start of this block (see "Count-in" in StandaloneTransport): the play head waits at
     * `seconds`. `countInBeat` beats of `countInBeats` had passed (accents every `countInBeatsPerBar`), one beat takes
     * `countInSecondsPerBeat` seconds of audio (the rate applied). Only when hasSeconds. This describes the START of the
     * block (for the countdown and the cursor): a count-in may end or begin inside a block, so whatever produces sound
     * per sample (the metronome, an audio track) must go by StandaloneBlock::segments instead.
     */
    bool countingIn = false;
    double countInBeat = 0.0;
    int countInBeats = 0;
    int countInBeatsPerBar = 4;
    double countInSecondsPerBeat = 0.0;
};

} // namespace tss::core
