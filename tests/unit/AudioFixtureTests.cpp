// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Guitar Pro 8 fixtures with an audio track, made by the author's helper in Guitar Pro 8 with their own audio (click tracks
// at known tempos), saved as Guitar Pro 8 wrote them. Their sync points sit within 3.4 ms of the clicks (v2 of the
// fixtures, 2026-11-28).
//
// Every fixture of tests/fixtures that has a BackingTrack is checked against what Guitar Pro 8 itself guarantees (the
// gap tempo between two sync points equals the ModifiedTempo of the first, within 0.05 BPM: within 0.002 on every gap
// examined except the first gap of the pickup, 120.14 against 120.10), and the three named fixtures against the
// values Guitar Pro 8 shows for them:
//  - audio_wav_syncpoints: 12 bars of 4/4, WAV 48 kHz, FramePadding -66300, sync points at bars 1, 5, 7 (beat 3) and 9
//    (120.05 / 132.07 / 99.97 / 120.00 BPM).
//  - audio_mp3_repeats: bars 1-2, ||: 3-4 :|| with endings 5 (first) and 6 (second), 7-8; play order
//    1 2 3 4 5 3 4 6 7 8. MP3, FramePadding +22250, sync points at bar 1, bar 3 on its second pass
//    (Automation/Bar 5 = the play order, BarIndex 2, BarOccurrence 1) and bar 7 (119.93 / 128.06 / 120.00 BPM).
//  - audio_pickup: a pickup of two quarters and 6 bars, WAV, FramePadding -44125, sync points at the pickup's
//    first note, its second beat (Position 0.5 of the pickup's own length) and bar 3 (120.10 / 120.02 / 111.94 BPM).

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
        CHECK(gapBpm == Approx(*sp.modifiedTempo).margin(0.05));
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
    CHECK(audioFixtures >= 3); // at least the three named ones below
}

namespace
{

/** The only warning the fixtures carry is an unrelated one from their MusicXML origin (ShowStringNumber). */
void checkNoAudioWarning(const LoadedScore& loaded)
{
    CHECK(loaded.expansionWarnings.empty());
    for (const auto& w : loaded.parserWarnings)
    {
        CAPTURE(w);
        CHECK(w.find("ShowStringNumber") != std::string::npos);
    }
}

std::shared_ptr<const LoadedScore> loadAudioFixture(const std::string& name)
{
    auto loaded = buildLoadedScore(fixtureFile(name), loadFixture(name));
    REQUIRE(loaded != nullptr);
    REQUIRE(loaded->model.backingTrack.has_value());
    return loaded;
}

} // namespace

TEST_CASE("audio_wav_syncpoints.gp: several sync points and a negative FramePadding", "[audiosync][fixture]")
{
    const auto loaded = loadAudioFixture("audio_wav_syncpoints");
    const auto& bt = *loaded->model.backingTrack;
    CHECK(bt.framePadding == -66300.0);
    CHECK(juce::String(bt.embeddedFilePath).endsWith(".wav"));
    CHECK(loaded->model.syncPoints.size() == 4);
    checkNoAudioWarning(*loaded);

    const auto& sync = loaded->expandedSyncMap;
    REQUIRE(sync.points().size() == 4);
    CHECK(sync.points()[1].ppq == 16.0);
    CHECK(sync.points()[2].ppq == 26.0); // beat 3 of bar 7
    CHECK(sync.points()[3].ppq == 32.0);
    // Bar 1 is 66300 frames into the audio.
    CHECK(sync.audioOffsetSeconds() == Approx(66300.0 / 44100.0));
    CHECK(sync.audioSecondsAtPpq(32.0).value() == Approx((711800.0 + 66300.0) / 44100.0));

    // The tempo Guitar Pro shows for each stretch; the score's 120 is not used.
    const auto& tempo = loaded->tempoMap(true);
    CHECK(tempo.bpmAt(8.0) == Approx(120.0493).margin(0.005));
    CHECK(tempo.bpmAt(20.0) == Approx(132.07152).margin(0.005));
    CHECK(tempo.bpmAt(28.0) == Approx(99.971405).margin(0.005));
    CHECK(tempo.bpmAt(40.0) == Approx(120.00498).margin(0.0001));
    // Without repeats the score order has the same tempo.
    CHECK(loaded->tempoFromSyncPoints(false));
    CHECK(loaded->tempoMap(false).ppqToSeconds(40.0) == Approx(tempo.ppqToSeconds(40.0)).margin(0.001));
}

