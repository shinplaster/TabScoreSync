// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

// In-memory storage for the license tests: slots whose reads and writes the test controls.

#include "LicenseTestKeys.h"

#include "license/LicenseManager.h"
#include "license/LicenseStorage.h"

#include <catch2/catch_test_macros.hpp>

#include <juce_core/juce_core.h>

#include <atomic>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

namespace tss::test::license
{

using namespace tss::core::license;
using namespace tss::license;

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

} // namespace tss::test::license
