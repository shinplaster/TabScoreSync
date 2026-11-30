// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/ScrollPolicy.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

namespace
{

double clampTarget(double target, const ScrollGeometry& g) noexcept
{
    const double maxTop = std::max(0.0, g.contentHeight - g.viewHeight);
    return std::clamp(target, 0.0, maxTop);
}

bool usable(const ScrollGeometry& g) noexcept
{
    return std::isfinite(g.viewTop) && std::isfinite(g.viewHeight) && std::isfinite(g.contentHeight) &&
           std::isfinite(g.systemTop) && std::isfinite(g.systemBottom) && g.viewHeight > 0.0 &&
           g.systemBottom >= g.systemTop;
}

double clampTargetX(double target, const HorizontalScrollGeometry& g) noexcept
{
    const double maxLeft = std::max(0.0, g.contentWidth - g.viewWidth);
    return std::clamp(snapRowScrollX(target, g.headerWidth, effectivePinnedHeaderWidth(g.pinnedHeaderWidth, g.viewWidth)), 0.0,
                      maxLeft);
}

bool usableX(const HorizontalScrollGeometry& g) noexcept
{
    return std::isfinite(g.viewLeft) && std::isfinite(g.viewWidth) && std::isfinite(g.contentWidth) &&
           std::isfinite(g.barLeft) && std::isfinite(g.barRight) && std::isfinite(g.cursorX) &&
           std::isfinite(g.pinnedHeaderWidth) && g.viewWidth > 0.0 && g.barRight >= g.barLeft;
}

double headerOf(const HorizontalScrollGeometry& g) noexcept
{
    return effectivePinnedHeaderWidth(g.pinnedHeaderWidth, g.viewWidth);
}

/**
 * The x that a page turn puts at the left of the usable part of the view: the left edge of the cursor's bar, or, when
 * that bar does not fit into the usable part (a dense bar at a high zoom), the cursor itself: such a bar is paged
 * through by the cursor, so that the cursor never runs off the right edge inside it.
 */
double pageAnchorX(const HorizontalScrollGeometry& g) noexcept
{
    const double usableWidth = g.viewWidth - headerOf(g);
    const bool fits = (g.barRight - g.barLeft) + kRowScrollLeftPadding <= usableWidth;
    return fits ? g.barLeft : std::max(g.barLeft, g.cursorX);
}

} // namespace

double effectivePinnedHeaderWidth(double headerWidth, double viewWidth) noexcept
{
    if (!std::isfinite(headerWidth) || !std::isfinite(viewWidth) || !(headerWidth > 0.0) || !(viewWidth > 0.0))
        return 0.0;
    return std::min(headerWidth, 0.5 * viewWidth);
}

double snapRowScrollX(double target, double headerWidth, double pinnedStrip) noexcept
{
    if (std::isfinite(headerWidth) && std::isfinite(pinnedStrip) && headerWidth > 0.0 && pinnedStrip > 0.0 &&
        target < (headerWidth - pinnedStrip) + kRowScrollLeftPadding)
        return 0.0;
    return target;
}

std::optional<double> autoScrollTarget(AutoScrollMode mode, const ScrollGeometry& g) noexcept
{
    if (!usable(g))
        return std::nullopt;

    if (mode == AutoScrollMode::Page)
    {
        const double systemHeight = g.systemBottom - g.systemTop;
        const double viewBottom = g.viewTop + g.viewHeight;
        const bool aboveView = g.systemTop < g.viewTop;
        const bool nearBottom = g.systemBottom > viewBottom - 0.5 * systemHeight;
        if (!aboveView && !nearBottom)
            return std::nullopt;

        const double target = clampTarget(g.systemTop - kPageScrollTopMargin, g);
        if (std::abs(target - g.viewTop) <= 1.0)
            return std::nullopt;
        return target;
    }

    // A system taller than the view (several tracks) cannot be centred: its middle would be in the middle
    // of the view and both its ends out of it. It is put at the top, like a page turn does, so that the
    // cursor's system starts where the eye is.
    const bool taller = (g.systemBottom - g.systemTop) > g.viewHeight;
    const double centre = 0.5 * (g.systemTop + g.systemBottom);
    const double target = clampTarget(taller ? g.systemTop - kPageScrollTopMargin : centre - 0.5 * g.viewHeight, g);
    if (std::abs(target - g.viewTop) <= 0.5)
        return std::nullopt;
    return target;
}

std::optional<double> forcedPageTarget(const ScrollGeometry& g) noexcept
{
    if (!usable(g))
        return std::nullopt;
    const double target = clampTarget(g.systemTop - kPageScrollTopMargin, g);
    if (std::abs(target - g.viewTop) <= 1.0)
        return std::nullopt;
    return target;
}

