// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/RefreshPolicy.h"

#include "core/license/TrialEvaluator.h"

#include <algorithm>

namespace tss::core::license
{

bool hasRefreshCredential(const ActivationRecord& record) noexcept
{
    return record.credentialKind != LicenseInputKind::Invalid && !record.credential.empty();
}

bool licenseAccepted(const LicenseClaims& claims, const ActivationRecord& record) noexcept
{
    return claims.source == LicenseSource::Offline || hasRefreshCredential(record);
}

bool refreshDue(const LicenseClaims& claims, const ActivationRecord& record, std::int64_t now) noexcept
{
    if (claims.source == LicenseSource::Offline || !hasRefreshCredential(record))
        return false;
    const auto last = record.lastRefresh;
    if (last <= 0 || last > kMaxTimestamp)
        return true;
    now = std::clamp(now, std::int64_t{0}, kMaxTimestamp); // both are in [0, kMaxTimestamp]: no overflow below
    return now - last >= kRefreshIntervalSeconds || last > now + kSecondsPerDay;
}

} // namespace tss::core::license
