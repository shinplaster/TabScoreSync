// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "LicenseTestKeys.h"

#include "license/LicenseManager.h"
#include "license/LicenseStorage.h"
#include "license/MachineIdentity.h"
#include "license/ProtectedData.h"

#include <catch2/catch_test_macros.hpp>

#include <juce_core/juce_core.h>

#include <atomic>
#include <iostream>
#include <thread>

using namespace tss::core::license;
using namespace tss::license;
using namespace tss::test::license;

namespace
{

constexpr std::int64_t kT0 = 1'795'000'000;
constexpr std::int64_t kDay = kSecondsPerDay;

/** A scratch folder and registry key that the test removes again; the product's real records are never touched. */
struct Sandbox
{
    juce::File folder = juce::File::createTempFile("tss-license-test");
    juce::String registryKey = "HKEY_CURRENT_USER\\Software\\Shin-plaster\\TabScoreSyncTest\\" +
                               juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()) + "\\";

    Sandbox()
    {
        folder.createDirectory();
    }
    ~Sandbox()
    {
        folder.deleteRecursively();
#if JUCE_WINDOWS
        juce::WindowsRegistry::deleteKey(registryKey.dropLastCharacters(1));
#endif
    }

    LicenseEnvironment environment(std::int64_t* clock, std::optional<MachineHash> machine = machineA()) const
    {
        LicenseEnvironment env;
        env.storage = storageLayoutForTests(folder, registryKey);
        env.machine = machine;
        env.trustedKeys = {trustedVectorKey()};
        env.now = [clock] { return *clock; };
        return env;
    }

    juce::File trialFile(const char* which) const
    {
        return folder.getChildFile(which).getChildFile("state-test.dat");
    }
};

} // namespace

TEST_CASE("Protected data: round trip and tamper detection", "[license][storage]")
{
    const juce::MemoryBlock plain("secret record", 13);
    const auto sealed = protectData(plain, "purpose A");
    REQUIRE(sealed.has_value());
    const auto opened = unprotectData(*sealed, "purpose A");
    REQUIRE(opened.has_value());
    CHECK(*opened == plain);

    if (isProtectionAvailable())
    {
        CHECK(*sealed != plain);
        CHECK_FALSE(unprotectData(*sealed, "purpose B").has_value());
        auto changed = *sealed;
        static_cast<char*>(changed.getData())[changed.getSize() - 5] ^= 0x01;
        CHECK_FALSE(unprotectData(changed, "purpose A").has_value());
    }
    CHECK_FALSE(unprotectData(juce::MemoryBlock{}, "purpose A").has_value());
}

TEST_CASE("License manager: first run, continuation and expiry", "[license][storage]")
{
    Sandbox sandbox;
    std::int64_t clock = kT0;
    {
        LicenseManager manager(sandbox.environment(&clock));
        const auto first = manager.evaluate();
        CHECK(first.mode == LicenseMode::Trial);
        CHECK(first.trial.startsNewTrial);
        CHECK(first.trial.daysLeft == 14);
    }
    CHECK(sandbox.trialFile("primary").existsAsFile());
    CHECK(sandbox.trialFile("secondary").existsAsFile());

    // A later process (another plugin instance, the app) continues the same trial.
    clock = kT0 + 3 * kDay;
    {
        LicenseManager manager(sandbox.environment(&clock));
        const auto later = manager.evaluate();
        CHECK(later.mode == LicenseMode::Trial);
        CHECK_FALSE(later.trial.startsNewTrial);
        CHECK(later.trial.daysLeft == 11);
    }

    clock = kT0 + 15 * kDay;
    LicenseManager manager(sandbox.environment(&clock));
    CHECK(manager.evaluate().mode == LicenseMode::Limited);
}

TEST_CASE("License manager: deleting places does not restart the trial", "[license][storage]")
{
    Sandbox sandbox;
    std::int64_t clock = kT0;
    LicenseManager(sandbox.environment(&clock)).evaluate();

    clock = kT0 + 20 * kDay;
    sandbox.trialFile("primary").deleteFile();
    sandbox.trialFile("secondary").deleteFile();
    {
        LicenseManager manager(sandbox.environment(&clock));
        const auto status = manager.evaluate();
#if JUCE_WINDOWS
        // The registry and machine-wide copies survived and restored the others.
        CHECK(status.mode == LicenseMode::Limited);
        CHECK_FALSE(status.trial.startsNewTrial);
        CHECK(sandbox.trialFile("primary").existsAsFile());
#else
        CHECK(status.trial.startsNewTrial); // no third place on this platform yet
#endif
    }
}

