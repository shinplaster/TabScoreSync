// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

#include <optional>

namespace tss::license
{

/**
 * Encryption by the operating system for the records that the app keeps on the computer.
 *
 * Windows: DPAPI (CryptProtectData with `purpose` as the additional entropy). User scope: only the same user on the
 * same computer can decrypt it. Machine scope (CRYPTPROTECT_LOCAL_MACHINE): any user of the same computer can decrypt
 * it (used for the copy in ProgramData that every Windows account of the computer reads). DPAPI adds a MAC, so a
 * changed byte makes unprotect() fail.
 *
 * Other platforms: NOT protected yet (the data is returned as it is). macOS gets the Keychain before the app is sold
 * there (roadmap, Phase 5c); until then the records rely on their checksum only.
 */
bool isProtectionAvailable() noexcept;

enum class ProtectionScope
{
    User,
    Machine
};

/** std::nullopt when the system call fails. */
std::optional<juce::MemoryBlock> protectData(const juce::MemoryBlock& plain, const juce::String& purpose,
                                             ProtectionScope scope = ProtectionScope::User);

/**
 * std::nullopt when the data was changed, was protected for another purpose, user or computer, or is not protected
 * data.
 */
std::optional<juce::MemoryBlock> unprotectData(const juce::MemoryBlock& protectedBytes, const juce::String& purpose);

} // namespace tss::license
