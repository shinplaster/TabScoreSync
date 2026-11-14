// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/Version.h"

#include <tss_core/BuildInfo.h>

namespace tss::core
{

juce::String versionString()
{
    return juce::String(TSS_VERSION_STRING);
}

} // namespace tss::core