TEST_CASE("License manager: an edited record ends the trial", "[license][storage]")
{
    Sandbox sandbox;
    std::int64_t clock = kT0;
    LicenseManager(sandbox.environment(&clock)).evaluate();

    // Overwrite one copy with garbage (or with a plain record that is not protected by the OS).
    const auto garbage = serializeTrialRecord(TrialRecord{machineA(), kT0 + 100 * kDay, kT0 + 100 * kDay, 0});
    const juce::MemoryBlock plainRecord(garbage.data(), garbage.size());
    if (isProtectionAvailable())
        REQUIRE(sandbox.trialFile("secondary").replaceWithData(plainRecord.getData(), plainRecord.getSize()));
    else
        REQUIRE(sandbox.trialFile("secondary").replaceWithText("edited"));

    clock = kT0 + kDay;
    {
        LicenseManager manager(sandbox.environment(&clock));
        const auto status = manager.evaluate();
        CHECK(status.mode == LicenseMode::Limited);
        CHECK(status.trial.status == TrialStatus::Tampered);
    }
    // Still over after the damaged copy was replaced by intact ones (they now carry the expired flag).
    clock = kT0 + 2 * kDay;
    LicenseManager manager(sandbox.environment(&clock));
    CHECK(manager.evaluate().trial.status == TrialStatus::Tampered);
}

TEST_CASE("License manager: records of another computer do not carry over", "[license][storage]")
{
    Sandbox sandbox;
    std::int64_t clock = kT0;
    LicenseManager(sandbox.environment(&clock, machineB())).evaluate();

    clock = kT0 + 30 * kDay;
    LicenseManager manager(sandbox.environment(&clock, machineA()));
    const auto status = manager.evaluate();
    CHECK(status.trial.startsNewTrial);
    CHECK(status.mode == LicenseMode::Trial);
}

TEST_CASE("License manager: storing and removing a license", "[license][storage]")
{
    Sandbox sandbox;
    std::int64_t clock = kT0 + 30 * kDay;
    LicenseManager manager(sandbox.environment(&clock));
    CHECK(manager.evaluate().mode == LicenseMode::Trial); // first run here

    clock += 20 * kDay;
    CHECK(manager.evaluate().mode == LicenseMode::Limited);

    const auto credential = classifyLicenseInput("TSS-0D3F2B1C-1F7E-4A2B-9D3C-0E2F1A3B4C5D");
    // Not for this computer, or not signed by a trusted key: rejected, nothing stored.
    auto otherMachine = sampleLicense();
    otherMachine.machine = machineB();
    CHECK(manager.storeLicense(signLicense(otherMachine), credential) == LicenseManager::StoreResult::Rejected);
    CHECK(manager.storeLicense(signLicense(sampleLicense(), otherSeed()), credential) ==
          LicenseManager::StoreResult::Rejected);
    CHECK_FALSE(manager.activation().has_value());

    CHECK(manager.storeLicense(signLicense(sampleLicense()), credential) == LicenseManager::StoreResult::Stored);
    CHECK(manager.status().mode == LicenseMode::Licensed);
    REQUIRE(manager.activation().has_value());
    CHECK(manager.activation()->credential == credential.normalized);
    CHECK(manager.activation()->lastRefresh == clock);

    // Another process sees it; the clock does not matter for a license.
    {
        std::int64_t pastClock = kT0 - 300 * kDay;
        LicenseManager other(sandbox.environment(&pastClock));
        CHECK(other.evaluate().mode == LicenseMode::Licensed);
    }

    // Copied to another computer (its own records): not licensed there.
    {
        Sandbox elsewhere;
        const auto activationFile = sandbox.folder.getChildFile("primary").getChildFile("activation-test.dat");
        const auto copy = elsewhere.folder.getChildFile("primary").getChildFile("activation-test.dat");
        REQUIRE(copy.getParentDirectory().createDirectory());
        REQUIRE(activationFile.copyFileTo(copy));
        LicenseManager other(elsewhere.environment(&clock, machineB()));
        CHECK(other.evaluate().mode != LicenseMode::Licensed);
        REQUIRE(other.activation().has_value()); // the copy was read, but its token is for machine A
    }

    manager.removeLicense();
    CHECK(manager.status().mode == LicenseMode::Limited);
    CHECK_FALSE(manager.activation().has_value());
}

