// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/SyncAnchor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

using namespace tss::core;
using Catch::Approx;

namespace
{

TransportState state(double ppq, int num = 4, int den = 4)
{
    TransportState s;
    s.ppq = ppq;
    s.timeSigNum = num;
    s.timeSigDen = den;
    s.hasPosition = true;
    return s;
}

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

} // namespace

TEST_CASE("barLengthPpq", "[sync][anchor]")
{
    CHECK(barLengthPpq(4, 4) == 4.0);
    CHECK(barLengthPpq(3, 4) == 3.0);
    CHECK(barLengthPpq(6, 8) == 3.0);
    CHECK(barLengthPpq(7, 8) == 3.5);
    CHECK(barLengthPpq(2, 2) == 4.0);
    CHECK_FALSE(barLengthPpq(0, 4).has_value());
    CHECK_FALSE(barLengthPpq(4, 0).has_value());
    CHECK_FALSE(barLengthPpq(-4, 4).has_value());
    CHECK_FALSE(barLengthPpq(4, -4).has_value());
}

TEST_CASE("anchorFromCurrentBar uses the host bar start when available", "[sync][anchor]")
{
    auto s = state(13.5);
    s.hasLastBarStart = true;
    s.ppqLastBarStart = 12.0;
    CHECK(anchorFromCurrentBar(s) == 12.0);

    // Exactly on the bar line.
    s.ppq = 12.0;
    CHECK(anchorFromCurrentBar(s) == 12.0);

    // A bar start in the future, or a non-finite one, is not plausible: fall back to the time signature.
    s.ppq = 13.5;
    s.ppqLastBarStart = 20.0;
    CHECK(anchorFromCurrentBar(s) == 12.0);
    s.ppqLastBarStart = kNan;
    CHECK(anchorFromCurrentBar(s) == 12.0);
}

TEST_CASE("anchorFromCurrentBar floors to the bar of the time signature", "[sync][anchor]")
{
    CHECK(anchorFromCurrentBar(state(0.0)) == 0.0);
    CHECK(anchorFromCurrentBar(state(3.99)) == 0.0);
    CHECK(anchorFromCurrentBar(state(4.0)) == 4.0);
    CHECK(anchorFromCurrentBar(state(13.5)) == 12.0);
    CHECK(anchorFromCurrentBar(state(13.5, 3, 4)) == 12.0);
    CHECK(anchorFromCurrentBar(state(13.5, 7, 8)) == 10.5);
    CHECK(anchorFromCurrentBar(state(13.5, 6, 8)) == 12.0);
    // Pre-roll: negative positions floor towards minus infinity.
    CHECK(anchorFromCurrentBar(state(-0.5)) == -4.0);
    CHECK(anchorFromCurrentBar(state(-4.0)) == -4.0);
}

TEST_CASE("anchorFromCurrentBar falls back to 4/4 for an invalid time signature", "[sync][anchor]")
{
    CHECK(anchorFromCurrentBar(state(13.5, 0, 4)) == 12.0);
    CHECK(anchorFromCurrentBar(state(13.5, 4, 0)) == 12.0);
    CHECK(anchorFromCurrentBar(state(13.5, -3, -4)) == 12.0);
}

TEST_CASE("anchorFromCurrentBar rejects unusable states", "[sync][anchor]")
{
    auto noPosition = state(4.0);
    noPosition.hasPosition = false;
    CHECK_FALSE(anchorFromCurrentBar(noPosition).has_value());
    CHECK_FALSE(anchorFromCurrentBar(state(kNan)).has_value());
    CHECK_FALSE(anchorFromCurrentBar(state(kInf)).has_value());
    CHECK_FALSE(anchorFromCurrentBar(state(-kInf)).has_value());
    CHECK_FALSE(anchorFromCurrentBar(state(2.0e7)).has_value());
}

TEST_CASE("anchorFromDawBarNumber", "[sync][anchor]")
{
    CHECK(anchorFromDawBarNumber(1, 4, 4) == 0.0);
    CHECK(anchorFromDawBarNumber(2, 4, 4) == 4.0);
    CHECK(anchorFromDawBarNumber(5, 4, 4) == 16.0);
    CHECK(anchorFromDawBarNumber(5, 3, 4) == 12.0);
    CHECK(anchorFromDawBarNumber(3, 6, 8) == 6.0);
    CHECK(anchorFromDawBarNumber(0, 4, 4) == -4.0); // pre-roll bar
    CHECK(anchorFromDawBarNumber(-1, 4, 4) == -8.0);

    CHECK_FALSE(anchorFromDawBarNumber(2, 0, 4).has_value());
    CHECK_FALSE(anchorFromDawBarNumber(2, 4, 0).has_value());
    CHECK_FALSE(anchorFromDawBarNumber(2, -4, 4).has_value());
    CHECK_FALSE(anchorFromDawBarNumber(std::numeric_limits<int>::max(), 4, 4).has_value());
    CHECK_FALSE(anchorFromDawBarNumber(std::numeric_limits<int>::min(), 4, 4).has_value());
}

