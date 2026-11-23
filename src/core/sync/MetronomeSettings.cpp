// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/MetronomeSettings.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

namespace
{

constexpr double kQuietestDb = -40.0; // the gain just above the silent end of the control
constexpr double kSilentBelow = 0.001;

} // namespace

MetronomeSettings sanitizedMetronome(MetronomeSettings settings) noexcept
{
    settings.volume = std::isfinite(settings.volume) ? std::clamp(settings.volume, 0.0, 1.0) : kDefaultMetronomeVolume;
    return settings;
}

float metronomeGain(double volume) noexcept
{
    if (!std::isfinite(volume) || volume <= kSilentBelow)
        return 0.0f;
    const double clamped = std::min(volume, 1.0);
    const double db = kQuietestDb * (1.0 - clamped);
    return static_cast<float>(std::pow(10.0, db / 20.0));
}

} // namespace tss::core
