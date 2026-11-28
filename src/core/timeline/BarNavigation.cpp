// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/timeline/BarNavigation.h"

#include "core/timeline/BarSeek.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

namespace
{

/** The tolerance while paused: a seek puts the play head exactly on its target (the same as Home's). */
constexpr double kPausedTolerancePpq = 1.0e-4;
/** What the page keys leave of the old page on screen, in pixels. */
constexpr int kPageOverlapPx = 40;

/** The entry that the position is in (the first before the start, the last after the end); empty without entries. */
std::optional<std::size_t> entryAt(const PlaybackTimeline& timeline, double ppq) noexcept
{
    if (timeline.empty())
        return std::nullopt;
    const auto position = timeline.locate(ppq);
    if (!position)
        return std::size_t{0};
    return position->entryIndex;
}

/** Where a play of an entry starts: its start, but 0 for the first entry (a pickup is reached through its lead-in). */
double entryHead(const PlaybackTimeline& timeline, std::size_t index) noexcept
{
    return index == 0 ? 0.0 : timeline.entries()[index].startPpq;
}

/** The position is not at `head` any more (it is more than `tolerance` past it). */
bool pastHead(double currentPpq, double head, double tolerance) noexcept
{
    return std::isfinite(currentPpq) && currentPpq - head > tolerance;
}

/** Position 0, unless the play head is there already. */
std::optional<double> songStartUnlessThere(double currentPpq, double tolerance) noexcept
{
    if (pastHead(currentPpq, 0.0, tolerance))
        return 0.0;
    return std::nullopt;
}

} // namespace

double headTolerancePpq(const ScoreModel& score, const PlaybackTimeline& timeline, double currentPpq,
                        bool playing) noexcept
{
    if (!playing)
        return kPausedTolerancePpq;
    const auto index = entryAt(timeline, currentPpq);
    if (!index)
        return kPausedTolerancePpq;
    const int bar = timeline.entries()[*index].masterBarIndex;
    if (bar < 0 || static_cast<std::size_t>(bar) >= score.masterBars.size())
        return kPausedTolerancePpq;
    const auto& timeSig = score.masterBars[static_cast<std::size_t>(bar)].timeSig;
    if (timeSig.denominator <= 0)
        return 1.0;
    // A compound meter (6/8, 9/8, 12/8, 6/16 ...) counts dotted beats: three of its notes.
    const bool compound = timeSig.denominator >= 8 && timeSig.numerator > 3 && timeSig.numerator % 3 == 0;
    const double beat = (compound ? 12.0 : 4.0) / static_cast<double>(timeSig.denominator);
    // A bar (a pickup) that is not longer than a beat: half of it, so that Left can still go back to its head.
    const double length = timeline.entries()[*index].lengthPpq;
    return std::max(std::min(beat, length / 2.0), kPausedTolerancePpq);
}

std::optional<double> nextBarTarget(const PlaybackTimeline& timeline, double currentPpq) noexcept
{
    const auto index = entryAt(timeline, currentPpq);
    if (!index)
        return std::nullopt;
    const int current = timeline.entries()[*index].masterBarIndex;
    std::optional<int> next;
    for (const auto& entry : timeline.entries())
        if (entry.masterBarIndex > current && (!next || entry.masterBarIndex < *next))
            next = entry.masterBarIndex;
    if (!next)
        return std::nullopt;
    return firstOccurrenceStartPpq(timeline, *next);
}

std::optional<double> previousBarTarget(const PlaybackTimeline& timeline, double currentPpq,
                                        double headTolerance) noexcept
{
    const auto index = entryAt(timeline, currentPpq);
    if (!index)
        return std::nullopt;
    const double head = entryHead(timeline, *index);
    if (pastHead(currentPpq, head, headTolerance))
        return head; // the head of this play of the bar first
    const int current = timeline.entries()[*index].masterBarIndex;
    std::optional<int> previous;
    for (const auto& entry : timeline.entries())
        if (entry.masterBarIndex < current && (!previous || entry.masterBarIndex > *previous))
            previous = entry.masterBarIndex;
    if (!previous)
        return songStartUnlessThere(currentPpq, headTolerance); // the first bar: only back to the start
    return firstOccurrenceStartPpq(timeline, *previous);
}

