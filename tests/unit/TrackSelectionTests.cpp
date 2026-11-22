// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/LayoutEngine.h"
#include "core/layout/StaffSlots.h"
#include "core/layout/TrackSelection.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core;

namespace
{

Track makeTrack(const char* name, InstrumentKind kind, bool tuned)
{
    Track track;
    track.name = name;
    track.instrument = kind;
    if (tuned)
    {
        track.tuningMidi = {64, 59, 55, 50, 45, 40};
        track.staves.resize(1); // (the tracks that can be drawn have a staff; "Vocals" and the drum kits here have none)
    }
    return track;
}

/** 0 "Drums" (drum kit), 1 "Vocals" (no tuning), 2 "Lead", 3 "Bass", 4 "Lead" (a second track of the same name). */
ScoreModel makeScoreWithTracks()
{
    ScoreModel score;
    score.tracks.push_back(makeTrack("Drums", InstrumentKind::Drums, false));
    score.tracks.push_back(makeTrack("Vocals", InstrumentKind::Other, false));
    score.tracks.push_back(makeTrack("Lead", InstrumentKind::Guitar, true));
    score.tracks.push_back(makeTrack("Bass", InstrumentKind::Bass, true));
    score.tracks.push_back(makeTrack("Lead", InstrumentKind::Guitar, true));
    return score;
}

} // namespace

TEST_CASE("isTabTrack follows the layout's criterion", "[track]")
{
    const auto score = makeScoreWithTracks();
    CHECK_FALSE(isTabTrack(score.tracks[0]));
    CHECK_FALSE(isTabTrack(score.tracks[1]));
    CHECK(isTabTrack(score.tracks[2]));
    CHECK(isTabTrack(score.tracks[3]));

    // A drum kit that has a tuning is still a drum kit.
    Track drumsWithTuning = makeTrack("Kit", InstrumentKind::Drums, true);
    CHECK_FALSE(isTabTrack(drumsWithTuning));

    // So is a piano: the tuning that a file holds on it is a placeholder.
    Track pianoWithTuning = makeTrack("Piano", InstrumentKind::Other, true);
    pianoWithTuning.tabCapable = false;
    CHECK_FALSE(isTabTrack(pianoWithTuning));

    CHECK_FALSE(isTabTrackIndex(score, -1));
    CHECK_FALSE(isTabTrackIndex(score, 0));
    CHECK(isTabTrackIndex(score, 2));
    CHECK_FALSE(isTabTrackIndex(score, 5));
    CHECK_FALSE(isTabTrackIndex(score, 1 << 30));
}

TEST_CASE("isDrawableTrack agrees with the layout engine's UnsupportedTrack", "[track][layout]")
{
    auto score = makeScoreWithTracks();
    MasterBar master;
    for (auto& track : score.tracks)
    {
        track.staves.emplace_back();
        track.staves[0].bars.emplace_back();
    }
    score.masterBars.push_back(master);

    for (int i = 0; i < static_cast<int>(score.tracks.size()); ++i)
    {
        LayoutSettings settings;
        settings.trackIndex = i;
        const auto layout = layoutScore(score, settings, FontMetrics::nominal());
        REQUIRE(layout.has_value());
        CAPTURE(i);
        CHECK((layout->status != LayoutStatus::UnsupportedTrack) == isDrawableTrackIndex(score, i));
    }
}

TEST_CASE("firstTabTrackIndex prefers a track with strings, then any drawable track", "[track]")
{
    auto score = makeScoreWithTracks();
    CHECK(firstTabTrackIndex(score) == 2);

    // Only a drum kit and a piano (staves, no strings): the piano is the default.
    ScoreModel pianoScore;
    pianoScore.tracks.push_back(makeTrack("Drums", InstrumentKind::Drums, false));
    pianoScore.tracks.push_back(makeTrack("Piano", InstrumentKind::Other, false));
    pianoScore.tracks[0].staves.resize(1);
    pianoScore.tracks[1].staves.resize(2);
    CHECK(firstTabTrackIndex(pianoScore) == 1);
    CHECK(resolveTrackIndex(pianoScore, -1, "") == 1);
    CHECK(resolveTrackIndex(pianoScore, 1, "Piano") == 1);
    CHECK(resolveTrackIndex(pianoScore, 0, "Drums") == 1); // a drum kit is never chosen
    // A guitar that comes after the piano is still the default.
    pianoScore.tracks.push_back(makeTrack("Guitar", InstrumentKind::Guitar, true));
    CHECK(firstTabTrackIndex(pianoScore) == 2);
    CHECK(resolveTrackIndex(pianoScore, 1, "Piano") == 1); // but a saved choice of the piano is kept

    ScoreModel noTab;
    noTab.tracks.push_back(makeTrack("Drums", InstrumentKind::Drums, false));
    CHECK(firstTabTrackIndex(noTab) == 0); // none: 0 (the layout reports UnsupportedTrack)
    CHECK(firstTabTrackIndex(ScoreModel{}) == 0);
}

