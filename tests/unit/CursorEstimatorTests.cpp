// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/CursorEstimator.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

using namespace tss::core;
using Catch::Approx;

namespace
{

constexpr std::int64_t kMs = 1'000'000; // nanoseconds per millisecond

// At 120 bpm one quarter note lasts 500 ms, i.e. 1 ms = 0.002 ppq.
constexpr double kPpqPerMsAt120 = 0.002;

TransportState playing(double ppq, std::int64_t wallMs, double bpm = 120.0, std::uint64_t block = 1)
{
    TransportState s;
    s.ppq = ppq;
    s.bpm = bpm;
    s.isPlaying = true;
    s.hasPosition = true;
    s.wallTimeNs = wallMs * kMs;
    s.blockCounter = block;
    return s;
}

TransportState stopped(double ppq, std::int64_t wallMs, std::uint64_t block = 1)
{
    TransportState s = playing(ppq, wallMs, 120.0, block);
    s.isPlaying = false;
    return s;
}

} // namespace

TEST_CASE("CursorEstimator extrapolates between blocks while playing", "[sync][cursor]")
{
    CursorEstimator estimator;
    const auto s = playing(4.0, 1000);
    CHECK(estimator.update(s, 1000 * kMs) == Approx(4.0));
    CHECK(estimator.update(s, 1010 * kMs) == Approx(4.0 + 10 * kPpqPerMsAt120));
    CHECK(estimator.update(s, 1100 * kMs) == Approx(4.0 + 100 * kPpqPerMsAt120));
    CHECK(estimator.hasOutput());
    CHECK(estimator.lastOutput() == Approx(4.0 + 100 * kPpqPerMsAt120));
}

TEST_CASE("CursorEstimator tracks steady playback smoothly and monotonically", "[sync][cursor]")
{
    // Blocks every 11 ms, GUI frames every 16 ms, block timestamps carry +-3 ms of jitter.
    CursorEstimator estimator;
    const std::int64_t jitter[] = {0, 3, -3, 1, -2, 2, 0, -1};
    double previous = -1.0;
    std::size_t block = 0;
    TransportState latest = playing(0.0, 0, 120.0, 0);
    double maxError = 0.0;

    for (std::int64_t frameMs = 0; frameMs <= 3000; frameMs += 16)
    {
        // Deliver every block that happened up to this frame.
        while (static_cast<std::int64_t>(block) * 11 <= frameMs)
        {
            const std::int64_t blockMs = static_cast<std::int64_t>(block) * 11;
            latest =
                playing(static_cast<double>(blockMs) * kPpqPerMsAt120, blockMs + jitter[block % 8], 120.0, block + 1);
            ++block;
        }
        const double output = estimator.update(latest, frameMs * kMs);
        CHECK(output >= previous);
        previous = output;
        maxError = std::max(maxError, std::abs(output - static_cast<double>(frameMs) * kPpqPerMsAt120));
    }
    // The output stays within a few milliseconds of the true position (10 ms = 0.02 ppq).
    CHECK(maxError < 0.02);
}

TEST_CASE("CursorEstimator follows tempo changes", "[sync][cursor]")
{
    CursorEstimator estimator;
    CHECK(estimator.update(playing(0.0, 0, 120.0, 1), 0) == Approx(0.0));
    CHECK(estimator.update(playing(0.0, 0, 120.0, 1), 100 * kMs) == Approx(0.2));
    // At t = 500 ms the host is at 1.0 ppq and speeds up to 240 bpm (0.004 ppq per ms).
    const auto fast = playing(1.0, 500, 240.0, 2);
    CHECK(estimator.update(fast, 500 * kMs) == Approx(1.0));
    CHECK(estimator.update(fast, 550 * kMs) == Approx(1.0 + 50 * 0.004));
}

