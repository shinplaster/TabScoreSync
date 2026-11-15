// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "TestSupport.h"
#include "core/HostName.h"
#include "core/score/LoadedScore.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core;

TEST_CASE("buildLoadedScore: builds both timelines", "[score][loaded]")
{
    const auto file = tss::test::fixtureFile("repeats");
    auto loaded = buildLoadedScore(file, tss::test::loadFixture("repeats"));
    REQUIRE(loaded != nullptr);

    CHECK(loaded->file == file);
    CHECK_FALSE(loaded->model.masterBars.empty());
    CHECK(loaded->flatTimeline.entries().size() == loaded->model.masterBars.size());
    // The fixture has repeats, so the expanded order is longer than the score.
    CHECK(loaded->expandedTimeline.entries().size() > loaded->flatTimeline.entries().size());
    CHECK(&loaded->timeline(true) == &loaded->expandedTimeline);
    CHECK(&loaded->timeline(false) == &loaded->flatTimeline);
}

TEST_CASE("buildLoadedScore: a failed load yields nullptr", "[score][loaded]")
{
    auto result = loadScore(juce::File("does-not-exist.gp"));
    REQUIRE_FALSE(result.ok());
    CHECK(buildLoadedScore(juce::File("does-not-exist.gp"), std::move(result)) == nullptr);
}

TEST_CASE("describeHost", "[host]")
{
    CHECK(describeHost("Cakewalk Sonar", "C:\\Program Files\\Cakewalk\\Sonar.exe") == "Cakewalk Sonar");
    CHECK(describeHost("Unknown", "C:\\Program Files\\LUNA\\LUNA.exe") == "Unknown (LUNA.exe)");
    CHECK(describeHost("Unknown", "/Applications/Foo.app/Contents/MacOS/Foo") == "Unknown (Foo)");
    CHECK(describeHost("Unknown", "Host.exe") == "Unknown (Host.exe)");
    CHECK(describeHost("", "") == "Unknown");
    CHECK(describeHost("Unknown", "C:\\dir\\") == "Unknown");
}
