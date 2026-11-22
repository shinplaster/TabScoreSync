// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Phase 6b: the columns that the tracks of a layout share in a bar (the pure part, see MultiTrackLayoutTests for the layout).

#include "core/layout/SharedColumns.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <vector>

using namespace tss::core;
using Catch::Approx;

namespace
{

ColumnInput onset(int num, int den, double left = 0.5, double right = 0.5, double grace = 0.0)
{
    ColumnInput in;
    in.start = Rational(num, den);
    in.offsetPpq = 4.0 * static_cast<double>(num) / static_cast<double>(den);
    in.halfLeft = left;
    in.halfRight = right;
    in.graceWidth = grace;
    return in;
}

/** What the engine gives the onsets of one track alone (the formulas of finishMeasure, written out). */
std::vector<std::pair<double, double>> expectedSpaces(const TrackColumnsInput& track, double lengthPpq, const SpacingParams& p)
{
    std::vector<std::pair<double, double>> out;
    double natFlex = 0.0;
    for (std::size_t i = 0; i < track.onsets.size(); ++i)
    {
        const ColumnInput& o = track.onsets[i];
        double minSpace = 0.0;
        double duration = 0.0;
        if (i + 1 < track.onsets.size())
        {
            minSpace = o.halfRight + track.onsets[i + 1].halfLeft + p.onsetPad + track.onsets[i + 1].graceWidth;
            duration = track.onsets[i + 1].offsetPpq - o.offsetPpq;
        }
        else
        {
            minSpace = o.halfRight + p.endPad;
            duration = lengthPpq - o.offsetPpq;
        }
        duration = std::clamp(duration, 1.0 / 32.0, 16.0);
        const double relative = std::max(p.minRelativeSpace, 1.0 + p.spacePerOctave * approxLog2(duration));
        const double nat = std::max(minSpace, p.quarterSpace * relative);
        natFlex += nat;
        out.emplace_back(minSpace, nat);
    }
    if (natFlex < p.minBarFlex && !out.empty())
        out.back().second += p.minBarFlex - natFlex;
    return out;
}

} // namespace

TEST_CASE("SharedColumns: nothing in, nothing out", "[columns]")
{
    const auto none = buildSharedColumns({}, 4.0, SpacingParams{});
    CHECK(none.columns.empty());
    CHECK(none.columnOf.empty());
    const auto empty = buildSharedColumns({TrackColumnsInput{}, TrackColumnsInput{}}, 4.0, SpacingParams{});
    CHECK(empty.columns.empty());
    CHECK(empty.columnOf.size() == 2);
}

TEST_CASE("SharedColumns: one track gives the spaces of the engine", "[columns]")
{
    const SpacingParams params;
    TrackColumnsInput track;
    track.onsets = {onset(0, 1, 0.9, 0.6), onset(1, 8, 1.4, 0.7, 0.8), onset(1, 4), onset(3, 4, 0.5, 1.2), onset(7, 8)};
    const auto shared = buildSharedColumns({track}, 4.0, params);
    const auto expected = expectedSpaces(track, 4.0, params);
    REQUIRE(shared.columns.size() == track.onsets.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        CAPTURE(i);
        CHECK(shared.columnOf[0][i] == i);
        CHECK(shared.columns[i].minSpace == expected[i].first);
        CHECK(shared.columns[i].natSpace == expected[i].second);
    }
    double nat = 0.0;
    double min = 0.0;
    for (const auto& e : expected)
    {
        min += e.first;
        nat += e.second;
    }
    CHECK(shared.natFlex == nat);
    CHECK(shared.minFlex == min);
}

TEST_CASE("SharedColumns: the union of the onsets, in order", "[columns]")
{
    // A: quarters and an eighth; B: triplet eighths. They share the 0 and the 1/2.
    TrackColumnsInput a;
    a.onsets = {onset(0, 1), onset(1, 4), onset(1, 2)};
    TrackColumnsInput b;
    b.onsets = {onset(0, 1), onset(1, 3), onset(1, 2)};
    const auto shared = buildSharedColumns({a, b}, 4.0, SpacingParams{});
    REQUIRE(shared.columns.size() == 4);
    CHECK(shared.columns[0].start == Rational(0, 1));
    CHECK(shared.columns[1].start == Rational(1, 4));
    CHECK(shared.columns[2].start == Rational(1, 3));
    CHECK(shared.columns[3].start == Rational(1, 2));
    CHECK(shared.columnOf[0] == std::vector<std::size_t>{0, 1, 3});
    CHECK(shared.columnOf[1] == std::vector<std::size_t>{0, 2, 3});
    CHECK(shared.columns[2].offsetPpq == Approx(4.0 / 3.0));

    // The order of the tracks does not change the columns.
    const auto swapped = buildSharedColumns({b, a}, 4.0, SpacingParams{});
    REQUIRE(swapped.columns.size() == 4);
    for (std::size_t c = 0; c < 4; ++c)
    {
        CHECK(swapped.columns[c].start == shared.columns[c].start);
        CHECK(swapped.columns[c].minSpace == shared.columns[c].minSpace);
        CHECK(swapped.columns[c].natSpace == shared.columns[c].natSpace);
    }
    CHECK(swapped.columnOf[0] == shared.columnOf[1]);
    CHECK(swapped.columnOf[1] == shared.columnOf[0]);
}

