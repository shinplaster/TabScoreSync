// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/TimeStretcher.h"

#include <memory>

namespace tss::audio
{

/**
 * core::TimeStretcher with Signalsmith Stretch (MIT; https://github.com/Signalsmith-Audio/signalsmith-stretch, pinned
 * in the top-level CMakeLists.txt): two channels, its default preset (blocks of 120 ms every 30 ms) with the
 * computation split over the intervals (one interval more latency, half the worst block; see the CPU test) for the
 * given sample rate. The constructor allocates everything (message thread); seek() and process() then work in the room
 * it reserved (checked by a test that counts allocations). The output is fixed to a time-stretch: no pitch or formant
 * change.
 */
class SignalsmithTimeStretcher final : public core::TimeStretcher
{
public:
    /** Throws std::bad_alloc when memory runs out. `sampleRate` must be positive. */
    explicit SignalsmithTimeStretcher(double sampleRate);
    ~SignalsmithTimeStretcher() override;

    int inputLatency() const noexcept override;
    int outputLatency() const noexcept override;
    int seekLength() const noexcept override;
    void seek(const float* const* input, int inputSamples, double rate) noexcept override;
    void process(const float* const* input, int inputSamples, float* const* output,
                 int outputSamples) noexcept override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

/**
 * Makes the stretch kit for decoded audio at `sampleRate` (two SignalsmithTimeStretchers and their room). Null when
 * memory runs out (the audio then plays at 100 % only). Message thread or a background thread; never the audio thread.
 */
std::shared_ptr<core::AudioStretchKit> makeStretchKit(double sampleRate) noexcept;

} // namespace tss::audio
