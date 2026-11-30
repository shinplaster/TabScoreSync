// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/LicenseStatus.h"

#include <algorithm>

namespace tss::core::license
{

LicenseStatus combineLicenseStatus(const std::optional<LicenseClaims>& license, const TrialOutcome& trial)
{
    LicenseStatus status;
    status.trial = trial;
    if (license)
    {
        status.mode = LicenseMode::Licensed;
        status.license = license;
    }
    else
    {
        status.mode = trial.status == TrialStatus::Active ? LicenseMode::Trial : LicenseMode::Limited;
    }
    return status;
}

LicenseStatus storageUnavailableStatus()
{
    TrialOutcome trial;
    trial.status = TrialStatus::StorageUnavailable;
    return combineLicenseStatus(std::nullopt, trial);
}

std::optional<LicenseStatus> advanceLicenseStatus(const LicenseStatus& status, std::int64_t effectiveNow)
{
    if (status.mode != LicenseMode::Trial || status.trial.status != TrialStatus::Active)
        return std::nullopt;
    // The latest time ever seen, which the evaluation measured the trial against, is a lower bound: whatever the clock
    // says, the days left never increase.
    effectiveNow = std::max(effectiveNow, status.trial.recordToWrite.lastSeen);
    auto next = status;
    if (effectiveNow >= status.trial.trialEnd)
    {
        next.mode = LicenseMode::Limited;
        next.trial.status = TrialStatus::Expired;
        next.trial.daysLeft = 0;
        return next;
    }
    const std::int64_t left = status.trial.trialEnd - effectiveNow;
    next.trial.daysLeft =
        std::min(status.trial.daysLeft, static_cast<int>((left + kSecondsPerDay - 1) / kSecondsPerDay));
    if (next.trial.daysLeft == status.trial.daysLeft)
        return std::nullopt;
    return next;
}

} // namespace tss::core::license
