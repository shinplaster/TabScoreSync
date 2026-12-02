// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Where the diagnostic log looks for its switch and where it writes. Both are fixed per OS and built only from JUCE's
 * special locations; no setting, environment variable or file content can move them.
 *
 *   Windows: %LOCALAPPDATA%\TabScoreSync\diagnostic-log.txt, logs in %LOCALAPPDATA%\TabScoreSync\diag\
 *   macOS:   ~/Library/Application Support/TabScoreSync/diagnostic-log.txt, logs in ~/Library/Logs/TabScoreSync/
 *
 * (Other platforms, which are not shipped, use ~/.config/TabScoreSync/.) None of these functions touches the disk
 * except isDiagLogEnabled().
 */

/** The file whose presence turns the log on. Its content is never read. */
juce::File diagLogEnableFile();

/** The folder the log files are written to. It may not exist yet. */
juce::File diagLogOutputFolder();

/** True when the enable file exists (one existsAsFile() call). Call it once, when the processor is created. */
bool isDiagLogEnabled();

} // namespace tss::core