TEST_CASE("SharedColumns: a column has the largest room of its members", "[columns]")
{
    TrackColumnsInput a;
    a.onsets = {onset(0, 1, 0.5, 0.5), onset(1, 2, 0.4, 0.4, 0.0)};
    TrackColumnsInput b;
    b.onsets = {onset(0, 1, 0.9, 1.3), onset(1, 2, 1.1, 0.2, 0.7)};
    const auto shared = buildSharedColumns({a, b}, 4.0, SpacingParams{});
    REQUIRE(shared.columns.size() == 2);
    CHECK(shared.columns[0].halfLeft == 0.9);
    CHECK(shared.columns[0].halfRight == 1.3);
    CHECK(shared.columns[1].halfLeft == 1.1);
    CHECK(shared.columns[1].graceWidth == 0.7);
    const SpacingParams p;
    CHECK(shared.columns[0].minSpace == Approx(1.3 + 1.1 + p.onsetPad + 0.7));
    CHECK(shared.columns[1].minSpace == Approx(0.4 + p.endPad));
}

TEST_CASE("SharedColumns: between two onsets of a track the columns take at least what the track alone would", "[columns]")
{
    const SpacingParams params;
    TrackColumnsInput a;
    a.onsets = {onset(0, 1, 0.7, 1.0), onset(1, 2, 2.0, 0.8, 1.0), onset(3, 4)};
    TrackColumnsInput b;
    b.onsets = {onset(0, 1), onset(1, 8, 0.6, 0.6), onset(1, 4, 0.6, 0.9), onset(3, 8), onset(1, 2, 0.5, 0.5), onset(5, 8), onset(3, 4)};
    TrackColumnsInput c;
    c.onsets = {onset(0, 1, 1.5, 0.5), onset(1, 6, 0.5, 2.0), onset(2, 3, 0.5, 0.5)};
    const std::vector<TrackColumnsInput> tracks{a, b, c};
    const auto shared = buildSharedColumns(tracks, 4.0, params);
    for (std::size_t t = 0; t < tracks.size(); ++t)
    {
        const auto alone = expectedSpaces(tracks[t], 4.0, params);
        for (std::size_t o = 0; o < tracks[t].onsets.size(); ++o)
        {
            const std::size_t from = shared.columnOf[t][o];
            const std::size_t to = o + 1 < tracks[t].onsets.size() ? shared.columnOf[t][o + 1] : shared.columns.size();
            double min = 0.0;
            double nat = 0.0;
            for (std::size_t col = from; col < to; ++col)
            {
                min += shared.columns[col].minSpace;
                nat += shared.columns[col].natSpace;
            }
            CAPTURE(t, o);
            CHECK(min >= alone[o].first - 1.0e-9);
            CHECK(nat >= min - 1.0e-9);
        }
    }
    // Every column has room (the minimum is positive and the natural space is never less).
    for (const auto& column : shared.columns)
    {
        CHECK(column.minSpace > 0.0);
        CHECK(column.natSpace >= column.minSpace);
    }
}

TEST_CASE("SharedColumns: two dynamics of a track are kept apart", "[columns]")
{
    SpacingParams params;
    TrackColumnsInput a;
    a.onsets = {onset(0, 1), onset(1, 4), onset(1, 2)};
    a.pairs = {{0, 1, 5.0}};
    const auto adjacent = buildSharedColumns({a}, 4.0, params);
    CHECK(adjacent.columns[0].minSpace == 5.0);

    // Another track has columns in between: the distance is met by the spaces of the columns between the two.
    TrackColumnsInput b;
    b.onsets = {onset(0, 1), onset(1, 8), onset(1, 4)};
    TrackColumnsInput c;
    c.onsets = {onset(0, 1), onset(1, 4)};
    c.pairs = {{0, 1, 9.0}};
    const auto shared = buildSharedColumns({b, c}, 4.0, params);
    REQUIRE(shared.columns.size() == 3);
    CHECK(shared.columns[0].minSpace + shared.columns[1].minSpace >= 9.0 - 1.0e-9);
    // A pair that is already met changes nothing.
    TrackColumnsInput d = c;
    d.pairs = {{0, 1, 0.1}};
    const auto met = buildSharedColumns({b, d}, 4.0, params);
    const auto none = buildSharedColumns({b, c}, 4.0, params);
    CHECK(met.columns[0].minSpace + met.columns[1].minSpace < none.columns[0].minSpace + none.columns[1].minSpace);
    // A pair that names a missing onset or runs backwards is ignored.
    TrackColumnsInput e = c;
    e.pairs = {{0, 7, 9.0}, {1, 0, 9.0}};
    const auto ignored = buildSharedColumns({b, e}, 4.0, params);
    CHECK(ignored.columns[0].minSpace == met.columns[0].minSpace);
}

TEST_CASE("SharedColumns: a bar is never narrower than kMinBarFlex", "[columns]")
{
    SpacingParams params;
    TrackColumnsInput a;
    a.onsets = {onset(0, 1)}; // a whole bar rest
    const auto shared = buildSharedColumns({a}, 1.0, params);
    CHECK(shared.natFlex == params.minBarFlex);
    REQUIRE(shared.columns.size() == 1);
    CHECK(shared.columns[0].natSpace == params.minBarFlex);
    CHECK(shared.minFlex < shared.natFlex);
}