TEST_CASE("resolveTrackIndex restores a saved choice", "[track]")
{
    const auto score = makeScoreWithTracks();

    SECTION("a matching number and name keep the number")
    {
        CHECK(resolveTrackIndex(score, 3, "Bass") == 3);
        CHECK(resolveTrackIndex(score, 4, "Lead") == 4); // the second "Lead": the number decides
        CHECK(resolveTrackIndex(score, 2, "Lead") == 2);
    }
    SECTION("an empty name accepts any tab track at that number")
    {
        CHECK(resolveTrackIndex(score, 3, "") == 3);
    }
    SECTION("no choice gives the first tab track")
    {
        CHECK(resolveTrackIndex(score, -1, "") == 2);
        CHECK(resolveTrackIndex(score, -7, "") == 2);
    }
    SECTION("a number that fits no track falls back to the name")
    {
        CHECK(resolveTrackIndex(score, 99, "Bass") == 3);
        CHECK(resolveTrackIndex(score, -1, "Bass") == 3);
        CHECK(resolveTrackIndex(score, 99, "Lead") == 2); // the first one of that name
    }
    SECTION("the number names another track: the name wins")
    {
        // The tracks were reordered: "Bass" used to be number 1.
        CHECK(resolveTrackIndex(score, 1, "Bass") == 3);
        CHECK(resolveTrackIndex(score, 2, "Bass") == 3);
    }
    SECTION("a track that cannot be drawn is never chosen")
    {
        CHECK(resolveTrackIndex(score, 0, "") == 2);       // drums
        CHECK(resolveTrackIndex(score, 1, "") == 2);       // no staff
        CHECK(resolveTrackIndex(score, 0, "Drums") == 2);  // a drum kit by its name
        CHECK(resolveTrackIndex(score, 1, "Vocals") == 2);
    }
    SECTION("an unknown name and no valid number give the first tab track")
    {
        CHECK(resolveTrackIndex(score, 99, "Nobody") == 2);
        CHECK(resolveTrackIndex(score, -1, "Nobody") == 2);
    }
    SECTION("a valid number with another name goes by the name, else the default")
    {
        CHECK(resolveTrackIndex(score, 3, "Nobody") == 2);
    }
    SECTION("names are compared as UTF-8 text")
    {
        ScoreModel japanese;
        japanese.tracks.push_back(makeTrack("Drums", InstrumentKind::Drums, false));
        japanese.tracks.push_back(makeTrack("\xE3\x82\xAE\xE3\x82\xBF\xE3\x83\xBC", InstrumentKind::Guitar, true));
        const auto name = trackNameForState(japanese, 1);
        CHECK(name == juce::String::fromUTF8("\xE3\x82\xAE\xE3\x82\xBF\xE3\x83\xBC"));
        CHECK(resolveTrackIndex(japanese, 0, name) == 1);
        CHECK(resolveTrackIndex(japanese, -1, name) == 1);
    }
}

TEST_CASE("resolveTrackIndex on scores without a tab track or without tracks", "[track]")
{
    ScoreModel none;
    CHECK(resolveTrackIndex(none, -1, "") == 0);
    CHECK(resolveTrackIndex(none, 5, "x") == 0);

    ScoreModel drumsOnly;
    drumsOnly.tracks.push_back(makeTrack("Drums", InstrumentKind::Drums, false));
    CHECK(resolveTrackIndex(drumsOnly, 0, "Drums") == 0); // nothing better: the layout says UnsupportedTrack
}

TEST_CASE("trackNameForState", "[track]")
{
    const auto score = makeScoreWithTracks();
    CHECK(trackNameForState(score, 2) == "Lead");
    CHECK(trackNameForState(score, 0) == "Drums");
    CHECK(trackNameForState(score, -1).isEmpty());
    CHECK(trackNameForState(score, 5).isEmpty());
}
