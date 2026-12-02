// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/HostIdentity.h"

#include <catch2/catch_test_macros.hpp>

#include <iterator>
#include <set>
#include <string>
#include <utility>

using namespace tss::core;

TEST_CASE("identifyHost: a host that JUCE knows", "[host]")
{
    const auto check = [](const char* description, HostKind kind)
    {
        const auto host = identifyHost(description, "C:\\whatever\\other.exe");
        INFO(description);
        CHECK(host.kind == kind);
        CHECK(host.name == description);
        CHECK_FALSE(host.fromExecutable);
        CHECK(host.executable == "other.exe");
    };
    check("Cakewalk Sonar", HostKind::Sonar);
    check("Cakewalk by Bandlab", HostKind::Sonar);
    check("Cakewalk Sonar 8", HostKind::Sonar);
    check("Steinberg Cubase 10.5", HostKind::Cubase);
    check("Steinberg Nuendo", HostKind::Nuendo);
    check("Ableton Live 11", HostKind::AbletonLive);
    check("Bitwig Studio", HostKind::Bitwig);
    check("FL Studio", HostKind::FLStudio);
    check("Reaper", HostKind::Reaper);
    check("Studio One", HostKind::StudioOne);
    check("Fender Studio Pro", HostKind::StudioOne);
    check("Tracktion Waveform", HostKind::Waveform);
    check("Tracktion 3", HostKind::Waveform);
    check("Apple Logic", HostKind::Logic);
    check("Apple GarageBand", HostKind::GarageBand);
    check("ProTools", HostKind::ProTools);
    check("pluginval", HostKind::Pluginval);
    // Known to JUCE, but not a kind of ours: the name stays, the kind is Unknown.
    check("Ardour", HostKind::Unknown);
    check("JUCE AudioPluginHost", HostKind::Unknown);
}

TEST_CASE("identifyHost: the JUCE description wins over the executable", "[host]")
{
    const auto host = identifyHost("Cakewalk Sonar", "C:\\Program Files\\LUNA\\LUNA.exe");
    CHECK(host.kind == HostKind::Sonar);
    CHECK_FALSE(host.fromExecutable);
    CHECK(identifyHost("  Reaper  ", "").name == "Reaper");
}

TEST_CASE("identifyHost: executables of hosts that JUCE does not know", "[host]")
{
    const auto check = [](const char* path, HostKind kind, const char* name, const char* executable)
    {
        const auto host = identifyHost("Unknown", path);
        INFO(path);
        CHECK(host.kind == kind);
        CHECK(host.name == name);
        CHECK(host.executable == executable);
        CHECK(host.fromExecutable);
    };
    check("C:\\Program Files\\LUNA\\LUNA.exe", HostKind::Luna, "LUNA", "LUNA.exe");
    check("C:\\Program Files\\Bitwig Studio\\5.2\\BitwigPluginHost64.exe", HostKind::Bitwig, "Bitwig Studio",
          "BitwigPluginHost64.exe");
    check("C:\\Program Files\\Bitwig Studio\\BitwigPluginHost-X64-SSE41.exe", HostKind::Bitwig, "Bitwig Studio",
          "BitwigPluginHost-X64-SSE41.exe");
    check("C:\\Program Files\\REAPER (x64)\\reaper_host64.exe", HostKind::Reaper, "REAPER", "reaper_host64.exe");
    check("C:\\Program Files\\REAPER (x64)\\reaper_host32.exe", HostKind::Reaper, "REAPER", "reaper_host32.exe");
    check("C:\\Program Files\\Image-Line\\FL Studio 21\\FL64.exe", HostKind::FLStudio, "FL Studio", "FL64.exe");
    check("C:\\Program Files\\Image-Line\\FL Studio 21\\FL.exe", HostKind::FLStudio, "FL Studio", "FL.exe");
    check("C:\\Program Files\\Image-Line\\FL Studio 21\\ilbridge.exe", HostKind::FLStudio, "FL Studio", "ilbridge.exe");
    check("C:\\Program Files\\PreSonus\\Studio One 6\\Studio One.exe", HostKind::StudioOne, "Studio One", "Studio One.exe");
    check("C:\\Program Files\\Fender\\Studio Pro\\Studio Pro.exe", HostKind::StudioOne, "Fender Studio Pro",
          "Studio Pro.exe");
    check("C:\\Program Files\\Cakewalk\\Cakewalk Core\\Cakewalk.exe", HostKind::Sonar, "Cakewalk Sonar", "Cakewalk.exe");
    check("C:\\Program Files\\Cakewalk\\Sonar\\Sonar.exe", HostKind::Sonar, "Cakewalk Sonar", "Sonar.exe");
    check("C:\\Program Files\\Steinberg\\Cubase 13\\Cubase13.exe", HostKind::Cubase, "Steinberg Cubase", "Cubase13.exe");
    check("C:\\Program Files\\Steinberg\\Nuendo 12\\Nuendo12.exe", HostKind::Nuendo, "Steinberg Nuendo", "Nuendo12.exe");
    check("C:\\ProgramData\\Ableton\\Live 12 Suite\\Program\\Ableton Live 12 Suite.exe", HostKind::AbletonLive,
          "Ableton Live", "Ableton Live 12 Suite.exe");
    check("C:\\Program Files\\Tracktion\\Waveform 13\\Waveform13.exe", HostKind::Waveform, "Tracktion Waveform",
          "Waveform13.exe");
    check("C:\\Program Files\\Avid\\Pro Tools\\Pro Tools.exe", HostKind::ProTools, "Pro Tools", "Pro Tools.exe");
    check("C:\\tools\\pluginval.exe", HostKind::Pluginval, "pluginval", "pluginval.exe");
}

