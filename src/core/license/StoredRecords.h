// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/LicenseInput.h"
#include "core/license/MachineHash.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tss::core::license
{

/*
 * The records that the app keeps on the computer. They are serialised here and then encrypted by the platform layer
 * (src/license: DPAPI on Windows) before they are written; the platform layer also decides where they go. Each
 * record ends with a keyed BLAKE2b checksum. On Windows DPAPI already detects any change (it adds its own MAC); the
 * checksum catches damage on platforms whose protection is weaker. Neither is a secret: what makes the licensed state
 * unforgeable is the server's signature on the license token, and a broken trial record ends the trial.
 */

/** Longest text a record stores per field; longer values are refused before they are stored (see LicenseManager). */
inline constexpr std::size_t kMaxStoredTextBytes = 1024;

inline constexpr std::uint64_t kTrialFlagExpired = 0x01; // the trial was ended (a damaged record was found)

/** The local record of the trial (kept in several places; see TrialEvaluator). */
struct TrialRecord
{
    MachineHash machine{};
    std::int64_t firstRun = 0; // Unix seconds: the start of the trial
    std::int64_t lastSeen = 0; // Unix seconds: the latest time the app ran (detects a clock that was set back)
    std::uint64_t flags = 0;

    bool operator==(const TrialRecord&) const = default;
};

std::vector<std::uint8_t> serializeTrialRecord(const TrialRecord& record);
/** std::nullopt for anything that is not an intact record of this format. */
std::optional<TrialRecord> parseTrialRecord(std::span<const std::uint8_t> bytes);

/**
 * What the app keeps about the activation of this computer: the signed tokens from the server and what the user
 * entered (needed to re-check and to deactivate). The tokens carry the trust; this record only stores them.
 */
struct ActivationRecord
{
    std::string licenseToken; // empty when the computer is not activated
    std::string trialToken;   // the server's signed trial start, if the app ever reached the server
    LicenseInputKind credentialKind = LicenseInputKind::Invalid;
    std::string credential;       // normalised Polar key, issued key or BOOTH order number
    std::int64_t lastRefresh = 0; // Unix seconds of the activation or last re-check; informational (see refreshDue)

    bool operator==(const ActivationRecord&) const = default;
};

std::vector<std::uint8_t> serializeActivationRecord(const ActivationRecord& record);
std::optional<ActivationRecord> parseActivationRecord(std::span<const std::uint8_t> bytes);

} // namespace tss::core::license
