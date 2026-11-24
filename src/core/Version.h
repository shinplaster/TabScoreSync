// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

namespace tss::core
{

/** Returns the product version as "major.minor.patch", taken from the CMake project version. */
juce::String versionString();

/** What identifies one build; generated at build time (BuildStamp.cmake). */
struct BuildStamp
{
    /** Short git commit hash, or "unknown" when the build could not ask git. */
    juce::String commit{"unknown"};
    /** UTC date of the build, "YYYY-MM-DD". */
    juce::String date;
    /** The working tree had uncommitted changes. */
    bool modified = false;
    /** Built by GitHub Actions (CI); otherwise a local build. */
    bool ci = false;
};

/** The stamp of this build. */
BuildStamp buildStamp();

/**
 * One line for the Info panel and the diagnostics, e.g. "a1b2c3d · 2026-12-01 · CI" or
 * "a1b2c3d · 2026-12-01 · local, modified". The separator is U+00B7, which the embedded fonts have.
 */
juce::String formatBuildLine(const BuildStamp& stamp);

} // namespace tss::core