TEST_CASE("License manager: the server's trial token survives deleting everything", "[license][storage]")
{
    Sandbox sandbox;
    std::int64_t clock = kT0;
    {
        LicenseManager manager(sandbox.environment(&clock));
        manager.evaluate();
        const TrialClaims server{machineA(), kT0 - 5 * kDay, kT0};
        CHECK(manager.storeTrialToken(signTrial(server)) == LicenseManager::StoreResult::Stored);
        CHECK(manager.status().trial.trialStart == kT0 - 5 * kDay);
        CHECK(manager.status().trial.daysLeft == 9);

        // Removing a license keeps the trial token.
        manager.storeLicense(signLicense(sampleLicense()), classifyLicenseInput("12345678"));
        manager.removeLicense();
        REQUIRE(manager.activation().has_value());
        CHECK_FALSE(manager.activation()->trialToken.empty());
    }

    // The trial records deleted: the server's start (kept in the activation record) still applies.
    sandbox.trialFile("primary").deleteFile();
    sandbox.trialFile("secondary").deleteFile();
    sandbox.trialFile("machine").deleteFile();
#if JUCE_WINDOWS
    juce::WindowsRegistry::deleteValue(sandbox.registryKey + "State-test");
#endif
    clock = kT0 + 10 * kDay;
    LicenseManager manager(sandbox.environment(&clock));
    const auto status = manager.evaluate();
    CHECK_FALSE(status.trial.startsNewTrial);
    CHECK(status.mode == LicenseMode::Limited);
}

TEST_CASE("License manager: a damaged activation copy is repaired from the intact one", "[license][storage]")
{
    Sandbox sandbox;
    std::int64_t clock = kT0;
    LicenseManager manager(sandbox.environment(&clock));
    manager.evaluate();
    REQUIRE(manager.storeLicense(signLicense(sampleLicense()), classifyLicenseInput("12345678")) ==
            LicenseManager::StoreResult::Stored);

    const auto activationFile = sandbox.folder.getChildFile("primary").getChildFile("activation-test.dat");
    REQUIRE(activationFile.replaceWithText("damaged"));
    CHECK(manager.evaluate().mode == LicenseMode::Licensed);
    // The damaged copy was rewritten.
    juce::MemoryBlock data;
    REQUIRE(activationFile.loadFileAsData(data));
    CHECK(data.getSize() > 20);
}

TEST_CASE("License manager: no machine identity means no license", "[license][storage]")
{
    Sandbox sandbox;
    std::int64_t clock = kT0;
    LicenseManager manager(sandbox.environment(&clock, std::nullopt));
    CHECK(manager.evaluate().mode == LicenseMode::Trial);
    CHECK(manager.storeLicense(signLicense(sampleLicense()), classifyLicenseInput("12345678")) ==
          LicenseManager::StoreResult::Rejected);
}

TEST_CASE("Machine identity of this computer", "[license][machine]")
{
    const auto first = currentMachineIdentity();
    const auto second = currentMachineIdentity();
    REQUIRE(first.has_value() == second.has_value());
    if (first)
        CHECK(first->hash == second->hash);
}

TEST_CASE("Print this computer's machine hash", "[.machineid]")
{
    // Run manually (ScoreSyncTests "[.machineid]") to compare the hash across processes and reboots.
    const auto identity = currentMachineIdentity();
    REQUIRE(identity.has_value());
    std::cout << "machine hash: " << machineHashDisplayText(identity->hash)
              << " source: " << (identity->source == MachineIdSource::DeviceId ? "device" : "machineguid") << '\n';
}

