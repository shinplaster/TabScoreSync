// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/license/PracticeLock.h"

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace tss::core;
using namespace tss::core::license;

namespace
{

PracticeSettings everythingOn()
{
    PracticeSettings settings;
    settings.repeat = true;
    settings.panelShown = true;
    settings.rangeMode = RepeatRangeMode::Bars;
    settings.hasBars = true;
    settings.fromBar = 5;
    settings.toBar = 8;
    settings.countIn = true;
    settings.countInBars = 2;
    settings.countInEveryPass = true;
    settings.trainer = true;
    settings.trainerFrom = 70;
    settings.trainerTo = 110;
    settings.trainerStep = 4;
    settings.trainerEvery = 2;
    settings.trainerStopAtEnd = true;
    return settings;
}

} // namespace

TEST_CASE("The practice lock holds only in the limited mode of the standalone app", "[license][practice]")
{
    CHECK(practiceLocked(true, true));
    CHECK_FALSE(practiceLocked(true, false)); // the trial or a license: everything works
    CHECK_FALSE(practiceLocked(false, true)); // the plugin build has no practice features
    CHECK_FALSE(practiceLocked(false, false));
}

TEST_CASE("Without the lock the saved practice settings take effect as they are", "[license][practice]")
{
    const auto saved = everythingOn();
    CHECK(effectivePractice(saved, false) == saved);
    CHECK(effectivePractice(PracticeSettings{}, false) == PracticeSettings{});
}

TEST_CASE("The lock switches the practice features off and keeps the numbers", "[license][practice]")
{
    const auto saved = everythingOn();
    const auto effective = effectivePractice(saved, true);

    CHECK_FALSE(effective.repeat);
    CHECK_FALSE(effective.panelShown);
    CHECK_FALSE(effective.countIn);
    CHECK_FALSE(effective.trainer);
    CHECK(effective.rangeMode == RepeatRangeMode::WholeSong);
    CHECK_FALSE(effective.repeatsBars()); // no bar range is placed, repeated or drawn

    // The numbers stay, so that nothing is lost on the way back (and the saved settings themselves are not touched).
    CHECK(effective.hasBars);
    CHECK(effective.fromBar == 5);
    CHECK(effective.toBar == 8);
    CHECK(effective.countInBars == 2);
    CHECK(effective.countInEveryPass);
    CHECK(effective.trainerFrom == 70);
    CHECK(effective.trainerTo == 110);
    CHECK(effective.trainerStep == 4);
    CHECK(effective.trainerEvery == 2);
    CHECK(effective.trainerStopAtEnd);
    CHECK(saved == everythingOn());
}

TEST_CASE("Each refused practice feature has its notice", "[license][practice]")
{
    CHECK(std::string(lockedFeatureNotice(PracticeFeature::Repeat)) == "Repeat needs a license (the trial has ended)");
    CHECK(std::string(lockedFeatureNotice(PracticeFeature::CountIn)) ==
          "Count-in needs a license (the trial has ended)");
    CHECK(std::string(lockedFeatureNotice(PracticeFeature::BarRange)) ==
          "Bar ranges need a license (the trial has ended)");
    CHECK(std::string(lockedFeatureNotice(PracticeFeature::SpeedTrainer)) ==
          "The speed trainer needs a license (the trial has ended)");
}
