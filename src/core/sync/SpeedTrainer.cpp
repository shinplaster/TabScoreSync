// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/SpeedTrainer.h"

#include <algorithm>

namespace tss::core
{

int trainerStepCount(const PracticeSettings& requested) noexcept
{
    const auto settings = sanitizedPractice(requested);
    const int span = settings.trainerTo - settings.trainerFrom;
    // Ceiling division: the last step is To itself even when the span is not a multiple of the step.
    return 1 + (span + settings.trainerStep - 1) / settings.trainerStep;
}

int trainerStepOfPass(const PracticeSettings& requested, int pass) noexcept
{
    const auto settings = sanitizedPractice(requested);
    const int index = (std::max(pass, 1) - 1) / settings.trainerEvery;
    return std::min(index, trainerStepCount(settings) - 1);
}

double trainerRateOfPass(const PracticeSettings& requested, int pass) noexcept
{
    const auto settings = sanitizedPractice(requested);
    const int percent =
        std::min(settings.trainerFrom + trainerStepOfPass(settings, pass) * settings.trainerStep, settings.trainerTo);
    return static_cast<double>(percent) / 100.0;
}

std::optional<int> trainerFinalPass(const PracticeSettings& requested) noexcept
{
    const auto settings = sanitizedPractice(requested);
    if (!settings.trainerStopAtEnd)
        return std::nullopt;
    return (trainerStepCount(settings) - 1) * settings.trainerEvery + 1;
}

std::optional<bool> trainerStopAtEndOfClick(bool clickedStop, bool clickedIsOn) noexcept
{
    if (!clickedIsOn)
        return std::nullopt;
    return clickedStop;
}

} // namespace tss::core
