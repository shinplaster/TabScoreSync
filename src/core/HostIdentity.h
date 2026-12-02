// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

namespace tss::core
{

/** The hosts (DAWs and test tools) that the plugin tells apart. */
enum class HostKind
{
    Unknown,
    AbletonLive,
    Bitwig,
    Cubase,
    Nuendo,
    FLStudio,
    GarageBand,
    Logic,
    Luna,
    ProTools,
    Reaper,
    Sonar,
    StudioOne,
    Waveform,
    Pluginval,
};

/** Who is hosting the plugin. */
struct HostIdentity
{
    HostKind kind = HostKind::Unknown;
    /** Human-readable name; "Unknown" when nothing identifies the host. */
    juce::String name{"Unknown"};
    /** File name of the host executable (as given, with its extension), or empty. */
    juce::String executable;
    /** True when the host was identified from the executable name because JUCE did not know it. */
    bool fromExecutable = false;
};

/**
 * Identifies the host. `juceDescription` is what juce::PluginHostType::getHostDescription() returns; when it is known
 * (not empty, not "Unknown") it decides the name and, when it matches a HostKind, the kind. Otherwise the file name of
 * `hostExecutablePath` is matched against a table of executable names, including the plugin bridge and sandbox
 * processes that hosts use. Hosts that run plugins out of process on macOS (AUHostingService) are reported with a
 * descriptive name but kind Unknown, since they are not a DAW. Never throws; any input is accepted.
 */
HostIdentity identifyHost(const juce::String& juceDescription, const juce::String& hostExecutablePath);

/**
 * One-line text for the Info panel, e.g. "Cakewalk Sonar", "Bitwig Studio (identified from BitwigPluginHost64.exe)" or
 * "Unknown (foo.exe)". The result is not sanitized; pass it through safeExternalText before drawing.
 */
juce::String describeHost(const HostIdentity& host);

/**
 * Short, stable name of a kind: lower-case letters and digits only (for log file names and columns), e.g. "sonar",
 * "flstudio", "unknown". Never empty.
 */
const char* shortName(HostKind kind) noexcept;

} // namespace tss::core
