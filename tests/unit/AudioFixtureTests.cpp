// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Guitar Pro 8 fixtures with an audio track (made by the author with their own audio). Every fixture of tests/fixtures
// that has a BackingTrack is checked against what Guitar Pro 8 itself guarantees (the gap tempo between two sync points
// equals the ModifiedTempo of the first, which held to 0.0001 BPM on every file examined), and the named fixtures below
// against what was asked for when they were made. A named fixture that is not committed yet is reported and skipped, so
// new fixtures drop in without touching this file (their exact values are added to kExpectations when they arrive).

#include "TestSupport.h"

#include "core/score/LoadedScore.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>
#include <string>

using namespace tss::test;
using Catch::Approx;

namespace
{

/** What a named audio fixture was made to contain (practice design 8.1, PR 5). */
struct AudioFixtureExpectation
{
    const char* name;
    /** Number of sync points (0: at least two). */
    std::size_t syncPoints;
    /** Sign of BackingTrack/FramePadding: -1 (bar 1 inside the audio) or +1 (the audio starts after bar 1). */
    int framePaddingSign;
    /** A sync point sits on a later pass of a repeated bar (BarOccurrence > 0). */
    bool laterPass;
    /** The score starts with a pickup. */
    bool pickup;
    /** Extension of the embedded audio file ("" when Guitar Pro wrote none). */
    const char* extension;
};

constexpr AudioFixtureExpectation kExpectations[] = {
    {"audio_wav_syncpoints", 4, -1, false, false, ".wav"},
    {"audio_mp3_repeats", 3, +1, true, false, ".mp3"},
    {"audio_pickup", 0, -1, false, true, ""},
};

bool zipHasEntry(const juce::File& file, const std::string& entry)
{
    juce::ZipFile zip(file);
    return zip.getEntry(juce::String(entry)) != nullptr;
}

/** The checks that hold for any audio fixture made with Guitar Pro 8. */
void checkGuitarProAudioFixture(const juce::File& file, const LoadedScore& loaded)
{
    const auto& model = loaded.model;
    REQUIRE(model.backingTrack.has_value());
    const auto& bt = *model.backingTrack;
    CHECK(bt.source == BackingTrackSource::Local);
    REQUIRE_FALSE(bt.embeddedFilePath.empty());
    CHECK(zipHasEntry(file, bt.embeddedFilePath));

    // Every sync point lies on the play order, in order, at a valid tempo.
    const auto& sync = loaded.expandedSyncMap;
    REQUIRE_FALSE(sync.empty());
    CHECK(sync.unplacedCount() == 0);
    CHECK(sync.rejectedCount() == 0);
    CHECK(sync.points().size() == model.syncPoints.size());
    CHECK(loaded.tempoFromSyncPoints(true));

    // The tempo between two sync points is the ModifiedTempo of the first; the audio time of each point is reproduced.
    const auto points = sync.points();
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        CAPTURE(i);
        CHECK(sync.audioSecondsAtPpq(points[i].ppq).value() == Approx(points[i].audioSeconds).margin(1.0e-6));
        if (i + 1 == points.size())
            continue;
        const double gapBpm =
            (points[i + 1].ppq - points[i].ppq) * 60.0 / (points[i + 1].audioSeconds - points[i].audioSeconds);
        const auto& sp = model.syncPoints.at(points[i].syncPointIndex);
        REQUIRE(sp.modifiedTempo.has_value());
        CHECK(gapBpm == Approx(*sp.modifiedTempo).margin(0.01));
    }
}

} // namespace

TEST_CASE("audio fixtures: every fixture with an audio track follows Guitar Pro's sync points", "[audiosync][fixture]")
{
    const auto dir = fixtureFile("x").getParentDirectory();
    int audioFixtures = 0;
    for (const auto& entry : juce::RangedDirectoryIterator(dir, false, "*.gp"))
    {
        const auto file = entry.getFile();
        auto result = loadScore(file);
        if (!result.ok() || !result.score->backingTrack)
            continue;
        ++audioFixtures;
        CAPTURE(file.getFileName().toStdString());
        const auto loaded = buildLoadedScore(file, std::move(result));
        REQUIRE(loaded != nullptr);
        checkGuitarProAudioFixture(file, *loaded);
    }
    if (audioFixtures == 0)
        WARN("No fixture with an audio track is committed yet (the author's fixtures for PR 5 are pending).");
}

TEST_CASE("audio fixtures: the named fixtures hold what they were made for", "[audiosync][fixture]")
{
    for (const auto& expected : kExpectations)
    {
        CAPTURE(expected.name);
        const auto file = fixtureFile(expected.name);
        if (!file.existsAsFile())
        {
            WARN(std::string("Fixture ") + expected.name + ".gp is not committed yet; skipped.");
            continue;
        }
        auto result = loadFixture(expected.name);
        REQUIRE(result.ok());
        const auto loaded = buildLoadedScore(file, std::move(result));
        REQUIRE(loaded != nullptr);
        const auto& model = loaded->model;
        REQUIRE(model.backingTrack.has_value());

        if (expected.syncPoints > 0)
            CHECK(model.syncPoints.size() == expected.syncPoints);
        else
            CHECK(model.syncPoints.size() >= 2);
        CHECK((model.backingTrack->framePadding > 0.0 ? 1 : -1) == expected.framePaddingSign);
        bool laterPass = false;
        for (const auto& sp : model.syncPoints)
            laterPass = laterPass || sp.barOccurrence > 0;
        CHECK(laterPass == expected.laterPass);
        CHECK(model.masterBars.front().isPickup() == expected.pickup);
        if (*expected.extension != '\0')
            CHECK(juce::String(model.backingTrack->embeddedFilePath).endsWithIgnoreCase(expected.extension));
    }
}
