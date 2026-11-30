// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/Version.h"
#include "core/layout/LabelCharset.h"
#include "core/license/LicenseToken.h"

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

    // A license covers one major version: the app must ask for the major version it is.
    CHECK(parts[0].getIntValue() == static_cast<int>(tss::core::license::kAppLicenseMajor));
}

TEST_CASE("formatBuildLine", "[core][version]")
{
    using tss::core::BuildStamp;
    using tss::core::formatBuildLine;
    const auto dot = juce::String::fromUTF8(" \xC2\xB7 ");

    CHECK(formatBuildLine({"a1b2c3d", "2026-12-01", false, true}) == "a1b2c3d" + dot + "2026-12-01" + dot + "CI");
    CHECK(formatBuildLine({"a1b2c3d", "2026-12-01", true, false}) ==
          "a1b2c3d" + dot + "2026-12-01" + dot + "local, modified");
    CHECK(formatBuildLine({"a1b2c3d", "2026-12-01", false, false}) == "a1b2c3d" + dot + "2026-12-01" + dot + "local");
    CHECK(formatBuildLine({"unknown", "2026-12-01", false, false}) == "unknown" + dot + "2026-12-01" + dot + "local");
    // Degenerate input still gives a line.
    CHECK(formatBuildLine({"", "", false, true}) == "unknown" + dot + "CI");
    // The separator is a character that the embedded fonts have.
    CHECK(tss::core::isAllowedLabelCodePoint(0xB7));
}

TEST_CASE("buildStamp is generated at build time", "[core][version]")
{
    const auto stamp = tss::core::buildStamp();
    CHECK(stamp.commit.isNotEmpty());
    CHECK((stamp.commit == "unknown" || stamp.commit.containsOnly("0123456789abcdef")));
    // "YYYY-MM-DD"
    REQUIRE(stamp.date.length() == 10);
    CHECK(stamp.date[4] == '-');
    CHECK(stamp.date[7] == '-');
    CHECK(stamp.date.removeCharacters("-").containsOnly("0123456789"));
}

TEST_CASE("a CI build knows its commit", "[core][version]")
{
    // On GitHub Actions the checkout is a git work tree, so the stamp must carry a real hash, not "unknown".
    if (juce::SystemStats::getEnvironmentVariable("GITHUB_ACTIONS", {}) != "true")
        SKIP("not running on GitHub Actions");
    const auto commit = tss::core::buildStamp().commit;
    CHECK(commit.length() >= 7);
    CHECK(commit.containsOnly("0123456789abcdef"));
}
