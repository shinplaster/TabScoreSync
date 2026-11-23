// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/OutputLatency.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

using namespace tss::core;
using Catch::Approx;

namespace
{
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
} // namespace

TEST_CASE("sanitizedOutputLatency forces the latency into range", "[latency]")
{
    CHECK(sanitizedOutputLatency(0.02) == 0.02);
    CHECK(sanitizedOutputLatency(0.0) == 0.0);
    CHECK(sanitizedOutputLatency(-0.5) == 0.0);
    CHECK(sanitizedOutputLatency(kNan) == 0.0);
    CHECK(sanitizedOutputLatency(kInf) == 0.0);
    CHECK(sanitizedOutputLatency(5.0) == kMaxOutputLatencySeconds);
}

TEST_CASE("compensatedSeconds delays the cursor by the latency times the rate while playing", "[latency]")
{
    CHECK(compensatedSeconds(10.0, 0.2, 1.0, true, false, 0.0) == Approx(9.8));
    // At half speed 0.2 s of audio are 0.1 s of score; at double speed 0.4.
    CHECK(compensatedSeconds(10.0, 0.2, 0.5, true, false, 0.0) == Approx(9.9));
    CHECK(compensatedSeconds(10.0, 0.2, 2.0, true, false, 0.0) == Approx(9.6));
    CHECK(compensatedSeconds(10.0, 0.0, 1.0, true, false, 0.0) == 10.0);
}

TEST_CASE("compensatedSeconds leaves a stopped transport and a pending seek alone", "[latency]")
{
    CHECK(compensatedSeconds(10.0, 0.2, 1.0, false, false, 0.0) == 10.0);
    CHECK(compensatedSeconds(10.0, 0.2, 1.0, true, true, 0.0) == 10.0);
    CHECK(compensatedSeconds(10.0, 0.2, 1.0, false, true, 0.0) == 10.0);
}

TEST_CASE("compensatedSeconds never goes before where the playing started, before 0, or after the live position",
          "[latency]")
{
    // A seek to 10 s, 50 ms later: the sound has not arrived yet, so the cursor stays at the target.
    CHECK(compensatedSeconds(10.05, 0.2, 1.0, true, false, 10.0) == 10.0);
    // The latency has passed: the cursor moves.
    CHECK(compensatedSeconds(10.5, 0.2, 1.0, true, false, 10.0) == Approx(10.3));
    // Before 0.
    CHECK(compensatedSeconds(0.1, 0.5, 1.0, true, false, 0.0) == 0.0);
    CHECK(compensatedSeconds(0.1, 0.5, 1.0, true, false, -3.0) == 0.0);
    // A floor in the future (a stale value) cannot push the cursor ahead of the transport.
    CHECK(compensatedSeconds(5.0, 0.2, 1.0, true, false, 8.0) == 5.0);
}

TEST_CASE("compensatedSeconds tolerates bad numbers", "[latency]")
{
    CHECK(compensatedSeconds(10.0, kNan, 1.0, true, false, 0.0) == 10.0);
    CHECK(compensatedSeconds(10.0, -1.0, 1.0, true, false, 0.0) == 10.0);
    CHECK(compensatedSeconds(10.0, 0.2, kNan, true, false, 0.0) == Approx(9.8)); // rate counts as 1
    CHECK(compensatedSeconds(10.0, 0.2, 0.0, true, false, 0.0) == Approx(9.8));
    CHECK(compensatedSeconds(10.0, 0.2, 1.0, true, false, kNan) == 10.0);        // no usable floor: no compensation
    CHECK(compensatedSeconds(10.0, 50.0, 1.0, true, false, 0.0) == Approx(9.0)); // the latency is capped at 1 s
    CHECK(std::isnan(compensatedSeconds(kNan, 0.2, 1.0, true, false, 0.0)));
}
