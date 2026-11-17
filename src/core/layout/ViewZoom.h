// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <array>
#include <cstddef>
#include <optional>

namespace tss::core
{

/**
 * The zoom of the score view (1.0 = 100%): the steps of the zoom control and the pure logic behind the
 * buttons, the menu and Ctrl+wheel. The user interface offers 0.5 to 3.0 even though LayoutSettings
 * accepts a wider range (0.25 to 8): below 50% the text is unreadable, and above 300% a page of a big
 * score is huge for no use.
 */
inline constexpr double kMinViewZoom = 0.5;
inline constexpr double kMaxViewZoom = 3.0;
inline constexpr double kDefaultViewZoom = 1.0;

/** The zoom levels in percent, ascending. All of them are exact in binary when divided by 100. */
inline constexpr std::array<int, 8> kZoomPercentSteps{50, 75, 100, 125, 150, 200, 250, 300};

/** The zoom of step `index` (clamped into the table). */
double zoomOfStep(std::size_t index) noexcept;

/**
 * `zoom` forced into [kMinViewZoom, kMaxViewZoom]: NaN gives kDefaultViewZoom, +-infinity is clamped to the limits.
 * (The state reader maps text that is not a finite number to the default before it gets here.)
 */
double clampViewZoom(double zoom) noexcept;

/** The zoom as a whole percentage, e.g. 125 for 1.25 (of the clamped value). */
int zoomPercent(double zoom) noexcept;

/**
 * The next step in `direction` (> 0 zoom in, < 0 zoom out; 0 gives the clamped zoom itself): the smallest step
 * above the current zoom, or the largest below it. From a zoom that is not on a step (a restored 1.1) this is
 * the nearest step in that direction. std::nullopt when there is none (at the end of the table).
 */
std::optional<double> steppedZoom(double zoom, int direction) noexcept;

/** The index of the step that equals `zoom` (within 0.5%), or std::nullopt for a zoom between two steps. */
std::optional<std::size_t> exactZoomStep(double zoom) noexcept;

/**
 * Turns the vertical wheel movement of Ctrl+wheel into whole zoom steps. The movements add up until they reach
 * kThreshold (one notch of a mouse wheel is about 0.23 in JUCE on Windows, so it is one step; a smooth or
 * precise wheel that sends many small movements adds them up until the threshold). When a step is made the
 * remainder is dropped, a change of direction starts again from zero, and so does a pause of kIdleSeconds.
 * The caller passes the time (a monotonic clock in seconds), which keeps this class free of clocks.
 */
class WheelZoomAccumulator
{
public:
    /** Movement that makes one step. */
    static constexpr double kThreshold = 0.2;
    /** Most steps one event can make (a broken device could send huge values). */
    static constexpr int kMaxStepsPerEvent = 3;
    /** A pause this long forgets the movement that has not made a step yet. */
    static constexpr double kIdleSeconds = 0.4;

    /**
     * Adds a wheel movement at time `nowSeconds` (positive = wheel forwards = zoom in); returns the steps to
     * take (negative = out). Non-finite movements are ignored.
     */
    int add(double deltaY, double nowSeconds) noexcept;
    void reset() noexcept
    {
        accumulated = 0.0;
    }

private:
    double accumulated = 0.0;
    double lastSeconds = 0.0;
};

} // namespace tss::core
