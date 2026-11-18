// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstddef>

#include <juce_core/juce_core.h>

namespace tss::core
{

/** Number of hex characters of a SHA-256 digest. */
inline constexpr int kSha256HexLength = 64;

/**
 * SHA-256 of the bytes as 64 lowercase hex characters (juce::SHA256 from juce_cryptography). Returns an empty string
 * when memory runs out. Never throws.
 */
juce::String sha256Hex(const void* data, std::size_t size) noexcept;

/** True for exactly 64 hex characters (either case). */
bool isValidSha256Hex(const juce::String& text) noexcept;

/** The text as 64 lowercase hex characters, or an empty string when it is not a valid digest. */
juce::String normalizedSha256Hex(const juce::String& text) noexcept;

} // namespace tss::core
