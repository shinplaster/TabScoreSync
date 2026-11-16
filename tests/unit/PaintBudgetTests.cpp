// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/PaintBudget.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace tss::core;

TEST_CASE("PaintBudget: at least one system is started, then until the time is used up", "[layout][paint]")
{
    const PaintBudget budget{20.0, 1};
    CHECK(budget.mayStart(0, 0.0));
    CHECK(budget.mayStart(0, 500.0)); // progress is guaranteed even when the first one is slow
    CHECK(budget.mayStart(1, 5.0));
    CHECK(budget.mayStart(3, 19.9));
    CHECK_FALSE(budget.mayStart(1, 20.0));
    CHECK_FALSE(budget.mayStart(5, 400.0));
}

TEST_CASE("PaintBudget: odd times count as used up", "[layout][paint]")
{
    const PaintBudget budget{20.0, 1};
    CHECK_FALSE(budget.mayStart(1, -1.0));
    CHECK_FALSE(budget.mayStart(1, std::nan("")));
    CHECK_FALSE(budget.mayStart(1, std::numeric_limits<double>::infinity()));
}

TEST_CASE("PaintBudget: a simulated screen of slow systems is rendered over several paints", "[layout][paint]")
{
    // 30 systems of 8 ms each: a paint of 20 ms renders 1 + ... until the time is used up (3 systems:
    // started at 0, 8 and 16 ms), so the screen needs 10 paints and never one that is much longer.
    const PaintBudget budget = kDefaultPaintBudget;
    int remaining = 30;
    int paints = 0;
    double longest = 0.0;
    while (remaining > 0 && paints < 100)
    {
        double elapsed = 0.0;
        int started = 0;
        while (remaining > 0 && budget.mayStart(started, elapsed))
        {
            elapsed += 8.0;
            ++started;
            --remaining;
        }
        longest = std::max(longest, elapsed);
        ++paints;
    }
    CHECK(remaining == 0);
    CHECK(paints == 10);
    CHECK(longest <= budget.budgetMs + 8.0);
}
