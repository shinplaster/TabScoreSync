// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Decoding the audio embedded in a .gp file (src/audio/EmbeddedAudioDecoder; embedded audio PR 6): the formats told by
// the first bytes, WAV and MP3, the conversion to the device's sample rate and the limits for untrusted input.

#include "audio/EmbeddedAudioDecoder.h"
#include "core/gpif/GpArchiveReader.h"
#include "core/gpif/ScoreLoader.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace tss;
using Catch::Approx;

namespace
{

/** A WAV file in memory; `value(channel, frame)` gives the samples in [-1, 1]. */
juce::MemoryBlock makeWav(double rate, int channels, int bits, int frames, const std::function<float(int, int)>& value,
                          bool floatingPoint = false)
{
    juce::MemoryBlock block;
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(block, false);
        auto options = juce::AudioFormatWriterOptions()
                           .withSampleRate(rate)
                           .withNumChannels(channels)
                           .withBitsPerSample(bits)
                           .withSampleFormat(floatingPoint ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                                           : juce::AudioFormatWriterOptions::SampleFormat::integral);
        auto writer = juce::WavAudioFormat().createWriterFor(stream, options);
        REQUIRE(writer != nullptr);
        juce::AudioBuffer<float> buffer(channels, frames);
        for (int c = 0; c < channels; ++c)
            for (int n = 0; n < frames; ++n)
                buffer.setSample(c, n, value(c, n));
        REQUIRE(writer->writeFromAudioSampleBuffer(buffer, 0, frames));
    }
    return block;
}

audio::DecodeResult decode(const juce::MemoryBlock& block, double rate, const core::CancellationToken* cancel = nullptr,
                           const audio::DecodeLimits& limits = {})
{
    return audio::decodeEmbeddedAudio(block.getData(), block.getSize(), rate, cancel, limits);
}

float leftAt(const audio::DecodedAudio& a, std::size_t frame)
{
    return a.samples[2 * frame] / 32768.0f;
}

float rightAt(const audio::DecodedAudio& a, std::size_t frame)
{
    return a.samples[2 * frame + 1] / 32768.0f;
}

std::size_t peakFrame(const audio::DecodedAudio& a)
{
    std::size_t best = 0;
    for (std::size_t n = 0; n < a.frames; ++n)
        if (std::abs(a.samples[2 * n]) > std::abs(a.samples[2 * best]))
            best = n;
    return best;
}

juce::File fixture(const std::string& name)
{
    return juce::File(juce::String::fromUTF8(TSS_FIXTURES_DIR)).getChildFile(juce::String(name + ".gp"));
}

} // namespace

TEST_CASE("sniffAudioFile tells the format by the first bytes", "[audiodecoder]")
{
    const auto kindOf = [](const std::string& bytes) { return audio::sniffAudioFile(bytes.data(), bytes.size()); };
    CHECK(kindOf(std::string("RIFF") + std::string(4, '\0') + "WAVEfmt ") == audio::AudioFileKind::Wav);
    CHECK(kindOf(std::string("RF64") + std::string(4, '\0') + "WAVEds64") == audio::AudioFileKind::Wav);
    CHECK(kindOf("ID3\x04\x00\x00\x00\x00\x00\x00") == audio::AudioFileKind::Mp3);
    CHECK(kindOf("\xFF\xFB\x90\x64\x00\x00") == audio::AudioFileKind::Mp3);     // MPEG-1 layer III frame header
    CHECK(kindOf("\xFF\xFB\xF0\x64\x00\x00") == audio::AudioFileKind::Unknown); // bitrate index 15 is invalid
    CHECK(kindOf(std::string("\0\0\0\x20", 4) + "ftypM4A ") == audio::AudioFileKind::M4a);
    CHECK(kindOf("OggS\x00\x02") == audio::AudioFileKind::Ogg);
    CHECK(kindOf("fLaC\x00\x00") == audio::AudioFileKind::Flac);
    CHECK(kindOf(std::string("FORM") + std::string(4, '\0') + "AIFF") == audio::AudioFileKind::Aiff);
    CHECK(kindOf("RIFF") == audio::AudioFileKind::Unknown); // too short for WAVE
    CHECK(kindOf("abc") == audio::AudioFileKind::Unknown);
    CHECK(audio::sniffAudioFile(nullptr, 100) == audio::AudioFileKind::Unknown);
    CHECK(std::string(audio::audioFileKindName(audio::AudioFileKind::M4a)) == "AAC / M4A");
}

