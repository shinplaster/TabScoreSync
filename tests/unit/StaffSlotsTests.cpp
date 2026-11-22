// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 6a: the staves of a layout (StaffSlot) and how the layout reports them (SystemLayout::staves).

#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/StaffSlots.h"

#include <catch2/catch_test_macros.hpp>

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

TEST_CASE("staffSlotsFor: nothing for what cannot be drawn", "[slots]")
{
    const auto score = makeScore();
    for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        CHECK(staffSlotsFor(score, settingsFor(0, mode)).empty()); // a drum kit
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
    CHECK_FALSE(isDrawableTrack(score.tracks[0]));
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
    CHECK_FALSE(isDrawableTrackIndex(score, 0));
    CHECK_FALSE(isDrawableTrackIndex(score, -1));
    CHECK_FALSE(isDrawableTrackIndex(score, 8 + 1));
    CHECK(canShowTabIndex(score, 1));
    CHECK_FALSE(canShowTabIndex(score, 2));
    CHECK_FALSE(canShowTabIndex(score, 1 << 30));

    // A drum kit with a tuning is still a drum kit.
    CHECK_FALSE(canShowTab(makeTrack(InstrumentKind::Drums, true, 1)));
    CHECK_FALSE(isDrawableTrack(makeTrack(InstrumentKind::Drums, true, 1)));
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

TEST_CASE("The layout reports UnsupportedTrack for a drum kit and a track without staves only", "[slots][layout]")
{
    const auto score = makeScore();
    const FontMetrics metrics = FontMetrics::nominal();
    for (const int track : {0, 5})
    {
        CAPTURE(track);
        const auto layout = layoutScore(score, settingsFor(track, NotationMode::Both), metrics);
        REQUIRE(layout.has_value());
        CHECK(layout->status == LayoutStatus::UnsupportedTrack);
    }
    for (const int track : {2, 3, 6})
    {
        CAPTURE(track);
        const auto layout = layoutScore(score, settingsFor(track, NotationMode::Both), metrics);
        REQUIRE(layout.has_value());
        CHECK(layout->status == LayoutStatus::Ok);
    }
}
