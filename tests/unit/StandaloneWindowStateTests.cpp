// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/StandaloneWindowState.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core;

TEST_CASE("The restored bounds are read from the window state of a maximised window", "[standalone][window]")
{
    const auto bounds = restoredWindowBounds("fs 120 80 1172 700");
    REQUIRE(bounds.has_value());
    CHECK(*bounds == WindowBounds{120, 80, 1172, 700});
}

TEST_CASE("The restored bounds are read from the window state of a window that is not maximised",
          "[standalone][window]")
{
    const auto bounds = restoredWindowBounds("120 80 1172 700");
    REQUIRE(bounds.has_value());
    CHECK(*bounds == WindowBounds{120, 80, 1172, 700});
}

TEST_CASE("The restored bounds keep negative positions and ignore what follows the four numbers",
          "[standalone][window]")
{
    // A window on a display left of the primary one has a negative x; JUCE on Linux appends the frame size.
    const auto bounds = restoredWindowBounds("fs -1800 -20 1172 700 frame 30 1 1 1");
    REQUIRE(bounds.has_value());
    CHECK(*bounds == WindowBounds{-1800, -20, 1172, 700});
    CHECK(restoredWindowBounds("  FS   10  20  300  400  ") == WindowBounds{10, 20, 300, 400});
}

TEST_CASE("A window state without four whole numbers gives no bounds", "[standalone][window]")
{
    CHECK_FALSE(restoredWindowBounds("").has_value());
    CHECK_FALSE(restoredWindowBounds("fs").has_value());
    CHECK_FALSE(restoredWindowBounds("fs 10 20 300").has_value());
    CHECK_FALSE(restoredWindowBounds("10 20 300").has_value());
    CHECK_FALSE(restoredWindowBounds("10 20 abc 400").has_value());
    CHECK_FALSE(restoredWindowBounds("10.5 20 300 400").has_value());
    CHECK_FALSE(restoredWindowBounds("10 20 300 400x").has_value());
    CHECK_FALSE(restoredWindowBounds("- 20 300 400").has_value());
    CHECK_FALSE(restoredWindowBounds("10 20 99999999999 400").has_value()); // out of the int range
}

TEST_CASE("A window state with an empty size gives no bounds", "[standalone][window]")
{
    CHECK_FALSE(restoredWindowBounds("10 20 0 400").has_value());
    CHECK_FALSE(restoredWindowBounds("10 20 300 0").has_value());
    CHECK_FALSE(restoredWindowBounds("10 20 -300 400").has_value());
}

TEST_CASE("A minimised window counts as maximised when it was maximised before", "[standalone][window]")
{
    CHECK(windowWasMaximised(true, false, false));
    CHECK_FALSE(windowWasMaximised(false, false, true)); // restored since it was last seen maximised
    CHECK(windowWasMaximised(false, true, true));
    CHECK_FALSE(windowWasMaximised(false, true, false));
}
