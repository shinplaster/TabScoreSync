// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/TimeSigMismatch.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>

using namespace tss::core;

namespace
{

constexpr std::int64_t kMs = 1'000'000;

TimeSigObservation obs(int dawNum, int dawDen, int scoreNum, int scoreDen)
{
    return {dawNum, dawDen, scoreNum, scoreDen};
}

const TimeSigObservation kMismatch = obs(3, 4, 4, 4);
const TimeSigObservation kAgree = obs(4, 4, 4, 4);

} // namespace

TEST_CASE("TimeSigMismatch: bar lengths are compared, not the written signatures", "[sync][timesig]")
{
    CHECK_FALSE(barLengthsDiffer(4, 4, 4, 4));
    CHECK_FALSE(barLengthsDiffer(3, 4, 6, 8));
    CHECK_FALSE(barLengthsDiffer(6, 8, 3, 4));
    CHECK_FALSE(barLengthsDiffer(2, 2, 4, 4));
    CHECK_FALSE(barLengthsDiffer(1, 1, 4, 4));
    CHECK(barLengthsDiffer(4, 4, 3, 4));
    CHECK(barLengthsDiffer(3, 4, 4, 4));
    CHECK(barLengthsDiffer(6, 8, 6, 4));
    CHECK(barLengthsDiffer(7, 8, 4, 4));
    CHECK(barLengthsDiffer(5, 4, 5, 8));
}

TEST_CASE("TimeSigMismatch: an invalid signature never differs", "[sync][timesig]")
{
    CHECK_FALSE(barLengthsDiffer(0, 4, 4, 4));
    CHECK_FALSE(barLengthsDiffer(4, 0, 4, 4));
    CHECK_FALSE(barLengthsDiffer(-3, 4, 4, 4));
    CHECK_FALSE(barLengthsDiffer(3, -4, 4, 4));
    CHECK_FALSE(barLengthsDiffer(4, 4, 0, 4));
    CHECK_FALSE(barLengthsDiffer(4, 4, 4, 0));
    CHECK_FALSE(barLengthsDiffer(4, 4, -4, 4));
    CHECK_FALSE(barLengthsDiffer(4, 4, 4, -4));
    CHECK_FALSE(barLengthsDiffer(0, 0, 0, 0));
}

TEST_CASE("TimeSigMismatch: huge values do not overflow", "[sync][timesig]")
{
    constexpr int kMax = std::numeric_limits<int>::max();
    CHECK_FALSE(barLengthsDiffer(kMax, kMax, 1, 1));
    CHECK_FALSE(barLengthsDiffer(kMax, 4, kMax, 4));
    CHECK(barLengthsDiffer(kMax, 1, kMax - 1, 1));
    CHECK(barLengthsDiffer(kMax, kMax, kMax, kMax - 1));
}

TEST_CASE("TimeSigMismatch: the warning appears after 500 ms of mismatch", "[sync][timesig]")
{
    TimeSigMismatchDetector detector;
    std::int64_t now = 1000 * kMs;

    CHECK_FALSE(detector.update(kMismatch, now));
    CHECK_FALSE(detector.update(kMismatch, now + 250 * kMs));
    CHECK_FALSE(detector.update(kMismatch, now + 499 * kMs));
    CHECK_FALSE(detector.isShown());

    const auto shown = detector.update(kMismatch, now + 500 * kMs);
    REQUIRE(shown);
    CHECK(*shown == kMismatch);
    CHECK(detector.isShown());
}

TEST_CASE("TimeSigMismatch: a short blip never shows, and the timer starts over after it", "[sync][timesig]")
{
    TimeSigMismatchDetector detector;
    std::int64_t now = 0;

    CHECK_FALSE(detector.update(kMismatch, now));
    CHECK_FALSE(detector.update(kMismatch, now + 400 * kMs));
    // It agrees again for a moment: the run of mismatches is broken.
    CHECK_FALSE(detector.update(kAgree, now + 450 * kMs));
    // 700 ms after the first sample, but only 250 ms into the new run.
    CHECK_FALSE(detector.update(kMismatch, now + 500 * kMs));
    CHECK_FALSE(detector.update(kMismatch, now + 700 * kMs));
    CHECK_FALSE(detector.update(kMismatch, now + 999 * kMs));
    CHECK(detector.update(kMismatch, now + 1000 * kMs));
}

