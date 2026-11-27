// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/AudioTrackStatus.h"

#include <cmath>
#include <cstdio>

namespace tss::core
{

AudioBlocker audioBlocker(const AudioConditions& conditions) noexcept
{
    if (!conditions.enabled)
        return AudioBlocker::SwitchedOff;
    if (!conditions.tempoFromScore)
        return AudioBlocker::NeedsTempoScore;
    if (!conditions.expandRepeats)
        return AudioBlocker::NeedsExpandRepeats;
    if (!conditions.aligned)
        return AudioBlocker::NoSyncPoints;
    return AudioBlocker::None;
}

std::string formatAudioDuration(double seconds)
{
    if (!std::isfinite(seconds) || seconds < 0.0 || seconds > 1.0e7)
        return "0:00";
    const auto total = static_cast<long long>(std::floor(seconds + 0.5));
    char text[32];
    if (total >= 3600)
        std::snprintf(text, sizeof(text), "%lld:%02lld:%02lld", total / 3600, (total / 60) % 60, total % 60);
    else
        std::snprintf(text, sizeof(text), "%lld:%02lld", total / 60, total % 60);
    return text;
}

std::string audioStatusLine(const AudioLoadStatus& status, AudioBlocker blocker, std::size_t syncPoints, double rate)
{
    switch (status.state)
    {
    case AudioLoadState::NoTrack:
        return "This file has no audio track";
    case AudioLoadState::NotEmbedded:
        return "The audio of this file's audio track is not embedded in it";
    case AudioLoadState::NotLocal:
        return "This audio track is not an embedded file (not supported)";
    case AudioLoadState::Loading:
        return status.detail.empty() ? std::string("Loading the audio track\xE2\x80\xA6") : status.detail;
    case AudioLoadState::Failed:
        return status.detail.empty() ? std::string("The audio track cannot be read") : status.detail;
    case AudioLoadState::Ready:
        break;
    }

    switch (blocker)
    {
    case AudioBlocker::NeedsTempoScore:
        return "Audio needs Tempo: Score";
    case AudioBlocker::NeedsExpandRepeats:
        return "Audio needs Expand repeats";
    case AudioBlocker::NoSyncPoints:
        return "Audio needs sync points on the play order";
    case AudioBlocker::SwitchedOff:
    case AudioBlocker::None:
        break;
    }
    std::string line = status.detail;
    line += " \xC2\xB7 " + std::to_string(syncPoints) + (syncPoints == 1 ? " sync point" : " sync points");
    if (blocker == AudioBlocker::SwitchedOff)
        line += " \xC2\xB7 off";
    else if (std::isfinite(rate) && std::abs(rate - 1.0) >= 1.0e-9)
        line += " \xC2\xB7 time-stretched to " + std::to_string(static_cast<int>(std::lround(rate * 100.0))) +
                "% (pitch kept)";
    return line;
}

} // namespace tss::core
