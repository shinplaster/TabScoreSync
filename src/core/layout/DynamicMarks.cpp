// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/layout/DynamicMarks.h"

#include <optional>

namespace tss::core
{

std::vector<BarDynamicMarks> findShownDynamics(const Track& track, std::size_t staffIndex)
{
    std::vector<BarDynamicMarks> out;
    if (staffIndex >= track.staves.size())
        return out;
    const auto& bars = track.staves[staffIndex].bars;
    out.resize(bars.size());
    std::vector<std::optional<Dynamic>> last; // per voice slot: the dynamic of the previous beat that counts
    for (std::size_t b = 0; b < bars.size(); ++b)
    {
        const auto& voices = bars[b].voices;
        out[b].shown.resize(voices.size());
        if (last.size() < voices.size())
            last.resize(voices.size());
        for (std::size_t v = 0; v < voices.size(); ++v)
        {
            const auto& beats = voices[v].beats;
            out[b].shown[v].assign(beats.size(), 0);
            for (std::size_t i = 0; i < beats.size(); ++i)
            {
                const Beat& beat = beats[i];
                if (beat.grace != GraceType::None || beat.notes.empty())
                    continue;
                if (!last[v] || *last[v] != beat.dynamic)
                    out[b].shown[v][i] = 1;
                last[v] = beat.dynamic;
            }
        }
    }
    return out;
}

} // namespace tss::core
