// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/LicenseStatus.h"
#include "core/license/SessionPolicy.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace tss::core::license;

namespace
{

constexpr std::int64_t kStart = 1'795'000'000;

/** A trial that started at kStart and was evaluated at `evaluatedAt` (the record then holds that as its last time). */
LicenseStatus trialEvaluatedAt(std::int64_t evaluatedAt, std::int64_t trialStart = kStart)
{
    TrialOutcome trial;
    trial.status = TrialStatus::Active;
    trial.trialStart = trialStart;
    trial.trialEnd = trialStart + kTrialSeconds;
    const std::int64_t left = trial.trialEnd - evaluatedAt;
    trial.daysLeft = static_cast<int>((left + kSecondsPerDay - 1) / kSecondsPerDay);
    trial.recordToWrite.firstRun = trialStart;
    trial.recordToWrite.lastSeen = evaluatedAt;
    return combineLicenseStatus(std::nullopt, trial);
}

} // namespace

TEST_CASE("The watchdog fires 10 s after the start, and only while nothing was published", "[license][session]")
{
    CHECK(kEvaluationWatchdogMs == 10'000);
    CHECK_FALSE(evaluationWatchdogDue(false, 0));
    CHECK_FALSE(evaluationWatchdogDue(false, 5'000)); // the old limit: a slow computer is not limited yet
    CHECK_FALSE(evaluationWatchdogDue(false, 9'999));
    CHECK(evaluationWatchdogDue(false, 10'000));
    CHECK(evaluationWatchdogDue(false, 3'600'000));
    // A published state (a result of the records, or the watchdog's own) is never replaced by it.
    CHECK_FALSE(evaluationWatchdogDue(true, 10'000));
    CHECK_FALSE(evaluationWatchdogDue(true, 3'600'000));
}

TEST_CASE("An activation is offered only after the records were read", "[license][session]")
{
    CHECK(activationAllowed(true, false));
    CHECK_FALSE(activationAllowed(true, true));   // one is running
    CHECK_FALSE(activationAllowed(false, false)); // only the watchdog's state: a job would queue behind the stuck one
    CHECK_FALSE(activationAllowed(false, true));
}

TEST_CASE("The session clock never goes back with the system clock", "[license][session]")
{
    // Normal running: the clock and the monotonic time agree.
    CHECK(sessionClockNow(kStart + 100, kStart, 100'000) == kStart + 100);
    // The clock is set back an hour after the start: the monotonic time keeps the measuring time going.
    CHECK(sessionClockNow(kStart - 3'600 + 100, kStart, 100'000) == kStart + 100);
    // Set back to before the start of the process, and a long time later.
    CHECK(sessionClockNow(kStart - 400 * kSecondsPerDay, kStart, 5 * 3'600'000LL) == kStart + 5 * 3'600);
    // The clock set forward is followed.
    CHECK(sessionClockNow(kStart + kSecondsPerDay, kStart, 1'000) == kStart + kSecondsPerDay);
    // Odd inputs.
    CHECK(sessionClockNow(kStart, kStart, -5'000) == kStart);
    CHECK(sessionClockNow(kStart, kStart, 999) == kStart);
}

TEST_CASE("The trial of an open process ends on the monotonic time although the clock was set back", "[license][session]")
{
    const auto status = trialEvaluatedAt(kStart);
    // 13 days after the start the user sets the clock back to the first day: the monotonic time still ends it.
    const std::int64_t elapsedMs = 14 * kSecondsPerDay * 1000;
    const auto now = sessionClockNow(kStart, kStart, elapsedMs);
    const auto next = advanceLicenseStatus(status, now);
    REQUIRE(next.has_value());
    CHECK(next->mode == LicenseMode::Limited);
    CHECK(next->trial.status == TrialStatus::Expired);
}

TEST_CASE("The days left of a running trial never increase", "[license][session]")
{
    // Evaluated 5 days in: 9 days left. A clock that is set back (also to before the start of the trial) changes
    // nothing: the latest time seen is a lower bound.
    const auto status = trialEvaluatedAt(kStart + 5 * kSecondsPerDay);
    CHECK(status.trial.daysLeft == 9);
    for (const std::int64_t effective : {kStart + 5 * kSecondsPerDay, kStart + 2 * kSecondsPerDay, kStart,
                                         kStart - 3 * kSecondsPerDay, std::int64_t{0}, std::int64_t{-1},
                                         std::numeric_limits<std::int64_t>::min() / 2})
    {
        CAPTURE(effective);
        CHECK_FALSE(advanceLicenseStatus(status, effective).has_value());
    }

    // A later time is followed, and then going back again does not bring the days back.
    const auto later = advanceLicenseStatus(status, kStart + 8 * kSecondsPerDay + 1);
    REQUIRE(later.has_value());
    CHECK(later->trial.daysLeft == 6);
    CHECK_FALSE(advanceLicenseStatus(*later, kStart + 5 * kSecondsPerDay).has_value());

    // The one-day tolerance of the evaluation does not lengthen the trial while the process is open: evaluated 4 hours
    // before the end, a clock that now reads 20 hours before the end (inside the tolerance) is not followed back.
    const auto nearEnd = trialEvaluatedAt(kStart + kTrialSeconds - 4 * 3'600);
    CHECK(nearEnd.trial.daysLeft == 1);
    CHECK_FALSE(advanceLicenseStatus(nearEnd, kStart + kTrialSeconds - 20 * 3'600).has_value());
    const auto over = advanceLicenseStatus(nearEnd, kStart + kTrialSeconds + 1);
    REQUIRE(over.has_value());
    CHECK(over->trial.status == TrialStatus::Expired);
}

TEST_CASE("A trial that started in the future of the clock does not gain days", "[license][session]")
{
    // The evaluation of a start that lies after the clock now (the server's start): measured from that start.
    const auto status = trialEvaluatedAt(kStart + kSecondsPerDay, kStart + kSecondsPerDay);
    CHECK(status.trial.daysLeft == 14);
    CHECK_FALSE(advanceLicenseStatus(status, kStart - 100 * kSecondsPerDay).has_value());
    CHECK_FALSE(advanceLicenseStatus(status, kStart).has_value());
}
