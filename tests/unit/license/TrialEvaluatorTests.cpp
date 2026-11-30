// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "LicenseTestKeys.h"

#include "core/license/LicenseStatus.h"
#include "core/license/StoredRecords.h"
#include "core/license/TrialEvaluator.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace tss::core::license;
using namespace tss::test::license;

namespace
{

constexpr std::int64_t kT0 = 1'795'000'000; // an arbitrary start time
constexpr std::int64_t kDay = kSecondsPerDay;

SlotRead valid(std::int64_t firstRun, std::int64_t lastSeen, const MachineHash& machine = machineA(),
               std::uint64_t flags = 0)
{
    SlotRead read;
    read.state = SlotState::Valid;
    read.record = TrialRecord{machine, firstRun, lastSeen, flags};
    return read;
}

SlotRead missing()
{
    return {};
}

SlotRead corrupt()
{
    SlotRead read;
    read.state = SlotState::Corrupt;
    return read;
}

} // namespace

TEST_CASE("Trial: the first run starts a 14-day trial", "[license][trial]")
{
    const auto outcome = evaluateTrial({missing(), missing(), missing()}, std::nullopt, machineA(), kT0);
    CHECK(outcome.status == TrialStatus::Active);
    CHECK(outcome.startsNewTrial);
    CHECK(outcome.daysLeft == 14);
    CHECK(outcome.trialStart == kT0);
    CHECK(outcome.trialEnd == kT0 + 14 * kDay);
    CHECK(outcome.recordToWrite == TrialRecord{machineA(), kT0, kT0, 0});
}

TEST_CASE("Trial: days left and the end", "[license][trial]")
{
    const std::vector<SlotRead> slots{valid(kT0, kT0)};
    CHECK(evaluateTrial(slots, std::nullopt, machineA(), kT0 + 1).daysLeft == 14);
    CHECK(evaluateTrial(slots, std::nullopt, machineA(), kT0 + kDay).daysLeft == 13);
    CHECK(evaluateTrial(slots, std::nullopt, machineA(), kT0 + 13 * kDay + 1).daysLeft == 1);
    CHECK(evaluateTrial(slots, std::nullopt, machineA(), kT0 + 14 * kDay - 1).status == TrialStatus::Active);
    const auto over = evaluateTrial(slots, std::nullopt, machineA(), kT0 + 14 * kDay);
    CHECK(over.status == TrialStatus::Expired);
    CHECK(over.daysLeft == 0);
    CHECK_FALSE(over.startsNewTrial);
    CHECK(over.recordToWrite.lastSeen == kT0 + 14 * kDay);
}

TEST_CASE("Trial: deleting some places changes nothing", "[license][trial]")
{
    const auto now = kT0 + 20 * kDay;
    const auto outcome =
        evaluateTrial({missing(), valid(kT0, kT0 + 19 * kDay), missing()}, std::nullopt, machineA(), now);
    CHECK(outcome.status == TrialStatus::Expired);
    CHECK(outcome.recordToWrite == TrialRecord{machineA(), kT0, now, 0});
}

TEST_CASE("Trial: the earliest start and the latest time seen win", "[license][trial]")
{
    const auto now = kT0 + 5 * kDay;
    const auto outcome =
        evaluateTrial({valid(kT0 + 2 * kDay, kT0 + 4 * kDay), valid(kT0, kT0 + kDay)}, std::nullopt, machineA(), now);
    CHECK(outcome.trialStart == kT0);
    CHECK(outcome.daysLeft == 9);
}

