// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/LicenseText.h"

namespace tss::ui
{

using core::license::LicenseInputKind;
using core::license::LicenseMode;
using core::license::LicenseStatus;
using core::license::TrialStatus;
using ActionError = license::LicenseSync::ActionError;

namespace
{

juce::String daysText(int days)
{
    return juce::String(days) + (days == 1 ? " day" : " days");
}

} // namespace

juce::String licenseBadgeText(const LicenseStatus& status)
{
    switch (status.mode)
    {
    case LicenseMode::Licensed:
        return {};
    case LicenseMode::Trial:
        return "Trial: " + daysText(status.trial.daysLeft) + " left";
    case LicenseMode::Limited:
        break;
    }
    switch (status.trial.status)
    {
    case TrialStatus::ClockSetBack:
        return "Check the clock";
    case TrialStatus::StorageUnavailable:
        return "License records unavailable";
    default:
        return "Trial ended";
    }
}

Tone licenseBadgeTone(const LicenseStatus& status)
{
    if (status.mode == LicenseMode::Trial)
        return status.trial.daysLeft <= 3 ? Tone::Warning : Tone::Neutral;
    return status.mode == LicenseMode::Limited ? Tone::Warning : Tone::Neutral;
}

juce::String licenseSummary(const LicenseStatus& status)
{
    switch (status.mode)
    {
    case LicenseMode::Licensed:
        return "Licensed" + (status.license && !status.license->label.empty()
                                 ? " (" + juce::String(juce::CharPointer_UTF8(status.license->label.c_str())) + ")"
                                 : juce::String());
    case LicenseMode::Trial:
        return "Trial, " + daysText(status.trial.daysLeft) + " left";
    case LicenseMode::Limited:
        break;
    }
    switch (status.trial.status)
    {
    case TrialStatus::ClockSetBack:
        return "Limited (the clock is set back)";
    case TrialStatus::StorageUnavailable:
        return "Limited (license records unavailable)";
    case TrialStatus::Tampered:
        return "Limited (trial records changed)";
    default:
        return "Limited (trial ended)";
    }
}

juce::String licenseMode(const LicenseStatus& status)
{
    switch (status.mode)
    {
    case LicenseMode::Licensed:
        return "Licensed";
    case LicenseMode::Trial:
        return "Trial, " + daysText(status.trial.daysLeft) + " left";
    case LicenseMode::Limited:
        break;
    }
    return licenseSummary(status); // the limited mode carries no personal data
}

static juce::String baseLicenseExplanation(const LicenseStatus& status)
{
    switch (status.mode)
    {
    case LicenseMode::Licensed:
        if (status.license && status.license->source == core::license::LicenseSource::Offline)
            return "This computer is licensed with an activation code. Thank you for buying TabScoreSync! Deactivating "
                   "it here does not free its place on the server: ask the maker for that.";
        return "This computer is licensed. Thank you for buying TabScoreSync!";
    case LicenseMode::Trial:
        return "Trial: " + daysText(status.trial.daysLeft) +
               " left with every feature. After the trial the cursor follows the DAW for the first 32 bars played "
               "of each song (repeats count as played bars). Buy a license to keep using all of it.";
    case LicenseMode::Limited:
        break;
    }
    switch (status.trial.status)
    {
    case TrialStatus::ClockSetBack:
        return "The computer's clock is earlier than a time TabScoreSync has already seen. Please check the date and "
               "time. If they are right, TabScoreSync corrects this once it can reach the license server (restart it "
               "while online). Until then the cursor follows the first 32 bars played of each song (repeats count as "
               "played bars).";
    case TrialStatus::StorageUnavailable:
        return "TabScoreSync could not read or save its license records (another program may be holding them). The "
               "cursor follows the first 32 bars played of each song (repeats count as played bars) for now; restart "
               "the app or the DAW to try again.";
    case TrialStatus::Tampered:
        return "The trial has ended (its records were changed or damaged). The cursor follows the first 32 bars "
               "played of each song (repeats count as played bars). Buy a license to use all of it.";
    default:
        return "The trial has ended. The cursor follows the first 32 bars played of each song (repeats count as played "
               "bars). Buy a license to use all of it.";
    }
}

juce::String licenseExplanation(const LicenseStatus& status, bool standalone)
{
    auto text = baseLicenseExplanation(status);
    if (standalone && status.mode != LicenseMode::Licensed)
        text << " " << kStandalonePracticeLicenseNote;
    return text;
}

juce::String licenseActionMessage(const license::LicenseSync::ActionResult& result, bool deactivation)
{
    switch (result.error)
    {
    case ActionError::None:
        return deactivation ? "This computer has been deactivated." : "Activated. Thank you!";
    case ActionError::InvalidInput:
        return "This is not a license key or a BOOTH order number.";
    case ActionError::NotFound:
        return result.kind == LicenseInputKind::BoothOrder
                   ? "This BOOTH order number is not registered yet. Orders are usually registered within 24 hours of "
                     "the purchase; please try again later."
                   : "This license key is not valid (or it was refunded).";
    case ActionError::LimitReached:
        return result.kind == LicenseInputKind::PolarKey
                   ? "This key is already active on its maximum number of computers. Deactivate it on one of them, or "
                     "remove a computer in the Polar customer portal."
                   : "This license is already active on its maximum number of computers. Deactivate it on one of them, "
                     "or ask the maker for a reset (BOOTH buyers: a BOOTH message).";
    case ActionError::Revoked:
        return "This license has been blocked.";
    case ActionError::RateLimited:
        return deactivation
                   ? "Too many attempts, or this license was deactivated 6 times in the last 30 days. Please try "
                     "again later."
                   : "Too many attempts. Please try again in an hour.";
    case ActionError::Unavailable:
        return "Could not reach the license server. Check the internet connection and try again.";
    case ActionError::Rejected:
        return "The answer of the license server was not valid for this computer. Please report it on GitHub Issues.";
    case ActionError::NotOfflineToken:
        return "This is not an offline activation code. Please activate with your license key or BOOTH order number "
               "instead.";
    case ActionError::StorageFailed:
        return "The license could not be saved on this computer. Please try again.";
    case ActionError::NoMachineIdentity:
        return "This computer has no identity that a license can be tied to. Please report it on GitHub Issues.";
    }
    return {};
}

Tone licenseActionTone(const license::LicenseSync::ActionResult& result)
{
    return result.error == ActionError::None ? Tone::Good : Tone::Error;
}

} // namespace tss::ui