TEST_CASE("decodeEmbeddedAudio: WAV at the device's rate is copied", "[audiodecoder]")
{
    const auto wav = makeWav(48000.0, 2, 16, 4800, [](int c, int n)
                             { return (c == 0 ? 1.0f : -1.0f) * static_cast<float>(n % 1000) / 2000.0f; });
    const auto r = decode(wav, 48000.0);
    REQUIRE(r.status == audio::DecodeStatus::Ok);
    REQUIRE(r.audio != nullptr);
    const auto& a = *r.audio;
    CHECK(r.kind == audio::AudioFileKind::Wav);
    CHECK(a.frames == 4800);
    CHECK(a.samples.size() == 9600);
    CHECK(a.sampleRate == 48000.0);
    CHECK(a.sourceSampleRate == 48000.0);
    CHECK(a.sourceChannels == 2);
    CHECK(a.durationSeconds == Approx(0.1));
    for (std::size_t n = 0; n < 4800; n += 37)
    {
        CHECK(leftAt(a, n) == Approx(static_cast<float>(n % 1000) / 2000.0f).margin(1.0e-4));
        CHECK(rightAt(a, n) == Approx(-static_cast<float>(n % 1000) / 2000.0f).margin(1.0e-4));
    }
}

TEST_CASE("decodeEmbeddedAudio: mono goes to both sides, more channels keep the first two", "[audiodecoder]")
{
    const auto mono = decode(makeWav(44100.0, 1, 16, 1000, [](int, int n) { return n == 500 ? 0.5f : 0.0f; }), 44100.0);
    REQUIRE(mono.status == audio::DecodeStatus::Ok);
    CHECK(leftAt(*mono.audio, 500) == Approx(0.5f).margin(1.0e-3));
    CHECK(rightAt(*mono.audio, 500) == Approx(0.5f).margin(1.0e-3));
    CHECK(mono.audio->sourceChannels == 1);

    const auto three =
        decode(makeWav(44100.0, 3, 16, 1000, [](int c, int) { return 0.1f * static_cast<float>(c + 1); }), 44100.0);
    REQUIRE(three.status == audio::DecodeStatus::Ok);
    CHECK(leftAt(*three.audio, 10) == Approx(0.1f).margin(1.0e-3));
    CHECK(rightAt(*three.audio, 10) == Approx(0.2f).margin(1.0e-3));
}

TEST_CASE("decodeEmbeddedAudio: 24-bit and 32-bit float WAV", "[audiodecoder]")
{
    const auto fill = [](int, int n) { return std::sin(static_cast<float>(n) * 0.01f) * 0.8f; };
    for (const auto& [bits, floating] : {std::pair{24, false}, std::pair{32, true}})
    {
        CAPTURE(bits);
        const auto r = decode(makeWav(48000.0, 2, bits, 2000, fill, floating), 48000.0);
        REQUIRE(r.status == audio::DecodeStatus::Ok);
        for (std::size_t n = 0; n < 2000; n += 101)
            CHECK(leftAt(*r.audio, n) == Approx(fill(0, static_cast<int>(n))).margin(1.0e-4));
    }
}

TEST_CASE("decodeEmbeddedAudio converts to the device's rate without moving the audio in time", "[audiodecoder]")
{
    for (const auto& [from, to] :
         {std::pair{48000.0, 44100.0}, std::pair{44100.0, 48000.0}, std::pair{22050.0, 96000.0}})
    {
        CAPTURE(from, to);
        const int frames = static_cast<int>(from); // 1 s
        // A short burst (a few samples wide, so it survives the filter) at 0.5 s.
        const auto r = decode(makeWav(from, 1, 16, frames,
                                      [&](int, int n)
                                      {
                                          const double t = (n - from / 2) / from * 2000.0;
                                          return static_cast<float>(0.8 * std::exp(-t * t));
                                      }),
                              to);
        REQUIRE(r.status == audio::DecodeStatus::Ok);
        CHECK(r.audio->frames == static_cast<std::size_t>(std::llround(to)));
        CHECK(r.audio->sampleRate == to);
        CHECK(r.audio->sourceSampleRate == from);
        // The peak is still at 0.5 s (within one sample of the new rate).
        CHECK(std::abs(static_cast<double>(peakFrame(*r.audio)) - to / 2) <= 1.0);
        CHECK(leftAt(*r.audio, peakFrame(*r.audio)) == Approx(0.8f).margin(0.08f));
    }
}

