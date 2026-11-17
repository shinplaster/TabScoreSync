// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/StandaloneSettings.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace tss::core;
using Catch::Approx;

TEST_CASE("StandaloneSettings defaults", "[standalone][settings]")
{
    const StandaloneSettings settings;
    CHECK(settings.tempoMode == TempoMode::Score);
    CHECK(settings.manualBpm == 120.0);
    CHECK(settings.rate == 1.0);
    CHECK(sanitizedStandalone(settings) == settings);
}

TEST_CASE("sanitizedStandalone forces values into range", "[standalone][settings]")
{
    constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
    constexpr double kInf = std::numeric_limits<double>::infinity();

    auto s = sanitizedStandalone({TempoMode::Manual, 5.0, 0.01});
    CHECK(s.tempoMode == TempoMode::Manual);
    CHECK(s.manualBpm == kMinManualBpm);
    CHECK(s.rate == kMinPlaybackRate);

    s = sanitizedStandalone({TempoMode::Score, 5000.0, 9.0});
    CHECK(s.manualBpm == kMaxManualBpm);
    CHECK(s.rate == kMaxPlaybackRate);

    s = sanitizedStandalone({TempoMode::Score, kNan, kNan});
    CHECK(s.manualBpm == kDefaultManualBpm);
    CHECK(s.rate == 1.0);

    s = sanitizedStandalone({TempoMode::Score, kInf, -kInf});
    CHECK(s.manualBpm == kDefaultManualBpm);
    CHECK(s.rate == 1.0);
}

TEST_CASE("The rate presets are sorted and inside the range", "[standalone][settings]")
{
    int previous = 0;
    for (const int percent : kRatePercentSteps)
    {
        CHECK(percent > previous);
        previous = percent;
        CHECK(percent / 100.0 >= kMinPlaybackRate);
        CHECK(percent / 100.0 <= kMaxPlaybackRate);
    }
    CHECK(kRatePercentSteps.back() == 200);
}

TEST_CASE("parseTypedNumber accepts plain decimal numbers", "[standalone][settings]")
{
    CHECK(parseTypedNumber("120") == Approx(120.0));
    CHECK(parseTypedNumber("  85  ") == Approx(85.0));
    CHECK(parseTypedNumber("87.5") == Approx(87.5));
    CHECK(parseTypedNumber("75%") == Approx(75.0));
    CHECK(parseTypedNumber(" 75 % ") == Approx(75.0));
    CHECK(parseTypedNumber(".5") == Approx(0.5));
    CHECK(parseTypedNumber("0") == Approx(0.0));
    CHECK(parseTypedNumber("5.") == Approx(5.0));
    CHECK(parseTypedNumber("0012.250") == Approx(12.25));
}

TEST_CASE("parseTypedNumber converts the longest accepted input exactly", "[standalone][settings]")
{
    // 16 characters is the accepted maximum; the conversion must round like a decimal literal.
    CHECK(parseTypedNumber("0.10").value() == Approx(0.1).epsilon(0.0).margin(0.0));
    CHECK(parseTypedNumber("123.456789012345").value() == Approx(123.456789012345).epsilon(0.0).margin(0.0));
    CHECK(parseTypedNumber("9999999999999999").value() == Approx(9999999999999999.0).epsilon(0.0).margin(0.0));
}

TEST_CASE("parseTypedNumber rejects everything else", "[standalone][settings]")
{
    for (const char* text : {"", " ", "%", ".", "-5", "+5", "1e3", "1,5", "1.2.3", "abc", "12a", "%5", "5%%", "0x10",
                             "12345678901234567", "nan", "inf"})
        CHECK_FALSE(parseTypedNumber(text).has_value());
}
