// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/PracticeSettings.h"

namespace tss::core::license
{

/**
 * Whether the limits (the free bars, the practice lock) apply. They apply in the limited mode, and also until the
 * license records have been read (`evaluated` false): the answer is not known yet, and an unknown answer must not give
 * everything away (a program that holds a record file open could keep the read pending for a whole session). The notices
 * and the badge are shown only when `evaluated && limited`, so that a licensed user sees nothing while waiting. Nothing
 * the user saved is changed by waiting: the limits only keep features from taking effect (see practiceLocked()).
 */
constexpr bool limitsApply(bool evaluated, bool limited) noexcept
{
    return !evaluated || limited;
}

/**
 * The practice features of the standalone app after the trial (owner's decision D1 of the standalone polish,
 * 2026-11-28, "option C"): in the limited mode the standalone app stops repeat (the whole song and a bar range), the
 * choice of a bar range, the count-in, the speed trainer, the embedded audio track and the practice panel. Playback and
 * the click still work for the free bars (TrialLimit.h). The plugin build has none of these features and is not
 * affected.
 *
 * The saved settings are never changed by the lock: they only do not take effect while it holds, and they all work
 * again once a license is entered (effectivePractice()).
 *
 * Every part of the UI that greys out or refuses a practice feature asks practiceLocked(), so that the toolbar, the
 * keys and the panel always agree.
 */
constexpr bool practiceLocked(bool standalone, bool limited) noexcept
{
    return standalone && limited; // pass limitsApply(evaluated, limited): the lock also holds until the records are read
}

/** A practice feature that the lock refuses, for the notice that says so. */
enum class PracticeFeature
{
    Repeat,
    BarRange,
    CountIn,
    SpeedTrainer
};

/**
 * The practice settings that take effect: `saved` as it is, or while `locked` the same settings with repeat, the
 * count-in, the speed trainer and the practice panel off and the range mode the whole song (no bar range is placed,
 * repeated or drawn). The numbers (bars, count-in bars, trainer speeds) are kept as they are.
 */
PracticeSettings effectivePractice(const PracticeSettings& saved, bool locked) noexcept;

/** The notice (status bar, tooltip) for a feature that the lock refuses: "Repeat needs a license (the trial has
 * ended)". */
const char* lockedFeatureNotice(PracticeFeature feature) noexcept;

/** The card that the Practice button (and P) shows instead of the panel while the lock holds. */
inline constexpr const char* kPracticeLockedTitle = "Practice needs a license";
inline constexpr const char* kPracticeLockedBody =
    "The trial has ended. Repeat, the count-in, the speed trainer and the audio track are part of the full version. "
    "Playback and the click work for the first 32 bars.";
/** The tooltip of the Practice button while the lock holds. */
inline constexpr const char* kPracticeLockedTooltip = "Practice (needs a license after the trial)";

/** The status bar says this once when a file with an audio track is opened while the lock holds. */
inline constexpr const char* kAudioTrackLockedNotice = "This file has an audio track. Playing it needs a license.";

} // namespace tss::core::license