TEST_CASE("decodeEmbeddedAudio: the end of a converted file is complete and in time", "[audiodecoder]")
{
    // A burst 10 ms before the end: the flush at the end of the source pushes it out at the right place.
    const double from = 44100.0, to = 48000.0;
    const int frames = 44100;
    const auto r = decode(makeWav(from, 2, 16, frames,
                                  [&](int, int n)
                                  {
                                      const double t = (n - (frames - 441)) / from * 2000.0;
                                      return static_cast<float>(0.8 * std::exp(-t * t));
                                  }),
                          to);
    REQUIRE(r.status == audio::DecodeStatus::Ok);
    CHECK(r.audio->frames == 48000);
    CHECK(std::abs(static_cast<double>(peakFrame(*r.audio)) - (48000 - 480)) <= 1.0);
}

TEST_CASE("decodeEmbeddedAudio: data that only looks like MP3 frames lasts no longer than its bytes allow",
          "[audiodecoder][robustness]")
{
    // MPEG-1 layer III frame headers followed by 0xFF: the decoder finds "frames" everywhere. Whatever it finds, the
    // result is at most the length of the bytes at 8 kbit/s.
    std::string data;
    while (data.size() < 20000)
        data += std::string("\xFF\xFB\x10\xC4", 4) + std::string(200, '\xFF');
    juce::MemoryBlock block(data.data(), data.size());
    const auto r = decode(block, 48000.0);
    if (r.status == audio::DecodeStatus::Ok)
        CHECK(r.audio->durationSeconds <= data.size() * 8.0 / 8000.0 + 0.1);
}

TEST_CASE("decodeEmbeddedAudio enforces the limits", "[audiodecoder][robustness]")
{
    const auto silence = [](int, int) { return 0.0f; };
    const auto oneSecond = makeWav(8000.0, 1, 16, 8000, silence);

    audio::DecodeLimits shortLimit;
    shortLimit.maxSeconds = 0.5;
    CHECK(decode(oneSecond, 48000.0, nullptr, shortLimit).status == audio::DecodeStatus::TooLong);

    audio::DecodeLimits highRate;
    highRate.minSampleRate = 16000.0;
    CHECK(decode(oneSecond, 48000.0, nullptr, highRate).status == audio::DecodeStatus::OutOfRange);

    CHECK(decode(oneSecond, 1000.0).status == audio::DecodeStatus::OutOfRange);       // device rate
    CHECK(decode(oneSecond, 1.0e7).status == audio::DecodeStatus::OutOfRange);        // device rate
    CHECK(decode(oneSecond, std::nan("")).status == audio::DecodeStatus::OutOfRange); // device rate

    audio::DecodeLimits twoChannels;
    twoChannels.maxChannels = 2;
    CHECK(decode(makeWav(8000.0, 3, 16, 100, silence), 8000.0, nullptr, twoChannels).status ==
          audio::DecodeStatus::OutOfRange);

    core::CancellationToken cancel;
    cancel.cancel();
    CHECK(decode(oneSecond, 48000.0, &cancel).status == audio::DecodeStatus::Cancelled);
}

TEST_CASE("decodeEmbeddedAudio refuses what it does not read", "[audiodecoder][robustness]")
{
    const auto bytes = [](const std::string& s)
    {
        juce::MemoryBlock b(s.data(), s.size());
        return b;
    };
    auto m4a = decode(bytes(std::string("\0\0\0\x20", 4) + "ftypM4A " + std::string(100, '\0')), 48000.0);
    CHECK(m4a.status == audio::DecodeStatus::Unsupported);
    CHECK(m4a.kind == audio::AudioFileKind::M4a);
    CHECK(m4a.message == "This audio format (AAC / M4A) is not supported yet.");
    CHECK(decode(bytes("OggS" + std::string(100, '\0')), 48000.0).status == audio::DecodeStatus::Unsupported);
    CHECK(decode(bytes("fLaC" + std::string(100, '\0')), 48000.0).status == audio::DecodeStatus::Unsupported);
    CHECK(decode(bytes("hello, this is not audio at all"), 48000.0).status == audio::DecodeStatus::Unreadable);
    CHECK(decode(bytes(""), 48000.0).status == audio::DecodeStatus::Unreadable);
    // A RIFF/WAVE header without a usable format chunk.
    CHECK(decode(bytes(std::string("RIFF\x10\0\0\0WAVEjunk", 16) + std::string(64, 'z')), 48000.0).status !=
          audio::DecodeStatus::Ok);
}

