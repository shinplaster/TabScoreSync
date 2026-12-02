// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/HostIdentity.h"

#include <array>

namespace tss::core
{

namespace
{

enum class Match
{
    Exact,    // the whole normalized name equals the pattern
    Prefix,   // the normalized name starts with the pattern
    Contains, // the normalized name contains the pattern
};

struct ExecutableRule
{
    Match match;
    const char* pattern; // lower case, without ".exe"
    HostKind kind;
    const char* name; // display name for the kind
};

// Executable names, matched in order against the lower-cased file name without ".exe" (macOS bundle executables have
// no extension). The first match wins, so more specific patterns come first. Plugin bridge and sandbox processes are
// listed next to their DAW because a plugin instance may live in one of them.
constexpr std::array kExecutableRules = {
    ExecutableRule{Match::Prefix, "bitwig", HostKind::Bitwig, "Bitwig Studio"}, // BitwigPluginHost64, BitwigPluginHost-X64-SSE41
    ExecutableRule{Match::Contains, "reaper", HostKind::Reaper, "REAPER"},      // reaper, reaper_host64, reaper_host32
    ExecutableRule{Match::Exact, "fl64", HostKind::FLStudio, "FL Studio"},
    ExecutableRule{Match::Exact, "fl", HostKind::FLStudio, "FL Studio"},
    ExecutableRule{Match::Exact, "ilbridge", HostKind::FLStudio, "FL Studio"}, // FL Studio's plugin bridge
    ExecutableRule{Match::Prefix, "fl studio", HostKind::FLStudio, "FL Studio"},
    ExecutableRule{Match::Exact, "luna", HostKind::Luna, "LUNA"},
    ExecutableRule{Match::Prefix, "studio one", HostKind::StudioOne, "Studio One"},
    ExecutableRule{Match::Prefix, "fender studio pro", HostKind::StudioOne, "Fender Studio Pro"},
    ExecutableRule{Match::Prefix, "studio pro", HostKind::StudioOne, "Fender Studio Pro"}, // Studio One was renamed
    ExecutableRule{Match::Exact, "cakewalk", HostKind::Sonar, "Cakewalk Sonar"},
    ExecutableRule{Match::Prefix, "sonar", HostKind::Sonar, "Cakewalk Sonar"},
    ExecutableRule{Match::Prefix, "cubase", HostKind::Cubase, "Steinberg Cubase"},
    ExecutableRule{Match::Prefix, "nuendo", HostKind::Nuendo, "Steinberg Nuendo"},
    ExecutableRule{Match::Prefix, "ableton live", HostKind::AbletonLive, "Ableton Live"},
    ExecutableRule{Match::Prefix, "waveform", HostKind::Waveform, "Tracktion Waveform"},
    ExecutableRule{Match::Prefix, "pro tools", HostKind::ProTools, "Pro Tools"},
    ExecutableRule{Match::Prefix, "protools", HostKind::ProTools, "Pro Tools"},
    ExecutableRule{Match::Prefix, "logic", HostKind::Logic, "Logic Pro"}, // "Logic Pro" inside the app bundle
    ExecutableRule{Match::Prefix, "garageband", HostKind::GarageBand, "GarageBand"},
    ExecutableRule{Match::Prefix, "pluginval", HostKind::Pluginval, "pluginval"},
    // macOS runs Audio Units of some hosts in this system service. It is not a DAW, so the kind stays Unknown.
    ExecutableRule{Match::Prefix, "auhostingservice", HostKind::Unknown, "AU hosting service (out of process)"},
};

struct DescriptionRule
{
    const char* fragment; // lower case, searched in the JUCE description
    HostKind kind;
};

// Fragments of the strings juce::PluginHostType::getHostDescription() returns ("Ableton Live 11", "Cakewalk by
// Bandlab", "Steinberg Cubase 10.5", "Apple Logic", "ProTools", "Tracktion Waveform", ...). Other known hosts keep
// kind Unknown but still show their JUCE name.
constexpr std::array kDescriptionRules = {
    DescriptionRule{"ableton live", HostKind::AbletonLive},
    DescriptionRule{"bitwig", HostKind::Bitwig},
    DescriptionRule{"cubase", HostKind::Cubase},
    DescriptionRule{"nuendo", HostKind::Nuendo},
    DescriptionRule{"fl studio", HostKind::FLStudio},
    DescriptionRule{"garageband", HostKind::GarageBand},
    DescriptionRule{"logic", HostKind::Logic},
    DescriptionRule{"protools", HostKind::ProTools},
    DescriptionRule{"pro tools", HostKind::ProTools},
    DescriptionRule{"reaper", HostKind::Reaper},
    DescriptionRule{"sonar", HostKind::Sonar},
    DescriptionRule{"cakewalk", HostKind::Sonar},
    DescriptionRule{"studio one", HostKind::StudioOne},
    DescriptionRule{"fender studio pro", HostKind::StudioOne}, // JUCE 9 calls Studio One "Fender Studio Pro"
    DescriptionRule{"tracktion", HostKind::Waveform},
    DescriptionRule{"pluginval", HostKind::Pluginval},
};

bool matches(const juce::String& name, const ExecutableRule& rule)
{
    const juce::String pattern(rule.pattern);
    switch (rule.match)
    {
    case Match::Exact:
        return name == pattern;
    case Match::Prefix:
        return name.startsWith(pattern);
    case Match::Contains:
        return name.contains(pattern);
    }
    return false;
}

} // namespace

HostIdentity identifyHost(const juce::String& juceDescription, const juce::String& hostExecutablePath)
{
    HostIdentity host;

    // Take the last path component by hand so that both separators work on every platform.
    const auto path = hostExecutablePath.trim();
    host.executable = path.substring(path.lastIndexOfAnyOf("/\\") + 1).trim();

    const auto description = juceDescription.trim();
    if (description.isNotEmpty() && description != "Unknown")
    {
        host.name = description;
        const auto lower = description.toLowerCase();
        for (const auto& rule : kDescriptionRules)
        {
            if (lower.contains(rule.fragment))
            {
                host.kind = rule.kind;
                break;
            }
        }
        return host;
    }

    auto normalized = host.executable.toLowerCase();
    if (normalized.endsWith(".exe"))
        normalized = normalized.dropLastCharacters(4);

    for (const auto& rule : kExecutableRules)
    {
        if (matches(normalized, rule))
        {
            host.kind = rule.kind;
            host.name = rule.name;
            host.fromExecutable = true;
            break;
        }
    }
    return host;
}

juce::String describeHost(const HostIdentity& host)
{
    if (host.executable.isEmpty())
        return host.name;
    if (host.fromExecutable && host.kind != HostKind::Unknown)
        return host.name + " (identified from " + host.executable + ")";
    if (host.fromExecutable || host.name == "Unknown")
        return host.name + " (" + host.executable + ")";
    return host.name;
}

const char* shortName(HostKind kind) noexcept
{
    switch (kind)
    {
    case HostKind::Unknown:
        return "unknown";
    case HostKind::AbletonLive:
        return "live";
    case HostKind::Bitwig:
        return "bitwig";
    case HostKind::Cubase:
        return "cubase";
    case HostKind::Nuendo:
        return "nuendo";
    case HostKind::FLStudio:
        return "flstudio";
    case HostKind::GarageBand:
        return "garageband";
    case HostKind::Logic:
        return "logic";
    case HostKind::Luna:
        return "luna";
    case HostKind::ProTools:
        return "protools";
    case HostKind::Reaper:
        return "reaper";
    case HostKind::Sonar:
        return "sonar";
    case HostKind::StudioOne:
        return "studioone";
    case HostKind::Waveform:
        return "waveform";
    case HostKind::Pluginval:
        return "pluginval";
    }
    return "unknown";
}

} // namespace tss::core
