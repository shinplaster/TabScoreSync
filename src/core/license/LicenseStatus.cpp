// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/LicenseStatus.h"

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

} // namespace tss::core::license