TEST_CASE("TimeSigMismatch: the warning stays for 250 ms after the mismatch ends", "[sync][timesig]")
{
    TimeSigMismatchDetector detector;
    CHECK_FALSE(detector.update(kMismatch, 0));
    REQUIRE(detector.update(kMismatch, 500 * kMs));

    // Agreement for less than 250 ms: still shown, with the pair of the mismatch.
    const auto held = detector.update(kAgree, 600 * kMs);
    REQUIRE(held);
    CHECK(*held == kMismatch);
    CHECK(detector.update(kAgree, 849 * kMs));
    // A mismatch again resets the hide timer.
    CHECK(detector.update(kMismatch, 850 * kMs));
    CHECK(detector.update(kAgree, 900 * kMs));
    CHECK(detector.update(kAgree, 1149 * kMs));
    CHECK_FALSE(detector.update(kAgree, 1150 * kMs));
    CHECK_FALSE(detector.isShown());

    // Hidden: a new mismatch needs the full 500 ms again.
    CHECK_FALSE(detector.update(kMismatch, 1200 * kMs));
    CHECK_FALSE(detector.update(kMismatch, 1699 * kMs));
    CHECK(detector.update(kMismatch, 1700 * kMs));
}

TEST_CASE("TimeSigMismatch: a change of the pair while it is shown updates the text without a new debounce",
          "[sync][timesig]")
{
    TimeSigMismatchDetector detector;
    CHECK_FALSE(detector.update(kMismatch, 0));
    REQUIRE(detector.update(kMismatch, 500 * kMs));

    const auto other = obs(5, 4, 4, 4);
    const auto changed = detector.update(other, 510 * kMs);
    REQUIRE(changed);
    CHECK(*changed == other);

    // The same holds while it still waits to be shown: the first sample of the run counts.
    TimeSigMismatchDetector waiting;
    CHECK_FALSE(waiting.update(kMismatch, 0));
    CHECK_FALSE(waiting.update(other, 300 * kMs));
    const auto shown = waiting.update(other, 500 * kMs);
    REQUIRE(shown);
    CHECK(*shown == other);
}

TEST_CASE("TimeSigMismatch: a pair with the same bar length never warns", "[sync][timesig]")
{
    TimeSigMismatchDetector detector;
    for (std::int64_t t = 0; t <= 2000; t += 100)
        CHECK_FALSE(detector.update(obs(3, 4, 6, 8), t * kMs));
    for (std::int64_t t = 2100; t <= 4000; t += 100)
        CHECK_FALSE(detector.update(obs(2, 2, 4, 4), t * kMs));
}

TEST_CASE("TimeSigMismatch: an observation that cannot be made hides the warning and resets the timers",
          "[sync][timesig]")
{
    TimeSigMismatchDetector detector;
    CHECK_FALSE(detector.update(kMismatch, 0));
    REQUIRE(detector.update(kMismatch, 500 * kMs));

    // Not evaluable (stale transport, before bar 1, a new score...): gone at once.
    CHECK_FALSE(detector.update(std::nullopt, 510 * kMs));
    CHECK_FALSE(detector.isShown());

    // The next mismatch has to last 500 ms again.
    CHECK_FALSE(detector.update(kMismatch, 520 * kMs));
    CHECK_FALSE(detector.update(kMismatch, 1019 * kMs));
    CHECK(detector.update(kMismatch, 1020 * kMs));

    // The same while waiting: a gap in the observations starts the debounce over.
    TimeSigMismatchDetector waiting;
    CHECK_FALSE(waiting.update(kMismatch, 0));
    CHECK_FALSE(waiting.update(kMismatch, 400 * kMs));
    CHECK_FALSE(waiting.update(std::nullopt, 450 * kMs));
    CHECK_FALSE(waiting.update(kMismatch, 500 * kMs));
    CHECK_FALSE(waiting.update(kMismatch, 999 * kMs));
    CHECK(waiting.update(kMismatch, 1000 * kMs));
}

TEST_CASE("TimeSigMismatch: reset hides the warning", "[sync][timesig]")
{
    TimeSigMismatchDetector detector;
    CHECK_FALSE(detector.update(kMismatch, 0));
    REQUIRE(detector.update(kMismatch, 500 * kMs));
    detector.reset();
    CHECK_FALSE(detector.isShown());
    CHECK_FALSE(detector.update(kMismatch, 600 * kMs));
}

TEST_CASE("TimeSigMismatch: an invalid signature in the observation counts as agreement", "[sync][timesig]")
{
    TimeSigMismatchDetector detector;
    for (std::int64_t t = 0; t <= 1000; t += 100)
        CHECK_FALSE(detector.update(obs(0, 4, 4, 4), t * kMs));
}
