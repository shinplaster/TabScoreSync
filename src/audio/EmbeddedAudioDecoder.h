// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tss::audio
{

/** The format of an embedded audio file, told by its first bytes (Guitar Pro 8 may store it without an extension). */
enum class AudioFileKind
{
    Unknown,
    Wav,
    Mp3,
    /** MPEG-4 audio (M4A / AAC): not read in the first version (decision Q7). */
    M4a,
    Ogg,
    Flac,
    Aiff
};

/** The kind told by the first bytes (RIFF/RF64 + WAVE, ID3 or an MPEG audio frame header, ftyp, OggS, fLaC, FORM +
 * AIFF). */
AudioFileKind sniffAudioFile(const void* data, std::size_t size) noexcept;

/** A short name of the kind for the user ("WAV", "MP3", "AAC / M4A", ...). */
const char* audioFileKindName(AudioFileKind kind) noexcept;

/** Decoded audio: 16-bit stereo, interleaved (left, right), at `sampleRate` (the rate it was converted to). */
struct DecodedAudio
{
    std::vector<std::int16_t> samples;
    std::size_t frames = 0;
    double sampleRate = 0.0;
    /** What the file was. */
    AudioFileKind kind = AudioFileKind::Unknown;
    double sourceSampleRate = 0.0;
    int sourceChannels = 0;
    /** Length of the audio in seconds. */
    double durationSeconds = 0.0;
};

enum class DecodeStatus
{
    Ok,
    /** A format that is recognised but not read (M4A, Ogg, FLAC, AIFF). */
    Unsupported,
    /** Not a known audio format, or the decoder refused it (damaged, an unsupported variant). */
    Unreadable,
    /** Longer than DecodeLimits::maxSeconds. */
    TooLong,
    /** A sample rate outside the limits, too many channels or no audio at all. */
    OutOfRange,
    Cancelled,
    OutOfMemory
};

/** Limits for untrusted audio (practice design 4.3). */
struct DecodeLimits
{
    double maxSeconds = 30.0 * 60.0;
    double minSampleRate = 8000.0;
    double maxSampleRate = 192000.0;
    int maxChannels = 32;
};

struct DecodeResult
{
    DecodeStatus status = DecodeStatus::Unreadable;
    /** The kind the first bytes say, also on failure. */
    AudioFileKind kind = AudioFileKind::Unknown;
    /** A short English text for the user (empty when ok). */
    std::string message;
    std::shared_ptr<const DecodedAudio> audio;
};

/**
 * Decodes an embedded audio file (WAV or MP3, with JUCE's WavAudioFormat and MP3AudioFormat) to 16-bit stereo at
 * `targetSampleRate` (the rate of the audio device; must lie in [8 kHz, 384 kHz]). Mono is copied to both sides; of
 * more channels the first two are kept. A different source rate is converted with JUCE's windowed-sinc interpolator
 * (its delay is taken out, so frame n of the result is the source at n / targetSampleRate seconds). The data is only
 * read during the call. The input is untrusted: the format, the rate, the channels and the length are checked before
 * anything big is allocated, the decoding runs in chunks that poll `cancel` (may be null), and memory errors are
 * reported. Never throws. Slow for long files (a background thread).
 */
DecodeResult decodeEmbeddedAudio(const void* data, std::size_t size, double targetSampleRate,
                                 const core::CancellationToken* cancel = nullptr, const DecodeLimits& limits = {});

} // namespace tss::audio
