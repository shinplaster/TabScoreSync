// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/TrialEvaluator.h"

#include <algorithm>
#include <cstdlib>

namespace tss::core::license
{

TrialOutcome evaluateTrial(const std::vector<SlotRead>& slots, const std::optional<TrialClaims>& serverTrial,
                           const MachineHash& machine, std::int64_t now,
                           const std::optional<TrialClaims>& confirmedServerTrial)
{
    // Out-of-range clocks are treated as the nearest valid time (keeps the arithmetic below far from overflow).
    now = std::clamp(now, std::int64_t{0}, kMaxTimestamp);

    bool tampered = false;
    bool unreadable = false;
    std::optional<std::int64_t> start;
    std::optional<std::int64_t> latestSeen;

    const auto takeStart = [&](std::int64_t value) { start = start ? std::min(*start, value) : value; };
    const auto takeSeen = [&](std::int64_t value) { latestSeen = latestSeen ? std::max(*latestSeen, value) : value; };
    const auto inRange = [](std::int64_t t) { return t > 0 && t <= kMaxTimestamp; };

    // A token that the server issued during this session and that agrees with the local clock (within the tolerance)
    // shows that the local clock is right now. Times in the records that lie beyond it (by more than the tolerance)
    // were written under a wrong clock and are not seen times. A token from the records is never used for this: it
    // could be an old answer that the user kept.
    std::optional<std::int64_t> confirmedFutureLimit;
    if (confirmedServerTrial && confirmedServerTrial->machine == machine && inRange(confirmedServerTrial->trialStart) &&
        inRange(confirmedServerTrial->issuedAt) && confirmedServerTrial->trialStart <= confirmedServerTrial->issuedAt &&
        std::abs(now - confirmedServerTrial->issuedAt) <= kClockToleranceSeconds)
    {
        now = std::max(now, confirmedServerTrial->issuedAt);
        confirmedFutureLimit = now + kClockToleranceSeconds;
        takeStart(confirmedServerTrial->trialStart); // the server's start is never later than its issue time
        takeSeen(confirmedServerTrial->issuedAt);
    }
    const auto isFuture = [&](std::int64_t t) { return confirmedFutureLimit && t > *confirmedFutureLimit; };
    // The longest time that a record whose start was dropped had been used (its latest time seen minus its start, which
    // holds on a wrong clock as well: the clock was wrong by a constant). It still counts as used time (see below).
    std::optional<std::int64_t> usedByDroppedStart;

    for (const auto& slot : slots)
    {
        if (slot.state == SlotState::Corrupt)
        {
            tampered = true;
            continue;
        }
        if (slot.state == SlotState::Unreadable)
        {
            unreadable = true;
            continue;
        }
        if (slot.state != SlotState::Valid || slot.record.machine != machine)
            continue;
        if (!inRange(slot.record.firstRun) || !inRange(slot.record.lastSeen) ||
            (slot.record.flags & kTrialFlagExpired) != 0)
            tampered = true;
        const auto firstRun = std::clamp(slot.record.firstRun, std::int64_t{1}, kMaxTimestamp);
        const auto lastSeen = std::clamp(slot.record.lastSeen, std::int64_t{1}, kMaxTimestamp);
        if (!isFuture(firstRun))
            takeStart(firstRun);
        else
        {
            const std::int64_t used = std::max(lastSeen - firstRun, std::int64_t{0});
            usedByDroppedStart = usedByDroppedStart ? std::max(*usedByDroppedStart, used) : used;
        }
        if (!isFuture(lastSeen))
            takeSeen(lastSeen);
    }

    if (serverTrial && serverTrial->machine == machine && inRange(serverTrial->trialStart) &&
        inRange(serverTrial->issuedAt))
    {
        takeStart(serverTrial->trialStart);
        takeSeen(serverTrial->issuedAt);
    }

    // Dropping the start of a record must never lengthen the trial: the time that the record shows as used still counts,
    // so the trial cannot start later than (now - that time). Only ever an earlier start than without this.
    if (usedByDroppedStart)
        takeStart(std::max(now - *usedByDroppedStart, std::int64_t{1}));

    TrialOutcome outcome;
    outcome.startsNewTrial = !start.has_value();
    const std::int64_t trialStart = start.value_or(now);
    const std::int64_t seen = latestSeen.value_or(trialStart);

    outcome.trialStart = trialStart;
    outcome.trialEnd = trialStart + kTrialSeconds;
    outcome.recordToWrite.machine = machine;
    outcome.recordToWrite.firstRun = trialStart;
    outcome.recordToWrite.flags = tampered ? kTrialFlagExpired : 0;

    // A start in the future counts like a time already seen: the clock must have been later before.
    const std::int64_t latest = std::max(seen, trialStart);
    outcome.clockImplausible = now < kMinPlausibleTimestamp;
    const bool clockSetBack = now + kClockToleranceSeconds < latest || outcome.clockImplausible;
    outcome.recordToWrite.lastSeen = clockSetBack ? latest : std::max(latest, now);
    // The clock tolerance must not lengthen the trial: the end is measured against the latest time ever seen.
    const std::int64_t effectiveNow = std::max(now, latest);

    if (tampered)
        outcome.status = TrialStatus::Tampered;
    else if (outcome.startsNewTrial && unreadable)
        outcome.status = TrialStatus::StorageUnavailable; // something is there but cannot be read: never a new trial
    else if (clockSetBack)
        outcome.status = TrialStatus::ClockSetBack;
    else if (effectiveNow >= outcome.trialEnd)
        outcome.status = TrialStatus::Expired;
    else
    {
        outcome.status = TrialStatus::Active;
        const std::int64_t left = outcome.trialEnd - effectiveNow;
        outcome.daysLeft = static_cast<int>((left + kSecondsPerDay - 1) / kSecondsPerDay);
    }
    return outcome;
}

} // namespace tss::core::license
