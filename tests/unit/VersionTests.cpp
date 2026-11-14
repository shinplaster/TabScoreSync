// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/Version.h"

#include <catch2/catch_test_macros.hpp>

#include <juce_core/juce_core.h>

TEST_CASE("versionString matches the CMake project version", "[core][version]")
{
    const auto version = tss::core::versionString();

    REQUIRE(version.isNotEmpty());
    REQUIRE(version == juce::String(TSS_TEST_EXPECTED_VERSION));

    // Expect "major.minor.patch" with numeric components only.
    const auto parts = juce::StringArray::fromTokens(version, ".", "");
    REQUIRE(parts.size() == 3);
    for (const auto& part : parts)
    {
        REQUIRE(part.containsOnly("0123456789"));
    }
}
