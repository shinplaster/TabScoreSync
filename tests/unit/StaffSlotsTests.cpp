// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 6a: the staves of a layout (StaffSlot) and how the layout reports them (SystemLayout::staves).

#include "TestSupport.h"

#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/StaffSlots.h"

#include <catch2/catch_test_macros.hpp>

#include <initializer_list>
#include <type_traits>
#include <vector>

using namespace tss::core;

namespace
{

Track makeTrack(InstrumentKind kind, bool tuned, std::size_t staffCount, bool tabCapable = true)
{
    Track track;
    track.name = "Track";
    track.instrument = kind;
    track.tabCapable = tabCapable;
    if (tuned)
        track.tuningMidi = {64, 59, 55, 50, 45, 40};
    track.staves.resize(staffCount);
    for (auto& staff : track.staves)
        staff.bars.emplace_back();
    return track;
}

/**
 * 0 drums, 1 guitar (6 strings, 1 staff), 2 piano (no strings, 2 staves), 3 voice (no strings, 1 staff), 4 guitar with 2 staves,
 * 5 guitar without staves, 6 a piano that holds a placeholder guitar tuning (not tab capable), 7 a nine-staff track.
 */
ScoreModel makeScore()
{
    ScoreModel score;
    score.tracks.push_back(makeTrack(InstrumentKind::Drums, false, 1));
    score.tracks.push_back(makeTrack(InstrumentKind::Guitar, true, 1));
    score.tracks.push_back(makeTrack(InstrumentKind::Other, false, 2));
    score.tracks.push_back(makeTrack(InstrumentKind::Other, false, 1));
    score.tracks.push_back(makeTrack(InstrumentKind::Guitar, true, 2));
    score.tracks.push_back(makeTrack(InstrumentKind::Guitar, true, 0));
    score.tracks.push_back(makeTrack(InstrumentKind::Other, true, 1, false));
    score.tracks.push_back(makeTrack(InstrumentKind::Other, false, 9));
    score.masterBars.emplace_back();
    return score;
}

LayoutSettings settingsFor(int track, NotationMode mode)
{
    LayoutSettings settings;
    settings.trackIndex = track;
    settings.notation = mode;
    return settings;
}

using Slots = std::vector<StaffSlot>;

} // namespace

TEST_CASE("staffSlotsFor: a stringed track with one staff follows the notation mode", "[slots]")
{
    const auto score = makeScore();
    CHECK(staffSlotsFor(score, settingsFor(1, NotationMode::Tab)) == Slots{{1, 0, StaffKind::Tab}});
    CHECK(staffSlotsFor(score, settingsFor(1, NotationMode::Standard)) == Slots{{1, 0, StaffKind::Standard}});
    CHECK(staffSlotsFor(score, settingsFor(1, NotationMode::Both)) ==
          Slots{{1, 0, StaffKind::Standard}, {1, 0, StaffKind::Tab}});
}

TEST_CASE("staffSlotsFor: a track without strings or with several staves is five-line staves whatever the mode", "[slots]")
{
    const auto score = makeScore();
    for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        CAPTURE(static_cast<int>(mode));
        CHECK(staffSlotsFor(score, settingsFor(2, mode)) == Slots{{2, 0, StaffKind::Standard}, {2, 1, StaffKind::Standard}});
        CHECK(staffSlotsFor(score, settingsFor(3, mode)) == Slots{{3, 0, StaffKind::Standard}});
        CHECK(staffSlotsFor(score, settingsFor(4, mode)) == Slots{{4, 0, StaffKind::Standard}, {4, 1, StaffKind::Standard}});
        // The tuning that a piano holds is a placeholder: it makes no tab staff.
        CHECK(staffSlotsFor(score, settingsFor(6, mode)) == Slots{{6, 0, StaffKind::Standard}});
    }
}

TEST_CASE("staffSlotsFor: a grand staff is cut off at kMaxLayoutStaves", "[slots]")
{
    const auto score = makeScore();
    const auto slots = staffSlotsFor(score, settingsFor(7, NotationMode::Both));
    REQUIRE(slots.size() == 8);
    CHECK(slots.front() == StaffSlot{7, 0, StaffKind::Standard});
    CHECK(slots.back() == StaffSlot{7, 7, StaffKind::Standard});
}