TEST_CASE("Trial: a damaged record ends the trial for good", "[license][trial]")
{
    const auto now = kT0 + kDay;
    const auto outcome = evaluateTrial({valid(kT0, kT0), corrupt(), valid(kT0, kT0)}, std::nullopt, machineA(), now);
    CHECK(outcome.status == TrialStatus::Tampered);
    CHECK((outcome.recordToWrite.flags & kTrialFlagExpired) != 0);

    // The written record keeps the trial over even when every place is intact again.
    const std::vector<SlotRead> repaired{
        valid(outcome.recordToWrite.firstRun, outcome.recordToWrite.lastSeen, machineA(), outcome.recordToWrite.flags)};
    CHECK(evaluateTrial(repaired, std::nullopt, machineA(), now + kDay).status == TrialStatus::Tampered);

    // Every place damaged: not a new trial.
    const auto allBroken = evaluateTrial({corrupt(), corrupt(), corrupt()}, std::nullopt, machineA(), now);
    CHECK(allBroken.status == TrialStatus::Tampered);
    CHECK(combineLicenseStatus(std::nullopt, allBroken).mode == LicenseMode::Limited);
}

TEST_CASE("Trial: a record of another computer is ignored", "[license][trial]")
{
    const auto outcome =
        evaluateTrial({valid(kT0 - 100 * kDay, kT0 - 99 * kDay, machineB())}, std::nullopt, machineA(), kT0);
    CHECK(outcome.status == TrialStatus::Active);
    CHECK(outcome.startsNewTrial);
    CHECK(outcome.trialStart == kT0);
}

TEST_CASE("Trial: a clock set back is detected and restored when corrected", "[license][trial]")
{
    const std::vector<SlotRead> slots{valid(kT0, kT0 + 10 * kDay)};

    // Within the tolerance (time zones, small corrections): fine.
    CHECK(evaluateTrial(slots, std::nullopt, machineA(), kT0 + 9 * kDay + 1).status == TrialStatus::Active);

    const auto back = evaluateTrial(slots, std::nullopt, machineA(), kT0 + 5 * kDay);
    CHECK(back.status == TrialStatus::ClockSetBack);
    CHECK(back.recordToWrite.lastSeen == kT0 + 10 * kDay); // not moved back
    CHECK(combineLicenseStatus(std::nullopt, back).mode == LicenseMode::Limited);

    CHECK(evaluateTrial(slots, std::nullopt, machineA(), kT0 + 11 * kDay).status == TrialStatus::Active);

    // A start in the future (all records written with a later clock).
    CHECK(evaluateTrial({valid(kT0 + 30 * kDay, kT0 + 30 * kDay)}, std::nullopt, machineA(), kT0).status ==
          TrialStatus::ClockSetBack);
}

TEST_CASE("Trial: the server's trial start pins the trial", "[license][trial]")
{
    const TrialClaims server{machineA(), kT0, kT0 + 3 * kDay};

    // Everything deleted locally (or Windows reinstalled): the server's start still applies.
    const auto reset = evaluateTrial({missing(), missing(), missing()}, server, machineA(), kT0 + 20 * kDay);
    CHECK(reset.status == TrialStatus::Expired);
    CHECK_FALSE(reset.startsNewTrial);
    CHECK(reset.trialStart == kT0);

    // A later local start loses to the server's.
    CHECK(evaluateTrial({valid(kT0 + 10 * kDay, kT0 + 10 * kDay)}, server, machineA(), kT0 + 11 * kDay).trialStart ==
          kT0);

    // The server's issue time is a lower bound of the clock.
    CHECK(evaluateTrial({}, server, machineA(), kT0 + kDay).status == TrialStatus::ClockSetBack);

    // A server token of another computer is ignored.
    const TrialClaims other{machineB(), kT0 - 50 * kDay, kT0 - 50 * kDay};
    CHECK(evaluateTrial({}, other, machineA(), kT0).startsNewTrial);
}