namespace
{

/** A slot in memory whose reads and writes the test controls. */
struct FakeSlotState
{
    std::optional<juce::MemoryBlock> bytes;
    bool unreadable = false;
    bool failWrites = false;
};

class FakeSlot final : public StorageSlot
{
public:
    explicit FakeSlot(std::shared_ptr<FakeSlotState> s)
        : state(std::move(s))
    {
    }
    SlotData read() const override
    {
        if (state->unreadable)
            return {SlotData::State::Unreadable, {}};
        if (!state->bytes)
            return {};
        return {SlotData::State::Present, *state->bytes};
    }
    bool write(const juce::MemoryBlock& data) override
    {
        if (state->failWrites)
            return false;
        state->bytes = data;
        return true;
    }
    bool erase() override
    {
        if (state->failWrites)
            return false;
        state->bytes.reset();
        return true;
    }

private:
    std::shared_ptr<FakeSlotState> state;
};

#if JUCE_WINDOWS
/** Holds an inter-process lock on a thread of its own until release() (see the lock test below). */
class HeldLock
{
public:
    explicit HeldLock(const juce::String& name)
        : thread(
              [this, name]
              {
                  juce::InterProcessLock lock(name);
                  acquired = lock.enter(1000);
                  ready.signal();
                  done.wait(-1);
                  if (acquired)
                      lock.exit();
              })
    {
        ready.wait(-1);
        REQUIRE(acquired);
    }
    ~HeldLock()
    {
        release();
    }
    void release()
    {
        done.signal();
        if (thread.joinable())
            thread.join();
    }

private:
    juce::WaitableEvent ready;
    juce::WaitableEvent done;
    std::atomic<bool> acquired{false};
    std::thread thread;
};
#endif

struct FakeStorage
{
    std::vector<std::shared_ptr<FakeSlotState>> trial{
        std::make_shared<FakeSlotState>(), std::make_shared<FakeSlotState>(), std::make_shared<FakeSlotState>()};
    std::vector<std::shared_ptr<FakeSlotState>> activation{std::make_shared<FakeSlotState>(),
                                                           std::make_shared<FakeSlotState>()};
    juce::String lockName =
        "TabScoreSync-license-fake-" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64());

    LicenseEnvironment environment(std::int64_t* clock) const
    {
        LicenseEnvironment env;
        for (const auto& s : trial)
            env.storage.trialSlots.push_back(std::make_unique<FakeSlot>(s));
        for (const auto& s : activation)
            env.storage.activationSlots.push_back(std::make_unique<FakeSlot>(s));
        env.storage.lockName = lockName;
        env.machine = machineA();
        env.trustedKeys = {trustedVectorKey()};
        env.now = [clock] { return *clock; };
        return env;
    }

    void setAll(bool unreadable, bool failWrites)
    {
        for (auto& s : trial)
        {
            s->unreadable = unreadable;
            s->failWrites = failWrites;
        }
        for (auto& s : activation)
        {
            s->unreadable = unreadable;
            s->failWrites = failWrites;
        }
    }
};

} // namespace

TEST_CASE("License manager: a briefly unreadable copy does not end the trial", "[license][storage]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager(storage.environment(&clock)).evaluate();

    // One copy locked by another program: ignored, the others decide, nothing is marked as damage.
    storage.trial[1]->unreadable = true;
    clock = kT0 + kDay;
    {
        LicenseManager manager(storage.environment(&clock));
        const auto status = manager.evaluate();
        CHECK(status.mode == LicenseMode::Trial);
        CHECK(status.trial.daysLeft == 13);
    }
    storage.trial[1]->unreadable = false;
    LicenseManager manager(storage.environment(&clock));
    CHECK(manager.evaluate().trial.status == TrialStatus::Active);
}

TEST_CASE("License manager: blocking the records never starts a new trial", "[license][storage]")
{
    std::int64_t clock = kT0;

    SECTION("every copy unreadable")
    {
        FakeStorage storage;
        LicenseManager(storage.environment(&clock)).evaluate();
        storage.setAll(true, false);
        clock = kT0 + 30 * kDay;
        LicenseManager manager(storage.environment(&clock));
        const auto status = manager.evaluate();
        CHECK(status.mode == LicenseMode::Limited);
        CHECK(status.trial.status == TrialStatus::StorageUnavailable);
    }
    SECTION("nothing can be written")
    {
        FakeStorage storage;
        storage.setAll(false, true);
        LicenseManager manager(storage.environment(&clock));
        const auto status = manager.evaluate();
        CHECK(status.mode == LicenseMode::Limited);
        CHECK(status.trial.status == TrialStatus::StorageUnavailable);
    }
#if JUCE_WINDOWS
    // Simulated with another thread, which only works on Windows: there the lock is a named mutex (re-entrant only for
    // the thread that owns it). On macOS JUCE uses a POSIX file lock, which belongs to the process, so a second thread
    // of the same process is never blocked (the lock still serialises the plugin and the app, which are processes).
    SECTION("another process holds the lock")
    {
        FakeStorage storage;
        HeldLock held(storage.lockName);
        auto env = storage.environment(&clock);
        env.lockTimeoutMs = 50;
        LicenseManager manager(std::move(env));
        CHECK(manager.evaluate().trial.status == TrialStatus::StorageUnavailable);
        CHECK(manager.storeLicense(signLicense(sampleLicense()), classifyLicenseInput("12345678")) ==
              LicenseManager::StoreResult::WriteFailed);
        CHECK_FALSE(manager.removeLicense());
        held.release();
        CHECK(manager.evaluate().mode == LicenseMode::Trial);
    }
#endif
}