TEST_CASE("audio_mp3_repeats.gp: a sync point on the second pass and a positive FramePadding", "[audiosync][fixture]")
{
    const auto loaded = loadAudioFixture("audio_mp3_repeats");
    const auto& bt = *loaded->model.backingTrack;
    CHECK(bt.framePadding == 22250.0);
    CHECK(juce::String(bt.embeddedFilePath).endsWith(".mp3"));
    REQUIRE(loaded->model.syncPoints.size() == 3);
    // Automation/Bar (5) is the play order; the master bar comes from BarIndex.
    CHECK(loaded->model.syncPoints[1].barIndex == 2);
    CHECK(loaded->model.syncPoints[1].barOccurrence == 1);
    CHECK(loaded->model.syncPoints[2].barIndex == 6);
    checkNoAudioWarning(*loaded);

    // Play order 1 2 3 4 5 3 4 6 7 8: the second pass of bar 3 is entry 5, bar 7 is entry 8.
    const auto& entries = loaded->expandedTimeline.entries();
    REQUIRE(entries.size() == 10);
    const auto& sync = loaded->expandedSyncMap;
    REQUIRE(sync.points().size() == 3);
    CHECK(sync.points()[1].entryIndex == 5);
    CHECK(sync.points()[1].ppq == 20.0);
    CHECK(sync.points()[2].entryIndex == 8);
    CHECK(sync.points()[2].ppq == 32.0);
    // The audio starts 22250 frames after bar 1.
    CHECK(sync.audioOffsetSeconds() == Approx(-22250.0 / 44100.0));
    CHECK(sync.audioSecondsAtPpq(20.0).value() == Approx((441250.0 - 22250.0) / 44100.0));

    const auto& tempo = loaded->tempoMap(true);
    CHECK(tempo.bpmAt(10.0) == Approx(119.92857).margin(0.005));
    CHECK(tempo.bpmAt(25.0) == Approx(128.05814).margin(0.005));
    CHECK(tempo.bpmAt(36.0) == Approx(120.00007).margin(0.0001));

    // The score order cannot place the second pass and holds each first-pass point's own tempo.
    CHECK(loaded->flatSyncMap.points().size() == 2);
    CHECK(loaded->tempoMap(false).bpmAt(10.0) == Approx(119.92857).margin(0.0001));
    CHECK(loaded->tempoMap(false).bpmAt(26.0) == Approx(120.00007).margin(0.0001)); // bar 7 starts at 24 in score order
}

TEST_CASE("audio_pickup.gp: sync points in a pickup", "[audiosync][fixture][anacrusis]")
{
    const auto loaded = loadAudioFixture("audio_pickup");
    const auto& bt = *loaded->model.backingTrack;
    CHECK(bt.framePadding == -44125.0);
    REQUIRE(loaded->model.masterBars.front().isPickup());
    checkNoAudioWarning(*loaded);

    // The pickup of two quarters starts after two quarters of lead-in.
    REQUIRE(loaded->expandedTimeline.leadInPpq() == 2.0);
    const auto& sync = loaded->expandedSyncMap;
    REQUIRE(sync.points().size() == 3);
    CHECK(sync.points()[0].ppq == 2.0);  // the pickup's first note
    CHECK(sync.points()[1].ppq == 3.0);  // Position 0.5 of the pickup's own two quarters
    CHECK(sync.points()[2].ppq == 12.0); // bar 3
    // The pickup's first note is 44125 frames into the audio.
    CHECK(sync.audioSecondsAtPpq(2.0).value() == Approx(44125.0 / 44100.0));

    const auto& tempo = loaded->tempoMap(true);
    CHECK(tempo.bpmAt(0.0) == Approx(120.09635)); // the lead-in at the first point's ModifiedTempo
    CHECK(tempo.bpmAt(2.5) == Approx(60.0 / (22025.0 / 44100.0)).margin(0.001)); // one quarter in 22025 frames
    CHECK(tempo.bpmAt(8.0) == Approx(120.01679).margin(0.005));
    CHECK(tempo.bpmAt(20.0) == Approx(111.93577).margin(0.0001));
}