TEST_CASE("License status: a license wins over the trial", "[license][status]")
{
    const auto expired = evaluateTrial({valid(kT0, kT0)}, std::nullopt, machineA(), kT0 + 30 * kDay);
    CHECK(combineLicenseStatus(std::nullopt, expired).mode == LicenseMode::Limited);
    CHECK_FALSE(combineLicenseStatus(std::nullopt, expired).unlimited());
    const auto licensed = combineLicenseStatus(sampleLicense(), expired);
    CHECK(licensed.mode == LicenseMode::Licensed);
    CHECK(licensed.unlimited());
    const auto active = evaluateTrial({valid(kT0, kT0)}, std::nullopt, machineA(), kT0 + kDay);
    CHECK(combineLicenseStatus(std::nullopt, active).mode == LicenseMode::Trial);
}

TEST_CASE("Stored records: round trip and damage detection", "[license][records]")
{
    const TrialRecord trial{machineA(), kT0, kT0 + 5, kTrialFlagExpired};
    auto bytes = serializeTrialRecord(trial);
    REQUIRE(parseTrialRecord(bytes).has_value());
    CHECK(*parseTrialRecord(bytes) == trial);
    for (std::size_t i = 0; i < bytes.size(); ++i)
    {
        auto changed = bytes;
        changed[i] ^= 0x04;
        CAPTURE(i);
        CHECK_FALSE(parseTrialRecord(changed).has_value());
    }
    bytes.pop_back();
    CHECK_FALSE(parseTrialRecord(bytes).has_value());
    CHECK_FALSE(parseTrialRecord({}).has_value());

    ActivationRecord activation;
    activation.licenseToken = signLicense(sampleLicense());
    activation.trialToken = "trial";
    activation.credentialKind = LicenseInputKind::PolarKey;
    activation.credential = "TSS-0D3F2B1C-1F7E-4A2B-9D3C-0E2F1A3B4C5D";
    activation.lastRefresh = kT0;
    auto activationBytes = serializeActivationRecord(activation);
    REQUIRE(parseActivationRecord(activationBytes).has_value());
    CHECK(*parseActivationRecord(activationBytes) == activation);
    activationBytes[10] ^= 0x01;
    CHECK_FALSE(parseActivationRecord(activationBytes).has_value());
}

TEST_CASE("Trial: the clock tolerance does not lengthen the trial", "[license][trial]")
{
    // The app last ran 14 days and 10 hours after the start; the clock now reads 4 hours before the end (within the
    // tolerance of one day): the trial is still over.
    const std::vector<SlotRead> slots{valid(kT0, kT0 + 14 * kDay + 10 * 3600)};
    const auto outcome = evaluateTrial(slots, std::nullopt, machineA(), kT0 + 14 * kDay - 4 * 3600);
    CHECK(outcome.status == TrialStatus::Expired);
}

TEST_CASE("Trial: unreadable places", "[license][trial]")
{
    SlotRead unreadable;
    unreadable.state = SlotState::Unreadable;

    // Skipped when another place has the trial.
    const auto withValid = evaluateTrial({unreadable, valid(kT0, kT0)}, std::nullopt, machineA(), kT0 + kDay);
    CHECK(withValid.status == TrialStatus::Active);
    CHECK(withValid.daysLeft == 13);

    // Never a new trial.
    const auto alone = evaluateTrial({unreadable, missing(), missing()}, std::nullopt, machineA(), kT0);
    CHECK(alone.status == TrialStatus::StorageUnavailable);
    CHECK(combineLicenseStatus(std::nullopt, alone).mode == LicenseMode::Limited);

    // With the server's start it is decided normally.
    const TrialClaims server{machineA(), kT0, kT0};
    CHECK(evaluateTrial({unreadable}, server, machineA(), kT0 + kDay).status == TrialStatus::Active);
}

TEST_CASE("Trial: extreme times stay defined", "[license][trial]")
{
    const auto outcome = evaluateTrial({missing()}, std::nullopt, machineA(), std::numeric_limits<std::int64_t>::max());
    CHECK(outcome.trialStart == kMaxTimestamp);
    // A clock before any possible release (a dead CMOS battery) is a clock set back, not the start of a trial.
    CHECK(evaluateTrial({missing()}, std::nullopt, machineA(), std::numeric_limits<std::int64_t>::min()).status ==
          TrialStatus::ClockSetBack);
    CHECK(evaluateTrial({missing()}, std::nullopt, machineA(), kMinPlausibleTimestamp - 1).status ==
          TrialStatus::ClockSetBack);
    TrialRecord far{machineA(), kT0, kMaxTimestamp + 1, 0};
    CHECK_FALSE(parseTrialRecord(serializeTrialRecord(far)).has_value());
}