TEST_CASE("staffSlotsFor: a drum kit is one percussion staff, whatever the notation", "[slots]")
{
    const auto score = makeScore();
    for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
        CHECK(staffSlotsFor(score, settingsFor(0, mode)) == std::vector<StaffSlot>{{0, 0, StaffKind::Percussion}});
    // Even one with a tuning (and several staves: the first one is drawn).
    CHECK(staffSlotsForTrack(score, {0, NotationMode::Both}) == std::vector<StaffSlot>{{0, 0, StaffKind::Percussion}});
    ScoreModel more;
    more.tracks.push_back(makeTrack(InstrumentKind::Drums, true, 3));
    CHECK(staffSlotsFor(more, settingsFor(0, NotationMode::Tab)) == std::vector<StaffSlot>{{0, 0, StaffKind::Percussion}});
}

TEST_CASE("staffSlotsFor: nothing for what cannot be drawn", "[slots]")
{
    const auto score = makeScore();
    for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        CHECK(staffSlotsFor(score, settingsFor(5, mode)).empty()); // no staves
        CHECK(staffSlotsFor(score, settingsFor(-1, mode)).empty());
        CHECK(staffSlotsFor(score, settingsFor(8, mode)).empty());
        CHECK(staffSlotsFor(score, settingsFor(1 << 30, mode)).empty());
    }
    CHECK(staffSlotsFor(ScoreModel{}, settingsFor(0, NotationMode::Tab)).empty());
}

TEST_CASE("isDrawableTrack and canShowTab", "[slots]")
{
    const auto score = makeScore();
    CHECK(isDrawableTrack(score.tracks[0])); // a drum kit has a percussion staff
    CHECK(isDrawableTrack(score.tracks[1]));
    CHECK(isDrawableTrack(score.tracks[2]));
    CHECK(isDrawableTrack(score.tracks[3]));
    CHECK(isDrawableTrack(score.tracks[4]));
    CHECK_FALSE(isDrawableTrack(score.tracks[5]));

    CHECK_FALSE(canShowTab(score.tracks[0]));
    CHECK(canShowTab(score.tracks[1]));
    CHECK_FALSE(canShowTab(score.tracks[2]));
    CHECK_FALSE(canShowTab(score.tracks[3]));
    CHECK_FALSE(canShowTab(score.tracks[4])); // strings, but two staves
    CHECK_FALSE(canShowTab(score.tracks[5]));
    CHECK(isDrawableTrack(score.tracks[6]));
    CHECK_FALSE(canShowTab(score.tracks[6])); // a piano with a placeholder tuning

    CHECK(isDrawableTrackIndex(score, 2));
    CHECK(isDrawableTrackIndex(score, 0));
    CHECK_FALSE(isDrawableTrackIndex(score, 5)); // no staves
    CHECK_FALSE(isDrawableTrackIndex(score, -1));
    CHECK_FALSE(isDrawableTrackIndex(score, 8 + 1));
    CHECK(canShowTabIndex(score, 1));
    CHECK_FALSE(canShowTabIndex(score, 2));
    CHECK_FALSE(canShowTabIndex(score, 1 << 30));

    // A drum kit with a tuning is still a drum kit: no tablature, a percussion staff.
    CHECK_FALSE(canShowTab(makeTrack(InstrumentKind::Drums, true, 1)));
    CHECK(isDrawableTrack(makeTrack(InstrumentKind::Drums, true, 1)));
    CHECK_FALSE(isDrawableTrack(makeTrack(InstrumentKind::Drums, true, 0))); // (but not one without a staff)
}