TEST_CASE("CursorEstimator jumps on a loop and on seeks", "[sync][cursor]")
{
    CursorEstimator estimator;
    CHECK(estimator.update(playing(7.9, 1000, 120.0, 1), 1000 * kMs) == Approx(7.9));
    CHECK(estimator.update(playing(7.9, 1000, 120.0, 1), 1010 * kMs) == Approx(7.92));

    SECTION("loop back")
    {
        const auto looped = playing(0.0, 1020, 120.0, 2);
        CHECK(estimator.update(looped, 1020 * kMs) == Approx(0.0));
        CHECK(estimator.update(looped, 1030 * kMs) == Approx(0.02));
    }
    SECTION("seek forward")
    {
        const auto seek = playing(64.0, 1020, 120.0, 2);
        CHECK(estimator.update(seek, 1020 * kMs) == Approx(64.0));
    }
    SECTION("a seek back by only a few milliseconds with a new block counter reset")
    {
        // The block counter went back, so this is a restart, not jitter: follow it exactly.
        const auto restarted = playing(7.91, 1020, 120.0, 0);
        CHECK(estimator.update(restarted, 1020 * kMs) == Approx(7.91));
    }
}

TEST_CASE("CursorEstimator absorbs small backward jitter but not larger steps", "[sync][cursor]")
{
    CursorEstimator estimator;
    const auto first = playing(4.0, 1000, 120.0, 1);
    CHECK(estimator.update(first, 1016 * kMs) == Approx(4.032));

    // The next block reports a position 6 ms (0.012 ppq) behind the previous output.
    const auto next = playing(4.02, 1016, 120.0, 2);
    CHECK(estimator.update(next, 1016 * kMs) == Approx(4.032)); // held
    // Later the estimate has caught up again and moves on.
    CHECK(estimator.update(next, 1030 * kMs) == Approx(4.02 + 14 * kPpqPerMsAt120));

    // 100 ms behind (0.2 ppq) is a real jump back.
    const auto back = playing(3.8, 1030, 120.0, 3);
    CHECK(estimator.update(back, 1030 * kMs) == Approx(3.8));
}

TEST_CASE("CursorEstimator shows the exact locator while stopped", "[sync][cursor]")
{
    CursorEstimator estimator;
    CHECK(estimator.update(playing(2.0, 100, 120.0, 1), 150 * kMs) == Approx(2.1));

    // Stopping shows exactly the reported position, even with a late wall clock.
    CHECK(estimator.update(stopped(2.5, 160, 2), 5000 * kMs) == 2.5);
    CHECK(estimator.update(stopped(2.5, 160, 2), 9000 * kMs) == 2.5);
    // Moving the locator is followed in both directions.
    CHECK(estimator.update(stopped(40.0, 170, 3), 9100 * kMs) == 40.0);
    CHECK(estimator.update(stopped(1.0, 180, 4), 9200 * kMs) == 1.0);
    // A tiny backward locator move is not held either.
    CHECK(estimator.update(stopped(0.999, 190, 5), 9300 * kMs) == 0.999);

    // Starting playback again continues from the locator.
    CHECK(estimator.update(playing(0.999, 200, 120.0, 6), 200 * kMs) == Approx(0.999));
}