// ---------------------------------------------------------------------------------------------------------------------
// A clock that was far ahead at an earlier run, corrected by a server token that was received in this session.
// ---------------------------------------------------------------------------------------------------------------------

namespace
{

constexpr std::int64_t kAhead = 100 * kDay; // how far the clock was ahead at the first run

TrialClaims serverToken(std::int64_t trialStart, std::int64_t issuedAt, const MachineHash& machine = machineA())
{
    return TrialClaims{machine, trialStart, issuedAt};
}

/** The records of a first run under a clock that was kAhead too far ahead (the real first day was kT0). */
std::vector<SlotRead> aheadSlots()
{
    return {valid(kT0 + kAhead, kT0 + kAhead), valid(kT0 + kAhead, kT0 + kAhead), missing()};
}

} // namespace

TEST_CASE("Trial: a clock that was far ahead at the first run is corrected by the server's time", "[license][trial][q6]")
{
    const std::int64_t now = kT0 + 2 * kDay; // the clock is right again
    const auto slots = aheadSlots();

    // Without the server: limited until the date of the wrong clock.
    const auto offline = evaluateTrial(slots, std::nullopt, machineA(), now);
    CHECK(offline.status == TrialStatus::ClockSetBack);
    CHECK_FALSE(offline.startsNewTrial);

    SECTION("a fresh token of this session: the server's start, measured from the corrected time")
    {
        const auto token = serverToken(kT0, now); // the server saw this computer on the real first day
        const auto outcome = evaluateTrial(slots, token, machineA(), now, token);
        CHECK(outcome.status == TrialStatus::Active);
        CHECK(outcome.trialStart == kT0);
        CHECK(outcome.trialEnd == kT0 + 14 * kDay);
        CHECK(outcome.daysLeft == 12);
        CHECK_FALSE(outcome.startsNewTrial);
        // The corrected records go back: the first run and the last time seen.
        CHECK(outcome.recordToWrite == TrialRecord{machineA(), kT0, now, 0});
    }
    SECTION("the server first saw this computer today: the trial starts then")
    {
        const auto token = serverToken(now, now);
        const auto outcome = evaluateTrial(slots, token, machineA(), now, token);
        CHECK(outcome.status == TrialStatus::Active);
        CHECK(outcome.trialStart == now);
        CHECK(outcome.daysLeft == 14);
        CHECK(outcome.recordToWrite == TrialRecord{machineA(), now, now, 0});
    }
    SECTION("the corrected trial can be over by the real time")
    {
        const std::int64_t later = kT0 + 30 * kDay;
        const auto token = serverToken(kT0, later);
        const auto outcome = evaluateTrial(slots, token, machineA(), later, token);
        CHECK(outcome.status == TrialStatus::Expired);
        CHECK(outcome.trialStart == kT0);
        CHECK(outcome.daysLeft == 0);
    }
    SECTION("the server's issue time is a little ahead of the clock (within the tolerance)")
    {
        const auto token = serverToken(kT0, now + 20 * 3600);
        const auto outcome = evaluateTrial(slots, token, machineA(), now, token);
        CHECK(outcome.status == TrialStatus::Active);
        CHECK(outcome.recordToWrite.lastSeen == now + 20 * 3600); // max(now, issue time)
    }
}

