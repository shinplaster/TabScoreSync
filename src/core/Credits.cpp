// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/Credits.h"

#include <tss_core/BuildInfo.h>

namespace tss::core
{

juce::String juceVersionString()
{
    return juce::String(TSS_JUCE_VERSION_STRING);
}

const std::vector<Credit>& thirdPartyCredits()
{
    // Keep in step with packaging/THIRD_PARTY_NOTICES.txt (CreditsTests compares them).
    static const std::vector<Credit> credits = {
        {"JUCE", juceVersionString(), "AGPL-3.0", {}, false},
        {"VST3 SDK", "3.8.0", "MIT", "VST3 plug-in", false},
        {"PreSonus Plug-In Extensions", {}, "public domain", "VST3 plug-in", false},
        {"Apple AudioUnitSDK", "1.1.0", "Apache-2.0", "Audio Unit", false},
        {"Bravura music font", "1.482", "SIL Open Font License 1.1", {}, false},
        {"Noto Sans and Noto Serif", {}, "SIL Open Font License 1.1", {}, false},
        {"Monocypher", "4.0.3", "CC0-1.0", {}, false},
        {"VST Compatible logo", {}, "MIT", "About box", false},
        {"Signalsmith Stretch", "1.4.0", "MIT", "Standalone app", false},
        {"Signalsmith Linear", "0.6.4", "MIT", "Standalone app", false},
        // Headers bundled in JUCE, but listed on their own line: the licence (GPLv3) differs from the other libraries.
        {"ASIO SDK", juce::String(TSS_ASIO_SDK_VERSION_STRING), "GPL-3.0", "Standalone app, Windows", false},
        {"Unicode data tables", {}, "Unicode License v3", {}, false},
        {"zlib", "1.3.2", "zlib", {}, true},
        {"libpng", "1.6.58", "libpng-2.0", {}, true},
        {"libjpeg (IJG)", "10", "IJG", {}, true},
        {"HarfBuzz", "15.0.0", "MIT", {}, true},
        {"SheenBidi", "2.9.0", "Apache-2.0", {}, true},
        {"LunaSVG", "3.5.0", "MIT", {}, true},
        {"PlutoVG", "1.3.2", "MIT", {}, true},
    };
    return credits;
}

} // namespace tss::core
