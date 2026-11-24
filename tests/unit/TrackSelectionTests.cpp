// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/LayoutEngine.h"
#include "core/layout/StaffSlots.h"
#include "core/layout/TrackSelection.h"
#include "core/state/PluginState.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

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

    // Only a drum kit and a piano (staves, no strings): the piano is the default, as before: a drum kit is the default only when
    // nothing else can be shown.
    ScoreModel pianoScore;
    pianoScore.tracks.push_back(makeTrack("Drums", InstrumentKind::Drums, false));
    pianoScore.tracks.push_back(makeTrack("Piano", InstrumentKind::Other, false));
    pianoScore.tracks[0].staves.resize(1);
    pianoScore.tracks[1].staves.resize(2);
    CHECK(firstTabTrackIndex(pianoScore) == 1);
    CHECK(resolveTrackIndex(pianoScore, -1, "") == 1);
    CHECK(resolveTrackIndex(pianoScore, 1, "Piano") == 1);
    CHECK(resolveTrackIndex(pianoScore, 0, "Drums") == 0); // but a saved choice of the drum kit is kept
    CHECK(resolveTrackIndex(pianoScore, 0, "Other") == 1); // (an unknown saved name: the default again)
    // A drum kit alone is shown; a drum kit without a staff is not (nothing can be drawn: track 0, the layout says so).
    ScoreModel kitOnly;
    kitOnly.tracks.push_back(makeTrack("Drums", InstrumentKind::Drums, false));
    kitOnly.tracks[0].staves.resize(1);
    CHECK(firstTabTrackIndex(kitOnly) == 0);
    CHECK(resolveTrackIndex(kitOnly, -1, "") == 0);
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

// ---- Phase 6b: several shown tracks ----

TEST_CASE("resolveShownTracks resolves each saved entry and drops what names nothing", "[track][shown]")
{
    const auto score = makeScoreWithTracks(); // 0 Drums, 1 Vocals (no staff), 2 Lead, 3 Bass, 4 Lead
    using V = std::vector<int>;

    SECTION("entries that fit are kept, in score order")
    {
        CHECK(resolveShownTracks(score, {{3, "Bass"}, {2, "Lead"}}, 3, "Bass") == V{2, 3});
        // the number decides between two "Lead"
        CHECK(resolveShownTracks(score, {{4, "Lead"}, {2, "Lead"}}, 4, "Lead") == V{2, 4});
        CHECK(resolveShownTracks(score, {{3, ""}, {4, ""}}, 3, "") == V{3, 4});
    }
    SECTION("a number that no longer fits goes by the name")
    {
        CHECK(resolveShownTracks(score, {{1, "Bass"}, {9, "Lead"}}, 1, "Bass") == V{2, 3});
    }
    SECTION("an entry that names nothing is dropped, not replaced by the default track")
    {
        CHECK(resolveShownTracks(score, {{3, "Bass"}, {9, "Nobody"}, {-1, ""}}, 3, "Bass") == V{3});
        // (3, Nobody): number fits no name
        CHECK(resolveShownTracks(score, {{2, "Lead"}, {3, "Nobody"}}, 2, "Lead") == V{2});
    }
    SECTION("tracks that cannot be drawn are dropped")
    {
        CHECK(resolveShownTracks(score, {{0, "Drums"}, {1, "Vocals"}, {3, "Bass"}}, 0, "Drums") == V{3});
    }
    SECTION("a track named twice is kept once")
    {
        CHECK(resolveShownTracks(score, {{2, "Lead"}, {2, "Lead"}, {3, "Bass"}, {9, "Bass"}}, 2, "Lead") == V{2, 3});
    }
    SECTION("nothing left: the one track that a single saved choice gives")
    {
        CHECK(resolveShownTracks(score, {}, 3, "Bass") == V{3});
        CHECK(resolveShownTracks(score, {}, -1, "") == V{resolveTrackIndex(score, -1, "")});
        CHECK(resolveShownTracks(score, {{9, "Nobody"}, {8, "Else"}}, 9, "Nobody") == V{2});
        CHECK(resolveShownTracks(score, {{0, "Drums"}}, 0, "Drums") == V{2}); // only a drum kit: the default
    }
    SECTION("a score with no drawable track still gives one track (the layout then says UnsupportedTrack)")
    {
        ScoreModel drumsOnly;
        drumsOnly.tracks.push_back(makeTrack("Drums", InstrumentKind::Drums, false));
        CHECK(resolveShownTracks(drumsOnly, {}, -1, "") == V{0});
        CHECK(resolveShownTracks(ScoreModel{}, {}, -1, "") == V{0});
    }
}

TEST_CASE("resolveShownTracks shows at most kMaxShownTracks, the first in score order", "[track][shown]")
{
    ScoreModel score;
    std::vector<ShownTrack> saved;
    for (int i = 0; i < static_cast<int>(kMaxShownTracks) + 4; ++i)
    {
        score.tracks.push_back(makeTrack(("T" + std::to_string(i)).c_str(), InstrumentKind::Guitar, true));
        saved.push_back({static_cast<int>(kMaxShownTracks) + 3 - i, "T" + juce::String(static_cast<int>(kMaxShownTracks) + 3 - i)});
    }
    const auto shown = resolveShownTracks(score, saved, saved.front().trackIndex, saved.front().trackName);
    REQUIRE(shown.size() == kMaxShownTracks);
    for (std::size_t i = 0; i < shown.size(); ++i)
        CHECK(shown[i] == static_cast<int>(i));
}

