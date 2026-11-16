// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/CircleGroups.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

namespace
{

bool isFinite(double v) noexcept
{
    return std::isfinite(v);
}

} // namespace

CircleGroups groupCircles(std::span<const CircleInput> notes, const CircleGroupSettings& settings)
{
    CircleGroups out;
    out.shapeOfNote.assign(notes.size(), -1);
    out.enclosingShapeOfNote.assign(notes.size(), -1);

    // The members of each voice that has a circled note (in order of the first circled note of the voice).
    struct Group
    {
        int voice = 0;
        std::vector<std::size_t> members;
    };
    std::vector<Group> groups;
    for (std::size_t i = 0; i < notes.size(); ++i)
    {
        if (!notes[i].circled)
            continue;
        auto found = std::find_if(groups.begin(), groups.end(), [&](const Group& g) { return g.voice == notes[i].voice; });
        if (found == groups.end())
        {
            groups.push_back({notes[i].voice, {}});
            found = groups.end() - 1;
        }
        found->members.push_back(i);
    }

    const double extra = isFinite(settings.extraHalfHeight) ? std::max(settings.extraHalfHeight, 0.0) : 0.0;
    const double pad = isFinite(settings.cornerPad) ? std::max(settings.cornerPad, 0.0) : 0.0;

    for (const Group& group : groups)
    {
        CircleShape shape;
        shape.voice = group.voice;
        shape.count = static_cast<int>(group.members.size());
        shape.firstString = notes[group.members.front()].string;
        shape.lastString = shape.firstString;
        double widest = 0.0;
        double tallest = 0.0;
        for (const std::size_t m : group.members)
        {
            shape.firstString = std::min(shape.firstString, notes[m].string);
            shape.lastString = std::max(shape.lastString, notes[m].string);
            widest = std::max(widest, notes[m].singleHalfWidth);
            tallest = std::max(tallest, notes[m].singleHalfHeight);
        }
        shape.centreString = 0.5 * static_cast<double>(shape.firstString + shape.lastString);

        // The numbers of the same voice between the first and the last circled one that are not circled
        // themselves (tie destinations, for example) lie inside the ellipse: their boxes must fit in it too.
        std::vector<std::size_t> boxes = group.members;
        std::vector<std::size_t> enclosed;
        if (shape.count > 1)
            for (std::size_t i = 0; i < notes.size(); ++i)
                if (!notes[i].circled && notes[i].voice == group.voice && notes[i].string > shape.firstString &&
                    notes[i].string < shape.lastString)
                {
                    enclosed.push_back(i);
                    boxes.push_back(i);
                }

        if (shape.count == 1)
        {
            shape.halfWidth = widest;
            shape.halfHeight = tallest;
        }
        else
        {
            const double ends = 0.5 * static_cast<double>(shape.lastString - shape.firstString);
            double halfHeight = ends + tallest + extra;
            // Every padded corner must be below the top of the ellipse, with a little room to spare.
            for (const std::size_t m : boxes)
            {
                const double cornerY =
                    std::abs(static_cast<double>(notes[m].string) - shape.centreString) + notes[m].textHalfHeight + pad;
                halfHeight = std::max(halfHeight, cornerY + 0.05);
            }
            double halfWidth = widest;
            for (const std::size_t m : boxes)
            {
                const double cornerY =
                    std::abs(static_cast<double>(notes[m].string) - shape.centreString) + notes[m].textHalfHeight + pad;
                const double cornerX = notes[m].textHalfWidth + pad;
                const double ratio = cornerY / halfHeight; // < 1 by the line above
                halfWidth = std::max(halfWidth, cornerX / std::sqrt(1.0 - ratio * ratio));
            }
            shape.halfWidth = halfWidth;
            shape.halfHeight = halfHeight;
        }

        const int index = static_cast<int>(out.shapes.size());
        out.shapes.push_back(shape);
        for (const std::size_t m : group.members)
        {
            out.shapeOfNote[m] = index;
            out.enclosingShapeOfNote[m] = index;
        }
        for (const std::size_t m : enclosed)
            out.enclosingShapeOfNote[m] = index;
    }

    // Sorted by (firstString, voice): the order the shapes are drawn in; the indices of the notes follow.
    std::vector<int> order(out.shapes.size());
    for (std::size_t i = 0; i < order.size(); ++i)
        order[i] = static_cast<int>(i);
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b)
                     {
                         const CircleShape& sa = out.shapes[static_cast<std::size_t>(a)];
                         const CircleShape& sb = out.shapes[static_cast<std::size_t>(b)];
                         if (sa.firstString != sb.firstString)
                             return sa.firstString < sb.firstString;
                         return sa.voice < sb.voice;
                     });
    std::vector<CircleShape> sorted;
    std::vector<int> remap(order.size());
    sorted.reserve(order.size());
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        remap[static_cast<std::size_t>(order[i])] = static_cast<int>(i);
        sorted.push_back(out.shapes[static_cast<std::size_t>(order[i])]);
    }
    out.shapes = std::move(sorted);
    for (int& index : out.shapeOfNote)
        if (index >= 0)
            index = remap[static_cast<std::size_t>(index)];
    for (int& index : out.enclosingShapeOfNote)
        if (index >= 0)
            index = remap[static_cast<std::size_t>(index)];
    return out;
}

double chordRowHalfWidth(const CircleShape& shape, double rowOffset, double rowHalfHeight) noexcept
{
    if (!(shape.halfHeight > 0.0) || !(shape.halfWidth > 0.0))
        return 0.0;
    const double reach = std::abs(rowOffset) + std::max(rowHalfHeight, 0.0);
    if (!(reach < shape.halfHeight))
        return 0.0;
    const double ratio = reach / shape.halfHeight;
    return shape.halfWidth * std::sqrt(1.0 - ratio * ratio);
}

} // namespace tss::core
