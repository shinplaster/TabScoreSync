// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <limits>
#include <optional>

namespace tss::core
{

/** How the view follows the cursor (vertically in a page, horizontally in a row). */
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
 * Smooth: the target puts the system's centre in the middle of the view; a system taller than the view
 * (several tracks) is put at the top instead (minus kPageScrollTopMargin), since it cannot be centred. It
 * depends only on the system, never on the position inside it, so the view does not move while the cursor
 * stays in one system. No scroll when within 0.5 px.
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

// ---------------------------------------------------------------------------------------------
// Row (horizontal) view: the same two modes, along x.
// ---------------------------------------------------------------------------------------------

/**
 * The visible part of the row and the bar that holds the cursor (all in page x). `pinnedHeaderWidth` is the width of
 * the strip with the clef and the tuning names that stays at the left edge of the view while the row is scrolled
 * (0 when the header is not pinned): the score scrolls beneath it, so the usable part of the view starts right of it.
 */
struct HorizontalScrollGeometry
{
    double viewLeft = 0.0;
    double viewWidth = 0.0;
    double contentWidth = 0.0;
    double barLeft = 0.0;
    double barRight = 0.0;
    double cursorX = 0.0;
    double pinnedHeaderWidth = 0.0;
    /**
     * x of the left edge of the first bar (LayoutResult::headerWidth): the start of the row (clef, key and time signature of the
     * first bar) lies left of it. 0 = unknown (no snapping to the start, see snapRowScrollX).
     */
    double headerWidth = 0.0;
    /**
     * Smooth mode: the x that the view follows (RowScrollAnchor: continuous and linear in time, unlike the drawn cursor).
     * NaN = follow the cursor.
     */
    double anchorX = std::numeric_limits<double>::quiet_NaN();
};

/** Whether the header of a row is pinned by default: the one value that the view state, the view and the canvas share. */
inline constexpr bool kDefaultPinHeader = true;

/**
 * The width of the pinned header strip in a view `viewWidth` wide: the header's own width, at most half the view (a
 * header that would leave no room is limited), 0 for a width that is not finite or not positive. The scroll policy, the
 * anchoring of the view and the drawing of the strip all use this one width.
 */
double effectivePinnedHeaderWidth(double headerWidth, double viewWidth) noexcept;

/** Space kept left of a bar that was scrolled to the left of the usable part of the view. */
inline constexpr double kRowScrollLeftPadding = 8.0;

/**
 * Snaps a row scroll target to 0 when it would leave part of the start of the row (what lies between the pinned strip, which is
 * `pinnedStrip` wide, and the first bar at `headerWidth`: the key and time signature of the first bar) showing, clipped, next to
 * the strip: that is, when the target is within kRowScrollLeftPadding of the position that puts the first bar right of the strip.
 * Without a pinned strip (`pinnedStrip` <= 0) or without a known `headerWidth` (<= 0) the target is returned as it is.
 * Applied to the Page-mode and forced targets, not to the Smooth target (which must move continuously).
 */
double snapRowScrollX(double target, double headerWidth, double pinnedStrip) noexcept;
/** Page mode of a row: the view jumps when the cursor is in the last this fraction of the view. */
inline constexpr double kRowPageRightFraction = 0.15;
/** Smooth mode of a row: the anchor is kept this fraction of the usable width from the left edge of the usable part. */
inline constexpr double kRowSmoothCursorFraction = 1.0 / 3.0;
/** Smooth mode of a row: the drawn cursor is never closer than this (px; at most a quarter of the usable width) to either end of the usable part. */
inline constexpr double kRowSmoothCursorMargin = 24.0;

/**
 * The view left that auto-scroll wants for a row, or std::nullopt when the view should stay.
 *
 * Page: scroll when the cursor is left of the usable part of the view (or beyond it) or within
 * kRowPageRightFraction of the view width of its right edge (or beyond it); the target puts the left edge of the
 * cursor's bar just right of the pinned header (minus kRowScrollLeftPadding). A bar that does not fit into the usable
 * part of the view is paged through by the cursor instead: the target puts the cursor there, so it stays visible in
 * the whole bar. No scroll when the target is within 1 px of the current position.
 *
 * Smooth: the target puts the anchor (g.anchorX, or the cursor when it is NaN) kRowSmoothCursorFraction of the usable
 * width right of the usable part's left edge, so the score moves under a mark that stays in place; the drawn cursor is
 * kept at least kRowSmoothCursorMargin inside the usable part whatever the anchor says. No scroll when within 0.5 px.
 *
 * Both targets are clamped to [0, max(0, contentWidth - viewWidth)].
 */
std::optional<double> autoScrollTargetX(AutoScrollMode mode, const HorizontalScrollGeometry& geometry) noexcept;

/**
 * The target of the Smooth branch of autoScrollTargetX() without the 0.5 px rest: std::nullopt only for an unusable
 * geometry. A follower that is fed every frame needs the continuous value (see SmoothFollower).
 */
std::optional<double> smoothTargetX(const HorizontalScrollGeometry& geometry) noexcept;

/** Like the Page branch of autoScrollTargetX() without the trigger conditions (Back to cursor, a seek). */
std::optional<double> forcedPageTargetX(const HorizontalScrollGeometry& geometry) noexcept;

/** Space kept above or below the cursor's staff when the view is moved vertically to show it. */
inline constexpr double kRowRevealMargin = 8.0;

/**
 * The view top that shows the staff of the cursor (page y from `top` to `bottom`) with the least vertical movement, or
 * std::nullopt when it is visible already (or the input is unusable). Row view only: a window lower than the row (a
 * zoom above 100% in a small window) can scroll vertically, and auto-scroll must not leave the cursor out of sight.
 *
 * When the range is taller than the view it cannot all be shown: a view that overlaps the range stays where it is (so
 * that the user can look at the lower tracks of a tall system, and the view does not flip between the top and the
 * bottom); a view wholly above or below it is moved to the top of the range (a margin above it). A range that fits is
 * brought fully into view, with a margin of kRowRevealMargin on the side it moves to (less when the view has no more
 * room than the range and that margin: the range is then whole in view with what is left). The result is clamped to
 * [0, max(0, contentHeight - viewHeight)].
 *
 * `tolerance` is the coarseness of the positions that the view can really take (the caller puts it on whole pixels,
 * or on whole device pixels: ScoreView::snapScroll, up to a few layout pixels): a range that sticks out of the view by
 * no more than that counts as visible. Without it the result is only stable for a view that can be put anywhere:
 * when the range fits with less room to spare than the coarseness (a 6-track row in a window a few pixels higher than
 * its cursor line), the rounded target is a hair on the wrong side, the next frame asks for the opposite edge, and
 * the view flips between two positions every frame. With it, applying the (rounded) result and asking again gives
 * std::nullopt. 0 (the default) is the exact behaviour for a view that can take any position.
 */
std::optional<double> verticalRevealTarget(double viewTop, double viewHeight, double contentHeight, double top,
                                           double bottom, double tolerance = 0.0) noexcept;

/**
 * The tolerance for verticalRevealTarget when the view takes only multiples of `step` (layout pixels): rounding to the
 * nearest multiple moves a target by at most half a step, so a little more than that is enough (a whole step would let
 * up to a step of the range stay cut off at 125 % or 112.5 % display scale).
 */
constexpr double revealToleranceForStep(int step) noexcept
{
    return (step > 0 ? 0.5 * static_cast<double>(step) : 0.5) + 1.0e-3;
}

/**
 * Whether a manual vertical scroll of a row leaves auto-scroll on: only when the range of the cursor (page y from `top`
 * to `bottom`, as given to verticalRevealTarget) is taller than the view of `viewHeight`. Then the user has to scroll
 * to see the lower tracks, and verticalRevealTarget() does not fight a view that shows part of the range. For a range
 * that fits, a vertical scroll suspends auto-scroll like any other manual scroll ("Back to cursor" appears).
 */
bool rowVerticalScrollKeepsFollowing(double viewHeight, double top, double bottom) noexcept;

/**
 * Follows a target that moves continuously (the smooth scroll of a row) at its speed, without lagging behind it.
 *
 * smoothScrollStep() is a low-pass filter: behind a target that moves at speed v it stays v * tau behind (72 px at
 * 600 px/s), and the lag changes with every change of the speed. The follower estimates the speed of the target and
 * aims at the target plus the lag of the filter, which cancels it: in a steady state the position equals the target.
 *
 *  - The speed is the median of the last three per-frame speeds (low-passed afterwards), so a single frame in which the
 *    target jumps (a seek, a repeat) is not taken for speed, and the speed that was there goes on after the jump.
 *  - A target that stands still (no change for a frame) is aimed at without the lead, and after two such frames the speed
 *    estimate is zero: a stopped target is reached without overshooting it.
 *  - A frame after a stall (the real time since the last one was over kStallSeconds: the target moved over all of that
 *    time) gives no speed sample; the filter step itself is limited to kMaxStepSeconds.
 * After a jump the position approaches the new target exponentially, as smoothScrollStep() does.
 */
class SmoothFollower
{
public:
    static constexpr double kTimeConstantSeconds = 0.12;
    static constexpr double kVelocityTimeConstantSeconds = 0.1;
    /** A per-frame speed above this (px/s) is clamped before it is used. */
    static constexpr double kMaxTargetSpeed = 12000.0;
    /** The most the feed-forward moves the aim (px). */
    static constexpr double kMaxLead = 400.0;
    /** Longer than this since the last frame is a stall of the UI. */
    static constexpr double kStallSeconds = 0.25;
    /** The longest time one filter step counts for. */
    static constexpr double kMaxStepSeconds = 0.1;
    /** A target that moved less than this (px) in a frame stands still. */
    static constexpr double kStillPixels = 0.01;