TEST_CASE("SystemLayout::staves carries the track and staff of each staff", "[slots][layout]")
{
    // Track 1 is the one drawn: its index must show in the staves (the guitar is not track 0).
    const auto score = makeScore();
    const FontMetrics metrics = FontMetrics::nominal();

    for (const LayoutMode layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
        for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
        {
            CAPTURE(static_cast<int>(layoutMode), static_cast<int>(mode));
            auto settings = settingsFor(1, mode);
            settings.mode = layoutMode;
            const auto layout = layoutScore(score, settings, metrics);
            REQUIRE(layout.has_value());
            REQUIRE(layout->ok());
            REQUIRE_FALSE(layout->systems.empty());
            // (literal expectations: the kinds of the staves of the three notation modes, top to bottom)
            std::vector<StaffKind> expected;
            if (mode == NotationMode::Tab)
                expected = {StaffKind::Tab};
            else if (mode == NotationMode::Standard)
                expected = {StaffKind::Standard};
            else
                expected = {StaffKind::Standard, StaffKind::Tab};
            for (const auto& sys : layout->systems)
            {
                REQUIRE(sys.staves.size() == expected.size());
                for (std::size_t i = 0; i < expected.size(); ++i)
                {
                    CHECK(sys.staves[i].kind == expected[i]);
                    CHECK(sys.staves[i].trackIndex == 1);
                    CHECK(sys.staves[i].staffIndex == 0);
                }
                // The staves are in order from top to bottom and the system's staff range is their union.
                CHECK(sys.staffTop == sys.staves.front().top);
                CHECK(sys.staffBottom == sys.staves.back().bottom);
                for (std::size_t i = 1; i < sys.staves.size(); ++i)
                    CHECK(sys.staves[i].top > sys.staves[i - 1].bottom);
            }
            if (layoutMode == LayoutMode::Horizontal)
            {
                REQUIRE(layout->pinnedHeader.has_value());
                CHECK(layout->pinnedHeader->staves == layout->systems.front().staves);
            }
        }
}

TEST_CASE("A stringed track with two staves is a grand staff of five-line staves, whatever the mode", "[slots][layout]")
{
    const auto score = makeScore();
    const FontMetrics metrics = FontMetrics::nominal();
    for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        CAPTURE(static_cast<int>(mode));
        const auto layout = layoutScore(score, settingsFor(4, mode), metrics);
        REQUIRE(layout.has_value());
        REQUIRE(layout->ok());
        REQUIRE_FALSE(layout->systems.empty());
        const auto& staves = layout->systems.front().staves;
        REQUIRE(staves.size() == 2);
        CHECK(staves[0].kind == StaffKind::Standard);
        CHECK(staves[1].kind == StaffKind::Standard);
        CHECK(staves[0].trackIndex == 4);
        CHECK(staves[1].trackIndex == 4);
        CHECK(staves[0].staffIndex == 0);
        CHECK(staves[1].staffIndex == 1);
    }
}

TEST_CASE("The layout reports UnsupportedTrack for a track without staves only", "[slots][layout]")
{
    const auto score = makeScore();
    const FontMetrics metrics = FontMetrics::nominal();
    for (const int track : {5})
    {
        CAPTURE(track);
        const auto layout = layoutScore(score, settingsFor(track, NotationMode::Both), metrics);
        REQUIRE(layout.has_value());
        CHECK(layout->status == LayoutStatus::UnsupportedTrack);
    }
    for (const int track : {0, 2, 3, 6})
    {
        CAPTURE(track);
        const auto layout = layoutScore(score, settingsFor(track, NotationMode::Both), metrics);
        REQUIRE(layout.has_value());
        CHECK(layout->status == LayoutStatus::Ok);
    }
}

// ---------------------------------------------------------------------------------------------
// Phase 6b: a list of tracks
// ---------------------------------------------------------------------------------------------

namespace
{

LayoutSettings listSettings(std::initializer_list<TrackView> views)
{
    LayoutSettings settings;
    for (const TrackView& view : views)
        settings.tracks.push(view);
    return settings;
}

using Views = std::vector<TrackView>;

} // namespace

TEST_CASE("normalizedTrackViews: the legacy form is a list of one", "[slots][tracks]")
{
    const auto score = makeScore();
    TrackDropReport report;
    CHECK(normalizedTrackViews(score, settingsFor(1, NotationMode::Both), &report) == Views{{1, NotationMode::Both}});
    CHECK(report == TrackDropReport{});
    // A track that cannot show tablature is Standard, whatever was asked (so that equal requests compare equal).
    CHECK(normalizedTrackViews(score, settingsFor(2, NotationMode::Tab)) == Views{{2, NotationMode::Standard}});
    CHECK(normalizedTrackViews(score, settingsFor(4, NotationMode::Both)) == Views{{4, NotationMode::Standard}});

    report = {};
    // A drum kit is drawn (in Standard: it has no tablature).
    CHECK(normalizedTrackViews(score, settingsFor(0, NotationMode::Tab), &report) == Views{{0, NotationMode::Standard}});
    CHECK(report == TrackDropReport{});
    report = {};
    report = {};
    CHECK(normalizedTrackViews(score, settingsFor(5, NotationMode::Tab), &report).empty()); // no staves
    CHECK(report == TrackDropReport{0, 1});
    for (const int index : {-1, 8, 1 << 30})
    {
        report = {};
        CHECK(normalizedTrackViews(score, settingsFor(index, NotationMode::Tab), &report).empty());
        CHECK(report == TrackDropReport{1, 0});
    }
}