std::optional<double> autoScrollTargetX(AutoScrollMode mode, const HorizontalScrollGeometry& g) noexcept
{
    if (!usableX(g))
        return std::nullopt;

    const double header = headerOf(g);
    if (mode == AutoScrollMode::Page)
    {
        const bool leftOfView = g.cursorX < g.viewLeft + header;
        const bool nearRight = g.cursorX > g.viewLeft + g.viewWidth * (1.0 - kRowPageRightFraction);
        if (!leftOfView && !nearRight)
            return std::nullopt;

        const double target = clampTargetX(pageAnchorX(g) - header - kRowScrollLeftPadding, g);
        if (std::abs(target - g.viewLeft) <= 1.0)
            return std::nullopt;
        return target;
    }

    const auto target = smoothTargetX(g);
    if (!target || std::abs(*target - g.viewLeft) <= 0.5)
        return std::nullopt;
    return target;
}

std::optional<double> smoothTargetX(const HorizontalScrollGeometry& g) noexcept
{
    if (!usableX(g))
        return std::nullopt;
    const double header = headerOf(g);
    const double usable = g.viewWidth - header;
    const double anchor = std::isfinite(g.anchorX) ? g.anchorX : g.cursorX;
    double target = anchor - header - usable * kRowSmoothCursorFraction;

    // The drawn cursor is at the real note positions, which can be away from the anchor: it must stay in the usable part.
    const double margin = std::min(kRowSmoothCursorMargin, 0.25 * usable);
    const double lowest = g.cursorX + margin - g.viewWidth; // the cursor at most `margin` from the right edge
    const double highest = g.cursorX - header - margin;     // and at least `margin` right of the header
    if (lowest <= highest)
        target = std::clamp(target, lowest, highest);
    // Not snapped to the row start (snapRowScrollX): the target moves continuously with the cursor, and a snap would
    // make it jump by the width of the key signature when it leaves the start.
    return std::clamp(target, 0.0, std::max(0.0, g.contentWidth - g.viewWidth));
}

std::optional<double> forcedPageTargetX(const HorizontalScrollGeometry& g) noexcept
{
    if (!usableX(g))
        return std::nullopt;
    const double target = clampTargetX(pageAnchorX(g) - headerOf(g) - kRowScrollLeftPadding, g);
    if (std::abs(target - g.viewLeft) <= 1.0)
        return std::nullopt;
    return target;
}

std::optional<double> verticalRevealTarget(double viewTop, double viewHeight, double contentHeight, double top,
                                           double bottom, double tolerance) noexcept
{
    if (!std::isfinite(viewTop) || !std::isfinite(viewHeight) || !std::isfinite(contentHeight) || !std::isfinite(top) ||
        !std::isfinite(bottom) || !(viewHeight > 0.0) || bottom < top)
        return std::nullopt;
    const double slop = std::isfinite(tolerance) && tolerance > 0.0 ? tolerance : 0.0;
    const double maxTop = std::max(0.0, contentHeight - viewHeight);
    double target = viewTop;
    if ((bottom - top) > viewHeight)
    {
        // The range is taller than the view (several tracks make a tall system): showing the bottom would hide the top
        // and the other way round, and the view would flip between the two every frame. A view that shows any part of
        // the range stays where it is, so that the lower tracks can be looked at (the user's own vertical scroll is not
        // fought; the cursor line crosses the whole range, so some of it is in sight). Only a view that is wholly above
        // or below the range is moved, to its top (a margin above it).
        if (viewTop < bottom && viewTop + viewHeight > top)
            return std::nullopt;
        target = top - kRowRevealMargin;
    }
    else
    {
        // The range fits: it is brought fully into view. The margin kept on the side that it moves to is the usual one,
        // or what is left of the view when the range and the margins together do not fit (so that the range is whole in
        // view, and the result is stable: applying it and asking again gives nothing).
        // A range that sticks out by no more than `tolerance` is in view: the position that was applied is the target
        // rounded to what the view can take, which is on the far side of the exact edge by up to that much.
        const double margin = std::min(kRowRevealMargin, viewHeight - (bottom - top));
        if (top < viewTop - slop)
            target = top - margin;
        else if (bottom > viewTop + viewHeight + slop)
            target = bottom + margin - viewHeight;
        else
            return std::nullopt;
    }
    target = std::clamp(target, 0.0, maxTop);
    if (std::abs(target - viewTop) < 0.5)
        return std::nullopt;
    return target;
}

bool rowVerticalScrollKeepsFollowing(double viewHeight, double top, double bottom) noexcept
{
    return std::isfinite(viewHeight) && std::isfinite(top) && std::isfinite(bottom) && bottom >= top && (bottom - top) > viewHeight;
}

