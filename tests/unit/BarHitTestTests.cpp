// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/BarHitTest.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace tss::core;

namespace
{

/** Two systems: bars 0..2 at y 100..200 (x 60..360, 100 wide each), bars 3..4 at y 260..360. */
LayoutResult twoSystems()
{
    LayoutResult layout;
    layout.status = LayoutStatus::Ok;
    layout.systems.resize(2);

    auto fill = [](SystemLayout& system, float top, int firstBar, int count)
    {
        system.bounds = RectF{0.0f, top, 400.0f, 100.0f};
        for (int i = 0; i < count; ++i)
        {
            BarLayout bar;
            bar.masterBarIndex = firstBar + i;
            bar.rect = RectF{60.0f + 100.0f * static_cast<float>(i), top + 20.0f, 100.0f, 60.0f};
            bar.endX = bar.rect.right();
            system.bars.push_back(bar);
        }
    };
    fill(layout.systems[0], 100.0f, 0, 3);
    fill(layout.systems[1], 260.0f, 3, 2);
    return layout;
}

} // namespace

TEST_CASE("hitTestBar finds the bar under a point", "[layout][hittest]")
{
    const auto layout = twoSystems();
    CHECK(hitTestBar(layout, 70.0f, 150.0f) == 0);
    CHECK(hitTestBar(layout, 170.0f, 150.0f) == 1);
    CHECK(hitTestBar(layout, 359.0f, 150.0f) == 2);
    CHECK(hitTestBar(layout, 100.0f, 280.0f) == 3);
    CHECK(hitTestBar(layout, 250.0f, 359.0f) == 4);
}

TEST_CASE("hitTestBar counts the whole band of the system, not only the bar rectangle", "[layout][hittest]")
{
    const auto layout = twoSystems();
    // Above the staff (section and tempo rows) and below the bar rectangle, but inside the system band.
    CHECK(hitTestBar(layout, 170.0f, 101.0f) == 1);
    CHECK(hitTestBar(layout, 170.0f, 199.0f) == 1);
}

TEST_CASE("hitTestBar uses the left edge inclusively and the right bar line exclusively", "[layout][hittest]")
{
    const auto layout = twoSystems();
    CHECK(hitTestBar(layout, 60.0f, 150.0f) == 0);
    CHECK(hitTestBar(layout, 160.0f, 150.0f) == 1);
    CHECK(hitTestBar(layout, 159.99f, 150.0f) == 0);
    CHECK_FALSE(hitTestBar(layout, 360.0f, 150.0f).has_value());
    CHECK(hitTestBar(layout, 100.0f, 100.0f) == 0); // top edge of the band is inside
    CHECK_FALSE(hitTestBar(layout, 100.0f, 200.0f).has_value()); // bottom edge is outside
}

TEST_CASE("hitTestBar finds nothing outside the bars", "[layout][hittest]")
{
    const auto layout = twoSystems();
    CHECK_FALSE(hitTestBar(layout, 30.0f, 150.0f).has_value());   // the clef area before the first bar
    CHECK_FALSE(hitTestBar(layout, 380.0f, 150.0f).has_value());  // right of the last bar
    CHECK_FALSE(hitTestBar(layout, 100.0f, 230.0f).has_value());  // gap between the systems
    CHECK_FALSE(hitTestBar(layout, 100.0f, 50.0f).has_value());   // above the page content
    CHECK_FALSE(hitTestBar(layout, 100.0f, 900.0f).has_value());  // below the last system
    CHECK_FALSE(hitTestBar(layout, 350.0f, 300.0f).has_value());  // right of the last bar of a short system
    CHECK_FALSE(hitTestBar(layout, -5.0f, -5.0f).has_value());
}

TEST_CASE("hitTestBar ignores unusable layouts and coordinates", "[layout][hittest]")
{
    constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
    constexpr float kInf = std::numeric_limits<float>::infinity();
    auto layout = twoSystems();
    CHECK_FALSE(hitTestBar(layout, kNan, 150.0f).has_value());
    CHECK_FALSE(hitTestBar(layout, 100.0f, kNan).has_value());
    CHECK_FALSE(hitTestBar(layout, kInf, 150.0f).has_value());
    CHECK_FALSE(hitTestBar(layout, 100.0f, -kInf).has_value());

    CHECK_FALSE(hitTestBar(LayoutResult{}, 100.0f, 150.0f).has_value()); // no systems

    layout.status = LayoutStatus::UnsupportedTrack;
    CHECK_FALSE(hitTestBar(layout, 100.0f, 150.0f).has_value());

    // A system without bars (nothing to hit).
    LayoutResult empty;
    empty.systems.resize(1);
    empty.systems[0].bounds = RectF{0.0f, 0.0f, 100.0f, 100.0f};
    CHECK_FALSE(hitTestBar(empty, 50.0f, 50.0f).has_value());
}