TEST_CASE("Trial: without a confirmation by a token of this session nothing is corrected", "[license][trial][q6]")
{
    const std::int64_t now = kT0 + 2 * kDay;
    const auto slots = aheadSlots();

    SECTION("a token read from the records (a replay) is not a confirmation")
    {
        // Passed only as the known server trial, like a stored token: the start is pinned, the future time stays.
        const auto stored = serverToken(kT0, now);
        const auto outcome = evaluateTrial(slots, stored, machineA(), now);
        CHECK(outcome.status == TrialStatus::ClockSetBack);
        CHECK(outcome.trialStart == kT0);
    }
    SECTION("a stale token of this session (issued far from the clock now)")
    {
        const auto token = serverToken(kT0, now - 5 * kDay);
        const auto outcome = evaluateTrial(slots, token, machineA(), now, token);
        CHECK(outcome.status == TrialStatus::ClockSetBack);
    }
    SECTION("a token from the future of the clock (the clock is still wrong)")
    {
        const auto token = serverToken(kT0, now + 3 * kDay);
        const auto outcome = evaluateTrial(slots, token, machineA(), now, token);
        CHECK(outcome.status == TrialStatus::ClockSetBack);
    }
    SECTION("just outside the tolerance")
    {
        const auto before = serverToken(kT0, now - kDay - 1);
        CHECK(evaluateTrial(slots, before, machineA(), now, before).status == TrialStatus::ClockSetBack);
        const auto after = serverToken(kT0, now + kDay + 1);
        CHECK(evaluateTrial(slots, after, machineA(), now, after).status == TrialStatus::ClockSetBack);
        const auto edge = serverToken(kT0, now - kDay);
        CHECK(evaluateTrial(slots, edge, machineA(), now, edge).status == TrialStatus::Active);
    }
    SECTION("a token for another computer, or with a start after its issue time")
    {
        const auto other = serverToken(kT0, now, machineB());
        CHECK(evaluateTrial(slots, other, machineA(), now, other).status == TrialStatus::ClockSetBack);
        const auto odd = serverToken(now + 1, now);
        CHECK(evaluateTrial(slots, odd, machineA(), now, odd).status == TrialStatus::ClockSetBack);
    }
    SECTION("an unusable token")
    {
        for (const auto& token : {serverToken(0, now), serverToken(kT0, 0), serverToken(kT0, kMaxTimestamp + 1)})
            CHECK(evaluateTrial(slots, std::nullopt, machineA(), now, token).status == TrialStatus::ClockSetBack);
    }
}

TEST_CASE("Trial: the correction never undoes a tampered or an expired trial", "[license][trial][q6]")
{
    const std::int64_t now = kT0 + 2 * kDay;
    const auto token = serverToken(kT0, now);

    // A damaged place, or a record marked expired, stays Tampered whatever the server says.
    auto damaged = aheadSlots();
    damaged[2] = corrupt();
    const auto tampered = evaluateTrial(damaged, token, machineA(), now, token);
    CHECK(tampered.status == TrialStatus::Tampered);
    CHECK((tampered.recordToWrite.flags & kTrialFlagExpired) != 0);

    auto marked = aheadSlots();
    marked[0] = valid(kT0, kT0 + kAhead, machineA(), kTrialFlagExpired);
    CHECK(evaluateTrial(marked, token, machineA(), now, token).status == TrialStatus::Tampered);

    // A trial that is over by the real time stays over (a start that lies far in the future cannot restart it).
    const std::int64_t later = kT0 + 30 * kDay;
    const auto fresh = serverToken(kT0, later);
    const auto over = evaluateTrial({valid(kT0, kT0 + kAhead), missing()}, fresh, machineA(), later, fresh);
    CHECK(over.status == TrialStatus::Expired);
    CHECK(over.trialStart == kT0);
}

