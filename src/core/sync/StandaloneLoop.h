// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstdint>

namespace tss::core
{

/** Shortest repeat range that the standalone transport accepts, in score seconds (a shorter one is ignored). */
inline constexpr double kMinLoopSeconds = 1.0e-3;

/** Most clicks of one count-in (8 bars of the longest bar that the transport counts). */
inline constexpr int kMaxCountInBeats = 8 * 64;
/** Most beats of a bar of a count-in, and the shortest and longest beat in score seconds. */
inline constexpr int kMaxCountInBeatsPerBar = 64;
inline constexpr double kMinCountInBeatSeconds = 1.0e-3;
inline constexpr double kMaxCountInBeatSeconds = 60.0;

/**
 * A count-in (design 3.3): `beats` clicks, evenly spaced, before the play head starts to move. The first click of every
 * `beatsPerBar` clicks is an accent. `beatSeconds` is the beat in SCORE seconds (rate not applied): the transport
 * divides it by its rate, so a count-in follows the playback speed (and the speed after a wrap, for a count-in before
 * every pass). The message thread plans it from the bar that playing starts at (core::planCountIn).
 */
struct CountIn
{
    int beats = 0;
    int beatsPerBar = 4;
    double beatSeconds = 0.5;

    bool operator==(const CountIn& other) const noexcept = default;
};

/** True when the transport can play `countIn`: 1..kMaxCountInBeats beats, 1..kMaxCountInBeatsPerBar per bar, a finite beat in range. */
bool isUsableCountIn(const CountIn& countIn) noexcept;

/**
 * The repeat range of the standalone transport, in score seconds (the seconds of StandaloneTransport: at the tempo
 * of the score or the manual tempo, the rate NOT applied). The message thread computes it from a range in PPQ with
 * the current tempo map and sends it with StandaloneTransport::setLoop(); see "Repeat" in StandaloneTransport.
 *
 * The range is half-open, [startSeconds, endSeconds): when the play head reaches `endSeconds` it continues at
 * `startSeconds` in the same sample.
 */
struct StandaloneLoop
{
    bool enabled = false;
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    /**
     * The transport ignores the loop until it has applied this seek generation (0: at once). A loop that belongs to a
     * new tempo base is tagged like the click schedule (core::scheduleValidFromGeneration): it waits for the seek that
     * moves the play head into the new base, so a block never mixes the old position with the new range.
     */
    std::uint64_t validFromSeekGeneration = 0;
    /** The count-in before every pass ("Before every pass"): played at every wrap, the play head waiting at `start`. */
    CountIn passCountIn;

    bool operator==(const StandaloneLoop& other) const noexcept = default;
};

/**
 * True when the transport can use `loop`: enabled, both ends finite, 0 <= start, end - start >= kMinLoopSeconds and
 * end <= `maxSeconds` (the furthest position of the transport). The validity generation is not looked at.
 */
bool isUsableLoop(const StandaloneLoop& loop, double maxSeconds) noexcept;

/**
 * Message thread: folds a position that the cursor estimator extrapolated past the end of the repeat range back into
 * it, so that the cursor goes on at the start of the range before the audio thread has reported its wrap (and the
 * end of the score is never seen while the whole song repeats).
 *
 * `blockStartSeconds` is the position that the transport last reported (TransportState::seconds). The fold applies
 * only when the loop is usable and that position lies inside the range ([start, end)): a transport that started after
 * the range does not wrap (it plays on to the end), so neither does the estimate. Then an estimate at or past the end
 * comes back as start + (estimate - end), kept inside the range. Anything else is returned unchanged.
 */
double foldIntoLoop(double estimateSeconds, double blockStartSeconds, const StandaloneLoop& loop) noexcept;

/**
 * Message thread: the position that is being HEARD (see core::compensatedSeconds) while playing, once the transport
 * has wrapped at least once since the playing started (no seek pending). The live position minus the output latency
 * (latency * rate score seconds) is what comes out of the speakers; while the sound of the end of the range is still
 * on its way, that lies before the start of the range and is mapped back to the end: end - (start - shifted), never
 * earlier than the start. Otherwise the shifted position (never below 0, never above `liveSeconds`). Unlike
 * compensatedSeconds there is no floor at the place the playing started from: the range has been played through.
 * A loop that is not usable, or a live position outside it, gives the shifted position. A non-finite `liveSeconds` is
 * returned as it is; the latency and the rate are sanitised as in compensatedSeconds.
 */
double compensatedLoopSeconds(double liveSeconds, double latencySeconds, double rate, const StandaloneLoop& loop,
                              double maxSeconds) noexcept;

} // namespace tss::core
