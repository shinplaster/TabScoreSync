// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/text/ParseInteger.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <string>

using namespace tss::core;

TEST_CASE("parseDecimalInteger parses plain numbers", "[text][integer]")
{
    CHECK(parseDecimalInteger("0") == 0);
    CHECK(parseDecimalInteger("42") == 42);
    CHECK(parseDecimalInteger("+42") == 42);
    CHECK(parseDecimalInteger("-42") == -42);
    CHECK(parseDecimalInteger("  \t7\r\n") == 7);
    CHECK(parseDecimalInteger("0007") == 7);
    CHECK(parseDecimalInteger("-0") == 0);
}

TEST_CASE("parseDecimalInteger rejects anything that is not a number", "[text][integer]")
{
    CHECK_FALSE(parseDecimalInteger("").has_value());
    CHECK_FALSE(parseDecimalInteger("   ").has_value());
    CHECK_FALSE(parseDecimalInteger("-").has_value());
    CHECK_FALSE(parseDecimalInteger("+").has_value());
    CHECK_FALSE(parseDecimalInteger("12a").has_value());
    CHECK_FALSE(parseDecimalInteger("a12").has_value());
    CHECK_FALSE(parseDecimalInteger("1 2").has_value());
    CHECK_FALSE(parseDecimalInteger("1.5").has_value());
    CHECK_FALSE(parseDecimalInteger("1e3").has_value());
    CHECK_FALSE(parseDecimalInteger("--1").has_value());
    CHECK_FALSE(parseDecimalInteger("0x10").has_value());
}

TEST_CASE("parseDecimalInteger saturates instead of overflowing", "[text][integer]")
{
    constexpr auto kMax = std::numeric_limits<std::int64_t>::max();
    CHECK(parseDecimalInteger("9223372036854775807") == kMax);
    CHECK(parseDecimalInteger("9223372036854775808") == kMax);
    CHECK(parseDecimalInteger("99999999999999999999999999") == kMax);
    CHECK(parseDecimalInteger("-9223372036854775807") == -kMax);
    // INT64_MIN as text: this overflowed inside juce::String::getLargeIntValue (undefined behaviour).
    CHECK(parseDecimalInteger("-9223372036854775808") == -kMax);
    CHECK(parseDecimalInteger("-99999999999999999999999999") == -kMax);
    CHECK(parseDecimalInteger(std::string(5000, '9')) == kMax);
}

TEST_CASE("parseDecimalInteger limits the length of the text", "[text][integer]")
{
    CHECK(parseDecimalInteger("123456", 6) == 123456);
    CHECK_FALSE(parseDecimalInteger("1234567", 6).has_value());
    CHECK(parseDecimalInteger("  123456  ", 6) == 123456); // surrounding space is not counted
    CHECK_FALSE(parseDecimalInteger(std::string(100000, '1'), 32).has_value());
}
