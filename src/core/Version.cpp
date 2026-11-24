// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/Version.h"

#include <tss_core/BuildInfo.h>

namespace tss::core
{

namespace detail
{
// Defined in the source that BuildStamp.cmake generates in the build directory.
const char* generatedBuildCommit() noexcept;
const char* generatedBuildDate() noexcept;
bool generatedBuildModified() noexcept;
bool generatedBuildCi() noexcept;
} // namespace detail

juce::String versionString()
{
    return juce::String(TSS_VERSION_STRING);
}

BuildStamp buildStamp()
{
    BuildStamp stamp;
    stamp.commit = juce::String(detail::generatedBuildCommit());
    stamp.date = juce::String(detail::generatedBuildDate());
    stamp.modified = detail::generatedBuildModified();
    stamp.ci = detail::generatedBuildCi();
    return stamp;
}

juce::String formatBuildLine(const BuildStamp& stamp)
{
    const auto separator = juce::String::fromUTF8(" \xC2\xB7 ");
    auto line = stamp.commit.isEmpty() ? juce::String("unknown") : stamp.commit;
    if (stamp.date.isNotEmpty())
        line << separator << stamp.date;
    line << separator << (stamp.ci ? "CI" : "local");
    if (stamp.modified)
        line << ", modified";
    return line;
}

} // namespace tss::core
