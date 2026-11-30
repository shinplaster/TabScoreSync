// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/LicenseInput.h"
#include "core/license/RefreshPolicy.h"
#include "core/license/TrialEvaluator.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace tss::core::license;

namespace
{

constexpr std::int64_t kNow = 1'795'000'000;
constexpr const char* kPolarKey = "TSS-0D3F2B1C-1F7E-4A2B-9D3C-0E2F1A3B4C5D";

LicenseClaims claimsFrom(LicenseSource source, std::int64_t issuedAt = kNow)
{
    LicenseClaims claims;
    claims.source = source;
    claims.issuedAt = issuedAt;
    return claims;
}

ActivationRecord recordWith(LicenseInputKind kind, const char* credential, std::int64_t lastRefresh = kNow)
{
    ActivationRecord record;
    record.credentialKind = kind;
    record.credential = credential;
    record.lastRefresh = lastRefresh;
    return record;
}

LicenseInputKind kindOf(LicenseSource source)
{
    switch (source)
    {
    case LicenseSource::Polar:
        return LicenseInputKind::PolarKey;
    case LicenseSource::BoothOrder:
        return LicenseInputKind::BoothOrder;
    default:
        return LicenseInputKind::IssuedKey;
    }
}

const char* credentialOf(LicenseSource source)
{
    switch (source)
    {
    case LicenseSource::Polar:
        return kPolarKey;
    case LicenseSource::BoothOrder:
        return "12345678";
    default:
        return "TSSK-AB12C-D34EF-56GH7-8JK90";
    }
}

ActivationRecord validRecord(std::int64_t lastRefresh = kNow)
{
    return recordWith(LicenseInputKind::PolarKey, kPolarKey, lastRefresh);
}

} // namespace

TEST_CASE("A license counts by its signed source and the credential it can be re-checked with", "[license][refresh]")
{
    const auto none = recordWith(LicenseInputKind::Invalid, "");
    const auto polar = recordWith(LicenseInputKind::PolarKey, kPolarKey);

    // An offline token needs nothing else.
    CHECK(licenseAccepted(claimsFrom(LicenseSource::Offline), none));
    CHECK(licenseAccepted(claimsFrom(LicenseSource::Offline), polar));

    // A token of the server is a license only while it can be re-checked.
    for (const auto source : {LicenseSource::Polar, LicenseSource::BoothOrder, LicenseSource::IssuedKey})
    {
        CHECK_FALSE(licenseAccepted(claimsFrom(source), none));
        CHECK_FALSE(licenseAccepted(claimsFrom(source), recordWith(LicenseInputKind::Invalid, "12345678")));
        CHECK_FALSE(licenseAccepted(claimsFrom(source), recordWith(LicenseInputKind::BoothOrder, "")));
        // The credential must also be of the kind that the signed source names (see the test below).
        CHECK(licenseAccepted(claimsFrom(source), recordWith(kindOf(source), credentialOf(source))));
    }
}

TEST_CASE("A credential that the server would refuse as malformed is not usable", "[license][refresh][security]")
{
    // What the app itself stores is what classifyLicenseInput makes of the input: that form is usable.
    for (const char* input : {kPolarKey, "tssk-ab12-cd34-ef56-gh78-jk90", "#12345678", "12345678"})
    {
        const auto classified = classifyLicenseInput(input);
        REQUIRE(classified.kind != LicenseInputKind::Invalid);
        CHECK(hasRefreshCredential(recordWith(classified.kind, classified.normalized.c_str())));
    }

    // A record that was rebuilt by hand: a made-up text, the wrong kind, or a form that is not the normalised one.
    CHECK_FALSE(hasRefreshCredential(recordWith(LicenseInputKind::PolarKey, "x")));
    CHECK_FALSE(hasRefreshCredential(recordWith(LicenseInputKind::PolarKey, "12345678")));
    CHECK_FALSE(hasRefreshCredential(recordWith(LicenseInputKind::BoothOrder, kPolarKey)));
    CHECK_FALSE(hasRefreshCredential(recordWith(LicenseInputKind::IssuedKey, kPolarKey)));
    CHECK_FALSE(hasRefreshCredential(recordWith(LicenseInputKind::BoothOrder, "hello")));
    CHECK_FALSE(hasRefreshCredential(recordWith(LicenseInputKind::BoothOrder, "#12345678"))); // not normalised
    CHECK_FALSE(hasRefreshCredential(recordWith(LicenseInputKind::BoothOrder, " 12345678")));
    CHECK_FALSE(hasRefreshCredential(recordWith(LicenseInputKind::PolarKey, "tss-0d3f2b1c-1f7e-4a2b-9d3c-0e2f1a3b4c5d")));
    CHECK_FALSE(hasRefreshCredential(recordWith(LicenseInputKind::BoothOrder, "123")));

    // So a made-up credential does not make a token of the server a license, and a license is never re-checked
    // with it.
    const auto fake = recordWith(LicenseInputKind::PolarKey, "x", kNow);
    CHECK_FALSE(licenseAccepted(claimsFrom(LicenseSource::Polar), fake));
    CHECK_FALSE(refreshDue(claimsFrom(LicenseSource::Polar, 1), fake, kNow));
}

