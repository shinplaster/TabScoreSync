// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/BandAllocation.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

using namespace tss::core;
using Catch::Approx;

namespace
{

constexpr std::size_t idx(AboveBand band)
{
    return static_cast<std::size_t>(band);
}

} // namespace

TEST_CASE("Bands: rows that are not used take no room", "[layout][bands]")
{
    BandHeights heights{};
    heights[idx(AboveBand::Overlay)] = 1.5;
    const auto placement = stackBands(heights);
    CHECK(placement.total == Approx(1.5));
    CHECK(placement.top[idx(AboveBand::Overlay)] == 0.0);
    CHECK(placement.height[idx(AboveBand::Section)] == 0.0);
}

TEST_CASE("Bands: rows are stacked from the top in the order of the enumeration", "[layout][bands]")
{
    BandHeights heights{};
    heights[idx(AboveBand::Section)] = 1.9;
    heights[idx(AboveBand::Ending)] = 1.8;
    heights[idx(AboveBand::PalmMute)] = 1.3;
    heights[idx(AboveBand::Overlay)] = 2.2;
    const auto placement = stackBands(heights);

    CHECK(placement.top[idx(AboveBand::Section)] == Approx(0.0));
    CHECK(placement.top[idx(AboveBand::Ending)] == Approx(1.9));
    CHECK(placement.top[idx(AboveBand::PalmMute)] == Approx(3.7));
    CHECK(placement.top[idx(AboveBand::Overlay)] == Approx(5.0));
    CHECK(placement.total == Approx(7.2));
    CHECK(placement.height[idx(AboveBand::Overlay)] == Approx(2.2));

    // The overlay row is the one next to the staff: it ends where the staff starts.
    CHECK(placement.top[idx(AboveBand::Overlay)] + placement.height[idx(AboveBand::Overlay)] == Approx(placement.total));
}

TEST_CASE("Bands: bad heights count as zero", "[layout][bands]")
{
    BandHeights heights{};
    heights[idx(AboveBand::Section)] = -3.0;
    heights[idx(AboveBand::Tempo)] = std::numeric_limits<double>::quiet_NaN();
    heights[idx(AboveBand::Ending)] = std::numeric_limits<double>::infinity();
    heights[idx(AboveBand::FreeText)] = 1.0;
    const auto placement = stackBands(heights);
    CHECK(placement.total == Approx(1.0));
    CHECK(placement.top[idx(AboveBand::FreeText)] == 0.0);
}

TEST_CASE("Bands: a system needs the maximum of its bars", "[layout][bands]")
{
    BandHeights a{};
    BandHeights b{};
    a[idx(AboveBand::Overlay)] = 1.5;
    a[idx(AboveBand::Tempo)] = 1.7;
    b[idx(AboveBand::Overlay)] = 2.4;
    b[idx(AboveBand::Section)] = 1.9;
    mergeBandHeights(a, b);
    CHECK(a[idx(AboveBand::Overlay)] == Approx(2.4));
    CHECK(a[idx(AboveBand::Tempo)] == Approx(1.7));
    CHECK(a[idx(AboveBand::Section)] == Approx(1.9));
    CHECK(a[idx(AboveBand::Vibrato)] == 0.0);
}
