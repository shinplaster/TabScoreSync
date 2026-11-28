// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The audio of the Standalone app's audio track, three ways, chosen by the first bytes of the input:
//  - "PK\3\4": a .gp file: loadScore, and when it has an embedded audio file, readEntry and the decoder (the path of
//    AudioTrackService).
//  - "TSST": a sequence of calls to core::StandaloneAudioTrack (buffers, mappings, blocks with segments, rates, channel
//    counts, device stops), with real Signalsmith stretchers; the output must stay finite and bounded.
//  - anything else: the bytes of an embedded audio file (Content/Assets/...), sniffed and decoded with JUCE's WAV and
//  MP3
//    decoders at a device rate the input picks (8 to 384 kHz, so the resampler sees ratios from 1/48 to 24).
// The length limit is 10 seconds at 44.1 kHz instead of 30 minutes, and shorter at higher device rates (about 1.1 s at
// 384 kHz, where the conversion costs most): the product's limit only adds time to an input (garbage that looks like MP3
// frames decodes for minutes), not new paths, and libFuzzer counts more than 10 s per input (with ASan) as a timeout. Resource bombs that need large inputs (the WAV metadata of the security review of 2026-11-28) are covered by
// unit tests (tests/audio), not here: libFuzzer's inputs are small.

#include "audio/EmbeddedAudioDecoder.h"
#include "audio/SignalsmithTimeStretcher.h"
#include "core/gpif/GpArchiveReader.h"
#include "core/gpif/ScoreLoader.h"
#include "core/sync/StandaloneAudioTrack.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace
{

constexpr double kRates[] = {8000.0, 22050.0, 44100.0, 48000.0, 96000.0, 192000.0, 384000.0};

[[noreturn]] void invariant(const char* what)
{
    std::fprintf(stderr, "AUDIO INVARIANT: %s\n", what);
    std::fflush(stderr);
    std::abort();
}

void decodeAndCheck(const void* data, std::size_t size, double rate)
{
    tss::audio::DecodeLimits limits;
    limits.maxSeconds = std::clamp(10.0 * 44100.0 / rate, 1.0, 10.0);
    const auto result = tss::audio::decodeEmbeddedAudio(data, size, rate, nullptr, limits);
    if (result.status != tss::audio::DecodeStatus::Ok)
        return;
    const auto& audio = result.audio;
    if (audio == nullptr || audio->samples.size() != audio->frames * 2 || audio->sampleRate != rate ||
        static_cast<double>(audio->frames) > limits.maxSeconds * rate + 1.0)
        invariant("inconsistent decode result");
}

void fuzzArchive(const std::uint8_t* data, std::size_t size)
{
    const auto loaded = tss::core::loadScore(data, size);
    if (!loaded.ok() || !loaded.score->backingTrack || loaded.score->backingTrack->embeddedFilePath.empty())
        return;
    const auto entry = tss::core::GpArchiveReader::readEntry(data, size, loaded.score->backingTrack->embeddedFilePath,
                                                             4 * 1024 * 1024);
    if (!entry.ok())
        return;
    if (entry.bytes == nullptr || entry.bytes->getSize() == 0 || entry.bytes->getSize() > 4 * 1024 * 1024)
        invariant("readEntry returned more than its limit");
    decodeAndCheck(entry.bytes->getData(), entry.bytes->getSize(), kRates[size % std::size(kRates)]);
}

/** Reads the input as a sequence of small numbers. */
struct Cursor
{
    const std::uint8_t* data;
    std::size_t size;
    std::size_t pos = 0;

    bool done() const
    {
        return pos >= size;
    }
    std::uint8_t u8()
    {
        return pos < size ? data[pos++] : 0;
    }
    std::uint16_t u16()
    {
        return static_cast<std::uint16_t>(u8() | (u8() << 8));
    }
    std::int16_t s16()
    {
        return static_cast<std::int16_t>(u16());
    }
};

void fuzzTrack(const std::uint8_t* data, std::size_t size)
{
    // The stretchers are made once (they are expensive); every input starts them again before use.
    static const auto kit48 = tss::audio::makeStretchKit(48000.0);
    if (kit48 == nullptr)
        return;
    static std::vector<float> left(4096), right(4096);

    Cursor in{data, size, 4};
    tss::core::StandaloneAudioTrack track;
    track.setAudioRunning(true);
    std::vector<std::shared_ptr<std::vector<std::int16_t>>> keep; // owners stay alive for the whole input
    for (int op = 0; op < 64 && !in.done(); ++op)
    {
        switch (in.u8() % 6)
        {
        case 0: // a buffer: up to 4096 frames, at 48 or 44.1 kHz, with or without stretchers, a token
        {
            const std::size_t frames = in.u16() % 4097;
            auto pcm = std::make_shared<std::vector<std::int16_t>>(frames * 2);
            for (std::size_t i = 0; i < pcm->size(); ++i)
                (*pcm)[i] = static_cast<std::int16_t>((i * 2654435761u) >> 16);
            tss::core::AudioTrackBuffer buffer;
            buffer.owner = pcm;
            buffer.samples = frames > 0 ? pcm->data() : nullptr;
            buffer.frames = frames;
            const auto flags = in.u8();
            buffer.sampleRate = (flags & 1) ? 44100.0 : 48000.0;
            buffer.stretch = (flags & 2) ? kit48.get() : nullptr;
            buffer.scoreToken = flags >> 4;
            keep.push_back(pcm);
            track.setBuffer(buffer);
            break;
        }
        case 1: // a mapping: offsets, gains, ends including NaN and infinities
        {
            tss::core::AudioTrackMapping mapping;
            const auto flags = in.u8();
            mapping.playable = (flags & 1) != 0;
            mapping.scoreToken = flags >> 4;
            const auto offset = in.s16();
            mapping.offsetSeconds = (flags & 2) ? std::nan("") : offset / 100.0;
            mapping.gain = in.u8() / 128.0f;
            const auto end = in.s16();
            mapping.endSeconds = (flags & 4) ? INFINITY : (flags & 8) ? -INFINITY : end / 50.0;
            mapping.validFromSeekGeneration = in.u8() % 3;
            track.setMapping(mapping);
            break;
        }
        case 2:
        case 3: // a block: 0..4096 samples, rate 0..2.55, segments, one or two channels, a device rate
        {
            const int samples = in.u16() % 4097;
            const double rate = in.u8() / 100.0;
            const auto flags = in.u8();
            const double start = (flags & 0x40) ? 1.0e300 : in.s16() / 100.0;
            auto block = tss::core::MetronomeBlock::continuous(start, start + samples * rate / 48000.0, rate,
                                                               (flags & 1) != 0, flags % 4);
            block.segmentCount = 1 + (flags >> 1) % tss::core::kMaxBlockSegments;
            // Later segments as the transport makes them: a wrap (moving, with its own rate, 0 = the block's: the
            // speed trainer) or a count-in (the play head waits); the sample positions need not be in order.
            for (int s = 1; s < block.segmentCount; ++s)
            {
                const double segmentStart = in.s16() / 100.0;
                const double startSample = static_cast<double>(in.u16() % 5000);
                const auto kind = in.u8();
                tss::core::TransportSegment segment{segmentStart, segmentStart, startSample};
                if (kind & 1)
                {
                    segment.countIn = true;
                    segment.countInEndBeat = (kind >> 1) / 16.0;
                    segment.samplesPerBeat = 1024.0;
                    segment.countInBeats = 4;
                }
                else
                {
                    segment.rate = (kind >> 1) / 50.0;
                    segment.endSeconds = segmentStart + samples * (segment.rate > 0.0 ? segment.rate : rate) / 48000.0;
                }
                block.segments[static_cast<std::size_t>(s)] = segment;
            }
            std::fill(left.begin(), left.end(), 0.0f);
            std::fill(right.begin(), right.end(), 0.0f);
            float* channels[2] = {left.data(), right.data()};
            const int channelCount = (flags & 0x80) ? 1 : 2;
            track.process(block, channels, channelCount, samples, (flags & 0x20) ? 44100.0 : 48000.0);
            for (int i = 0; i < samples; ++i)
                if (!std::isfinite(left[static_cast<std::size_t>(i)]) ||
                    std::abs(left[static_cast<std::size_t>(i)]) > 8.0f ||
                    !std::isfinite(right[static_cast<std::size_t>(i)]) ||
                    std::abs(right[static_cast<std::size_t>(i)]) > 8.0f)
                    invariant("audio track output out of range");
            break;
        }
        case 4: // the device stops and starts again
            track.setAudioRunning(false);
            track.collectRetired();
            track.setAudioRunning(true);
            break;
        default:
            track.collectRetired();
            break;
        }
    }
    track.setAudioRunning(false);
    track.collectRetired();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    if (size >= 4 && std::memcmp(data, "TSST", 4) == 0)
        fuzzTrack(data, size);
    else if (size >= 4 && std::memcmp(data, "PK\x03\x04", 4) == 0)
        fuzzArchive(data, size);
    else
        decodeAndCheck(data, size, kRates[size % std::size(kRates)]);
    return 0;
}