TEST_CASE("A license of the server is re-checked 30 days after its signed issue time, an offline one never",
          "[license][refresh]")
{
    const auto at = [](std::int64_t issuedAt) { return claimsFrom(LicenseSource::Polar, issuedAt); };

    CHECK_FALSE(refreshDue(at(kNow), validRecord(), kNow));
    CHECK_FALSE(refreshDue(at(kNow - kRefreshIntervalSeconds + 1), validRecord(), kNow));
    CHECK(refreshDue(at(kNow - kRefreshIntervalSeconds), validRecord(), kNow));
    CHECK(refreshDue(at(kNow - 400 * kSecondsPerDay), validRecord(), kNow));

    // The unsigned lastRefresh of the record decides nothing: a record that was re-created with a fresh time (or with
    // any time) changes neither way.
    CHECK(refreshDue(at(kNow - 40 * kSecondsPerDay), validRecord(kNow), kNow));
    CHECK(refreshDue(at(kNow - 40 * kSecondsPerDay), validRecord(0), kNow));
    CHECK(refreshDue(at(kNow - 40 * kSecondsPerDay), validRecord(kNow + 1000 * kSecondsPerDay), kNow));
    CHECK_FALSE(refreshDue(at(kNow), validRecord(1), kNow));
    CHECK_FALSE(refreshDue(at(kNow), validRecord(0), kNow));

    // An issue time in the future (a clock set back) is checked again, within a day's slack.
    CHECK_FALSE(refreshDue(at(kNow + kSecondsPerDay), validRecord(), kNow));
    CHECK(refreshDue(at(kNow + kSecondsPerDay + 1), validRecord(), kNow));

    // Whatever the source of the token, the signed source decides, not the record.
    CHECK_FALSE(refreshDue(claimsFrom(LicenseSource::Offline, 1), validRecord(), kNow));
    CHECK_FALSE(refreshDue(claimsFrom(LicenseSource::Offline, 0), validRecord(0), kNow));
    // Nothing to re-check with: not due (the license is not accepted then, see licenseAccepted).
    CHECK_FALSE(refreshDue(at(1), recordWith(LicenseInputKind::Invalid, ""), kNow));
}

TEST_CASE("An issue time outside the valid times counts as due, without overflow", "[license][refresh]")
{
    constexpr auto kMin = std::numeric_limits<std::int64_t>::min();
    constexpr auto kMax = std::numeric_limits<std::int64_t>::max();
    const auto record = recordWith(LicenseInputKind::PolarKey, kPolarKey);
    for (const auto issued : {std::int64_t{0}, std::int64_t{-1}, kMin, kMin + 1, kMaxTimestamp + 1, kMax})
    {
        CAPTURE(issued);
        const auto claims = claimsFrom(LicenseSource::Polar, issued);
        CHECK(refreshDue(claims, record, kNow));
        // A clock that is out of range does not matter either.
        CHECK(refreshDue(claims, record, kMin));
        CHECK(refreshDue(claims, record, kMax));
    }
    // The last valid value is an ordinary time.
    CHECK_FALSE(refreshDue(claimsFrom(LicenseSource::Polar, kMaxTimestamp), record, kMaxTimestamp));
    CHECK(refreshDue(claimsFrom(LicenseSource::Polar, 1), record, kMax));
    CHECK(refreshDue(claimsFrom(LicenseSource::Polar, kNow), record, kMin)); // the clock counts as 0
}

