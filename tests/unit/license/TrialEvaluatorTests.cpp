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
