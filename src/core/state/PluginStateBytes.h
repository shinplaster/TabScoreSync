// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/state/PluginState.h"

#include <cstddef>
#include <optional>

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Binary form of the plugin state as handed to and from the host.
 *
 * Writing: the state document (see toXml) as plain UTF-8 text without a terminating NUL.
 * serializeState() never throws; std::nullopt means that an allocation failed.
 *
 * Reading accepts two encodings:
 *  - plain UTF-8 XML text (what serializeState writes), and
 *  - the wrapper of juce::AudioProcessor::copyXmlToBinary (magic 0x21324356, 32-bit little-endian
 *    length, UTF-8 text, NUL), which Phase 0 builds wrote for <TabScoreSyncState version="1"/>.
 * The wrapper is unpacked here by hand because juce_audio_processors is not available to core
 * (and its decoder parses XML, which is not allowed on the audio thread anyway).
 */
std::optional<juce::MemoryBlock> serializeState(const PluginState& state) noexcept;

/** Decodes either encoding and parses it with parsePluginState(). Never throws. */
std::optional<PluginState> parseStateBytes(const void* data, std::size_t size);

} // namespace tss::core