TEST_CASE("identifyHost: macOS paths and both separators", "[host]")
{
    auto host = identifyHost("Unknown", "/Applications/Logic Pro.app/Contents/MacOS/Logic Pro");
    CHECK(host.kind == HostKind::Logic);
    CHECK(host.name == "Logic Pro");
    CHECK(host.executable == "Logic Pro");
    CHECK(host.fromExecutable);

    host = identifyHost("", "/Applications/GarageBand.app/Contents/MacOS/GarageBand");
    CHECK(host.kind == HostKind::GarageBand);

    host = identifyHost("Unknown", "/Applications/REAPER.app/Contents/MacOS/REAPER");
    CHECK(host.kind == HostKind::Reaper);

    host = identifyHost("Unknown", "C:/Program Files/LUNA/LUNA.exe"); // forward slashes
    CHECK(host.kind == HostKind::Luna);
    host = identifyHost("Unknown", "C:\\Program Files/LUNA\\luna.exe"); // mixed
    CHECK(host.kind == HostKind::Luna);
}

TEST_CASE("identifyHost: case-insensitive and surrounded by whitespace", "[host]")
{
    CHECK(identifyHost("Unknown", "C:\\LUNA\\luna.EXE").kind == HostKind::Luna);
    CHECK(identifyHost("Unknown", "c:\\x\\BITWIGPLUGINHOST64.EXE").kind == HostKind::Bitwig);
    CHECK(identifyHost("Unknown", "  C:\\x\\studio one.exe  ").kind == HostKind::StudioOne);
    CHECK(identifyHost("unknown", "C:\\x\\LUNA.exe").kind == HostKind::Unknown); // JUCE's spelling is "Unknown" exactly
    CHECK(identifyHost("CAKEWALK sonar", "").kind == HostKind::Sonar);
}

TEST_CASE("identifyHost: the macOS AU hosting service is not a DAW", "[host]")
{
    for (const char* path : {"/System/Library/Frameworks/AudioToolbox.framework/AUHostingService.xpc/Contents/MacOS/AUHostingService",
                             "/System/Library/Frameworks/AudioToolbox.framework/XPCServices/AUHostingServiceXPC_arrow.xpc/Contents/MacOS/AUHostingServiceXPC_arrow"})
    {
        const auto host = identifyHost("Unknown", path);
        CHECK(host.kind == HostKind::Unknown);
        CHECK(host.name == "AU hosting service (out of process)");
        CHECK(host.fromExecutable);
        CHECK(describeHost(host).startsWith("AU hosting service (out of process) ("));
    }
}

