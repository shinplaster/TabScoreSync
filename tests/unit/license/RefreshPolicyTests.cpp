// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/RefreshPolicy.h"
#include "core/license/TrialEvaluator.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace tss::core::license;

namespace
{

constexpr std::int64_t kNow = 1'795'000'000;

LicenseClaims claimsFrom(LicenseSource source)
{
    LicenseClaims claims;
    claims.source = source;
    return claims;
}

ActivationRecord recordWith(LicenseInputKind kind, const char* credential, std::int64_t lastRefresh)
{
    ActivationRecord record;
    record.credentialKind = kind;
    record.credential = credential;
    record.lastRefresh = lastRefresh;
    return record;
}

} // namespace

TEST_CASE("A license counts by its signed source and the credential it can be re-checked with", "[license][refresh]")
{
    const auto none = recordWith(LicenseInputKind::Invalid, "", kNow);
    const auto polar = recordWith(LicenseInputKind::PolarKey, "TSS-0D3F2B1C-1F7E-4A2B-9D3C-0E2F1A3B4C5D", kNow);

    // An offline token needs nothing else.
    CHECK(licenseAccepted(claimsFrom(LicenseSource::Offline), none));
    CHECK(licenseAccepted(claimsFrom(LicenseSource::Offline), polar));

    // A token of the server is a license only while it can be re-checked.
    for (const auto source : {LicenseSource::Polar, LicenseSource::BoothOrder, LicenseSource::IssuedKey})
    {
        CHECK_FALSE(licenseAccepted(claimsFrom(source), none));
        CHECK_FALSE(licenseAccepted(claimsFrom(source), recordWith(LicenseInputKind::Invalid, "12345678", kNow)));
        CHECK_FALSE(licenseAccepted(claimsFrom(source), recordWith(LicenseInputKind::BoothOrder, "", kNow)));
        CHECK(licenseAccepted(claimsFrom(source), polar));
    }
}

TEST_CASE("A license of the server is re-checked every 30 days, an offline one never", "[license][refresh]")
{
    const auto claims = claimsFrom(LicenseSource::Polar);
    const auto fresh = [](std::int64_t lastRefresh)
    { return recordWith(LicenseInputKind::BoothOrder, "12345678", lastRefresh); };

    CHECK_FALSE(refreshDue(claims, fresh(kNow), kNow));
    CHECK_FALSE(refreshDue(claims, fresh(kNow - kRefreshIntervalSeconds + 1), kNow));
    CHECK(refreshDue(claims, fresh(kNow - kRefreshIntervalSeconds), kNow));
    CHECK(refreshDue(claims, fresh(kNow - 400 * kSecondsPerDay), kNow));

    // A last check in the future (a clock set back, or a record that was edited) is checked again, within a day's slack.
    CHECK_FALSE(refreshDue(claims, fresh(kNow + kSecondsPerDay), kNow));
    CHECK(refreshDue(claims, fresh(kNow + kSecondsPerDay + 1), kNow));

    // Whatever the source of the token, the signed source decides, not the record.
    CHECK_FALSE(refreshDue(claimsFrom(LicenseSource::Offline), fresh(1), kNow));
    CHECK_FALSE(refreshDue(claimsFrom(LicenseSource::Offline), fresh(0), kNow));
    // Nothing to re-check with: not due (the license is not accepted then, see licenseAccepted).
    CHECK_FALSE(refreshDue(claims, recordWith(LicenseInputKind::Invalid, "", 1), kNow));
}

TEST_CASE("A last check outside the valid times counts as due, without overflow", "[license][refresh]")
{
    const auto claims = claimsFrom(LicenseSource::IssuedKey);
    constexpr auto kMin = std::numeric_limits<std::int64_t>::min();
    constexpr auto kMax = std::numeric_limits<std::int64_t>::max();
    for (const auto last : {std::int64_t{0}, std::int64_t{-1}, kMin, kMin + 1, kMaxTimestamp + 1, kMax})
    {
        CAPTURE(last);
        const auto record = recordWith(LicenseInputKind::PolarKey, "TSS-X", last);
        CHECK(refreshDue(claims, record, kNow));
        // A clock that is out of range does not matter either.
        CHECK(refreshDue(claims, record, kMin));
        CHECK(refreshDue(claims, record, kMax));
    }
    // The last valid value is an ordinary time.
    CHECK_FALSE(refreshDue(claims, recordWith(LicenseInputKind::PolarKey, "TSS-X", kMaxTimestamp), kMaxTimestamp));
    CHECK(refreshDue(claims, recordWith(LicenseInputKind::PolarKey, "TSS-X", 1), kMax));
    CHECK(refreshDue(claims, recordWith(LicenseInputKind::PolarKey, "TSS-X", kNow), kMin)); // the clock counts as 0
}
