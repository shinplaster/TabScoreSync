// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/AudioTrackSettings.h"

#include "core/sync/MetronomeSettings.h"

#include <algorithm>
#include <cmath>

namespace tss::core
{

AudioTrackSettings sanitizedAudioTrack(AudioTrackSettings settings) noexcept
{
    settings.volume = std::isfinite(settings.volume) ? std::clamp(settings.volume, 0.0, 1.0) : kDefaultAudioTrackVolume;
    return settings;
}

float audioTrackGain(double volume) noexcept
{
    return metronomeGain(volume);
}

} // namespace tss::core