TEST_CASE("normalizedTrackViews: out of range, undrawable, duplicate, order and notation", "[slots][tracks]")
{
    const auto score = makeScore();
    TrackDropReport report;
    const auto views = normalizedTrackViews(
        score,
        listSettings({{3, NotationMode::Tab}, {99, NotationMode::Tab}, {0, NotationMode::Tab}, {1, NotationMode::Both},
                      {1, NotationMode::Tab}, {2, NotationMode::Both}, {5, NotationMode::Tab}, {-4, NotationMode::Both}}),
        &report);
    // Score order; the first entry of a track wins (Both, not Tab); tracks without tablature are Standard.
    CHECK(views == Views{{0, NotationMode::Standard}, {1, NotationMode::Both}, {2, NotationMode::Standard}, {3, NotationMode::Standard}});
    CHECK(report.invalid == 2);     // 99, -4
    CHECK(report.unsupported == 1); // the track without staves
}

TEST_CASE("normalizedTrackViews: a report is optional and a list of nothing usable is empty", "[slots][tracks]")
{
    const auto score = makeScore();
    CHECK(normalizedTrackViews(score, listSettings({{5, NotationMode::Tab}, {5, NotationMode::Both}})).empty());
    TrackDropReport report;
    CHECK(normalizedTrackViews(score, listSettings({{5, NotationMode::Tab}, {99, NotationMode::Tab}}), &report).empty());
    CHECK(report == TrackDropReport{1, 1});
    // The entries of the legacy fields are ignored once there is a list.
    auto settings = listSettings({{3, NotationMode::Tab}, {1, NotationMode::Standard}});
    settings.trackIndex = 99;
    CHECK(normalizedTrackViews(score, settings) == Views{{1, NotationMode::Standard}, {3, NotationMode::Standard}});
}

TEST_CASE("TrackViewList: fixed capacity of kMaxShownTracks", "[slots][tracks]")
{
    static_assert(kMaxShownTracks == 8);
    static_assert(std::is_trivially_copyable_v<LayoutSettings>);

    TrackViewList list;
    CHECK(list.empty());
    for (int i = 0; i < 12; ++i)
        list.push({11 - i, NotationMode::Standard});
    CHECK(list.size() == kMaxShownTracks); // the surplus is ignored
    CHECK(list.begin()->trackIndex == 11);
    CHECK((list.end() - 1)->trackIndex == 4);

    // Tracks 4..11 of a larger score, pushed in reverse: all of them are drawn, in score order.
    ScoreModel score;
    for (int i = 0; i < 12; ++i)
        score.tracks.push_back(makeTrack(InstrumentKind::Guitar, true, 1));
    score.masterBars.emplace_back();
    LayoutSettings settings;
    settings.tracks = list;
    const auto views = normalizedTrackViews(score, settings);
    REQUIRE(views.size() == kMaxShownTracks);
    for (std::size_t i = 0; i < views.size(); ++i)
        CHECK(views[i].trackIndex == static_cast<int>(i) + 4);

    // The unused entries stay at their default: two lists with the same content compare equal.
    TrackViewList a;
    TrackViewList b;
    a.push({2, NotationMode::Both});
    b.push({2, NotationMode::Both});
    CHECK(a == b);
    b.push({3, NotationMode::Tab});
    CHECK_FALSE(a == b);
}

TEST_CASE("LayoutSettings::normalized folds a list of one into the legacy form", "[slots][tracks]")
{
    LayoutSettings listed = listSettings({{2, NotationMode::Both}});
    LayoutSettings legacy = settingsFor(2, NotationMode::Both);
    CHECK_FALSE(listed == legacy);
    const LayoutSettings folded = listed.normalized();
    CHECK(folded.tracks.empty());
    CHECK(folded.trackIndex == 2);
    CHECK(folded.notation == NotationMode::Both);
    CHECK(folded == legacy.normalized());

    // Two or more stay as they are; an empty list stays empty.
    const LayoutSettings two = listSettings({{1, NotationMode::Tab}, {3, NotationMode::Standard}});
    CHECK(two.normalized().tracks.size() == 2);
    CHECK(legacy.normalized() == legacy);
    // (the horizontal normalization still happens)
    listed.mode = LayoutMode::Horizontal;
    listed.availableWidth = 1234.0;
    CHECK(listed.normalized().availableWidth == LayoutSettings::kMinWidth);
}

