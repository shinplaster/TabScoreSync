// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/LicenseInput.h"
#include "core/license/LicenseStatus.h"
#include "license/LicenseStorage.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace tss::license
{

/** Everything the manager depends on, so that the tests can replace each part. */
struct LicenseEnvironment
{
    StorageLayout storage;
    /** std::nullopt when this computer has no usable identity (then no token can match it). */
    std::optional<core::license::MachineHash> machine;
    std::vector<core::license::TrustedKey> trustedKeys;
    /** Unix seconds. */
    std::function<std::int64_t()> now;
    /**
     * Seconds of a monotonic clock (it does not follow the system clock being set back). Empty: std::chrono::steady_clock.
     * A trial token received from the server confirms the local clock only at the time it was received plus the time
     * that has passed since, by this clock.
     */
    std::function<std::int64_t()> monotonicSeconds;
    /** How long to wait for another process that is updating the records (they are tiny; this is a safety net). */
    int lockTimeoutMs = 3000;
};

/** The product environment: the real storage, this computer's identity, the embedded keys and the system clock. */
LicenseEnvironment productLicenseEnvironment();

/**
 * Keeps the license state of this computer. Thread-safe; the records are shared by every plugin instance and the
 * standalone app, so every read-modify-write runs under an inter-process lock.
 *
 * Without the lock (another process holds it for more than a few seconds) nothing is written: evaluate() decides from
 * what is on disk (and a trial that would start now is not granted, see evaluate()), and the store and remove calls
 * fail with WriteFailed / false so that the caller can retry.
 *
 * The manager never touches the network: the server client (PR 3) calls storeLicense() / storeTrialToken() with what
 * the server returned, and the manager accepts a token only after verifying its signature and its machine.
 */
class LicenseManager
{
public:
    explicit LicenseManager(LicenseEnvironment environment);

    /**
     * Reads every record, decides the state and writes the trial records back (which also starts the trial on the
     * first run and remembers the latest time seen). A new trial is granted only when its record was saved and read
     * back from at least one place; otherwise this run is limited (StorageUnavailable), so that blocking the records
     * cannot restart the trial. Call it when the app or an editor opens, not when a host merely scans the plugin; it
     * may wait a few seconds for the inter-process lock.
     */
    core::license::LicenseStatus evaluate();

    /** The result of the last evaluate() (Limited before the first one). Never waits for I/O. */
    core::license::LicenseStatus status() const;

    enum class StoreResult
    {
        Stored,
        Rejected,   // the token does not verify for this computer, or is too long to store
        NeedsCredential, // verified, but not an offline token and no credential was given: it could never be re-checked
        WriteFailed // verified, but it could not be saved (a trial token is still used for this session)
    };

    /**
     * Saves a license token from the server together with the credential that obtained it, then re-evaluates. A token
     * whose signed source is not Offline is stored only with a credential (core::license::licenseAccepted): the app
     * re-checks it with the server, which needs the credential.
     */
    StoreResult storeLicense(const std::string& licenseToken, const core::license::LicenseInput& credential);

    /**
     * Saves a trial token from the server (its start date pins the trial of this computer and its issue time is a
     * lower bound of the clock), then re-evaluates. A verified token is used for the rest of the session even when it
     * cannot be saved.
     */
    StoreResult storeTrialToken(const std::string& trialToken);

    /** Removes the license of this computer (after a deactivation, or when the server says it was revoked). */
    bool removeLicense();

    /** The stored activation record, for the server client (credential, last refresh). */
    std::optional<core::license::ActivationRecord> activation() const;

    const std::optional<core::license::MachineHash>& machine() const noexcept
    {
        return env.machine;
    }

private:
    core::license::LicenseStatus evaluateLocked(bool canWrite);
    core::license::LicenseStatus evaluateRecords(bool canWrite);
    void publish(const core::license::LicenseStatus& status);

    LicenseEnvironment env;
    LicenseStore store;
    mutable std::mutex mutex; // serialises the operations of this process
    mutable std::mutex statusMutex;
    core::license::LicenseStatus lastStatus;
    /**
     * The verified trial token(s) that the server issued in this session (used even when they could not be saved).
     * Only these may confirm the local clock (see core::license::evaluateTrial); a token read from the records may not.
     */
    std::optional<core::license::TrialClaims> sessionTrial;
    /** The monotonic seconds at which the issue time of sessionTrial was received (it ages with the process). */
    std::int64_t sessionTrialReceivedAt = 0;
    std::int64_t monotonicNow() const;
    /** sessionTrial with its issue time moved on by the time since it was received; std::nullopt without one. */
    std::optional<core::license::TrialClaims> confirmedSessionTrial() const;
};

} // namespace tss::license