namespace
{

/** A row of three segments side by side (x 0..260, 260..560, 560..760), one band y 20..120, bars 100 wide from x 60. */
LayoutResult threeSegments()
{
    LayoutResult layout;
    layout.status = LayoutStatus::Ok;
    layout.mode = LayoutMode::Horizontal;
    layout.systems.resize(3);
    const float lefts[] = {0.0f, 260.0f, 560.0f};
    const float rights[] = {260.0f, 560.0f, 760.0f};
    const int firstBars[] = {0, 2, 5};
    const int counts[] = {2, 3, 2};
    for (int s = 0; s < 3; ++s)
    {
        auto& system = layout.systems[static_cast<std::size_t>(s)];
        system.bounds = RectF{lefts[s], 20.0f, rights[s] - lefts[s], 100.0f};
        float x = s == 0 ? 60.0f : lefts[s];
        for (int i = 0; i < counts[s]; ++i)
        {
            BarLayout bar;
            bar.masterBarIndex = firstBars[s] + i;
            bar.rect = RectF{x, 40.0f, 100.0f, 60.0f};
            bar.endX = bar.rect.right();
            system.bars.push_back(bar);
            x += 100.0f;
        }
    }
    return layout;
}

} // namespace

TEST_CASE("hitTestBar finds the bar of a row across its segments", "[layout][hittest][row]")
{
    const auto layout = threeSegments();
    CHECK(hitTestBar(layout, 100.0f, 60.0f) == 0);
    CHECK(hitTestBar(layout, 200.0f, 60.0f) == 1);
    CHECK(hitTestBar(layout, 260.0f, 60.0f) == 2); // the first bar of the second segment starts at its edge
    CHECK(hitTestBar(layout, 559.0f, 60.0f) == 4);
    CHECK(hitTestBar(layout, 560.0f, 60.0f) == 5);
    CHECK(hitTestBar(layout, 759.0f, 119.0f) == 6);

    // The header, the margin at the end, and everything outside of the band.
    CHECK_FALSE(hitTestBar(layout, 30.0f, 60.0f).has_value());
    CHECK_FALSE(hitTestBar(layout, 760.0f, 60.0f).has_value());
    CHECK_FALSE(hitTestBar(layout, 900.0f, 60.0f).has_value());
    CHECK_FALSE(hitTestBar(layout, -1.0f, 60.0f).has_value());
    CHECK_FALSE(hitTestBar(layout, 300.0f, 19.0f).has_value());
    CHECK_FALSE(hitTestBar(layout, 300.0f, 120.0f).has_value());
    CHECK_FALSE(hitTestBar(layout, std::numeric_limits<float>::quiet_NaN(), 60.0f).has_value());
}

TEST_CASE("nearestBarAtEdge snaps a dragged marker to the nearest bar line", "[layout][hittest][repeat]")
{
    const auto layout = twoSystems();
    // Start marker (left edges at 60, 160, 260 in the first system).
    CHECK(nearestBarAtEdge(layout, 70.0f, 150.0f, BarEdge::Left) == 0);
    CHECK(nearestBarAtEdge(layout, 140.0f, 150.0f, BarEdge::Left) == 1);
    CHECK(nearestBarAtEdge(layout, 395.0f, 150.0f, BarEdge::Left) == 2);
    // End marker (right edges at 160, 260, 360).
    CHECK(nearestBarAtEdge(layout, 70.0f, 150.0f, BarEdge::Right) == 0);
    CHECK(nearestBarAtEdge(layout, 330.0f, 150.0f, BarEdge::Right) == 2);
    // Between the systems or outside them: the nearest system by y.
    CHECK(nearestBarAtEdge(layout, 170.0f, 220.0f, BarEdge::Left) == 1);
    CHECK(nearestBarAtEdge(layout, 170.0f, 250.0f, BarEdge::Left) == 4);
    CHECK(nearestBarAtEdge(layout, 70.0f, 900.0f, BarEdge::Left) == 3);
    CHECK(nearestBarAtEdge(layout, 70.0f, -50.0f, BarEdge::Right) == 0);
    // Unusable input.
    CHECK_FALSE(nearestBarAtEdge(layout, std::numeric_limits<float>::quiet_NaN(), 150.0f, BarEdge::Left).has_value());
    CHECK_FALSE(nearestBarAtEdge(LayoutResult{}, 70.0f, 150.0f, BarEdge::Left).has_value());
}