TEST_CASE("Trial: the correction never lengthens the trial", "[license][trial][q6]")
{
    const std::int64_t now = kT0 + 2 * kDay;
    const std::vector<std::vector<SlotRead>> sets{
        aheadSlots(),
        {valid(kT0, kT0 + kAhead), missing()},           // the real start, a later run under the wrong clock
        {valid(kT0 + kDay, kT0 + kDay), valid(kT0, kT0)}, // two places that differ
        {missing(), missing(), missing()},
    };
    for (const auto& slots : sets)
    {
        for (const std::int64_t startOfServer : {kT0 - 3 * kDay, kT0, now})
        {
            const auto token = serverToken(startOfServer, now);
            // The same start and the same end with and without the confirmation: only a limit by a time in the future
            // is lifted.
            const auto plain = evaluateTrial(slots, token, machineA(), now);
            const auto corrected = evaluateTrial(slots, token, machineA(), now, token);
            CHECK(corrected.trialStart == plain.trialStart);
            CHECK(corrected.trialEnd == plain.trialEnd);
            CHECK(corrected.recordToWrite.firstRun == plain.recordToWrite.firstRun);
            CHECK(corrected.recordToWrite.lastSeen <= plain.recordToWrite.lastSeen);
            if (corrected.status == TrialStatus::Active)
                CHECK(corrected.daysLeft <= 14);
        }
    }
}

TEST_CASE("Trial: restoring old records and setting the clock back is still stopped online", "[license][trial][q6]")
{
    // Day 1 backup of the records; 30 days later the trial is over. The user restores the backup and sets the clock to
    // day 2. The server's token (received in this session) carries the real time, which the clock does not match.
    const std::vector<SlotRead> restored{valid(kT0, kT0 + kDay), valid(kT0, kT0 + kDay), valid(kT0, kT0 + kDay)};
    const std::int64_t clock = kT0 + 2 * kDay;
    const auto real = serverToken(kT0, kT0 + 30 * kDay);
    const auto outcome = evaluateTrial(restored, real, machineA(), clock, real);
    CHECK(outcome.status == TrialStatus::ClockSetBack);

    // Only the clock set back, with the records of the real days.
    const std::vector<SlotRead> current{valid(kT0, kT0 + 30 * kDay)};
    CHECK(evaluateTrial(current, real, machineA(), clock, real).status == TrialStatus::ClockSetBack);
}

TEST_CASE("Trial: times near the confirmed time are still seen times", "[license][trial][q6]")
{
    const std::int64_t now = kT0 + 5 * kDay;
    const auto token = serverToken(kT0, now);
    // A last run half a day ahead of the clock now is within the tolerance: kept as a seen time (no effect on Active).
    const auto near = evaluateTrial({valid(kT0, now + kDay / 2)}, token, machineA(), now, token);
    CHECK(near.status == TrialStatus::Active);
    CHECK(near.recordToWrite.lastSeen == now + kDay / 2);
    // Two days ahead: from the wrong clock, dropped.
    const auto far = evaluateTrial({valid(kT0, now + 2 * kDay)}, token, machineA(), now, token);
    CHECK(far.status == TrialStatus::Active);
    CHECK(far.recordToWrite.lastSeen == now);
}

