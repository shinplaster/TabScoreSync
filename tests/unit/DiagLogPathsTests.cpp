// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/diag/DiagLogPaths.h"

#include <catch2/catch_test_macros.hpp>

using namespace tss::core;

TEST_CASE("diag paths: the enable file and the output folder are fixed per-user locations", "[diag]")
{
    const auto enable = diagLogEnableFile();
    const auto output = diagLogOutputFolder();

    CHECK(enable.getFileName() == "diagnostic-log.txt");
    CHECK(enable.getParentDirectory().getFileName() == "TabScoreSync");
    CHECK(juce::File::isAbsolutePath(enable.getFullPathName()));
    CHECK(juce::File::isAbsolutePath(output.getFullPathName()));

#if JUCE_WINDOWS
    const auto local = juce::File::getSpecialLocation(juce::File::windowsLocalAppData);
    CHECK(enable == local.getChildFile("TabScoreSync").getChildFile("diagnostic-log.txt"));
    CHECK(output == local.getChildFile("TabScoreSync").getChildFile("diag"));
    CHECK(enable.isAChildOf(local));
    CHECK(output.isAChildOf(local));
#elif JUCE_MAC
    const auto library = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
    CHECK(library.getFileName() == "Library");
    CHECK(enable == library.getChildFile("Application Support").getChildFile("TabScoreSync").getChildFile("diagnostic-log.txt"));
    CHECK(output == library.getChildFile("Logs").getChildFile("TabScoreSync"));
    CHECK(enable.isAChildOf(juce::File::getSpecialLocation(juce::File::userHomeDirectory)));
    CHECK(output.isAChildOf(juce::File::getSpecialLocation(juce::File::userHomeDirectory)));
#else
    CHECK(enable.isAChildOf(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)));
    CHECK(output.isAChildOf(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)));
#endif
}

TEST_CASE("diag paths: isDiagLogEnabled agrees with the enable file", "[diag]")
{
    // Does not create or delete anything: it only has to agree with the file system as it is.
    CHECK(isDiagLogEnabled() == diagLogEnableFile().existsAsFile());
}
