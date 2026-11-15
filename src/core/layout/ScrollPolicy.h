// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <optional>

namespace tss::core
{

/** How the view follows the cursor vertically. Not persisted in Phase 3a. */
enum class AutoScrollMode
{
    /** Jump so that the cursor's system is at the top when it nears the bottom or leaves the view. */
    Page,
    /** Keep the cursor's system around the vertical centre of the view, moving a little at a time. */
    Smooth
};

/** The visible part of the page and the system that holds the cursor (all in page y). */
struct ScrollGeometry
{
    double viewTop = 0.0;
    double viewHeight = 0.0;
    double contentHeight = 0.0;
    double systemTop = 0.0;
    double systemBottom = 0.0;
};

/** Space kept above a system that was scrolled to the top of the view. */
inline constexpr double kPageScrollTopMargin = 8.0;

/**
 * The scroll position (view top) that auto-scroll wants, or std::nullopt when the view should stay.
 *
 * Page: scroll when the system starts above the view or ends within half a system height of the bottom
 * edge (or beyond it); the target puts the system at the top (minus kPageScrollTopMargin). No scroll
 * when the target is within 1 px of the current position, so a view too short to show the system
 * comfortably does not keep re-triggering.
 *
 * Smooth: the target puts the system's centre in the middle of the view. It depends only on the
 * system, never on the position inside it, so the view does not move while the cursor stays in one
 * system. No scroll when within 0.5 px.
 *
 * Both targets are clamped to [0, max(0, contentHeight - viewHeight)].
 */
std::optional<double> autoScrollTarget(AutoScrollMode mode, const ScrollGeometry& geometry) noexcept;

/**
 * Like the Page branch of autoScrollTarget() but without the "near the bottom" test: the target that
 * puts the system at the top, or std::nullopt when the view is already there (within 1 px) or the
 * geometry is unusable. Used when auto-scroll resumes (Back to cursor).
 */
std::optional<double> forcedPageTarget(const ScrollGeometry& geometry) noexcept;

/**
 * One animation step towards `target`: an exponential approach with the time constant
 * `timeConstantSeconds`, independent of the frame rate. Snaps onto the target when closer than half a
 * pixel. dt <= 0 or NaN returns `current`.
 */
double smoothScrollStep(double current, double target, double dtSeconds, double timeConstantSeconds = 0.12) noexcept;

} // namespace tss::core