TEST_CASE("Trial: the time used under the wrong clock still counts after the correction", "[license][trial][q6]")
{
    const std::int64_t now = kT0 + 2 * kDay; // the clock is right again
    const auto token = serverToken(now, now); // the server first saw this computer when the wrong clock was fixed

    SECTION("14 days used on the clock that was ahead: the trial is over, not new")
    {
        const std::vector<SlotRead> slots{valid(kT0 + kAhead, kT0 + kAhead + 14 * kDay), missing(), missing()};
        const auto outcome = evaluateTrial(slots, token, machineA(), now, token);
        CHECK(outcome.status == TrialStatus::Expired);
        CHECK(outcome.trialStart == now - 14 * kDay);
        CHECK(outcome.daysLeft == 0);
        CHECK(outcome.recordToWrite.firstRun == now - 14 * kDay);
        CHECK(outcome.recordToWrite.lastSeen == now);
    }
    SECTION("5 days used: 9 days are left, as the clock that was ahead showed")
    {
        const std::vector<SlotRead> slots{valid(kT0 + kAhead, kT0 + kAhead + 5 * kDay), missing(), missing()};
        const auto outcome = evaluateTrial(slots, token, machineA(), now, token);
        CHECK(outcome.status == TrialStatus::Active);
        CHECK(outcome.trialStart == now - 5 * kDay);
        CHECK(outcome.daysLeft == 9);
    }
    SECTION("the largest use of the records counts, and a use below 0 counts as 0")
    {
        const std::vector<SlotRead> slots{valid(kT0 + kAhead, kT0 + kAhead + 3 * kDay),
                                          valid(kT0 + kAhead, kT0 + kAhead + 6 * kDay),
                                          valid(kT0 + kAhead + kDay, kT0 + kAhead)};
        const auto outcome = evaluateTrial(slots, token, machineA(), now, token);
        CHECK(outcome.status == TrialStatus::Active);
        CHECK(outcome.daysLeft == 8);

        const std::vector<SlotRead> backwards{valid(kT0 + kAhead + kDay, kT0 + kAhead)};
        const auto unused = evaluateTrial(backwards, token, machineA(), now, token);
        CHECK(unused.trialStart == now);
        CHECK(unused.daysLeft == 14);
    }
    SECTION("the earliest of the server's start, the records and the used time wins")
    {
        // The server's start is earlier than (now - 5 days): it stays.
        const std::vector<SlotRead> slots{valid(kT0 + kAhead, kT0 + kAhead + 5 * kDay), missing()};
        const auto early = serverToken(now - 8 * kDay, now);
        const auto outcome = evaluateTrial(slots, early, machineA(), now, early);
        CHECK(outcome.trialStart == now - 8 * kDay);
        CHECK(outcome.daysLeft == 6);
        // A surviving record with a start before (now - 5 days) stays as well.
        const std::vector<SlotRead> withReal{valid(kT0 + kAhead, kT0 + kAhead + 5 * kDay), valid(kT0 - 9 * kDay, kT0)};
        const auto real = evaluateTrial(withReal, token, machineA(), now, token);
        CHECK(real.trialStart == kT0 - 9 * kDay);
    }
    SECTION("a record whose start is real keeps it, even when its last time seen is ahead")
    {
        const std::vector<SlotRead> slots{valid(kT0, kT0 + kAhead)};
        const auto outcome = evaluateTrial(slots, token, machineA(), now, token);
        CHECK(outcome.trialStart == kT0);
        CHECK(outcome.daysLeft == 12);
    }
    SECTION("never later than without the use being counted: the start only moves earlier")
    {
        for (const std::int64_t used : std::vector<std::int64_t>{0, kDay, 5 * kDay, 13 * kDay, 40 * kDay, 2'000'000'000})
        {
            const std::vector<SlotRead> slots{valid(kT0 + kAhead, kT0 + kAhead + used)};
            const auto outcome = evaluateTrial(slots, token, machineA(), now, token);
            CHECK(outcome.trialStart <= now);
            CHECK(outcome.trialStart > 0);
        }
    }
}

TEST_CASE("Trial: a clock before 2026 is flagged as implausible", "[license][trial]")
{
    const auto early = evaluateTrial({valid(kT0, kT0)}, std::nullopt, machineA(), kMinPlausibleTimestamp - 1);
    CHECK(early.status == TrialStatus::ClockSetBack);
    CHECK(early.clockImplausible);
    // A clock that is only behind the records is set back, but plausible.
    const auto behind = evaluateTrial({valid(kT0, kT0 + 5 * kDay)}, std::nullopt, machineA(), kT0);
    CHECK(behind.status == TrialStatus::ClockSetBack);
    CHECK_FALSE(behind.clockImplausible);
    CHECK_FALSE(evaluateTrial({valid(kT0, kT0)}, std::nullopt, machineA(), kT0 + kDay).clockImplausible);
}
