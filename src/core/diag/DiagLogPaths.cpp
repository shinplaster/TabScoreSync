// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/diag/DiagLogPaths.h"

namespace tss::core
{

namespace
{

constexpr const char* kFolderName = "TabScoreSync";
constexpr const char* kEnableFileName = "diagnostic-log.txt";

/** The per-user folder that holds the enable file (the folder itself is not created here). */
juce::File settingsFolder()
{
#if JUCE_WINDOWS
    return juce::File::getSpecialLocation(juce::File::windowsLocalAppData).getChildFile(kFolderName);
#elif JUCE_MAC
    // userApplicationDataDirectory is ~/Library on macOS.
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Application Support")
        .getChildFile(kFolderName);
#else
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile(kFolderName);
#endif
}

} // namespace

juce::File diagLogEnableFile()
{
    return settingsFolder().getChildFile(kEnableFileName);
}

juce::File diagLogOutputFolder()
{
#if JUCE_WINDOWS
    return settingsFolder().getChildFile("diag");
#elif JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Logs")
        .getChildFile(kFolderName);
#else
    return settingsFolder().getChildFile("diag");
#endif
}

bool isDiagLogEnabled()
{
    return diagLogEnableFile().existsAsFile();
}

} // namespace tss::core
