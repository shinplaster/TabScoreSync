// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/LicenseToken.h"
#include "core/license/MachineHash.h"
#include "core/license/StoredRecords.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace tss::core::license
{

inline constexpr std::int64_t kSecondsPerDay = 24 * 60 * 60;
/** The full-featured trial: 14 days from the first run. */
inline constexpr std::int64_t kTrialDays = 14;
inline constexpr std::int64_t kTrialSeconds = kTrialDays * kSecondsPerDay;
/** How far the clock may go back (time zone changes, clock corrections) before it counts as set back. */
inline constexpr std::int64_t kClockToleranceSeconds = kSecondsPerDay;

/** What one storage place held. */
enum class SlotState
{
    Missing,    // nothing there
    Corrupt,    // something that does not decrypt or parse (changed, damaged, or written by someone else)
    Unreadable, // something is there but could not be read (locked by another program, access denied)
    Valid
};

struct SlotRead
{
    SlotState state = SlotState::Missing;
    TrialRecord record; // meaningful only when Valid
};

enum class TrialStatus
{
    Active,            // inside the 14 days
    Expired,           // the 14 days are over
    ClockSetBack,      // the clock is earlier than a time the app has already seen: limited until the clock is right
    Tampered,          // a damaged record was found: the trial is over for good
    StorageUnavailable // no record could be read or saved: limited for this run (never a fresh trial)
};

struct TrialOutcome
{
    TrialStatus status = TrialStatus::Expired;
    std::int64_t trialStart = 0;
    std::int64_t trialEnd = 0; // trialStart + kTrialSeconds
    /** Whole days left, rounded up (14 on the first day); 0 unless Active. */
    int daysLeft = 0;
    /** True when no record existed and no server trial was known: this run starts the trial. */
    bool startsNewTrial = false;
    /** True when the clock is before kMinPlausibleTimestamp (a dead CMOS battery): no server time can confirm that. */
    bool clockImplausible = false;
    /** What every storage place must hold after this evaluation (all places are rewritten with it). */
    TrialRecord recordToWrite;
};

/**
 * Decides the state of the trial from the records in every storage place, the server's signed trial start (when the
 * app has one; it must already be verified for this computer) and the current time. Pure: it reads and writes nothing.
 *
 *  - A Corrupt place, or a record marked expired, ends the trial for good (Tampered). Editing a record never extends
 *    the trial; it ends it. The record to write is marked expired so that the end survives a repair of the other
 *    places.
 *  - A valid record of another computer is ignored like a missing one (records are kept per machine hash, so this
 *    only happens with copied files).
 *  - An Unreadable place is skipped; but when nothing else gives a start, the result is StorageUnavailable, not a new
 *    trial (denying access to the records must not restart the trial).
 *  - Otherwise the trial starts at the earliest start among the valid records and the server's trial start, and the
 *    latest time seen is the latest of the records' lastSeen and the server's issue time. Deleting some places
 *    therefore changes nothing; deleting all of them starts a new trial only while the server's start is unknown.
 *  - A current time more than kClockToleranceSeconds before the latest time seen is a clock that was set back:
 *    ClockSetBack (the latest time seen is kept, so setting the clock right restores the trial). The end of the trial
 *    is measured against the latest of now and the latest time seen, so the tolerance never lengthens the trial.
 *  - Times outside (0, kMaxTimestamp] in a record are treated as damage.
 *  - A clock that was far ahead at an earlier run leaves times in the records that lie in the future of the real
 *    time. `confirmedServerTrial` (optional) is a trial token that the app received from the server in this very
 *    session (never one read from the records: that could be an old answer that was kept), verified for this
 *    computer, and the caller moves its issue time on by the time that passed since it was received (a token
 *    received days ago must not confirm a clock that was set back to that time). When its issue time is within
 *    kClockToleranceSeconds of `now`, the local clock is confirmed: the start and the last time seen of a record
 *    that lie later than max(now, issue time) + the tolerance came from the wrong clock and are not used. The
 *    trial then starts at the earliest start of the other records and the server, and the latest time seen is
 *    max(now, issue time), which is also what the end is measured against. The time that a record with a dropped
 *    start had been used (its last time seen minus its start, at least 0; the largest of them) still counts: the
 *    start is also no later than (max(now, issue time) - that time), so a year-ahead clock that was used for 14 days
 *    does not turn into a new trial. This never makes the trial start later or end later than before the correction
 *    (the server's start is never after its issue time, so a start in the future cannot win), and it does not
 *    touch a Tampered result. A token that does not agree with the clock (stale, or the clock is still wrong)
 *    changes nothing.
 *  - `clockImplausible` of the outcome is set when `now` is before kMinPlausibleTimestamp; that is ClockSetBack too.
 */
TrialOutcome evaluateTrial(const std::vector<SlotRead>& slots, const std::optional<TrialClaims>& serverTrial,
                           const MachineHash& machine, std::int64_t now,
                           const std::optional<TrialClaims>& confirmedServerTrial = std::nullopt);

} // namespace tss::core::license
