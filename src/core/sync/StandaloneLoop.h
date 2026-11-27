// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstdint>

namespace tss::core
{

/** Shortest repeat range that the standalone transport accepts, in score seconds (a shorter one is ignored). */
inline constexpr double kMinLoopSeconds = 1.0e-3;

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
