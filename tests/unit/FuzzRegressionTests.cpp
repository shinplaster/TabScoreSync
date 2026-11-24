// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Replays the inputs that the fuzzers (tests/fuzz) found, through the very code the fuzz targets run
// (tests/fuzz/FuzzPipeline.cpp). Every file under tests/fixtures/fuzz/<target>/ must be handled without a crash, a hang
// or a sanitizer report; what the result is does not matter. A new finding is added there as a minimised file (see
// tests/fixtures/fuzz/README.txt), after the bug it showed was fixed.

#include "fuzz/FuzzPipeline.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <juce_core/juce_core.h>

namespace
{

using FuzzFunction = void (*)(const std::uint8_t*, std::size_t);

struct Target
{
    const char* folder;
    FuzzFunction run;
};

const Target kTargets[] = {
    {"gp_archive", &tss::fuzz::fuzzGpArchive},
    {"gpif_xml", &tss::fuzz::fuzzGpifXml},
    {"plugin_state", [](const std::uint8_t* data, std::size_t size) { tss::fuzz::fuzzPluginState(data, size); }},
};

juce::File fuzzFixtureDir(const char* folder)
{
    return juce::File(juce::String::fromUTF8(TSS_FIXTURES_DIR)).getChildFile("fuzz").getChildFile(folder);
}

void replay(const juce::File& file, FuzzFunction run)
{
    tss::fuzz::exhaustiveLayouts = true;
    juce::MemoryBlock block;
    REQUIRE(file.loadFileAsData(block));
    run(static_cast<const std::uint8_t*>(block.getData()), block.getSize());
}

} // namespace

TEST_CASE("fuzz regression: every committed input is handled", "[fuzz]")
{
    for (const auto& target : kTargets)
    {
        const auto dir = fuzzFixtureDir(target.folder);
        REQUIRE(dir.isDirectory());
        for (const auto& file : dir.findChildFiles(juce::File::findFiles, false))
        {
            if (file.getFileName() == "README.txt" || file.getFileName() == ".gitkeep")
                continue;
            INFO(target.folder << "/" << file.getFileName().toStdString());
            replay(file, target.run);
        }
    }
}

TEST_CASE("fuzz pipeline: degenerate inputs", "[fuzz]")
{
    tss::fuzz::exhaustiveLayouts = true;
    const std::uint8_t one = 0;
    for (const auto& target : kTargets)
    {
        target.run(&one, 0);
        target.run(&one, 1);
    }
}

TEST_CASE("fuzz pipeline: the real fixtures go through the downstream stages", "[fuzz]")
{
    // The seeds of the fuzz targets are these files: the pipeline must be happy with all of them.
    const juce::File dir{juce::String::fromUTF8(TSS_FIXTURES_DIR)};
    const auto files = dir.findChildFiles(juce::File::findFiles, false, "*.gp");
    REQUIRE_FALSE(files.isEmpty());
    for (const auto& file : files)
    {
        INFO(file.getFileName().toStdString());
        replay(file, &tss::fuzz::fuzzGpArchive);
    }
}