TEST_CASE("staffSlotsForTrack and staffSlotsFor over a list of tracks", "[slots][tracks]")
{
    const auto score = makeScore();
    CHECK(staffSlotsForTrack(score, {1, NotationMode::Both}) == Slots{{1, 0, StaffKind::Standard}, {1, 0, StaffKind::Tab}});
    CHECK(staffSlotsForTrack(score, {2, NotationMode::Tab}) == Slots{{2, 0, StaffKind::Standard}, {2, 1, StaffKind::Standard}});
    CHECK(staffSlotsForTrack(score, {0, NotationMode::Tab}) == Slots{{0, 0, StaffKind::Percussion}});
    CHECK(staffSlotsForTrack(score, {5, NotationMode::Tab}).empty());
    CHECK(staffSlotsForTrack(score, {-1, NotationMode::Tab}).empty());

    // The tracks one after the other, in score order, each as it is drawn alone.
    const auto settings = listSettings({{3, NotationMode::Tab}, {1, NotationMode::Both}, {0, NotationMode::Tab}, {2, NotationMode::Tab}});
    CHECK(staffSlotsFor(score, settings) == Slots{{0, 0, StaffKind::Percussion},
                                                  {1, 0, StaffKind::Standard},
                                                  {1, 0, StaffKind::Tab},
                                                  {2, 0, StaffKind::Standard},
                                                  {2, 1, StaffKind::Standard},
                                                  {3, 0, StaffKind::Standard}});
    CHECK(staffSlotsFor(score, listSettings({{5, NotationMode::Tab}})).empty());
}

TEST_CASE("staffSlotsFor: the guitar, the bass and the piano of band.gp", "[slots][tracks][fixture]")
{
    auto loaded = tss::test::loadFixture("band");
    REQUIRE(loaded.ok());
    const ScoreModel& score = *loaded.score;
    REQUIRE(score.tracks.size() >= 4);

    // Track 0 guitar, 1 bass (both one staff with strings), 2 drums, 3 piano (two staves, no strings).
    const auto slots = staffSlotsFor(score, listSettings({{0, NotationMode::Both}, {1, NotationMode::Tab}, {3, NotationMode::Tab}}));
    CHECK(slots == Slots{{0, 0, StaffKind::Standard},
                         {0, 0, StaffKind::Tab},
                         {1, 0, StaffKind::Tab},
                         {3, 0, StaffKind::Standard},
                         {3, 1, StaffKind::Standard}});

    TrackDropReport report;
    const auto views = normalizedTrackViews(score, listSettings({{3, NotationMode::Tab}, {2, NotationMode::Tab}, {1, NotationMode::Standard}}), &report);
    CHECK(views == Views{{1, NotationMode::Standard}, {2, NotationMode::Standard}, {3, NotationMode::Standard}}); // (2: the drum kit)
    CHECK(report == TrackDropReport{});
}

TEST_CASE("LayoutSettings::normalized: several tracks are in score order, once each, and the legacy fields are reset", "[slots][tracks]")
{
    // The same tracks asked in another order, with a duplicate, and with other legacy fields: one request.
    LayoutSettings a = listSettings({{3, NotationMode::Standard}, {1, NotationMode::Both}, {0, NotationMode::Tab}});
    a.trackIndex = 5;
    a.notation = NotationMode::Both;
    LayoutSettings b = listSettings({{0, NotationMode::Tab}, {3, NotationMode::Standard}, {1, NotationMode::Both}, {3, NotationMode::Tab}});
    CHECK_FALSE(a == b);
    const LayoutSettings na = a.normalized();
    CHECK(na == b.normalized());
    REQUIRE(na.tracks.size() == 3);
    CHECK(na.tracks.items[0] == TrackView{0, NotationMode::Tab});
    CHECK(na.tracks.items[1] == TrackView{1, NotationMode::Both});
    CHECK(na.tracks.items[2] == TrackView{3, NotationMode::Standard}); // (the first entry of track 3 wins)
    CHECK(na.trackIndex == LayoutSettings{}.trackIndex);
    CHECK(na.notation == LayoutSettings{}.notation);
    CHECK(na.normalized() == na); // idempotent

    // Entries for one track only are the legacy form of that track.
    const LayoutSettings same = listSettings({{2, NotationMode::Both}, {2, NotationMode::Tab}}).normalized();
    CHECK(same.tracks.empty());
    CHECK(same.trackIndex == 2);
    CHECK(same.notation == NotationMode::Both);

    // Eight tracks pushed in reverse come out in order.
    LayoutSettings many;
    for (int t = 7; t >= 0; --t)
        many.tracks.push({t, NotationMode::Standard});
    const LayoutSettings sorted = many.normalized();
    REQUIRE(sorted.tracks.size() == 8);
    for (int t = 0; t < 8; ++t)
        CHECK(sorted.tracks.items[static_cast<std::size_t>(t)].trackIndex == t);
}
