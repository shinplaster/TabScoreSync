// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/ViewZoom.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

using namespace tss::core;
using Catch::Approx;

namespace
{

/** steppedZoom() as a plain number (NaN for "no step"), so that it can be compared with Approx. */
double stepped(double zoom, int direction)
{
    const auto next = steppedZoom(zoom, direction);
    return next ? *next : std::numeric_limits<double>::quiet_NaN();
}

} // namespace

TEST_CASE("The zoom steps are ascending and span 50 to 300 percent", "[zoom]")
{
    CHECK(kZoomPercentSteps.front() == 50);
    CHECK(kZoomPercentSteps.back() == 300);
    CHECK(kZoomPercentSteps.size() == 8);
    for (std::size_t i = 1; i < kZoomPercentSteps.size(); ++i)
        CHECK(kZoomPercentSteps[i] > kZoomPercentSteps[i - 1]);
    CHECK(zoomOfStep(0) == kMinViewZoom);
    CHECK(zoomOfStep(kZoomPercentSteps.size() - 1) == kMaxViewZoom);
    CHECK(zoomOfStep(2) == 1.0);
    CHECK(zoomOfStep(1000) == kMaxViewZoom); // clamped into the table
}

TEST_CASE("clampViewZoom and zoomPercent", "[zoom]")
{
    CHECK(clampViewZoom(1.0) == 1.0);
    CHECK(clampViewZoom(0.1) == kMinViewZoom);
    CHECK(clampViewZoom(8.0) == kMaxViewZoom);
    CHECK(clampViewZoom(std::numeric_limits<double>::quiet_NaN()) == kDefaultViewZoom);
    CHECK(clampViewZoom(std::numeric_limits<double>::infinity()) == kMaxViewZoom);
    CHECK(clampViewZoom(-std::numeric_limits<double>::infinity()) == kMinViewZoom);

    CHECK(zoomPercent(1.0) == 100);
    CHECK(zoomPercent(1.25) == 125);
    CHECK(zoomPercent(1.1) == 110);
    CHECK(zoomPercent(0.0) == 50);
    CHECK(zoomPercent(99.0) == 300);
}

TEST_CASE("steppedZoom walks the steps", "[zoom]")
{
    SECTION("in")
    {
        double zoom = kMinViewZoom;
        int percent[16];
        int count = 0;
        while (const auto next = steppedZoom(zoom, 1))
        {
            zoom = *next;
            REQUIRE(count < 16);
            percent[count++] = zoomPercent(zoom);
        }
        REQUIRE(count == 7);
        const int expected[] = {75, 100, 125, 150, 200, 250, 300};
        for (int i = 0; i < 7; ++i)
            CHECK(percent[i] == expected[i]);
        CHECK(zoom == kMaxViewZoom);
    }
    SECTION("out")
    {
        double zoom = kMaxViewZoom;
        int steps = 0;
        while (const auto next = steppedZoom(zoom, -1))
        {
            zoom = *next;
            ++steps;
            REQUIRE(steps < 16);
        }
        CHECK(steps == 7);
        CHECK(zoom == kMinViewZoom);
    }
    SECTION("the ends")
    {
        CHECK_FALSE(steppedZoom(kMaxViewZoom, 1).has_value());
        CHECK_FALSE(steppedZoom(kMinViewZoom, -1).has_value());
        CHECK(stepped(kMaxViewZoom, -1) == Approx(2.5));
        CHECK(stepped(kMinViewZoom, 1) == Approx(0.75));
    }
    SECTION("from a zoom between two steps it goes to the nearest step in that direction")
    {
        CHECK(stepped(1.1, 1) == Approx(1.25));
        CHECK(stepped(1.1, -1) == Approx(1.0));
        CHECK(stepped(1.248, 1) == Approx(1.5)); // within 0.5% of 1.25 counts as on it
        CHECK(stepped(1.2, -1) == Approx(1.0));
        CHECK(stepped(2.9, 1) == Approx(3.0));
        CHECK(stepped(2.9, -1) == Approx(2.5));
    }
    SECTION("outside the range and non-finite")
    {
        CHECK(stepped(0.1, 1) == Approx(0.75)); // clamped to 0.5 first
        CHECK_FALSE(steppedZoom(0.1, -1).has_value());
        CHECK_FALSE(steppedZoom(10.0, 1).has_value());
        CHECK(stepped(10.0, -1) == Approx(2.5));
        CHECK(stepped(std::nan(""), 1) == Approx(1.25)); // NaN counts as 100%
        CHECK(stepped(std::nan(""), -1) == Approx(0.75));
    }
    SECTION("zero stays")
    {
        CHECK(stepped(1.1, 0) == Approx(1.1));
    }
}