    void reset() noexcept
    {
        active = false;
    }
    bool isActive() const noexcept
    {
        return active;
    }
    /**
     * The position after `elapsedSeconds` (the REAL time since the last call; the filter step is limited by itself). The
     * first call after reset() starts at `current`.
     */
    double step(double current, double target, double elapsedSeconds) noexcept;

private:
    bool active = false;
    double position = 0.0;
    double lastTarget = 0.0;
    double velocity = 0.0;
    double speeds[3] = {0.0, 0.0, 0.0};
    int stillFrames = 0;
};

/**
 * A scroll position split for sub-pixel scrolling: the whole pixels (what the viewport can hold) and the fraction that
 * the content is shifted by on top of it, 0 <= fraction < 1. A position that is not finite gives {0, 0}.
 */
struct SubPixelScroll
{
    int whole = 0;
    double fraction = 0.0;
};
SubPixelScroll splitScrollPosition(double position) noexcept;

/**
 * `position` split for sub-pixel scrolling in a view that can scroll from 0 to `maxPosition`: a position outside of the
 * range is put on its end and has no fraction there (nothing is shifted at the ends, so there is no gap beside the last
 * pixels of the content).
 */
SubPixelScroll splitClampedScrollPosition(double position, double maxPosition) noexcept;

/** The view moved by less than this (px per frame) since the last frame: the scroll is at rest. */
inline constexpr double kScrollRestPixelsPerFrame = 0.02;
/** At rest, the scroll starts to move again above this (px per frame; higher than the rest speed: hysteresis). */
inline constexpr double kScrollMotionPixelsPerFrame = 0.05;
/** The frames in a row below kScrollRestPixelsPerFrame that make a moving scroll rest. */
inline constexpr int kScrollRestFrames = 3;

/**
 * Whether a smooth scroll that went from `previousPosition` to `position` in one frame has come to rest. While it moves
 * the score is drawn at the fractional position (smooth at any speed, slightly soft); at rest it is put on a whole device
 * pixel (crisp), which moves it by the remaining fraction (a pixel or less: the position is within 0.15 px of the target
 * by then, since the approach is exponential).
 */
bool isScrollAtRest(double position, double previousPosition) noexcept;

/**
 * Decides, frame by frame, whether a smooth scroll is moving (the score is drawn at the fractional position) or at rest
 * (put on a whole device pixel). Hysteresis, so that a very slow scroll does not flip between the two every frame (each
 * flip is a jump of up to half a pixel): it rests after kScrollRestFrames frames in a row that moved by less than
 * kScrollRestPixelsPerFrame, and moves again only with a frame above kScrollMotionPixelsPerFrame. The first frame is
 * motion.
 */
class ScrollRestDetector
{
public:
    void reset() noexcept
    {
        hasLast = false;
        atRest = false;
        quietFrames = 0;
    }
    /** Feeds the position of this frame; true = at rest. */
    bool update(double position) noexcept;

private:
    bool hasLast = false;
    bool atRest = false;
    int quietFrames = 0;
    double last = 0.0;
};

/**
 * One animation step towards `target`: an exponential approach with the time constant
 * `timeConstantSeconds`, independent of the frame rate. Snaps onto the target when closer than half a
 * pixel. dt <= 0 or NaN returns `current`.
 */
double smoothScrollStep(double current, double target, double dtSeconds, double timeConstantSeconds = 0.12) noexcept;

} // namespace tss::core