TEST_CASE("toggleShownTrack ticks and unticks, keeps one, caps and orders", "[track][shown]")
{
    const auto score = makeScoreWithTracks(); // drawable: 2, 3, 4
    using V = std::vector<int>;

    CHECK(toggleShownTrack(score, {3}, 2, true) == V{2, 3}); // in score order, not appended
    CHECK(toggleShownTrack(score, {2, 3}, 4, true) == V{2, 3, 4});
    CHECK(toggleShownTrack(score, {2, 3}, 3, true) == V{2, 3}); // already shown
    CHECK(toggleShownTrack(score, {2, 3, 4}, 3, false) == V{2, 4});
    CHECK(toggleShownTrack(score, {2, 3}, 4, false) == V{2, 3}); // not shown
    SECTION("the last shown track cannot be unticked")
    {
        CHECK(toggleShownTrack(score, {3}, 3, false) == V{3});
        CHECK(toggleShownTrack(score, {2, 3}, 2, false) == V{3});
        CHECK(toggleShownTrack(score, toggleShownTrack(score, {2, 3}, 2, false), 3, false) == V{3});
    }
    SECTION("tracks that cannot be drawn and numbers that are no tracks change nothing")
    {
        CHECK(toggleShownTrack(score, {3}, 0, true) == V{3}); // drum kit
        CHECK(toggleShownTrack(score, {3}, 1, true) == V{3}); // no staff
        CHECK(toggleShownTrack(score, {3}, 9, true) == V{3});
        CHECK(toggleShownTrack(score, {3}, -1, true) == V{3});
    }
    SECTION("a messy list comes back sorted and without duplicates")
    {
        CHECK(toggleShownTrack(score, {4, 2, 4}, 3, true) == V{2, 3, 4});
    }
    SECTION("at kMaxShownTracks no track is added")
    {
        ScoreModel big;
        V all;
        for (int i = 0; i < static_cast<int>(kMaxShownTracks) + 2; ++i)
            big.tracks.push_back(makeTrack("T", InstrumentKind::Guitar, true));
        for (int i = 0; i < static_cast<int>(kMaxShownTracks); ++i)
            all.push_back(i);
        CHECK(toggleShownTrack(big, all, static_cast<int>(kMaxShownTracks), true) == all);
        CHECK(toggleShownTrack(big, all, 0, false).size() == kMaxShownTracks - 1);
        // One below the cap still takes one more.
        auto fewer = toggleShownTrack(big, all, 0, false);
        CHECK(toggleShownTrack(big, fewer, static_cast<int>(kMaxShownTracks) + 1, true).size() == kMaxShownTracks);
    }
}

TEST_CASE("trackCountSuffix", "[track][shown]")
{
    CHECK(trackCountSuffix(0).isEmpty());
    CHECK(trackCountSuffix(1).isEmpty());
    CHECK(trackCountSuffix(2) == " +1");
    CHECK(trackCountSuffix(3) == " +2");
    CHECK(trackCountSuffix(kMaxShownTracks) == " +7");
}

// ---- A saved drum entry survives (PR #24 said that editing the track list dropped it; since Phase 6c it does not) ----

TEST_CASE("a drum kit with a staff keeps its place in the shown tracks", "[track][shown][drums]")
{
    ScoreModel score;
    score.tracks.push_back(makeTrack("Lead", InstrumentKind::Guitar, true));
    auto drums = makeTrack("Drums", InstrumentKind::Drums, false);
    drums.staves.resize(1); // Phase 6c: a drum kit has a (percussion) staff
    score.tracks.push_back(drums);
    score.tracks.push_back(makeTrack("Bass", InstrumentKind::Bass, true));
    using V = std::vector<int>;
    REQUIRE(isDrawableTrack(score.tracks[1]));

    const std::vector<ShownTrack> saved{{0, "Lead"}, {1, "Drums"}};
    CHECK(resolveShownTracks(score, saved, 0, "Lead") == V{0, 1});
    // Editing the list (ticking a third track) keeps the drum kit.
    CHECK(toggleShownTrack(score, {0, 1}, 2, true) == V{0, 1, 2});
    CHECK(toggleShownTrack(score, {0, 1, 2}, 0, false) == V{1, 2});

    // The saved state keeps the entry through the XML round trip.
    PluginState state;
    state.view.trackIndex = 0;
    state.view.trackName = "Lead";
    state.view.shownTracks = saved;
    const auto xml = toXml(state);
    REQUIRE(xml != nullptr);
    const auto read = fromXml(*xml);
    REQUIRE(read.has_value());
    REQUIRE(read->view.shownTracks.size() == 2);
    CHECK(read->view.shownTracks[1].trackName == "Drums");
    CHECK(resolveShownTracks(score, read->view.shownTracks, read->view.trackIndex, read->view.trackName) == V{0, 1});
}
