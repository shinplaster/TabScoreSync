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

TEST_CASE("buildLoadedScore: builds a tempo map for each timeline", "[score][loaded][tempomap]")
{
    const auto file = tss::test::fixtureFile("tempo");
    auto loaded = buildLoadedScore(file, tss::test::loadFixture("tempo"));
    REQUIRE(loaded != nullptr);

    CHECK(&loaded->tempoMap(true) == &loaded->expandedTempoMap);
    CHECK(&loaded->tempoMap(false) == &loaded->flatTempoMap);
    CHECK(loaded->flatTempoMap.size() == loaded->model.tempos.size());
    CHECK(loaded->expandedTempoMap.size() == loaded->model.tempos.size()); // no repeats in this fixture
    CHECK(loaded->flatTempoMap.bpmAt(0.0) == 100.0);

    // The plugin build does not ask for the maps: they stay constant 120.
    auto without = buildLoadedScore(file, tss::test::loadFixture("tempo"), nullptr, false);
    REQUIRE(without != nullptr);
    CHECK(without->flatTempoMap.empty());
    CHECK(without->expandedTempoMap.bpmAt(100.0) == 120.0);
    CHECK(without->flatTimeline.entries().size() == loaded->flatTimeline.entries().size());

    // A score without tempo automation: constant 120.
    auto plain = buildLoadedScore(tss::test::fixtureFile("simple_44"), tss::test::loadFixture("simple_44"));
    REQUIRE(plain != nullptr);
    CHECK(plain->flatTempoMap.bpmAt(0.0) == 120.0);
}

TEST_CASE("buildLoadedScore: the metronome clicks are built only with the tempo maps", "[score][loaded][metronome]")
{
    const auto file = tss::test::fixtureFile("repeats");

    auto withMaps = buildLoadedScore(file, tss::test::loadFixture("repeats"));
    REQUIRE(withMaps != nullptr);
    CHECK_FALSE(withMaps->flatClicks.clicks.empty());
    CHECK(withMaps->expandedClicks.clicks.size() > withMaps->flatClicks.clicks.size()); // the repeats play more bars
    CHECK(&withMaps->clickSchedule(true) == &withMaps->expandedClicks);
    CHECK(&withMaps->clickSchedule(false) == &withMaps->flatClicks);
    // The first click is the accent at the start; the seconds follow the tempo map of the same timeline.
    CHECK(withMaps->flatClicks.clicks.front().accent);
    CHECK(withMaps->flatClicks.clicks.front().seconds == 0.0);
    for (const auto& click : withMaps->expandedClicks.clicks)
    {
        CHECK(click.seconds == withMaps->expandedTempoMap.ppqToSeconds(click.ppq));
        if (click.seconds > 5.0)
            break;
    }

    // The plugin build does not pay for them.
    auto plugin = buildLoadedScore(file, tss::test::loadFixture("repeats"), nullptr, false);
    REQUIRE(plugin != nullptr);
    CHECK(plugin->flatClicks.clicks.empty());
    CHECK(plugin->expandedClicks.clicks.empty());
}
