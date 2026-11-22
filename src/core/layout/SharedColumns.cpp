// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/SharedColumns.h"

#include <algorithm>

namespace tss::core
{

namespace
{

struct Member
{
    std::size_t track;
    std::size_t onset;
};

} // namespace

SharedColumns buildSharedColumns(const std::vector<TrackColumnsInput>& tracks, double lengthPpq, const SpacingParams& params)
{
    SharedColumns out;
    out.columnOf.resize(tracks.size());
    std::vector<Member> members;
    for (std::size_t t = 0; t < tracks.size(); ++t)
    {
        out.columnOf[t].assign(tracks[t].onsets.size(), 0);
        for (std::size_t o = 0; o < tracks[t].onsets.size(); ++o)
            members.push_back({t, o});
    }
    if (members.empty())
        return out;

    // (Stable: the columns do not depend on the order the tracks come in beyond what equal starts share.)
    std::stable_sort(members.begin(), members.end(),
                     [&](const Member& a, const Member& b)
                     { return tracks[a.track].onsets[a.onset].start < tracks[b.track].onsets[b.onset].start; });

    for (const Member& member : members)
    {
        const ColumnInput& in = tracks[member.track].onsets[member.onset];
        if (out.columns.empty() || !(out.columns.back().start == in.start))
        {
            SharedColumn column;
            column.start = in.start;
            column.offsetPpq = in.offsetPpq;
            column.halfLeft = in.halfLeft;
            column.halfRight = in.halfRight;
            column.graceWidth = in.graceWidth;
            out.columns.push_back(column);
        }
        else
        {
            SharedColumn& column = out.columns.back();
            column.halfLeft = std::max(column.halfLeft, in.halfLeft);
            column.halfRight = std::max(column.halfRight, in.halfRight);
            column.graceWidth = std::max(column.graceWidth, in.graceWidth);
        }
        out.columnOf[member.track][member.onset] = out.columns.size() - 1;
    }

    // The minimum space after each column.
    const std::size_t count = out.columns.size();
    for (std::size_t c = 0; c < count; ++c)
    {
        SharedColumn& column = out.columns[c];
        if (c + 1 < count)
            column.minSpace = column.halfRight + out.columns[c + 1].halfLeft + params.onsetPad + out.columns[c + 1].graceWidth;
        else
            column.minSpace = column.halfRight + params.endPad;
    }

    // What a track asks of the distance between two of its onsets.
    for (std::size_t t = 0; t < tracks.size(); ++t)
        for (const PairMin& pair : tracks[t].pairs)
        {
            if (pair.from >= out.columnOf[t].size() || pair.to >= out.columnOf[t].size())
                continue;
            const std::size_t from = out.columnOf[t][pair.from];
            const std::size_t to = out.columnOf[t][pair.to];
            if (to <= from)
                continue;
            if (to == from + 1)
            {
                out.columns[from].minSpace = std::max(out.columns[from].minSpace, pair.distance);
                continue;
            }
            double sum = 0.0;
            for (std::size_t c = from; c < to; ++c)
                sum += out.columns[c].minSpace;
            if (sum < pair.distance)
                out.columns[to - 1].minSpace += pair.distance - sum;
        }

    // The natural space after each column grows with the duration to the next one.
    for (std::size_t c = 0; c < count; ++c)
    {
        SharedColumn& column = out.columns[c];
        double duration = c + 1 < count ? out.columns[c + 1].offsetPpq - column.offsetPpq : lengthPpq - column.offsetPpq;
        duration = duration < 1.0 / 32.0 ? 1.0 / 32.0 : (duration > 16.0 ? 16.0 : duration);
        const double relative = std::max(params.minRelativeSpace, 1.0 + params.spacePerOctave * approxLog2(duration));
        column.natSpace = std::max(column.minSpace, params.quarterSpace * relative);
        out.natFlex += column.natSpace;
        out.minFlex += column.minSpace;
    }
    if (out.natFlex < params.minBarFlex)
    {
        out.columns.back().natSpace += params.minBarFlex - out.natFlex;
        out.natFlex = params.minBarFlex;
    }
    return out;
}

} // namespace tss::core
