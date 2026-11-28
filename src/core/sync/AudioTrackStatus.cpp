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

namespace
{

/** The line for audio that is not loaded (every state but Ready). */
std::string notReadyLine(const AudioLoadStatus& status)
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
    case AudioLoadState::NeedsLicense:
        return "The audio track needs a license (the trial has ended)";
    case AudioLoadState::Ready:
        break;
    }
    return {};
}

/** Why loaded audio stays silent, for the blockers that are not the user's switch; empty for None and SwitchedOff. */
std::string blockerLine(AudioBlocker blocker)
{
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
    return {};
}

std::string formatLine(const AudioLoadStatus& status, std::size_t syncPoints)
{
    return status.detail + " \xC2\xB7 " + std::to_string(syncPoints) +
           (syncPoints == 1 ? " sync point" : " sync points");
}

bool isStretched(double rate) noexcept
{
    return std::isfinite(rate) && std::abs(rate - 1.0) >= 1.0e-9;
}

std::string percentOf(double rate)
{
    return std::to_string(static_cast<int>(std::lround(rate * 100.0))) + "%";
}

} // namespace

std::string audioStatusLine(const AudioLoadStatus& status, AudioBlocker blocker, std::size_t syncPoints,
                            double rate)
{
    if (status.state != AudioLoadState::Ready)
        return notReadyLine(status);
    if (auto line = blockerLine(blocker); !line.empty())
        return line;
    std::string line = formatLine(status, syncPoints);
    if (blocker == AudioBlocker::SwitchedOff)
        line += " \xC2\xB7 off";
    else if (isStretched(rate))
        line += " \xC2\xB7 time-stretched to " + percentOf(rate) + " (pitch kept)";
    return line;
}

AudioPanelText audioPanelText(const AudioLoadStatus& status, AudioBlocker blocker, std::size_t syncPoints,
                              double rate)
{
    AudioPanelText text;
    switch (status.state)
    {
    case AudioLoadState::NoTrack:
        text.state = notReadyLine(status);
        return text;
    case AudioLoadState::NotEmbedded:
    case AudioLoadState::NotLocal:
    case AudioLoadState::Failed:
    case AudioLoadState::NeedsLicense:
        text.state = notReadyLine(status);
        text.warning = true;
        return text;
    case AudioLoadState::Loading:
        text.available = true;
        text.playable = true;
        text.state = notReadyLine(status);
        return text;
    case AudioLoadState::Ready:
        break;
    }
    text.available = true;
    text.format = formatLine(status, syncPoints);
    text.state = blockerLine(blocker);
    text.playable = text.state.empty();
    text.warning = !text.playable;
    if (text.playable && blocker != AudioBlocker::SwitchedOff && isStretched(rate))
        text.state = "Time-stretched to " + percentOf(rate) + " (pitch kept)";
    return text;
}

} // namespace tss::core
