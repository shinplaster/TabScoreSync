// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

namespace tss::plugin
{

/**
 * What StandaloneApp.cpp needs from the processor to report the output latency of the audio device.
 *
 * StandaloneApp.cpp cannot include PluginProcessor.h: on macOS the JUCE standalone wrapper headers that it must include
 * first define `Point` as a macro (`juce::Point`), which breaks every later `juce::Point` (PluginProcessor.h has one).
 * This header has no JUCE dependency, so it is safe to include after the wrapper headers; the app reaches the processor
 * by a dynamic_cast from its juce::AudioProcessor. Message thread only.
 */
class OutputLatencySink
{
public:
    /** The output latency in seconds (already sanitized by the caller, see core::sanitizedOutputLatency). */
    virtual void setOutputLatencySeconds(double seconds) noexcept = 0;

protected:
    ~OutputLatencySink() = default;
};

} // namespace tss::plugin
