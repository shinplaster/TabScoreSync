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

Track makeTrack(InstrumentKind kind, bool tuned, std::size_t staffCount)
{
    Track track;
    track.name = "Track";
    track.instrument = kind;
    if (tuned)
        track.tuningMidi = {64, 59, 55, 50, 45, 40};
    track.staves.resize(staffCount);
    for (auto& staff : track.staves)
        staff.bars.emplace_back();
    return track;
}

/** 0 drums, 1 guitar (6 strings, 1 staff), 2 piano (no strings, 2 staves), 3 voice (no strings, 1 staff), 4 guitar with 2 staves, 5 guitar without staves. */
ScoreModel makeScore()
{
    ScoreModel score;
    score.tracks.push_back(makeTrack(InstrumentKind::Drums, false, 1));
    score.tracks.push_back(makeTrack(InstrumentKind::Guitar, true, 1));
    score.tracks.push_back(makeTrack(InstrumentKind::Other, false, 2));
    score.tracks.push_back(makeTrack(InstrumentKind::Other, false, 1));
    score.tracks.push_back(makeTrack(InstrumentKind::Guitar, true, 2));
    score.tracks.push_back(makeTrack(InstrumentKind::Guitar, true, 0));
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
    }
}

TEST_CASE("staffSlotsFor: nothing for what cannot be drawn", "[slots]")
{
    const auto score = makeScore();
    for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
    {
        CHECK(staffSlotsFor(score, settingsFor(0, mode)).empty()); // a drum kit
        CHECK(staffSlotsFor(score, settingsFor(5, mode)).empty()); // no staves
        CHECK(staffSlotsFor(score, settingsFor(-1, mode)).empty());
        CHECK(staffSlotsFor(score, settingsFor(6, mode)).empty());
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

    // A drum kit with a tuning is still a drum kit.
    CHECK_FALSE(canShowTab(makeTrack(InstrumentKind::Drums, true, 1)));
    CHECK_FALSE(isDrawableTrack(makeTrack(InstrumentKind::Drums, true, 1)));
}

TEST_CASE("singleStaffSlots: the three arrangements of one staff", "[slots]")
{
    CHECK(singleStaffSlots(7, NotationMode::Tab) == Slots{{7, 0, StaffKind::Tab}});
    CHECK(singleStaffSlots(7, NotationMode::Standard) == Slots{{7, 0, StaffKind::Standard}});
    CHECK(singleStaffSlots(7, NotationMode::Both) == Slots{{7, 0, StaffKind::Standard}, {7, 0, StaffKind::Tab}});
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
            for (const auto& sys : layout->systems)
            {
                const auto expected = staffSlotsFor(score, settings);
                REQUIRE(sys.staves.size() == expected.size());
                for (std::size_t i = 0; i < expected.size(); ++i)
                {
                    CHECK(sys.staves[i].kind == expected[i].kind);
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

TEST_CASE("A stringed track with two staves is still drawn from its first staff", "[slots][layout]")
{
    const auto score = makeScore();
    const FontMetrics metrics = FontMetrics::nominal();
    const auto layout = layoutScore(score, settingsFor(4, NotationMode::Both), metrics);
    REQUIRE(layout.has_value());
    REQUIRE(layout->ok());
    REQUIRE_FALSE(layout->systems.empty());
    const auto& staves = layout->systems.front().staves;
    REQUIRE(staves.size() == 2);
    CHECK(staves[0].kind == StaffKind::Standard);
    CHECK(staves[1].kind == StaffKind::Tab);
    CHECK(staves[0].trackIndex == 4);
    CHECK(staves[1].trackIndex == 4);
    CHECK(staves[0].staffIndex == 0);
    CHECK(staves[1].staffIndex == 0);
}

TEST_CASE("The layout still reports UnsupportedTrack for a track without strings and for a drum kit", "[slots][layout]")
{
    const auto score = makeScore();
    const FontMetrics metrics = FontMetrics::nominal();
    for (const int track : {0, 2, 3})
    {
        CAPTURE(track);
        const auto layout = layoutScore(score, settingsFor(track, NotationMode::Both), metrics);
        REQUIRE(layout.has_value());
        CHECK(layout->status == LayoutStatus::UnsupportedTrack);
    }
}
