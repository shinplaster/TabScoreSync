// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Writes valid saved-state blobs (serializeState) as seeds for fuzz_plugin_state, and, with a third folder, small WAV
// files (plain, 8/16/24-bit, float, extensible, RF64, with metadata chunks) and an audio-track call sequence for
// fuzz_audio_decode.
//   fuzz_seedgen <output folder> <fixtures folder> [<audio seeds folder>]
// The seeds are never committed; run-fuzz.ps1 regenerates them into its work directory.

#include "core/hash/Sha256.h"
#include "core/state/PluginState.h"
#include "core/state/PluginStateBytes.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include <juce_core/juce_core.h>

using namespace tss::core;

namespace
{

int written = 0;

void putLe(std::string& out, std::uint64_t value, int bytes)
{
    for (int i = 0; i < bytes; ++i)
        out.push_back(static_cast<char>((value >> (8 * i)) & 0xFF));
}

std::string chunk(const char* id, const std::string& body)
{
    std::string out(id, 4);
    putLe(out, body.size(), 4);
    out += body;
    if (body.size() & 1)
        out.push_back('\0');
    return out;
}

/** A small WAV: `format` 1 (PCM), 3 (float) or 0xFFFE (extensible); `extra` chunks go before the data. */
std::string wavBytes(int format, int channels, int bits, int rate, int frames, const std::string& extra, bool rf64)
{
    std::string fmt;
    putLe(fmt, static_cast<std::uint64_t>(format), 2);
    putLe(fmt, static_cast<std::uint64_t>(channels), 2);
    putLe(fmt, static_cast<std::uint64_t>(rate), 4);
    putLe(fmt, static_cast<std::uint64_t>(rate * channels * bits / 8), 4);
    putLe(fmt, static_cast<std::uint64_t>(channels * bits / 8), 2);
    putLe(fmt, static_cast<std::uint64_t>(bits), 2);
    if (format == 0xFFFE)
    {
        putLe(fmt, 22, 2);
        putLe(fmt, static_cast<std::uint64_t>(bits), 2);
        putLe(fmt, channels == 1 ? 4 : 3, 4);
        static const unsigned char kPcmGuid[16] = {0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
                                                   0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};
        fmt.append(reinterpret_cast<const char*>(kPcmGuid), 16);
    }
    std::string samples;
    for (int n = 0; n < frames * channels; ++n)
        for (int b = 0; b < bits / 8; ++b)
            samples.push_back(static_cast<char>((n * 37 + b * 11) & 0xFF));
    std::string body = "WAVE";
    if (rf64)
    {
        std::string ds64;
        putLe(ds64, 0, 8);
        putLe(ds64, samples.size(), 8);
        putLe(ds64, static_cast<std::uint64_t>(frames), 8);
        putLe(ds64, 0, 4);
        body += chunk("ds64", ds64);
    }
    body += chunk("fmt ", fmt) + extra;
    body += "data";
    putLe(body, rf64 ? 0xFFFFFFFFu : samples.size(), 4);
    body += samples;
    std::string out(rf64 ? "RF64" : "RIFF");
    putLe(out, rf64 ? 0xFFFFFFFFu : body.size(), 4);
    return out + body;
}

/** Seeds for fuzz_audio_decode: small WAV variants and one call sequence of its "TSST" mode. */
void writeAudioSeeds(const juce::File& dir)
{
    if (!dir.createDirectory())
        return;
    std::string labels = "adtl";
    for (int i = 0; i < 8; ++i)
    {
        std::string labl;
        putLe(labl, static_cast<std::uint64_t>(i), 4);
        labl += "label";
        labels += chunk("labl", labl);
    }
    std::string cue;
    putLe(cue, 1, 4);
    putLe(cue, 0, 4);
    putLe(cue, 10, 4);
    cue += "data";
    putLe(cue, 0, 12);
    const std::string metadata = chunk("LIST", labels) + chunk("cue ", cue) + chunk("bext", std::string(32, 'b'));
    // A buffer with stretchers, a playable mapping (token 1), blocks at 50 % and at 100 %.
    std::string track = "TSST";
    const unsigned char kOps[] = {0x00, 0x00, 0x08, 0x12, // buffer: 2048 frames, stretch, token 1
                                  0x01, 0x11, 0x10, 0x00, 0x80, 0x00, 0x10, 0x00, // mapping: playable, token 1
                                  0x02, 0x00, 0x01, 0x32, 0x03, 0x00, 0x00,       // block: 256, 50 %, playing
                                  0x02, 0x00, 0x01, 0x64, 0x01, 0x00, 0x00};      // block: 256, 100 %, playing
    track.append(reinterpret_cast<const char*>(kOps), sizeof(kOps));
    const std::pair<const char*, std::string> seeds[] = {
        {"pcm16-mono-8k.wav", wavBytes(1, 1, 16, 8000, 200, {}, false)},
        {"pcm24-stereo-48k.wav", wavBytes(1, 2, 24, 48000, 100, {}, false)},
        {"float32-stereo-44k.wav", wavBytes(3, 2, 32, 44100, 100, {}, false)},
        {"extensible-16.wav", wavBytes(0xFFFE, 2, 16, 48000, 100, {}, false)},
        {"rf64-16.wav", wavBytes(1, 2, 16, 48000, 100, {}, true)},
        {"pcm16-metadata.wav", wavBytes(1, 1, 16, 22050, 100, metadata, false)},
        {"pcm8-mono.wav", wavBytes(1, 1, 8, 11025, 200, {}, false)},
        {"track-sequence.bin", track},
    };
    for (const auto& [name, bytes] : seeds)
        if (dir.getChildFile(name).replaceWithData(bytes.data(), bytes.size()))
            ++written;
}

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
        std::fprintf(stderr, "usage: fuzz_seedgen <output folder> <fixtures folder> [<audio seeds folder>]\n");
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

    if (argc >= 4)
        writeAudioSeeds(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[3])));

    std::printf("fuzz_seedgen: wrote %d seeds to %s\n", written, out.getFullPathName().toRawUTF8());
    return written > 0 ? 0 : 1;
}