TEST_CASE("decodeEmbeddedAudio: a WAV whose header promises more than the file holds", "[audiodecoder][robustness]")
{
    auto wav = makeWav(8000.0, 1, 16, 8000, [](int, int) { return 0.25f; });
    const std::string text(static_cast<const char*>(wav.getData()), wav.getSize());
    const auto data = text.find("data");
    REQUIRE(data != std::string::npos);
    const auto header = data + 8; // the samples start here
    REQUIRE(wav.getSize() == header + 16000);
    // The data chunk claims 2 GiB: the result is never longer than what the file can hold (no huge allocation).
    auto* bytes = static_cast<unsigned char*>(wav.getData());
    bytes[data + 4] = 0xF0;
    bytes[data + 5] = 0xFF;
    bytes[data + 6] = 0xFF;
    bytes[data + 7] = 0x7F;
    // (JUCE's reader refuses a data chunk that runs past the file; a reader that took it would be cut at the file.)
    const auto claimed = decode(wav, 8000.0);
    if (claimed.status == audio::DecodeStatus::Ok)
        CHECK(claimed.audio->frames <= 8000 + header / 2);
    else
        CHECK((claimed.status == audio::DecodeStatus::OutOfRange || claimed.status == audio::DecodeStatus::Unreadable));

    // A file cut in the middle of its data: refused or read up to the cut, never more.
    juce::MemoryBlock cut(makeWav(8000.0, 1, 16, 8000, [](int, int) { return 0.25f; }).getData(), header + 2000);
    const auto r = decode(cut, 8000.0);
    if (r.status == audio::DecodeStatus::Ok)
        CHECK(r.audio->frames <= 1000 + header / 2);
    else
        CHECK((r.status == audio::DecodeStatus::OutOfRange || r.status == audio::DecodeStatus::Unreadable));
}

TEST_CASE("decodeEmbeddedAudio survives damaged WAV and MP3 data", "[audiodecoder][robustness]")
{
    std::mt19937 random(2026);
    const auto wav = makeWav(44100.0, 2, 16, 2000, [](int, int n) { return std::sin(n * 0.05f) * 0.5f; });
    for (int round = 0; round < 300; ++round)
    {
        juce::MemoryBlock damaged(wav);
        auto* bytes = static_cast<unsigned char*>(damaged.getData());
        const int flips = 1 + static_cast<int>(random() % 8);
        for (int f = 0; f < flips; ++f)
            bytes[random() % std::min<std::size_t>(damaged.getSize(), 80)] = static_cast<unsigned char>(random());
        damaged.setSize(12 + random() % (damaged.getSize() - 12), false);
        const auto r = decode(damaged, 48000.0);
        if (r.status == audio::DecodeStatus::Ok)
            for (auto s : r.audio->samples)
                REQUIRE(s == s);
    }
    // MPEG frame headers followed by noise.
    for (int round = 0; round < 100; ++round)
    {
        std::string data = "\xFF\xFB\x90\x64";
        for (int i = 0; i < 2000; ++i)
            data.push_back(static_cast<char>(random()));
        juce::MemoryBlock block(data.data(), data.size());
        (void)decode(block, 44100.0);
    }
}