double SmoothFollower::step(double current, double target, double elapsedSeconds) noexcept
{
    if (!std::isfinite(target))
        return std::isfinite(current) ? current : 0.0;
    const double elapsed = std::isfinite(elapsedSeconds) && elapsedSeconds > 0.0 ? elapsedSeconds : 0.0;
    const double dt = std::min(elapsed, kMaxStepSeconds); // what one filter step counts for
    if (!active || !std::isfinite(position))
    {
        active = true;
        position = std::isfinite(current) ? current : target;
        lastTarget = target;
        velocity = 0.0;
        speeds[0] = speeds[1] = speeds[2] = 0.0;
        stillFrames = 0;
    }
    else if (elapsed > 0.0)
    {
        const double delta = target - lastTarget;
        lastTarget = target;
        if (elapsed > kStallSeconds)
        {
            stillFrames = 0; // the target moved over the whole stall: no speed to read from it
        }
        else
        {
            stillFrames = std::abs(delta) <= kStillPixels ? stillFrames + 1 : 0;
            speeds[0] = speeds[1];
            speeds[1] = speeds[2];
            speeds[2] = std::clamp(delta / elapsed, -kMaxTargetSpeed, kMaxTargetSpeed);
            if (stillFrames >= 2)
            {
                velocity = 0.0; // stopped
                speeds[0] = speeds[1] = speeds[2] = 0.0;
            }
            else
            {
                // The median of three: one frame of a seek is not a speed.
                const double median = std::max(std::min(speeds[0], speeds[1]),
                                               std::min(std::max(speeds[0], speeds[1]), speeds[2]));
                velocity += (median - velocity) * (1.0 - std::exp(-elapsed / kVelocityTimeConstantSeconds));
            }
        }
    }

    // The lag of the discrete filter behind a ramp of speed v: v * dt * (1 - alpha) / alpha, with alpha = 1 - exp(-dt / tau)
    // (a little less than v * tau). Aiming that far ahead puts the position on a steadily moving target. A target that
    // stands still is aimed at as it is.
    double lead = 0.0;
    if (stillFrames == 0)
    {
        double lagSeconds = kTimeConstantSeconds;
        if (dt > 0.0)
        {
            const double alpha = 1.0 - std::exp(-dt / kTimeConstantSeconds);
            if (alpha > 1.0e-9)
                lagSeconds = dt * (1.0 - alpha) / alpha;
        }
        lead = std::clamp(velocity * lagSeconds, -kMaxLead, kMaxLead);
    }
    position = smoothScrollStep(position, target + lead, dt, kTimeConstantSeconds);
    return position;
}

SubPixelScroll splitScrollPosition(double position) noexcept
{
    if (!std::isfinite(position) || std::abs(position) > 1.0e9)
        return {};
    const double whole = std::floor(position);
    return {static_cast<int>(whole), position - whole};
}

SubPixelScroll splitClampedScrollPosition(double position, double maxPosition) noexcept
{
    const double upper = std::isfinite(maxPosition) && maxPosition > 0.0 ? maxPosition : 0.0;
    if (!std::isfinite(position))
        return {};
    if (position <= 0.0)
        return {};
    if (position >= upper)
        return {static_cast<int>(std::floor(upper)), 0.0};
    return splitScrollPosition(position);
}

bool ScrollRestDetector::update(double position) noexcept
{
    if (!std::isfinite(position))
    {
        reset();
        return true;
    }
    const double delta = hasLast ? std::abs(position - last) : 1.0; // the first frame is motion
    hasLast = true;
    last = position;
    if (atRest)
    {
        if (delta >= kScrollMotionPixelsPerFrame)
        {
            atRest = false;
            quietFrames = 0;
        }
    }
    else if (delta < kScrollRestPixelsPerFrame)
    {
        if (++quietFrames >= kScrollRestFrames)
            atRest = true;
    }
    else
    {
        quietFrames = 0;
    }
    return atRest;
}

bool isScrollAtRest(double position, double previousPosition) noexcept
{
    if (!std::isfinite(position) || !std::isfinite(previousPosition))
        return true;
    return std::abs(position - previousPosition) < kScrollRestPixelsPerFrame;
}

double smoothScrollStep(double current, double target, double dtSeconds, double timeConstantSeconds) noexcept
{
    if (!std::isfinite(current) || !std::isfinite(target))
        return std::isfinite(target) ? target : current;
    if (!(dtSeconds > 0.0))
        return current;

    const double diff = target - current;
    if (std::abs(diff) < 0.5)
        return target;

    const double tau = timeConstantSeconds > 1.0e-6 ? timeConstantSeconds : 1.0e-6;
    const double alpha = 1.0 - std::exp(-dtSeconds / tau);
    const double next = current + diff * alpha;
    return std::abs(target - next) < 0.5 ? target : next;
}

} // namespace tss::core