std::vector<int> sectionStarts(const ScoreModel& score)
{
    std::vector<int> starts;
    for (std::size_t i = 0; i < score.masterBars.size(); ++i)
        if (score.masterBars[i].section)
            starts.push_back(static_cast<int>(i));
    return starts;
}

SectionTarget nextSectionTarget(const ScoreModel& score, const PlaybackTimeline& timeline, double currentPpq)
{
    const auto starts = sectionStarts(score);
    if (starts.empty())
        return {true, std::nullopt};
    const auto index = entryAt(timeline, currentPpq);
    if (!index)
        return {};
    const int current = timeline.entries()[*index].masterBarIndex;
    for (const int start : starts)
        if (start > current)
            if (const auto ppq = firstOccurrenceStartPpq(timeline, start))
                return {false, ppq};
    return {};
}

SectionTarget previousSectionTarget(const ScoreModel& score, const PlaybackTimeline& timeline, double currentPpq,
                                    double headTolerance)
{
    const auto starts = sectionStarts(score);
    if (starts.empty())
        return {true, std::nullopt};
    const auto index = entryAt(timeline, currentPpq);
    if (!index)
        return {};
    const auto& entries = timeline.entries();
    const int current = entries[*index].masterBarIndex;

    // The section the play head is in: the last mark at or before its bar.
    const auto after = std::upper_bound(starts.begin(), starts.end(), current);
    if (after == starts.begin())
        return {false, songStartUnlessThere(currentPpq, headTolerance)}; // before the first section
    const int section = *(after - 1);

    // Where this play last passed the head of that section (walking back through the playback order).
    for (std::size_t i = *index + 1; i-- > 0;)
    {
        if (entries[i].masterBarIndex != section)
            continue;
        const double head = entryHead(timeline, i);
        if (pastHead(currentPpq, head, headTolerance))
            return {false, head};
        break; // at that head: on to the previous section
    }

    // The previous section that is played, or the start of the song.
    for (auto it = after - 1; it != starts.begin();)
    {
        --it;
        if (const auto ppq = firstOccurrenceStartPpq(timeline, *it))
            return {false, ppq};
    }
    return {false, songStartUnlessThere(currentPpq, headTolerance)};
}

std::optional<double> lastBarTarget(const PlaybackTimeline& timeline) noexcept
{
    std::optional<int> last;
    for (const auto& entry : timeline.entries())
        if (!last || entry.masterBarIndex > *last)
            last = entry.masterBarIndex;
    if (!last)
        return std::nullopt;
    return firstOccurrenceStartPpq(timeline, *last);
}

std::optional<double> endTarget(const PlaybackTimeline& timeline, std::optional<std::size_t> rangeEndEntry,
                                double currentPpq, double tolerance) noexcept
{
    if (rangeEndEntry && *rangeEndEntry < timeline.entries().size())
    {
        const double rangeEnd = entryHead(timeline, *rangeEndEntry);
        // At the head of that bar (just past it while playing): the second press goes on to the last bar.
        const bool atRangeEnd = std::isfinite(currentPpq) && currentPpq >= rangeEnd - kPausedTolerancePpq &&
                                currentPpq - rangeEnd <= tolerance;
        if (!atRangeEnd)
            return rangeEnd;
    }
    return lastBarTarget(timeline);
}

double endTargetWithinLimit(const PlaybackTimeline& timeline, double target,
                            std::optional<std::size_t> limitEntry) noexcept
{
    if (!limitEntry || *limitEntry >= timeline.entries().size())
        return target;
    if (target < timeline.entries()[*limitEntry].startPpq - kPausedTolerancePpq)
        return target;
    return *limitEntry == 0 ? 0.0 : entryHead(timeline, *limitEntry - 1);
}

int pageScrollStep(bool row, int viewWidth, int viewHeight, double pinnedHeaderWidth) noexcept
{
    const double extent =
        row ? static_cast<double>(viewWidth) - std::max(pinnedHeaderWidth, 0.0) : static_cast<double>(viewHeight);
    const double step = extent - static_cast<double>(kPageOverlapPx);
    if (!std::isfinite(step) || step < 1.0)
        return 1;
    return static_cast<int>(step);
}

} // namespace tss::core
