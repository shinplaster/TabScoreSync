// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// The bytes of an embedded audio file (Content/Assets/... of a .gp): sniffing and decoding with the WAV and MP3
// decoders of JUCE, as AudioTrackService does, at one of two device rates (the input decides). The result must be sane:
// as many frames as samples / 2, never longer than the limit allows.

#include "audio/EmbeddedAudioDecoder.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const double rate = (size % 2 == 0) ? 48000.0 : 44100.0;
    tss::audio::DecodeLimits limits;
    limits.maxSeconds = 10.0;
    const auto result = tss::audio::decodeEmbeddedAudio(data, size, rate, nullptr, limits);
    if (result.status == tss::audio::DecodeStatus::Ok)
    {
        const auto& audio = result.audio;
        if (audio == nullptr || audio->samples.size() != audio->frames * 2 || audio->sampleRate != rate ||
            static_cast<double>(audio->frames) > limits.maxSeconds * rate + 1.0)
        {
            std::fprintf(stderr, "AUDIO DECODER INVARIANT: inconsistent result\n");
            std::fflush(stderr);
            std::abort();
        }
    }
    return 0;
}