TEST_CASE("The trial is checked online during the trial and while only the clock looks set back", "[license][refresh]")
{
    const auto statusOf = [](TrialStatus trialStatus, bool licensed = false)
    {
        TrialOutcome trial;
        trial.status = trialStatus;
        return combineLicenseStatus(licensed ? std::optional<LicenseClaims>(LicenseClaims{}) : std::nullopt, trial);
    };

    CHECK(shouldCheckTrialOnline(statusOf(TrialStatus::Active)));
    CHECK(shouldCheckTrialOnline(statusOf(TrialStatus::ClockSetBack)));
    // Nothing for the other states, and nothing with a license.
    CHECK_FALSE(shouldCheckTrialOnline(statusOf(TrialStatus::Expired)));
    CHECK_FALSE(shouldCheckTrialOnline(statusOf(TrialStatus::Tampered)));
    CHECK_FALSE(shouldCheckTrialOnline(statusOf(TrialStatus::StorageUnavailable)));
    CHECK_FALSE(shouldCheckTrialOnline(statusOf(TrialStatus::Active, true)));
    CHECK_FALSE(shouldCheckTrialOnline(statusOf(TrialStatus::ClockSetBack, true)));
    CHECK_FALSE(shouldCheckTrialOnline(storageUnavailableStatus()));
}

TEST_CASE("The kind of the credential must be the one that the signed source names", "[license][refresh][security]")
{
    constexpr const char* kIssued = "TSSK-AB12C-D34EF-56GH7-8JK90";
    const auto polar = recordWith(LicenseInputKind::PolarKey, kPolarKey);
    const auto booth = recordWith(LicenseInputKind::BoothOrder, "12345678");
    const auto issued = recordWith(LicenseInputKind::IssuedKey, kIssued);

    CHECK(credentialMatchesSource(LicenseInputKind::PolarKey, LicenseSource::Polar));
    CHECK(credentialMatchesSource(LicenseInputKind::BoothOrder, LicenseSource::BoothOrder));
    CHECK(credentialMatchesSource(LicenseInputKind::IssuedKey, LicenseSource::IssuedKey));
    for (const auto kind : {LicenseInputKind::Invalid, LicenseInputKind::PolarKey, LicenseInputKind::BoothOrder,
                            LicenseInputKind::IssuedKey})
        CHECK_FALSE(credentialMatchesSource(kind, LicenseSource::Offline));

    struct Case
    {
        LicenseSource source;
        const ActivationRecord* own;
        const ActivationRecord* others[2];
    };
    const Case cases[] = {{LicenseSource::Polar, &polar, {&booth, &issued}},
                          {LicenseSource::BoothOrder, &booth, {&polar, &issued}},
                          {LicenseSource::IssuedKey, &issued, {&polar, &booth}}};
    for (const auto& c : cases)
    {
        const auto claims = claimsFrom(c.source);
        CHECK(licenseAccepted(claims, *c.own));
        CHECK(refreshDue(claims, *c.own, kNow + 31 * 24 * 3600));
        for (const auto* other : c.others)
        {
            // A usable credential of another kind is no license, and is not used to re-check.
            CHECK(hasRefreshCredential(*other));
            CHECK_FALSE(licenseAccepted(claims, *other));
            CHECK_FALSE(refreshDue(claims, *other, kNow + 31 * 24 * 3600));
        }
    }
    // An offline token needs no credential, whatever kind the record holds.
    CHECK(licenseAccepted(claimsFrom(LicenseSource::Offline), booth));
}

TEST_CASE("The trial is not checked online when the clock is before 2026", "[license][refresh]")
{
    TrialOutcome trial;
    trial.status = TrialStatus::ClockSetBack;
    trial.clockImplausible = true;
    CHECK_FALSE(shouldCheckTrialOnline(combineLicenseStatus(std::nullopt, trial)));
    trial.clockImplausible = false;
    CHECK(shouldCheckTrialOnline(combineLicenseStatus(std::nullopt, trial)));
}