TEST_CASE("CursorEstimator does not run away when the host stalls", "[sync][cursor]")
{
    CursorEstimator estimator;
    const auto s = playing(10.0, 1000, 120.0, 1);
    const double limit = 10.0 + 200 * kPpqPerMsAt120;
    CHECK(estimator.update(s, 1100 * kMs) == Approx(10.0 + 100 * kPpqPerMsAt120));
    CHECK(estimator.update(s, 1200 * kMs) == Approx(limit));
    CHECK(estimator.update(s, 1500 * kMs) == Approx(limit));
    // After kStaleAfterNs without a block the transport counts as stopped: the cursor stays on the
    // last reported position instead of sitting 200 ms ahead of it.
    CHECK(estimator.update(s, 60'000 * kMs) == Approx(10.0));
}

TEST_CASE("CursorEstimator treats a stale snapshot as stopped", "[sync][cursor]")
{
    CursorEstimator estimator;
    const auto s = playing(10.0, 1000, 120.0, 1);

    // Exactly at the limit the snapshot is still fresh enough to extrapolate (capped at 200 ms).
    const std::int64_t staleAfterMs = CursorEstimator::kStaleAfterNs / kMs;
    CHECK(estimator.update(s, (1000 + staleAfterMs) * kMs, 100.0) == Approx(10.0 + 200 * kPpqPerMsAt120 + 0.2));

    // One millisecond later: no extrapolation and no display offset.
    CHECK(estimator.update(s, (1000 + staleAfterMs + 1) * kMs, 100.0) == Approx(10.0));

    // Blocks arrive again: playback is followed as before (a normal discontinuity, no hold).
    const auto resumed = playing(10.5, 5000, 120.0, 2);
    CHECK(estimator.update(resumed, 5100 * kMs) == Approx(10.5 + 100 * kPpqPerMsAt120));
}

TEST_CASE("CursorEstimator clamps a wall clock that is ahead of now", "[sync][cursor]")
{
    CursorEstimator estimator;
    // The snapshot claims to be from the future: no negative elapsed time.
    CHECK(estimator.update(playing(5.0, 2000, 120.0, 1), 1000 * kMs) == Approx(5.0));
}

TEST_CASE("CursorEstimator applies the display offset only while playing", "[sync][cursor]")
{
    CursorEstimator estimator;
    // +100 ms at 120 bpm = +0.2 ppq.
    CHECK(estimator.update(playing(4.0, 1000), 1000 * kMs, 100.0) == Approx(4.2));
    CHECK(estimator.update(stopped(4.0, 1010, 2), 1010 * kMs, 100.0) == 4.0);

    estimator.reset();
    CHECK(estimator.update(playing(4.0, 1000), 1000 * kMs, -100.0) == Approx(3.8));
    CHECK(estimator.update(playing(4.0, 1000, 120.0, 2), 1000 * kMs, std::numeric_limits<double>::quiet_NaN()) ==
          Approx(4.0));
}

TEST_CASE("CursorEstimator ignores invalid input", "[sync][cursor]")
{
    CursorEstimator estimator;
    CHECK(estimator.update(TransportState{}, 0) == 0.0); // hasPosition is false
    CHECK_FALSE(estimator.hasOutput());

    CHECK(estimator.update(playing(3.0, 100), 100 * kMs) == Approx(3.0));

    TransportState noPosition = playing(9.0, 110);
    noPosition.hasPosition = false;
    CHECK(estimator.update(noPosition, 110 * kMs) == Approx(3.0)); // previous output

    CHECK(estimator.update(playing(std::numeric_limits<double>::quiet_NaN(), 120), 120 * kMs) == Approx(3.0));
    CHECK(estimator.update(playing(std::numeric_limits<double>::infinity(), 120), 120 * kMs) == Approx(3.0));
    CHECK(estimator.lastOutput() == Approx(3.0));
}

TEST_CASE("CursorEstimator handles unusable tempi", "[sync][cursor]")
{
    for (const double bpm :
         {0.0, -120.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), 1.0e300})
    {
        CAPTURE(bpm);
        CursorEstimator estimator;
        // No extrapolation without a valid tempo, and nothing non-finite comes out.
        const double out = estimator.update(playing(4.0, 1000, bpm), 1100 * kMs, 50.0);
        CHECK(out == 4.0);
        CHECK(std::isfinite(estimator.update(playing(4.5, 1100, bpm, 2), 1150 * kMs)));
    }
}

TEST_CASE("CursorEstimator survives extreme clock values", "[sync][cursor]")
{
    CursorEstimator estimator;
    TransportState s = playing(1.0, 0);
    s.wallTimeNs = std::numeric_limits<std::int64_t>::min();
    CHECK(std::isfinite(estimator.update(s, std::numeric_limits<std::int64_t>::max())));
    s.wallTimeNs = std::numeric_limits<std::int64_t>::max();
    CHECK(std::isfinite(estimator.update(s, std::numeric_limits<std::int64_t>::min())));
    // The stall guard still holds: never more than 200 ms (0.4 ppq at 120 bpm) ahead.
    s.wallTimeNs = std::numeric_limits<std::int64_t>::min();
    CHECK(estimator.update(s, std::numeric_limits<std::int64_t>::max()) <= 1.0 + 0.4 + 1e-9);
}

TEST_CASE("CursorEstimator reset forgets the previous output", "[sync][cursor]")
{
    CursorEstimator estimator;
    estimator.update(playing(4.0, 1000), 1016 * kMs);
    estimator.reset();
    CHECK_FALSE(estimator.hasOutput());
    CHECK(estimator.lastOutput() == 0.0);
    // Without the reset a position 6 ms behind would be held; now it is taken as is.
    CHECK(estimator.update(playing(4.02, 1016, 120.0, 2), 1016 * kMs) == Approx(4.02));
}