TEST_CASE("anchorFromCurrentBar only trusts a plausible host bar start", "[sync][anchor]")
{
    auto s = state(13.5);
    s.hasLastBarStart = true;

    // More than one bar behind ppq: the host value is stale or belongs to another meter.
    s.ppqLastBarStart = 8.0;
    CHECK(anchorFromCurrentBar(s) == 12.0);
    s.ppqLastBarStart = -5.0;
    CHECK(anchorFromCurrentBar(s) == 12.0);
    s.ppqLastBarStart = -1.0e9;
    CHECK(anchorFromCurrentBar(s) == 12.0);

    // Plausible: 0 <= ppq - lastBarStart < one bar.
    s.ppqLastBarStart = 10.0; // 3.5 behind
    CHECK(anchorFromCurrentBar(s) == 10.0);
    s.ppqLastBarStart = 13.5; // exactly at ppq
    CHECK(anchorFromCurrentBar(s) == 13.5);

    // The bar length follows the time signature: 3/4 is 3 quarter notes long.
    auto waltz = state(13.5, 3, 4);
    waltz.hasLastBarStart = true;
    waltz.ppqLastBarStart = 10.0; // 3.5 behind: more than a 3/4 bar
    CHECK(anchorFromCurrentBar(waltz) == 12.0);
    waltz.ppqLastBarStart = 12.0;
    CHECK(anchorFromCurrentBar(waltz) == 12.0);

    // Rounding noise on both ends is tolerated.
    s.ppqLastBarStart = 13.5 + 1.0e-9;
    CHECK(anchorFromCurrentBar(s) == 13.5 + 1.0e-9);
    s.ppqLastBarStart = 13.5 - 4.0 + 1.0e-5; // just under one bar behind
    CHECK(anchorFromCurrentBar(s) == 13.5 - 4.0 + 1.0e-5);
    // A start one bar (less the tolerance) behind is the same as the next bar line: the floor
    // fallback decides, exactly like PlaybackTimeline::locate.
    s.ppqLastBarStart = 13.5 - 4.0 + 1.0e-9;
    CHECK(anchorFromCurrentBar(s) == 12.0);

    // A host that says "no bar start" is ignored even if the (default) value looks plausible.
    s.hasLastBarStart = false;
    s.ppqLastBarStart = 13.0;
    CHECK(anchorFromCurrentBar(s) == 12.0);
}

TEST_CASE("anchorFromCurrentBar snaps a rounding error below a bar line", "[sync][anchor]")
{
    // seconds * bpm / 60 style positions land a hair short of the bar line.
    CHECK(anchorFromCurrentBar(state(15.999999999999998)) == 16.0);
    CHECK(anchorFromCurrentBar(state(16.0)) == 16.0);
    CHECK(anchorFromCurrentBar(state(16.0 - 5.0e-7)) == 16.0); // within the 1e-6 tolerance
    CHECK(anchorFromCurrentBar(state(16.0 - 2.0e-6)) == 12.0); // clearly still bar 4
    CHECK(anchorFromCurrentBar(state(2.9999999999999996, 3, 4)) == 3.0);
    CHECK(anchorFromCurrentBar(state(-4.0e-16)) == 0.0);
    CHECK(anchorFromCurrentBar(state(-4.000000000000001)) == -4.0);
}

TEST_CASE("anchorFromCurrentBar agrees with the timeline near a bar boundary", "[sync][anchor]")
{
    // A position a rounding error short of the next bar start belongs to that bar (the timeline
    // lookup applies kBoundaryEpsilonPpq), so the anchor must not stay on the previous bar even
    // when the host still reports the previous bar start.
    auto s = state(16.0 - 5.0e-7);
    s.hasLastBarStart = true;
    s.ppqLastBarStart = 12.0;
    CHECK(anchorFromCurrentBar(s) == 16.0);

    // Clearly inside the bar the host's start is used as before.
    s.ppq = 16.0 - 1.0e-3;
    CHECK(anchorFromCurrentBar(s) == 12.0);
    s.ppq = 12.0;
    CHECK(anchorFromCurrentBar(s) == 12.0);
    s.ppq = 12.0 - 5.0e-7; // a hair before the reported start: still within the tolerance
    CHECK(anchorFromCurrentBar(s) == 12.0);

    // Exactly one bar after the reported start is the next bar, as for the fallback.
    s.ppq = 16.0;
    CHECK(anchorFromCurrentBar(s) == 16.0);
}

TEST_CASE("anchorFromCurrentBar never returns negative zero", "[sync][anchor]")
{
    auto s = state(0.0);
    s.hasLastBarStart = true;
    s.ppqLastBarStart = -0.0;
    const auto anchor = anchorFromCurrentBar(s);
    REQUIRE(anchor.has_value());
    CHECK(*anchor == 0.0);
    CHECK_FALSE(std::signbit(*anchor));

    const auto fromFallback = anchorFromCurrentBar(state(-0.0));
    REQUIRE(fromFallback.has_value());
    CHECK_FALSE(std::signbit(*fromFallback));
}
