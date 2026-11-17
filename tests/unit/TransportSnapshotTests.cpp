// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/TransportSnapshot.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <thread>

using namespace tss::core;

namespace
{

/** A state whose fields are all derived from n, so a torn read is detectable. */
TransportState stateFor(std::uint64_t n)
{
    TransportState s;
    s.ppq = static_cast<double>(n);
    s.ppqLastBarStart = static_cast<double>(n) * 2.0;
    s.hasLastBarStart = (n & 1u) != 0;
    s.bpm = static_cast<double>(n) + 0.5;
    s.timeSigNum = static_cast<int>(n % 1000) + 1;
    s.timeSigDen = static_cast<int>(n % 1000) + 2;
    s.isPlaying = (n & 2u) != 0;
    s.isLooping = (n & 4u) != 0;
    s.hasPosition = (n & 8u) != 0;
    s.hostTimeNs = static_cast<std::int64_t>(n) * 3;
    s.wallTimeNs = static_cast<std::int64_t>(n) * 5;
    s.blockCounter = n;
    s.hasSeconds = (n & 16u) != 0;
    s.seconds = static_cast<double>(n) * 0.25;
    s.rate = static_cast<double>(n % 7) + 0.5;
    s.seekGeneration = n * 11;
    return s;
}

bool isConsistent(const TransportState& s)
{
    const auto n = s.blockCounter;
    const TransportState e = stateFor(n);
    return s.ppq == e.ppq && s.ppqLastBarStart == e.ppqLastBarStart && s.hasLastBarStart == e.hasLastBarStart &&
           s.bpm == e.bpm && s.timeSigNum == e.timeSigNum && s.timeSigDen == e.timeSigDen &&
           s.isPlaying == e.isPlaying && s.isLooping == e.isLooping && s.hasPosition == e.hasPosition &&
           s.hostTimeNs == e.hostTimeNs && s.wallTimeNs == e.wallTimeNs && s.hasSeconds == e.hasSeconds &&
           s.seconds == e.seconds && s.rate == e.rate && s.seekGeneration == e.seekGeneration;
}

} // namespace

TEST_CASE("TransportSnapshot has nothing to read before the first write", "[sync][snapshot]")
{
    TransportSnapshot snapshot;
    TransportState out;
    out.ppq = 42.0;
    CHECK_FALSE(snapshot.tryRead(out));
    CHECK(out.ppq == 42.0); // untouched
    CHECK_FALSE(snapshot.read().has_value());
}

TEST_CASE("TransportSnapshot round-trips every field", "[sync][snapshot]")
{
    TransportSnapshot snapshot;

    TransportState in;
    in.ppq = -3.25;
    in.ppqLastBarStart = -4.0;
    in.hasLastBarStart = true;
    in.bpm = 133.333;
    in.timeSigNum = 7;
    in.timeSigDen = 8;
    in.isPlaying = true;
    in.isLooping = true;
    in.hasPosition = true;
    in.hostTimeNs = -1234567890123LL;
    in.wallTimeNs = std::numeric_limits<std::int64_t>::max();
    in.blockCounter = std::numeric_limits<std::uint64_t>::max();
    snapshot.write(in);

    const auto out = snapshot.read();
    REQUIRE(out.has_value());
    CHECK(out->ppq == in.ppq);
    CHECK(out->ppqLastBarStart == in.ppqLastBarStart);
    CHECK(out->hasLastBarStart);
    CHECK(out->bpm == in.bpm);
    CHECK(out->timeSigNum == 7);
    CHECK(out->timeSigDen == 8);
    CHECK(out->isPlaying);
    CHECK(out->isLooping);
    CHECK(out->hasPosition);
    CHECK(out->hostTimeNs == in.hostTimeNs);
    CHECK(out->wallTimeNs == in.wallTimeNs);
    CHECK(out->blockCounter == in.blockCounter);

    // All flags cleared, special doubles and a negative time signature survive as well.
    TransportState second;
    second.ppq = std::numeric_limits<double>::quiet_NaN();
    second.bpm = std::numeric_limits<double>::infinity();
    second.timeSigNum = -1;
    second.timeSigDen = 0;
    snapshot.write(second);
    const auto again = snapshot.read();
    REQUIRE(again.has_value());
    CHECK(std::isnan(again->ppq));
    CHECK(std::isinf(again->bpm));
    CHECK(again->timeSigNum == -1);
    CHECK(again->timeSigDen == 0);
    CHECK_FALSE(again->isPlaying);
    CHECK_FALSE(again->isLooping);
    CHECK_FALSE(again->hasPosition);
    CHECK_FALSE(again->hasLastBarStart);
}

TEST_CASE("TransportSnapshot round-trips the standalone fields", "[sync][snapshot]")
{
    TransportSnapshot snapshot;
    TransportState in;
    in.hasSeconds = true;
    in.seconds = 12.625;
    in.rate = 0.75;
    in.seekGeneration = std::numeric_limits<std::uint64_t>::max() - 1;
    snapshot.write(in);

    auto out = snapshot.read();
    REQUIRE(out.has_value());
    CHECK(out->hasSeconds);
    CHECK(out->seconds == 12.625);
    CHECK(out->rate == 0.75);
    CHECK(out->seekGeneration == in.seekGeneration);
    CHECK_FALSE(out->hasPosition); // the flags do not leak into each other

    snapshot.write(TransportState{});
    out = snapshot.read();
    REQUIRE(out.has_value());
    CHECK_FALSE(out->hasSeconds);
    CHECK(out->seconds == 0.0);
    CHECK(out->rate == 1.0);
    CHECK(out->seekGeneration == 0);
}

TEST_CASE("TransportSnapshot returns the latest state", "[sync][snapshot]")
{
    TransportSnapshot snapshot;
    for (std::uint64_t n = 1; n <= 10; ++n)
        snapshot.write(stateFor(n));
    const auto out = snapshot.read();
    REQUIRE(out.has_value());
    CHECK(out->blockCounter == 10);
    CHECK(isConsistent(*out));
}

TEST_CASE("TransportSnapshot never yields a torn read under contention", "[sync][snapshot][threads]")
{
    TransportSnapshot snapshot;
    constexpr std::uint64_t kWrites = 2'000'000;
    std::atomic<bool> done{false};
    std::atomic<bool> start{false};

    std::thread writer(
        [&]
        {
            while (!start.load())
                std::this_thread::yield();
            for (std::uint64_t n = 1; n <= kWrites; ++n)
                snapshot.write(stateFor(n));
            done.store(true);
        });

    std::uint64_t reads = 0;
    std::uint64_t torn = 0;
    std::uint64_t lastCounter = 0;
    std::uint64_t goingBackwards = 0;
    start.store(true);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!done.load() && std::chrono::steady_clock::now() < deadline)
    {
        TransportState s;
        if (snapshot.tryRead(s))
        {
            ++reads;
            if (!isConsistent(s))
                ++torn;
            if (s.blockCounter < lastCounter)
                ++goingBackwards;
            lastCounter = s.blockCounter;
        }
    }
    writer.join();

    CHECK(torn == 0);
    CHECK(goingBackwards == 0);
    CHECK(reads > 0);

    // After the writer finished the final state must be readable.
    const auto last = snapshot.read();
    REQUIRE(last.has_value());
    CHECK(last->blockCounter == kWrites);
    CHECK(isConsistent(*last));
}
