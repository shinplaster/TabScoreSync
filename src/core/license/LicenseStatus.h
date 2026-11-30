// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/LicenseToken.h"
#include "core/license/TrialEvaluator.h"

#include <optional>

namespace tss::core::license
{

enum class LicenseMode
{
    Licensed, // a valid license token for this computer
    Trial,    // inside the 14 days
    Limited   // after the trial (or with a broken trial record or a clock set back): the first 32 played bars only
};

/** The license state of this computer as the UI sees it. Never part of the plugin state saved in projects. */
struct LicenseStatus
{
    LicenseMode mode = LicenseMode::Limited;
    std::optional<LicenseClaims> license; // set when Licensed
    TrialOutcome trial;                   // always evaluated, so the UI can say why it is limited

    bool unlimited() const noexcept
    {
        return mode != LicenseMode::Limited;
    }
};

/** A valid license wins; otherwise the trial decides. */
LicenseStatus combineLicenseStatus(const std::optional<LicenseClaims>& license, const TrialOutcome& trial);

/** The limited state when the license records could not be read or saved (TrialStatus::StorageUnavailable). */
LicenseStatus storageUnavailableStatus();

/**
 * Moves a status on to the time `effectiveNow` (Unix seconds) without reading anything: a trial that has run out since
 * the status was decided becomes Limited (TrialStatus::Expired, no days left), and the days left of a running trial
 * are recounted. The caller passes sessionClockNow() (the clock now, but never earlier than the clock at start plus
 * the monotonic time since), so that setting the clock back does not lengthen the trial. The latest time the evaluation
 * saw (trial.recordToWrite.lastSeen) is a lower bound as well, and the days left never increase. A licensed or already
 * limited status is returned unchanged. std::nullopt when nothing changed.
 */
std::optional<LicenseStatus> advanceLicenseStatus(const LicenseStatus& status, std::int64_t effectiveNow);

} // namespace tss::core::license
