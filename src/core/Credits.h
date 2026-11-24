// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace tss::core
{

/** One piece of third-party software or data that ships with the plug-in or the app. */
struct Credit
{
    juce::String name;
    /** Empty when the notices give no version (the Noto fonts, the Unicode tables, the PreSonus headers). */
    juce::String version;
    /** Short licence name, e.g. "MIT". */
    juce::String licence;
    /** Where it is used, e.g. "VST3 plug-in"; empty when it is used everywhere. */
    juce::String usedIn;
    /** A library that is bundled inside JUCE (shown on one line in the About box). */
    bool bundledInJuce = false;
};

/**
 * The third-party credits shown in the About box. The list follows packaging/THIRD_PARTY_NOTICES.txt (the notices file
 * is the reference; a unit test checks that every entry, with its version, appears there). The JUCE version comes from
 * TSS_JUCE_VERSION in the top-level CMakeLists.txt.
 */
const std::vector<Credit>& thirdPartyCredits();

/** The JUCE version this build uses ("9.0.5"). */
juce::String juceVersionString();

} // namespace tss::core
