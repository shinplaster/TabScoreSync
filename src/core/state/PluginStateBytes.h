// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/state/PluginState.h"

#include <cstddef>
#include <optional>

#include <juce_core/juce_core.h>

namespace tss::core
{

/** Largest block that setStateInformation can hand over: the XML text, the trailer header and a 64 MiB score. */
inline constexpr std::size_t kMaxStateBlockBytes =
    kMaxStateBytes + kEmbedTrailerHeaderBytes + static_cast<std::size_t>(kMaxEmbeddedFileBytes);

/**
 * Binary form of the plugin state as handed to and from the host.
 *
 * Writing: the state document (see toXml) as plain UTF-8 text without a terminating NUL, and, only when
 * willWriteEmbeddedScore() is true, the embedded score as a binary trailer:
 *
 *   [XML UTF-8 text][0x00]["TSSEMBED" 8 bytes][format u32 LE = 1][length u64 LE][raw .gp bytes]
 *
 * The XML part is limited to kMaxStateBytes as always. The XML carries the SHA-256 and the size of the embedded
 * file in <Embed>, which the reader checks against the trailer.
 * serializeState() never throws; std::nullopt means that an allocation failed.
 *
 * Reading accepts two encodings:
 *  - plain UTF-8 XML text with an optional trailer (what serializeState writes), and
 *  - the wrapper of juce::AudioProcessor::copyXmlToBinary (magic 0x21324356, 32-bit little-endian
 *    length, UTF-8 text, NUL), which Phase 0 builds wrote for <TabScoreSyncState version="1"/>.
 * The wrapper is unpacked here by hand because juce_audio_processors is not available to core
 * (and its decoder parses XML, which is not allowed on the audio thread anyway).
 *
 * The trailer is read tolerantly: a wrong magic, an unknown format version, a length that does not match the
 * bytes that follow, a length above kMaxEmbeddedFileBytes, an <Embed> element without a matching sha256 and size,
 * a SHA-256 that does not match, or enabled="0" drops the embedded copy only; the rest of the state is read as usual.
 */
std::optional<juce::MemoryBlock> serializeState(const PluginState& state, const StateWriteOptions& options = {}) noexcept;

/**
 * Decodes either encoding and parses it with parsePluginState() (a "~/" path is expanded with `homePath`). The
 * returned state has embeddedBytes only when the trailer passed every check above. Computes a SHA-256 over the
 * trailer (about 0.3 s for 64 MiB): call it on a thread that may take that long (the message thread). Never throws.
 */
std::optional<PluginState> parseStateBytes(const void* data, std::size_t size, const juce::String& homePath = {});

} // namespace tss::core