TEST_CASE("License manager: a verified trial token is used even when it cannot be saved", "[license][storage]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    CHECK(manager.evaluate().mode == LicenseMode::Trial);

    storage.setAll(false, true); // the records can no longer be changed
    clock = kT0 + kDay;
    const TrialClaims server{machineA(), kT0 - 20 * kDay, kT0 + kDay};
    CHECK(manager.storeTrialToken(signTrial(server)) == LicenseManager::StoreResult::WriteFailed);
    CHECK(manager.status().mode == LicenseMode::Limited); // the server's start ended the trial
    CHECK(manager.evaluate().mode == LicenseMode::Limited);
}

TEST_CASE("License manager: tokens are stored trimmed and length-checked", "[license][storage]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    manager.evaluate();
    const auto token = signLicense(sampleLicense());
    const auto credential = classifyLicenseInput("12345678");

    CHECK(manager.storeLicense(token + std::string("\0junk", 5), credential) == LicenseManager::StoreResult::Rejected);
    CHECK(manager.storeLicense("\r\n " + token + " \n", credential) == LicenseManager::StoreResult::Stored);
    REQUIRE(manager.activation().has_value());
    CHECK(manager.activation()->licenseToken == token);
}

TEST_CASE("License manager: a record truncated to zero bytes counts as missing", "[license][storage]")
{
    Sandbox sandbox;
    std::int64_t clock = kT0;
    LicenseManager(sandbox.environment(&clock)).evaluate();
    REQUIRE(sandbox.trialFile("secondary").deleteFile());
    REQUIRE(sandbox.trialFile("secondary").create().wasOk());
    REQUIRE(sandbox.trialFile("secondary").getSize() == 0);
    clock = kT0 + kDay;
    LicenseManager manager(sandbox.environment(&clock));
    const auto status = manager.evaluate();
    CHECK(status.trial.status == TrialStatus::Active);
    CHECK(status.trial.daysLeft == 13);
    CHECK(sandbox.trialFile("secondary").getSize() > 0); // rewritten
}

TEST_CASE("License manager: no trial starts with a clock before any release", "[license][storage]")
{
    FakeStorage storage;
    std::int64_t clock = kMinPlausibleTimestamp - kDay; // a dead CMOS battery
    {
        LicenseManager manager(storage.environment(&clock));
        CHECK(manager.evaluate().trial.status == TrialStatus::ClockSetBack);
    }
    CHECK_FALSE(storage.trial[0]->bytes.has_value()); // nothing written
    clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    const auto status = manager.evaluate();
    CHECK(status.trial.startsNewTrial);
    CHECK(status.trial.trialStart == kT0);
}

TEST_CASE("License manager: an unreadable activation record is not overwritten", "[license][storage]")
{
    FakeStorage storage;
    std::int64_t clock = kT0;
    LicenseManager manager(storage.environment(&clock));
    manager.evaluate();
    REQUIRE(manager.storeLicense(signLicense(sampleLicense()), classifyLicenseInput("12345678")) ==
            LicenseManager::StoreResult::Stored);
    const auto before = storage.activation[0]->bytes;

    for (auto& s : storage.activation)
        s->unreadable = true;
    const TrialClaims server{machineA(), kT0, kT0 + 60};
    CHECK(manager.storeTrialToken(signTrial(server)) == LicenseManager::StoreResult::WriteFailed);
    CHECK_FALSE(manager.markRefreshed());
    CHECK_FALSE(manager.removeLicense());
    for (auto& s : storage.activation)
        s->unreadable = false;
    CHECK(storage.activation[0]->bytes == before);
    CHECK(manager.evaluate().mode == LicenseMode::Licensed);
}
