// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

namespace tss::core
{

/**
 * How long one paint of the score may keep rendering systems that are not cached yet. A system image can
 * be expensive (text in a script the system has to search a font for), and a screen can show many
 * systems at once (a small zoom): rendering all of them in one paint could block the message thread for
 * seconds. The canvas therefore renders systems one after the other until the budget is used up, leaves
 * the rest blank, and paints again for the rest.
 */
struct PaintBudget
{
    /** Time after which no further system is started in one paint (milliseconds). */
    double budgetMs = 20.0;
    /** At least this many systems are started in every paint, so that painting always makes progress. */
    int minimumStarts = 1;

    /**
     * Whether another system may be started: `startedSoFar` systems were started in this paint and
     * `elapsedMs` have passed since it began. A NaN or negative time counts as used up (safe side).
     */
    bool mayStart(int startedSoFar, double elapsedMs) const noexcept
    {
        if (startedSoFar < minimumStarts)
            return true;
        return elapsedMs >= 0.0 && elapsedMs < budgetMs; // false for NaN
    }
};

inline constexpr PaintBudget kDefaultPaintBudget{};

} // namespace tss::core
