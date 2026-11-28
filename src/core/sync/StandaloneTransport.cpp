// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/StandaloneTransport.h"

namespace tss::core
{

TransportState secondsEstimatorInput(const TransportState& state) noexcept
{
    TransportState input = state;
    input.ppq = state.seconds;
    input.bpm = 60.0 * state.rate;
    input.hasPosition = state.hasPosition && state.hasSeconds;
    input.isPlaying = state.isPlaying && !state.countingIn; // the play head waits during a count-in
    input.isLooping = false;
    input.hasLastBarStart = false;
    return input;
}

} // namespace tss::core
