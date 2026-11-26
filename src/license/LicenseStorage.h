// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/MachineHash.h"
#include "core/license/StoredRecords.h"
#include "core/license/TrialEvaluator.h"
#include "license/ProtectedData.h"

#include <juce_core/juce_core.h>

#include <memory>
#include <optional>
#include <vector>

namespace tss::license
{

/** What a slot held when it was read. */
struct SlotData
{
    enum class State
    {
        Missing,    // nothing there
        Unreadable, // something there that could not be read (locked by another program, access denied)
        Present     // the bytes below (possibly empty or damaged: the caller decides)
    };
    State state = State::Missing;
    juce::MemoryBlock bytes;
};

/** One place that holds a copy of a record (a file or a registry value). */
class StorageSlot
{
public:
    virtual ~StorageSlot() = default;
    virtual SlotData read() const = 0;
    virtual bool write(const juce::MemoryBlock& data) = 0;
    /** True when nothing is left there. */
    virtual bool erase() = 0;
    /** How the record in this slot is encrypted. */
    virtual ProtectionScope scope() const noexcept
    {
        return ProtectionScope::User;
    }
};

std::unique_ptr<StorageSlot> makeFileSlot(const juce::File& file, ProtectionScope scope = ProtectionScope::User);
/** A REG_BINARY value under HKEY_CURRENT_USER (full value path); nullptr on other platforms. */
std::unique_ptr<StorageSlot> makeRegistrySlot(const juce::String& valuePath);

struct StorageLayout
{
    std::vector<std::unique_ptr<StorageSlot>> trialSlots;
    std::vector<std::unique_ptr<StorageSlot>> activationSlots;
    /** Name of the inter-process lock that serialises read-modify-write of the records (plugin and app). */
    juce::String lockName;
};

/**
 * Where the product keeps its records. The names carry the first 4 bytes of the machine hash, so that a computer whose
 * identity reads differently (or two computers that share a roaming profile) never overwrite each other's records.
 *
 * Windows, trial: %APPDATA%\TabScoreSync\state-<id>.dat, %LOCALAPPDATA%\TabScoreSync\state-<id>.dat,
 *                 HKCU\Software\Shin-plaster\TabScoreSync\State-<id>, and %PROGRAMDATA%\TabScoreSync\state-<id>.dat
 *                 (machine-scope DPAPI: every Windows account of the computer reads the first account's trial, so a
 *                 new account does not start a new trial; other accounts cannot change that file).
 *          activation: %APPDATA%\TabScoreSync\activation-<id>.dat and HKCU\...\Activation-<id>.
 * macOS:   ~/Library/Application Support/TabScoreSync/ and ~/Library/Caches/TabScoreSync/ (Keychain later, 5c).
 * Uninstalling leaves them in place on purpose (a reinstall continues the trial).
 */
StorageLayout productStorageLayout(const std::optional<core::license::MachineHash>& machine);

/** The same structure under a scratch folder and registry key, for the unit tests. */
StorageLayout storageLayoutForTests(const juce::File& folder, const juce::String& registryKey);

/** Reads and writes the records through the OS protection (ProtectedData.h). No locking: see LicenseManager. */
class LicenseStore
{
public:
    explicit LicenseStore(StorageLayout layout);

    std::vector<core::license::SlotRead> readTrialSlots() const;
    /**
     * Writes the record to every trial slot; returns how many slots hold it afterwards. A slot whose current record
     * (`current`, from readTrialSlots(), same order) differs only by a lastSeen less than an hour older is left alone,
     * which saves writes and does not wait on slots that another Windows account owns.
     */
    int writeTrialRecord(const core::license::TrialRecord& record,
                         const std::vector<core::license::SlotRead>& current = {});

    struct ActivationRead
    {
        std::optional<core::license::ActivationRecord> record; // the first intact copy
        bool needsRepair = false;                              // a slot is missing, damaged or different
        bool unreadable = false; // a slot could not be read: do not overwrite what may be there
    };
    ActivationRead readActivation() const;
    bool writeActivation(const core::license::ActivationRecord& record);
    bool eraseActivation();

    const juce::String& lockName() const noexcept
    {
        return layout.lockName;
    }

private:
    StorageLayout layout;
};

} // namespace tss::license
