// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "license/LicenseManager.h"

#include "core/license/RefreshPolicy.h"
#include "license/MachineIdentity.h"
#include "license/ServerConfig.h"

#include <algorithm>
#include <chrono>

namespace tss::license
{

namespace
{

using namespace core::license;

/** Takes the inter-process lock for the scope, if it can. */
class RecordsLock
{
public:
    RecordsLock(const juce::String& name, int timeoutMs)
        : lock(name)
        , held(lock.enter(timeoutMs))
    {
    }
    ~RecordsLock()
    {
        if (held)
            lock.exit();
    }
    bool isHeld() const noexcept
    {
        return held;
    }

private:
    juce::InterProcessLock lock;
    bool held = false;
};

/** The earlier start and the later issue time of two trial tokens of the same computer. */
std::optional<TrialClaims> merged(const std::optional<TrialClaims>& a, const std::optional<TrialClaims>& b)
{
    if (!a)
        return b;
    if (!b)
        return a;
    return TrialClaims{a->machine, std::min(a->trialStart, b->trialStart), std::max(a->issuedAt, b->issuedAt)};
}

} // namespace

LicenseEnvironment productLicenseEnvironment()
{
    LicenseEnvironment env;
    if (const auto identity = currentMachineIdentity())
        env.machine = identity->hash;
    env.storage = productStorageLayout(env.machine);
    env.trustedKeys = productTrustedKeys();
    env.now = [] { return static_cast<std::int64_t>(juce::Time::currentTimeMillis() / 1000); };
    return env;
}

LicenseManager::LicenseManager(LicenseEnvironment environment)
    : env(std::move(environment))
    , store(std::move(env.storage))
{
}

LicenseStatus LicenseManager::evaluate()
{
    std::lock_guard guard(mutex);
    RecordsLock lock(store.lockName(), env.lockTimeoutMs);
    return evaluateLocked(lock.isHeld());
}

LicenseStatus LicenseManager::evaluateLocked(bool canWrite)
{
    try
    {
        return evaluateRecords(canWrite);
    }
    catch (...)
    {
        // Out of memory or a failing system call must not reach the host: limited for this run, nothing written.
        const auto status = storageUnavailableStatus();
        publish(status);
        return status;
    }
}

LicenseStatus LicenseManager::evaluateRecords(bool canWrite)
{
    const MachineHash machine = env.machine.value_or(MachineHash{});
    const auto activation = store.readActivation();

    std::optional<LicenseClaims> license;
    std::optional<TrialClaims> serverTrial;
    if (env.machine && activation.record)
    {
        if (!activation.record->licenseToken.empty())
        {
            license = verifyLicenseToken(activation.record->licenseToken, env.trustedKeys, machine).claims;
            // The signed source decides, not the unsigned record: a server-issued token without a credential to
            // re-check it with (a record that was rebuilt or written by an older build) is no license.
            if (license && !licenseAccepted(*license, *activation.record))
                license.reset();
        }
        if (!activation.record->trialToken.empty())
            serverTrial = verifyTrialToken(activation.record->trialToken, env.trustedKeys, machine).claims;
    }
    serverTrial = merged(serverTrial, sessionTrial);

    const auto slots = store.readTrialSlots();
    auto trial = evaluateTrial(slots, serverTrial, machine, env.now(), confirmedSessionTrial());

    int written = 0;
    // A trial that would start with a clock that is set back is not written (its start would be wrong for good).
    const bool wrongStart = trial.startsNewTrial && trial.status == TrialStatus::ClockSetBack;
    if (canWrite && trial.status != TrialStatus::StorageUnavailable && !wrongStart)
    {
        written = store.writeTrialRecord(trial.recordToWrite, slots);
        if (activation.needsRepair && activation.record && !activation.unreadable)
            store.writeActivation(*activation.record);
    }

    if (trial.startsNewTrial && trial.status == TrialStatus::Active)
    {
        // A new trial must be on disk before it is granted: otherwise blocking the records (denying writes, holding
        // the lock) would start a fresh trial on every run.
        const auto reread = store.readTrialSlots();
        const bool saved = written > 0 && std::any_of(reread.begin(), reread.end(),
                                                      [&](const SlotRead& r)
                                                      {
                                                          return r.state == SlotState::Valid &&
                                                                 r.record.machine == machine &&
                                                                 r.record.firstRun == trial.trialStart;
                                                      });
        if (!saved)
        {
            trial.status = TrialStatus::StorageUnavailable;
            trial.daysLeft = 0;
        }
    }

    const auto status = combineLicenseStatus(license, trial);
    publish(status);
    return status;
}

std::int64_t LicenseManager::monotonicNow() const
{
    if (env.monotonicSeconds)
        return env.monotonicSeconds();
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::optional<TrialClaims> LicenseManager::confirmedSessionTrial() const
{
    if (!sessionTrial)
        return std::nullopt;
    // The token says what the server's time was when it was issued; now it is that plus what has passed since. Without
    // this a token received days ago would confirm a clock that is set back to the time of its issue.
    auto aged = *sessionTrial;
    const std::int64_t elapsed = std::max(monotonicNow() - sessionTrialReceivedAt, std::int64_t{0});
    aged.issuedAt = std::min(aged.issuedAt + std::min(elapsed, kMaxTimestamp), kMaxTimestamp);
    return aged;
}

void LicenseManager::publish(const LicenseStatus& status)
{
    std::lock_guard guard(statusMutex);
    lastStatus = status;
}

LicenseStatus LicenseManager::status() const
{
    std::lock_guard guard(statusMutex);
    return lastStatus;
}

LicenseManager::StoreResult LicenseManager::storeLicense(const std::string& licenseToken,
                                                         const LicenseInput& credential)
{
    std::lock_guard guard(mutex);
    const std::string token(trimTokenText(licenseToken));
    if (!env.machine || token.size() > kMaxStoredTextBytes || credential.normalized.size() > kMaxStoredTextBytes)
        return StoreResult::Rejected;
    const auto claims = verifyLicenseToken(token, env.trustedKeys, *env.machine).claims;
    if (!claims)
        return StoreResult::Rejected;
    {
        ActivationRecord candidate;
        candidate.credentialKind = credential.kind;
        candidate.credential = credential.normalized;
        if (!licenseAccepted(*claims, candidate))
            return StoreResult::NeedsCredential;
    }

    RecordsLock lock(store.lockName(), env.lockTimeoutMs);
    if (!lock.isHeld())
        return StoreResult::WriteFailed;
    const auto current = store.readActivation();
    if (current.unreadable)
        return StoreResult::WriteFailed; // do not overwrite a record that may be there
    auto record = current.record.value_or(ActivationRecord{});
    record.licenseToken = token;
    record.credentialKind = credential.kind;
    record.credential = credential.normalized;
    record.lastRefresh = env.now();
    const bool written = store.writeActivation(record);
    evaluateLocked(true);
    return written ? StoreResult::Stored : StoreResult::WriteFailed;
}

LicenseManager::StoreResult LicenseManager::storeTrialToken(const std::string& trialToken)
{
    std::lock_guard guard(mutex);
    const std::string token(trimTokenText(trialToken));
    if (!env.machine || token.size() > kMaxStoredTextBytes)
        return StoreResult::Rejected;
    const auto claims = verifyTrialToken(token, env.trustedKeys, *env.machine).claims;
    if (!claims)
        return StoreResult::Rejected;
    if (!sessionTrial || claims->issuedAt >= sessionTrial->issuedAt)
        sessionTrialReceivedAt = monotonicNow(); // the merged issue time is this token's: it ages from now
    sessionTrial = merged(sessionTrial, claims);

    RecordsLock lock(store.lockName(), env.lockTimeoutMs);
    if (!lock.isHeld())
    {
        evaluateLocked(false);
        return StoreResult::WriteFailed;
    }
    const auto current = store.readActivation();
    if (current.unreadable)
    {
        evaluateLocked(false);
        return StoreResult::WriteFailed;
    }
    auto record = current.record.value_or(ActivationRecord{});
    // The server keeps the first day it saw this computer, so a newer token normally has the same start and a later
    // issue time (a later lower bound of the clock). A token with a later start never replaces one with an earlier
    // start.
    const auto stored = record.trialToken.empty()
                            ? std::nullopt
                            : verifyTrialToken(record.trialToken, env.trustedKeys, *env.machine).claims;
    if (!stored || claims->trialStart < stored->trialStart ||
        (claims->trialStart == stored->trialStart && claims->issuedAt > stored->issuedAt))
        record.trialToken = token;
    const bool written = store.writeActivation(record);
    evaluateLocked(true);
    return written ? StoreResult::Stored : StoreResult::WriteFailed;
}

bool LicenseManager::removeLicense()
{
    std::lock_guard guard(mutex);
    RecordsLock lock(store.lockName(), env.lockTimeoutMs);
    if (!lock.isHeld())
        return false;
    const auto current = store.readActivation();
    if (current.unreadable)
        return false;
    const auto& record = current.record;
    bool done = true;
    if (record && !record->trialToken.empty())
    {
        // Keep the server's trial start: removing a license must not give a new trial.
        ActivationRecord kept;
        kept.trialToken = record->trialToken;
        done = store.writeActivation(kept);
    }
    else
    {
        done = store.eraseActivation();
    }
    evaluateLocked(true);
    return done;
}

std::optional<ActivationRecord> LicenseManager::activation() const
{
    std::lock_guard guard(mutex);
    return store.readActivation().record;
}

} // namespace tss::license