TEST_CASE("identifyHost: unknown, empty and garbage input", "[host]")
{
    auto host = identifyHost("Unknown", "/Applications/Foo.app/Contents/MacOS/Foo");
    CHECK(host.kind == HostKind::Unknown);
    CHECK(host.name == "Unknown");
    CHECK(host.executable == "Foo");
    CHECK_FALSE(host.fromExecutable);

    host = identifyHost("", "");
    CHECK(host.kind == HostKind::Unknown);
    CHECK(host.name == "Unknown");
    CHECK(host.executable.isEmpty());

    host = identifyHost("Unknown", "C:\\dir\\");
    CHECK(host.kind == HostKind::Unknown);
    CHECK(host.executable.isEmpty());

    host = identifyHost("Unknown", "\\\\//..\\");
    CHECK(host.kind == HostKind::Unknown);
    CHECK(identifyHost("Unknown", ".exe").kind == HostKind::Unknown);
    CHECK(identifyHost(juce::String::fromUTF8("\xE3\x82\xAE\xE3\x82\xBF\xE3\x83\xBC"), "\x01\x02").kind == HostKind::Unknown);
}

TEST_CASE("describeHost: the text of the Info panel", "[host]")
{
    CHECK(describeHost(identifyHost("Cakewalk Sonar", "C:\\Program Files\\Cakewalk\\Sonar.exe")) == "Cakewalk Sonar");
    CHECK(describeHost(identifyHost("Unknown", "C:\\Bitwig\\BitwigPluginHost64.exe")) ==
          "Bitwig Studio (identified from BitwigPluginHost64.exe)");
    CHECK(describeHost(identifyHost("Unknown", "C:\\Program Files\\Foo\\foo.exe")) == "Unknown (foo.exe)");
    CHECK(describeHost(identifyHost("Unknown", "/Applications/Foo.app/Contents/MacOS/Foo")) == "Unknown (Foo)");
    CHECK(describeHost(identifyHost("Unknown", "Host.exe")) == "Unknown (Host.exe)");
    CHECK(describeHost(identifyHost("", "")) == "Unknown");
    CHECK(describeHost(identifyHost("Unknown", "C:\\dir\\")) == "Unknown");
    CHECK(describeHost(identifyHost("Ardour", "/usr/bin/ardour8")) == "Ardour");
}

TEST_CASE("shortName: every kind has a distinct, lower-case alphanumeric name", "[host][diag]")
{
    const std::pair<HostKind, const char*> expected[] = {
        {HostKind::Unknown, "unknown"},       {HostKind::AbletonLive, "live"},   {HostKind::Bitwig, "bitwig"},
        {HostKind::Cubase, "cubase"},         {HostKind::Nuendo, "nuendo"},      {HostKind::FLStudio, "flstudio"},
        {HostKind::GarageBand, "garageband"}, {HostKind::Logic, "logic"},        {HostKind::Luna, "luna"},
        {HostKind::ProTools, "protools"},     {HostKind::Reaper, "reaper"},      {HostKind::Sonar, "sonar"},
        {HostKind::StudioOne, "studioone"},   {HostKind::Waveform, "waveform"},  {HostKind::Pluginval, "pluginval"},
    };
    std::set<std::string> seen;
    for (const auto& [kind, name] : expected)
    {
        const std::string actual = shortName(kind);
        CHECK(actual == name);
        CHECK_FALSE(actual.empty());
        for (const char c : actual)
            CHECK(((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')));
        seen.insert(actual);
    }
    CHECK(seen.size() == std::size(expected));
    // Every HostKind up to the last one is covered by the table above.
    CHECK(std::size(expected) == static_cast<std::size_t>(HostKind::Pluginval) + 1);
}
