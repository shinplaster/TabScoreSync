// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/PracticeSettings.h"

#include <algorithm>
#include <utility>

namespace tss::core
{

PracticeSettings sanitizedPractice(PracticeSettings settings) noexcept
{
    settings.countInBars = std::clamp(settings.countInBars, kMinCountInBars, kMaxCountInBars);
    settings.trainerFrom = std::clamp(settings.trainerFrom, kMinTrainerPercent, kMaxTrainerPercent);
    settings.trainerTo = std::clamp(settings.trainerTo, kMinTrainerPercent, kMaxTrainerPercent);
    if (settings.trainerFrom > settings.trainerTo)
        std::swap(settings.trainerFrom, settings.trainerTo);
    settings.trainerStep = std::clamp(settings.trainerStep, kMinTrainerStep, kMaxTrainerStep);
    settings.trainerEvery = std::clamp(settings.trainerEvery, kMinTrainerEvery, kMaxTrainerEvery);
    if (!settings.hasBars)
    {
        settings.rangeMode = RepeatRangeMode::WholeSong;
        settings.fromBar = 1;
        settings.toBar = 1;
        return settings;
    }
    settings.fromBar = std::clamp(settings.fromBar, 0, kMaxPracticeBarNumber);
    settings.toBar = std::clamp(settings.toBar, 0, kMaxPracticeBarNumber);
    if (settings.fromBar > settings.toBar)
        std::swap(settings.fromBar, settings.toBar);
    return settings;
}

} // namespace tss::core
