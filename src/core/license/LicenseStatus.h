// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/LicenseToken.h"
#include "core/license/TrialEvaluator.h"

#include <optional>

namespace tss::core::license
{

enum class LicenseMode
{
    Licensed, // a valid license token for this computer
    Trial,    // inside the 14 days
    Limited   // after the trial (or with a broken trial record or a clock set back): the first 32 played bars only
};

/** The license state of this computer as the UI sees it. Never part of the plugin state saved in projects. */
struct LicenseStatus
{
    LicenseMode mode = LicenseMode::Limited;
    std::optional<LicenseClaims> license; // set when Licensed
    TrialOutcome trial;                   // always evaluated, so the UI can say why it is limited

    bool unlimited() const noexcept
    {
        return mode != LicenseMode::Limited;
    }
};

/** A valid license wins; otherwise the trial decides. */
LicenseStatus combineLicenseStatus(const std::optional<LicenseClaims>& license, const TrialOutcome& trial);

} // namespace tss::core::license
