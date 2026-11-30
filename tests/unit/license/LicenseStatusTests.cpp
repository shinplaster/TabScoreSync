// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/LicenseStatus.h"
#include "core/license/PracticeLock.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core::license;

namespace
{

constexpr std::int64_t kStart = 1'795'000'000;

LicenseStatus runningTrial(int daysLeft)
{
    TrialOutcome trial;
    trial.status = TrialStatus::Active;
    trial.trialStart = kStart;
    trial.trialEnd = kStart + kTrialSeconds;
    trial.daysLeft = daysLeft;
    return combineLicenseStatus(std::nullopt, trial);
}

} // namespace

TEST_CASE("The limits apply until the license records have been read", "[license][status]")
{
    CHECK(limitsApply(false, false)); // not read yet: limited, whatever the (unknown) answer will be
    CHECK(limitsApply(false, true));
    CHECK(limitsApply(true, true));
    CHECK_FALSE(limitsApply(true, false)); // read, and licensed or in the trial

    // The practice lock follows: the standalone app waits for the records with the features off, the plugin has none.
    CHECK(practiceLocked(true, limitsApply(false, false)));
    CHECK_FALSE(practiceLocked(false, limitsApply(false, false)));
    CHECK_FALSE(practiceLocked(true, limitsApply(true, false)));
}

TEST_CASE("The unavailable-records status is limited", "[license][status]")
{
    const auto status = storageUnavailableStatus();
    CHECK(status.mode == LicenseMode::Limited);
    CHECK_FALSE(status.unlimited());
    CHECK(status.trial.status == TrialStatus::StorageUnavailable);
    CHECK_FALSE(status.license.has_value());
}

TEST_CASE("A running trial ends when its end has passed", "[license][status]")
{
    const auto status = runningTrial(14);
    const auto end = kStart + kTrialSeconds;

    // Before the end only the days left change (and only when the count changes).
    CHECK_FALSE(advanceLicenseStatus(status, kStart + 100).has_value());
    const auto later = advanceLicenseStatus(status, kStart + 3 * kSecondsPerDay + 1);
    REQUIRE(later.has_value());
    CHECK(later->mode == LicenseMode::Trial);
    CHECK(later->trial.daysLeft == 11);
    const auto lastDay = advanceLicenseStatus(status, end - 1);
    REQUIRE(lastDay.has_value());
    CHECK(lastDay->mode == LicenseMode::Trial);
    CHECK(lastDay->trial.daysLeft == 1);

    // At the end, and after it: limited, as the evaluation of the records would say.
    for (const auto now : {end, end + 1, end + 400 * kSecondsPerDay})
    {
        const auto over = advanceLicenseStatus(status, now);
        REQUIRE(over.has_value());
        CHECK(over->mode == LicenseMode::Limited);
        CHECK_FALSE(over->unlimited());
        CHECK(over->trial.status == TrialStatus::Expired);
        CHECK(over->trial.daysLeft == 0);
        CHECK(over->trial.trialStart == kStart);
        // Once limited there is nothing left to advance.
        CHECK_FALSE(advanceLicenseStatus(*over, now + kSecondsPerDay).has_value());
    }
}

TEST_CASE("Only a running trial is advanced", "[license][status]")
{
    LicenseClaims claims;
    TrialOutcome expiredTrial;
    expiredTrial.status = TrialStatus::Expired;
    const auto licensed = combineLicenseStatus(claims, expiredTrial);
    CHECK(licensed.mode == LicenseMode::Licensed);
    CHECK_FALSE(advanceLicenseStatus(licensed, kStart + 10'000 * kSecondsPerDay).has_value());
    CHECK_FALSE(advanceLicenseStatus(storageUnavailableStatus(), kStart).has_value());

    // A license with a trial that is still running in the record is not touched either.
    auto both = combineLicenseStatus(claims, runningTrial(5).trial);
    CHECK_FALSE(advanceLicenseStatus(both, kStart + 10'000 * kSecondsPerDay).has_value());
}
