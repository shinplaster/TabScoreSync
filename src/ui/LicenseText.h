// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/LicenseStatus.h"
#include "license/LicenseSync.h"
#include "ui/DisplayModel.h"

#include <juce_core/juce_core.h>

namespace tss::ui
{

/**
 * Where the "Buy" buttons lead: the product site's purchase section (Polar and BOOTH are linked from there).
 * TODO(release): the final purchase URL is not decided yet (owner, 2026-11-26); this is the only place to change.
 */
inline constexpr const char* kPurchaseUrl = "https://shinplaster.github.io/TabScoreSync/#buy";

/** The text of the status bar badge ("Trial: 12 days left", "Trial ended"); empty when licensed. */
juce::String licenseBadgeText(const core::license::LicenseStatus& status);
Tone licenseBadgeTone(const core::license::LicenseStatus& status);

/** One line for the About box and "Copy diagnostics" ("Licensed (Polar ****-E304DA)", "Trial, 12 days left"). */
juce::String licenseSummary(const core::license::LicenseStatus& status);

/** The mode only, for "Copy diagnostics" (no label: it holds part of a key or an order number). */
juce::String licenseMode(const core::license::LicenseStatus& status);

/** The explanation at the top of the license panel. */
juce::String licenseExplanation(const core::license::LicenseStatus& status);

/** The notice over the score when the cursor is held at the end of the free bars (32 played bars). */
inline constexpr const char* kTrialLimitNotice =
    "The trial has ended: the cursor follows the first 32 bars played (repeats count as played bars).";

/** The result of an activation or a deactivation, for the license panel. */
juce::String licenseActionMessage(const license::LicenseSync::ActionResult& result, bool deactivation);
Tone licenseActionTone(const license::LicenseSync::ActionResult& result);

} // namespace tss::ui
