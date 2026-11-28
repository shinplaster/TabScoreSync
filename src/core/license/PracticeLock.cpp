// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/PracticeLock.h"

namespace tss::core::license
{

PracticeSettings effectivePractice(const PracticeSettings& saved, bool locked) noexcept
{
    if (!locked)
        return saved;
    auto effective = saved;
    effective.repeat = false;
    effective.panelShown = false;
    effective.rangeMode = RepeatRangeMode::WholeSong;
    effective.countIn = false;
    effective.trainer = false;
    return effective;
}

const char* lockedFeatureNotice(PracticeFeature feature) noexcept
{
    switch (feature)
    {
    case PracticeFeature::Repeat:
        return "Repeat needs a license (the trial has ended)";
    case PracticeFeature::BarRange:
        return "Bar ranges need a license (the trial has ended)";
    case PracticeFeature::CountIn:
        return "Count-in needs a license (the trial has ended)";
    case PracticeFeature::SpeedTrainer:
        return "The speed trainer needs a license (the trial has ended)";
    }
    return "";
}

} // namespace tss::core::license
