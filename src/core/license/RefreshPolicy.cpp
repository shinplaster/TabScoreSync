// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/RefreshPolicy.h"

#include "core/license/LicenseInput.h"
#include "core/license/TrialEvaluator.h"

#include <algorithm>

namespace tss::core::license
{

bool hasRefreshCredential(const ActivationRecord& record) noexcept
{
    if (record.credentialKind == LicenseInputKind::Invalid || record.credential.empty())
        return false;
    try
    {
        const auto input = classifyLicenseInput(record.credential);
        return input.kind == record.credentialKind && input.normalized == record.credential;
    }
    catch (...) // out of memory: not usable
    {
        return false;
    }
}

bool licenseAccepted(const LicenseClaims& claims, const ActivationRecord& record) noexcept
{
    return claims.source == LicenseSource::Offline || hasRefreshCredential(record);
}

bool refreshDue(const LicenseClaims& claims, const ActivationRecord& record, std::int64_t now) noexcept
{
    if (claims.source == LicenseSource::Offline || !hasRefreshCredential(record))
        return false;
    const auto issued = claims.issuedAt;
    if (issued <= 0 || issued > kMaxTimestamp)
        return true;
    now = std::clamp(now, std::int64_t{0}, kMaxTimestamp); // both are in [0, kMaxTimestamp]: no overflow below
    return now - issued >= kRefreshIntervalSeconds || issued > now + kSecondsPerDay;
}

bool shouldCheckTrialOnline(const LicenseStatus& status) noexcept
{
    if (status.mode == LicenseMode::Trial)
        return true;
    return status.mode == LicenseMode::Limited && !status.license && status.trial.status == TrialStatus::ClockSetBack;
}

} // namespace tss::core::license