TEST_CASE("decodeEmbeddedAudio reads the audio of the Guitar Pro 8 fixtures", "[audiodecoder][fixture]")
{
    struct Expected
    {
        const char* name;
        audio::AudioFileKind kind;
        double seconds;
        double sourceRate;
    };
    for (const auto& expected : {Expected{"audio_wav_syncpoints", audio::AudioFileKind::Wav, 25.9, 48000.0},
                                 Expected{"audio_mp3_repeats", audio::AudioFileKind::Mp3, 19.5, 44100.0},
                                 Expected{"audio_pickup", audio::AudioFileKind::Wav, 14.8, 48000.0}})
    {
        CAPTURE(expected.name);
        auto loaded = core::loadScore(fixture(expected.name));
        REQUIRE(loaded.ok());
        const auto entry = core::GpArchiveReader::readEntry(fixture(expected.name),
                                                            loaded.score->backingTrack->embeddedFilePath, 320LL << 20);
        REQUIRE(entry.ok());
        for (const double deviceRate : {44100.0, 48000.0})
        {
            CAPTURE(deviceRate);
            const auto r = audio::decodeEmbeddedAudio(entry.bytes->getData(), entry.bytes->getSize(), deviceRate);
            REQUIRE(r.status == audio::DecodeStatus::Ok);
            CHECK(r.kind == expected.kind);
            CHECK(r.audio->sourceSampleRate == expected.sourceRate);
            CHECK(r.audio->sourceChannels == 1);
            CHECK(r.audio->durationSeconds == Approx(expected.seconds).margin(0.1));
            CHECK(r.audio->sampleRate == deviceRate);
        }
    }
}

TEST_CASE("decodeEmbeddedAudio: a gapless MP3 starts at its first real sample", "[audiodecoder][fixture]")
{
    // The audio of audio_mp3_repeats is a click track whose first click is the first sample of the source (Guitar Pro 8
    // shows it there, and its sync points are placed for that). JUCE's decoder alone puts it 576 + 529 + 1 samples
    // late.
    auto loaded = core::loadScore(fixture("audio_mp3_repeats"));
    REQUIRE(loaded.ok());
    const auto entry = core::GpArchiveReader::readEntry(fixture("audio_mp3_repeats"),
                                                        loaded.score->backingTrack->embeddedFilePath, 320LL << 20);
    REQUIRE(entry.ok());
    for (const double rate : {44100.0, 48000.0})
    {
        CAPTURE(rate);
        const auto r = audio::decodeEmbeddedAudio(entry.bytes->getData(), entry.bytes->getSize(), rate);
        REQUIRE(r.status == audio::DecodeStatus::Ok);
        std::size_t first = 0;
        while (first < r.audio->frames && std::abs(r.audio->samples[2 * first]) < 0.02 * 32768)
            ++first;
        CHECK(first <= static_cast<std::size_t>(rate / 1000.0)); // within 1 ms of the start
    }
}

TEST_CASE("decodeEmbeddedAudio: a WAV starts at its first sample", "[audiodecoder][fixture]")
{
    // audio_wav_syncpoints has a quiet lead-in click at 0.5 s.
    auto loaded = core::loadScore(fixture("audio_wav_syncpoints"));
    REQUIRE(loaded.ok());
    const auto entry = core::GpArchiveReader::readEntry(fixture("audio_wav_syncpoints"),
                                                        loaded.score->backingTrack->embeddedFilePath, 320LL << 20);
    REQUIRE(entry.ok());
    const auto r = audio::decodeEmbeddedAudio(entry.bytes->getData(), entry.bytes->getSize(), 48000.0);
    REQUIRE(r.status == audio::DecodeStatus::Ok);
    std::size_t first = 0;
    while (first < r.audio->frames && std::abs(r.audio->samples[2 * first]) < 0.02 * 32768)
        ++first;
    CHECK(std::abs(static_cast<double>(first) - 24000.0) <= 48.0);
}

namespace
{

/** The bytes of a WAV with a chunk of `extra` (id + body) inserted right before its data chunk. */
juce::MemoryBlock withChunkBeforeData(const juce::MemoryBlock& wav, const std::string& extra)
{
    const std::string text(static_cast<const char*>(wav.getData()), wav.getSize());
    const auto data = text.find("data");
    REQUIRE(data != std::string::npos);
    std::string out = text.substr(0, data) + extra + text.substr(data);
    const auto riff = static_cast<std::uint32_t>(out.size() - 8);
    for (int i = 0; i < 4; ++i)
        out[4 + static_cast<std::size_t>(i)] = static_cast<char>((riff >> (8 * i)) & 0xFF);
    return juce::MemoryBlock(out.data(), out.size());
}

std::string le32(std::uint32_t v)
{
    std::string s(4, '\0');
    for (int i = 0; i < 4; ++i)
        s[static_cast<std::size_t>(i)] = static_cast<char>((v >> (8 * i)) & 0xFF);
    return s;
}

} // namespace

