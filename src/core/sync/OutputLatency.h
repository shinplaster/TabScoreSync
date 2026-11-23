// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

namespace tss::core
{

/** Largest output latency that is used (seconds); a device that reports more is taken to be mistaken. */
inline constexpr double kMaxOutputLatencySeconds = 1.0;

/**
 * An output latency forced into [0, kMaxOutputLatencySeconds] (NaN, infinity and negative values give 0).
 *
 * What the latency is. The standalone transport moves along while a block is processed, but the sound of that block
 * is heard later: one buffer plus whatever the device adds. juce::AudioIODevice::getOutputLatencyInSamples() already
 * includes the buffer of the device in every backend that the standalone app uses (checked in the JUCE sources that
 * this project builds against): WASAPI reports `latencySamples + currentBufferSizeSamples`, DirectSound reports
 * `1.5 * buffer size`, ASIO reports the output latency of the driver (which includes the driver's buffer) and
 * CoreAudio reports `device latency + safety offset + buffer size + stream latency`. So the caller must NOT add the
 * buffer size again: the latency in seconds is `getOutputLatencyInSamples() / sampleRate` and nothing else.
 */
double sanitizedOutputLatency(double seconds) noexcept;

/**
 * The position (score seconds) that is being HEARD while the standalone transport is at `liveSeconds`: the cursor is
 * drawn there so that it agrees with the metronome click that comes out of the speakers.
 *
 * While playing, the sound lags the transport by `latencySeconds` of audio, which is `latencySeconds * rate` score
 * seconds, so the result is `liveSeconds - latencySeconds * rate`. The result is `liveSeconds` itself (no
 * compensation) when:
 *  - the transport is not playing (the cursor shows where playing will go on from), or
 *  - a seek is pending (the target is shown until the audio thread has applied it).
 *
 * `floorSeconds` is where the playing started: the target of the last seek, or the position that the transport was
 * stopped at. The result is never earlier than that (the first `latency` of a playback would otherwise show the
 * cursor jumping back from the place that was just chosen), never earlier than 0, and never later than `liveSeconds`.
 * A non-finite `liveSeconds` is returned as it is; a non-finite `floorSeconds` counts as `liveSeconds` (no
 * compensation); a rate that is not positive and finite counts as 1.
 */
double compensatedSeconds(double liveSeconds, double latencySeconds, double rate, bool playing, bool seekPending,
                          double floorSeconds) noexcept;

} // namespace tss::core
