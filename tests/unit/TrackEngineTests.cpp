// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 6b, part 1: a list of tracks in the settings, the per-track engine and its limits. The layout of one track must be the
// same whichever way the request is spelled.

#include "TestSupport.h"

#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutDump.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/StaffSlots.h"
#include "core/layout/StandardStaff.h"
#include "core/layout/TrackBudget.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace tss::test;

namespace
{

const FontMetrics kMetrics = FontMetrics::nominal();

std::string dumpFor(const ScoreModel& score, const LayoutSettings& settings)
{
    const auto layout = layoutScore(score, settings, kMetrics);
    REQUIRE(layout.has_value());
    return dumpLayout(*layout);
}

} // namespace

TEST_CASE("layoutScore: a list of one track lays out exactly like the legacy form", "[layout][tracks][fixture]")
{
    for (const std::string name : {"simple_44", "staff", "multitrack", "piano_grand", "band", "notation", "techniques", "effects",
                                   "tempo", "repeats"})
    {
        auto loaded = loadFixture(name);
        REQUIRE(loaded.ok());
        const ScoreModel& score = *loaded.score;
        std::vector<int> tracks{firstTabTrackIndex(score)};
        if (name == "band")
            tracks = {0, 1, 3}; // guitar, bass, piano (2 is the drum kit)
        for (const int track : tracks)
            for (const NotationMode mode : {NotationMode::Tab, NotationMode::Standard, NotationMode::Both})
                for (const LayoutMode layoutMode : {LayoutMode::Page, LayoutMode::Horizontal})
                {
                    CAPTURE(name, track, static_cast<int>(mode), static_cast<int>(layoutMode));
                    LayoutSettings legacy;
                    legacy.trackIndex = track;
                    legacy.notation = mode;
                    legacy.mode = layoutMode;
                    LayoutSettings listed;
                    listed.mode = layoutMode;
                    listed.tracks.push({track, mode});
                    REQUIRE(listed.tracks.size() == 1);

                    const auto a = layoutScore(score, legacy, kMetrics);
                    const auto b = layoutScore(score, listed, kMetrics);
                    REQUIRE(a.has_value());
                    REQUIRE(b.has_value());
                    CHECK(dumpLayout(*a) == dumpLayout(*b));
                    CHECK(a->shownTracks == std::vector<int>{track});
                    CHECK(b->shownTracks == std::vector<int>{track});
                    CHECK(b->trackIndex == track);
                    // The cache key of the two spellings is one.
                    CHECK(listed.normalized() == legacy.normalized());
                }
    }
}

TEST_CASE("layoutScore: the status of a list of tracks", "[layout][tracks][fixture]")
{
    auto loaded = loadFixture("band"); // 0 guitar, 1 bass, 2 drums, 3 piano
    REQUIRE(loaded.ok());
    ScoreModel score = *loaded.score;
    score.tracks[2].staves.clear(); // (the drum kit is drawn; a track without a staff is what cannot be)

    const auto statusOf = [&](std::initializer_list<TrackView> views)
    {
        LayoutSettings settings;
        for (const TrackView& view : views)
            settings.tracks.push(view);
        const auto layout = layoutScore(score, settings, kMetrics);
        REQUIRE(layout.has_value());
        return layout->status;
    };
    CHECK(statusOf({{2, NotationMode::Tab}}) == LayoutStatus::UnsupportedTrack);
    CHECK(statusOf({{2, NotationMode::Tab}, {2, NotationMode::Standard}}) == LayoutStatus::UnsupportedTrack);
    CHECK(statusOf({{99, NotationMode::Tab}}) == LayoutStatus::InvalidTrack);
    CHECK(statusOf({{2, NotationMode::Tab}, {99, NotationMode::Tab}}) == LayoutStatus::InvalidTrack);
    CHECK(statusOf({{2, NotationMode::Tab}, {-1, NotationMode::Tab}}) == LayoutStatus::InvalidTrack);
    // What cannot be drawn is left out and the rest is drawn.
    CHECK(statusOf({{2, NotationMode::Tab}, {99, NotationMode::Tab}, {1, NotationMode::Tab}}) == LayoutStatus::Ok);

    LayoutSettings settings;
    settings.tracks.push({3, NotationMode::Tab});
    settings.tracks.push({2, NotationMode::Tab});
    settings.tracks.push({1, NotationMode::Both});
    const auto layout = layoutScore(score, settings, kMetrics);
    REQUIRE(layout.has_value());
    REQUIRE(layout->ok());
    // The track without a staff (here the drum kit with its staff taken away) is left out; the two tracks that are drawn are in score order.
    CHECK(layout->trackIndex == 1);
    CHECK(layout->shownTracks == std::vector<int>{1, 3});
}

TEST_CASE("TextRole::TrackName has a name in the dump", "[layout][tracks]")
{
    LayoutResult layout;
    SystemLayout system;
    Text text;
    text.utf8 = "Gtr";
    text.x = 12.0f;
    text.y = 34.0f;
    text.size = 11.0f;
    text.role = TextRole::TrackName;
    text.align = TextAlign::Right;
    system.primitives.emplace_back(text);
    layout.systems.push_back(std::move(system));
    const std::string dump = dumpLayout(layout);
    CHECK(dump.find("T trackname right 12.00 34.00 size11.00 \"Gtr\"") != std::string::npos);
}

TEST_CASE("budgetFor(1) is the constants of the engine", "[layout][tracks]")
{
    static_assert(budgetFor(1) == TrackBudget{});
    static_assert(budgetFor(0) == TrackBudget{});
    static_assert(budgetFor(1).onsetsPerBar == kMaxLayoutOnsetsPerBar);
    static_assert(budgetFor(1).graceMarks == kMaxBarGraceMarks);
    static_assert(budgetFor(1).decorations == kMaxBarDecorationPrimitives);
    static_assert(budgetFor(1).stdBeats == kMaxStdBeatsPerBar);
    static_assert(budgetFor(1).stdNotes == kMaxStdNotesPerBar);
    static_assert(budgetFor(1).stdCurves == kMaxStdCurvesPerBar);
    CHECK(budgetFor(1) == TrackBudget{});
}

TEST_CASE("budgetFor(N) shares the limits of a bar between the tracks", "[layout][tracks]")
{
    static_assert(trackBudgetDivisor(1) == 1);
    static_assert(trackBudgetDivisor(2) == 3);
    static_assert(trackBudgetDivisor(8) == 9);
    // Eight tracks: 1024 / 9 = 113 onsets of a bar each (the figure of the design).
    CHECK(budgetFor(8).onsetsPerBar == 113);
    CHECK(budgetFor(2).onsetsPerBar == kMaxLayoutOnsetsPerBar / 3);

    TrackBudget previous = budgetFor(1);
    for (std::size_t n = 2; n <= kMaxShownTracks; ++n)
    {
        const TrackBudget budget = budgetFor(n);
        CAPTURE(n);
        CHECK(budget.onsetsPerBar < previous.onsetsPerBar);
        CHECK(budget.decorations <= previous.decorations);
        CHECK(budget.stdBeats <= previous.stdBeats);
        CHECK(budget.stdNotes <= previous.stdNotes);
        CHECK(budget.stdCurves <= previous.stdCurves);
        CHECK(budget.graceMarks <= previous.graceMarks);
        CHECK(budget.onsetsPerBar >= 1);
        CHECK(budget.graceMarks >= 1);
        CHECK(budget.decorations >= 1);
        CHECK(budget.stdBeats >= 1);
        CHECK(budget.stdNotes >= 1);
        CHECK(budget.stdCurves >= 1);
        previous = budget;
    }
}