TEST_CASE("decodeEmbeddedAudio: a WAV full of metadata decodes at once (JUCE never sees the metadata)",
          "[audiodecoder][robustness]")
{
    // A LIST/adtl chunk of 16 MiB of minimal "labl" sub-chunks: JUCE's own reader turned each into map entries
    // (millions, gigabytes, seconds, not cancellable). Security review of 2026-11-28.
    const auto wav = makeWav(8000.0, 1, 16, 8000, [](int, int n) { return n == 100 ? 0.5f : 0.0f; });
    std::string adtl = "adtl";
    const std::string label = std::string("labl") + le32(4) + le32(0);
    while (adtl.size() < (16u << 20))
        adtl += label;
    const auto bomb = withChunkBeforeData(wav, "LIST" + le32(static_cast<std::uint32_t>(adtl.size())) + adtl);
    // Many small chunks as well.
    std::string many;
    for (int i = 0; i < 200000; ++i)
        many += std::string("junk") + le32(0);
    const auto chunky = withChunkBeforeData(wav, many);

    for (const auto* input : {&bomb, &chunky})
    {
        const auto start = std::chrono::steady_clock::now();
        const auto r = decode(*input, 8000.0);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        REQUIRE(r.status == audio::DecodeStatus::Ok);
        CHECK(r.audio->frames == 8000);
        CHECK(leftAt(*r.audio, 100) == Approx(0.5f).margin(1.0e-3));
        CHECK(seconds < 1.0);
    }
}

TEST_CASE("decodeEmbeddedAudio: RF64 WAV", "[audiodecoder]")
{
    // An RF64 file made from a plain one: "RF64", a ds64 chunk with the sizes, a data chunk that says 0xFFFFFFFF.
    const auto wav = makeWav(8000.0, 2, 16, 4000, [](int c, int n) { return c == 0 ? (n % 100) / 200.0f : 0.25f; });
    const std::string text(static_cast<const char*>(wav.getData()), wav.getSize());
    const auto fmt = text.find("fmt ");
    const auto data = text.find("data");
    REQUIRE((fmt != std::string::npos && data != std::string::npos));
    const std::string fmtChunk = text.substr(fmt, data - fmt);
    const std::string samples = text.substr(data + 8);
    std::string ds64 = "ds64" + le32(28) + le32(0) + le32(0) + le32(static_cast<std::uint32_t>(samples.size())) +
                       le32(0) + le32(4000) + le32(0) + le32(0);
    const std::string rf64 =
        "RF64" + le32(0xFFFFFFFFu) + "WAVE" + ds64 + fmtChunk + "data" + le32(0xFFFFFFFFu) + samples;
    const auto r = decode(juce::MemoryBlock(rf64.data(), rf64.size()), 8000.0);
    REQUIRE(r.status == audio::DecodeStatus::Ok);
    CHECK(r.audio->frames == 4000);
    CHECK(rightAt(*r.audio, 10) == Approx(0.25f).margin(1.0e-3));

    // A chunk after the data (iXML, LIST): the data ends where ds64 says, the chunk is never played as audio.
    const std::string trailing = rf64 + "LIST" + le32(4000) + std::string(4000, '\x7F');
    const auto withTrailing = decode(juce::MemoryBlock(trailing.data(), trailing.size()), 8000.0);
    REQUIRE(withTrailing.status == audio::DecodeStatus::Ok);
    CHECK(withTrailing.audio->frames == 4000);
}

TEST_CASE("decodeEmbeddedAudio reacts to cancel at once, also on a long file", "[audiodecoder][robustness]")
{
    // 10 minutes at 8 kHz converted to 96 kHz: seconds of work; a cancel 20 ms in must end it within a fraction of
    // that.
    const auto wav = makeWav(8000.0, 1, 16, 8000 * 600, [](int, int n) { return (n % 80) / 160.0f; });
    core::CancellationToken cancel;
    std::thread canceller(
        [&]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            cancel.cancel();
        });
    const auto start = std::chrono::steady_clock::now();
    const auto r = decode(wav, 96000.0, &cancel);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    canceller.join();
    CHECK(r.status == audio::DecodeStatus::Cancelled);
    CHECK(seconds < 1.0);
}