TEST_CASE("exactZoomStep finds the step a zoom sits on", "[zoom]")
{
    CHECK(exactZoomStep(1.0).value_or(99) == 2u);
    CHECK(exactZoomStep(0.5).value_or(99) == 0u);
    CHECK(exactZoomStep(3.0).value_or(99) == 7u);
    CHECK(exactZoomStep(1.001).value_or(99) == 2u); // within 0.5%
    CHECK_FALSE(exactZoomStep(1.1).has_value());
    CHECK_FALSE(exactZoomStep(1.12).has_value());
}

TEST_CASE("WheelZoomAccumulator makes one step per notch", "[zoom]")
{
    SECTION("a notch of 0.234375 (JUCE on Windows) is one step, every time")
    {
        WheelZoomAccumulator wheel;
        double now = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            now += 0.05;
            CAPTURE(i);
            CHECK(wheel.add(0.234375, now) == 1); // never two in a row of notches: the remainder is dropped
        }
        for (int i = 0; i < 12; ++i)
        {
            now += 0.05;
            CHECK(wheel.add(-0.234375, now) == -1);
        }
    }
    SECTION("small movements add up to the threshold, then start again")
    {
        WheelZoomAccumulator wheel;
        int total = 0;
        double now = 0.0;
        for (int i = 0; i < 100; ++i)
            total += wheel.add(0.0625, now += 0.01); // 4 movements = 0.25 make one step
        CHECK(total == 25);
    }
    SECTION("nothing below the threshold, and turning back starts again")
    {
        WheelZoomAccumulator wheel;
        CHECK(wheel.add(0.15, 0.0) == 0);
        CHECK(wheel.add(-0.15, 0.01) == 0); // not 0.0: the 0.15 forward is forgotten
        CHECK(wheel.add(-0.1, 0.02) == -1); // -0.25 in all
        CHECK(wheel.add(0.0, 0.03) == 0);
    }
    SECTION("a pause forgets what has not made a step")
    {
        WheelZoomAccumulator wheel;
        CHECK(wheel.add(0.15, 0.0) == 0);
        CHECK(wheel.add(0.15, 0.1) == 1); // 0.3 without a pause
        CHECK(wheel.add(0.15, 1.0) == 0);
        CHECK(wheel.add(0.15, 1.0 + WheelZoomAccumulator::kIdleSeconds + 0.1) == 0); // 0.3 would have been a step
        CHECK(wheel.add(0.15, 1.0 + WheelZoomAccumulator::kIdleSeconds + 0.2) == 1);
    }
    SECTION("a clock that goes backwards or is broken starts again")
    {
        WheelZoomAccumulator wheel;
        CHECK(wheel.add(0.15, 10.0) == 0);
        CHECK(wheel.add(0.15, 5.0) == 0);
        CHECK(wheel.add(0.15, std::nan("")) == 0);
        CHECK(wheel.add(0.15, 5.0) == 0);
    }
    SECTION("an event makes at most three steps, and never in a broken state")
    {
        WheelZoomAccumulator wheel;
        CHECK(wheel.add(100.0, 0.0) == WheelZoomAccumulator::kMaxStepsPerEvent);
        CHECK(wheel.add(-1.0e300, 0.01) == -WheelZoomAccumulator::kMaxStepsPerEvent);
        CHECK(wheel.add(std::nan(""), 0.02) == 0);
        CHECK(wheel.add(std::numeric_limits<double>::infinity(), 0.03) == 0);
        CHECK(wheel.add(0.234, 0.04) == 1);
        wheel.reset();
        CHECK(wheel.add(0.1, 0.05) == 0);
    }
}
