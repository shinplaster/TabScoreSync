// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Writes valid saved-state blobs (serializeState) as seeds for fuzz_plugin_state.
//   fuzz_seedgen <output folder> <fixtures folder>
// The seeds are never committed; run-fuzz.ps1 regenerates them into its work directory.

#include "core/hash/Sha256.h"
#include "core/state/PluginState.h"
#include "core/state/PluginStateBytes.h"

#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include <juce_core/juce_core.h>

using namespace tss::core;

namespace
{

int written = 0;

void writeSeed(const juce::File& dir, const juce::String& name, const PluginState& state, bool embed)
{
    StateWriteOptions options;
    options.homePath = R"(C:\Users\fuzz)";
    options.allowEmbedding = embed;
    const auto bytes = serializeState(state, options);
    if (!bytes)
        return;
    const auto file = dir.getChildFile(name + ".state");
    if (file.replaceWithData(bytes->getData(), bytes->getSize()))
        ++written;
}

std::shared_ptr<const juce::MemoryBlock> readFixture(const juce::File& dir, const juce::String& name)
{
    auto block = std::make_shared<juce::MemoryBlock>();
    if (!dir.getChildFile(name + ".gp").loadFileAsData(*block))
        return nullptr;
    return block;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: fuzz_seedgen <output folder> <fixtures folder>\n");
        return 2;
    }
    const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
    const juce::File fixtures = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2]));
    if (!out.createDirectory())
    {
        std::fprintf(stderr, "cannot create %s\n", out.getFullPathName().toRawUTF8());
        return 1;
    }

    // 1. The empty state and a path-only state.
    PluginState empty;
    writeSeed(out, "empty", empty, false);

    PluginState pathOnly;
    pathOnly.filePath = R"(C:\Music\song.gp)";
    pathOnly.sync.anchorDawPpq = 16.0;
    pathOnly.sync.displayOffsetMs = -120.0;
    pathOnly.sync.expandRepeats = false;
    pathOnly.editorWidth = 1000;
    pathOnly.editorHeight = 700;
    pathOnly.standalone.tempoMode = TempoMode::Manual;
    pathOnly.standalone.manualBpm = 90.0;
    pathOnly.standalone.rate = 0.75;
    pathOnly.metronome.enabled = true;
    pathOnly.metronome.volume = 0.4;
    writeSeed(out, "path_only", pathOnly, false);

    PluginState network = pathOnly;
    network.filePath = R"(\\server\share\song.gp)";
    writeSeed(out, "path_network", network, false);

    PluginState tilde = pathOnly;
    tilde.filePath = R"(C:\Users\fuzz\Music\song.gp)"; // saved as "~/Music/song.gp"
    writeSeed(out, "path_home", tilde, false);

    // 2. A view with several tracks and per-track notation, without a score.
    PluginState multiNoScore = pathOnly;
    multiNoScore.view.trackIndex = 2;
    multiNoScore.view.trackName = "Lead";
    multiNoScore.view.zoom = 1.5;
    multiNoScore.view.scrollMode = AutoScrollMode::Smooth;
    multiNoScore.view.layoutMode = LayoutMode::Horizontal;
    multiNoScore.view.pinHeader = false;
    multiNoScore.view.notationOverrides = {{2, "Lead", NotationMode::Standard}, {0, "Bass", NotationMode::Both}};
    multiNoScore.view.shownTracks = {{2, "Lead"}, {0, "Bass"}, {1, "Piano"}};
    writeSeed(out, "view_multi", multiNoScore, false);

    // 3. States that carry a score: single track, several tracks, drums, a grand staff.
    struct Embed
    {
        const char* fixture;
        int track;
        bool multi;
        NotationMode mode;
        LayoutMode layout;
    };
    const Embed embeds[] = {
        {"simple_44", -1, false, NotationMode::Tab, LayoutMode::Page},
        {"multitrack", 1, true, NotationMode::Both, LayoutMode::Page},
        {"band", 0, true, NotationMode::Standard, LayoutMode::Horizontal},
        {"drums", 0, false, NotationMode::Tab, LayoutMode::Page},
        {"piano_grand", 0, false, NotationMode::Standard, LayoutMode::Page},
        {"repeats", -1, false, NotationMode::Both, LayoutMode::Horizontal},
        {"staff", 0, false, NotationMode::Both, LayoutMode::Page},
    };
    for (const auto& e : embeds)
    {
        const auto bytes = readFixture(fixtures, e.fixture);
        if (bytes == nullptr)
        {
            std::fprintf(stderr, "missing fixture %s\n", e.fixture);
            continue;
        }
        PluginState state = pathOnly;
        state.filePath = juce::String(R"(C:\Music\)") + e.fixture + ".gp";
        state.embeddedBytes = bytes;
        state.embeddedSha256 = sha256Hex(bytes->getData(), bytes->getSize());
        state.view.trackIndex = e.track;
        state.view.layoutMode = e.layout;
        if (e.track >= 0)
            state.view.notationOverrides = {{e.track, juce::String(), e.mode}};
        if (e.multi)
            state.view.shownTracks = {{0, juce::String()}, {1, juce::String()}, {2, juce::String()}};
        writeSeed(out, juce::String("embed_") + e.fixture, state, true);

        if (std::string(e.fixture) == "simple_44")
        {
            PluginState noPath = state;
            noPath.filePath = juce::String(); // only the saved copy
            writeSeed(out, "embed_nopath", noPath, true);
        }
    }

    std::printf("fuzz_seedgen: wrote %d seeds to %s\n", written, out.getFullPathName().toRawUTF8());
    return written > 0 ? 0 : 1;
}
