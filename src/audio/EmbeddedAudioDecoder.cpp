// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "audio/EmbeddedAudioDecoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <optional>
#include <vector>

#include <juce_audio_formats/juce_audio_formats.h>

namespace tss::audio
{

namespace
{

/** Frames decoded per step (polls the token between steps). */
constexpr int kChunkFrames = 32768;
/** Highest device rate a buffer is made for. */
constexpr double kMaxTargetRate = 384000.0;
/** The lowest MP3 bitrate (MPEG-2.5 layer III, bits per second): an MP3 cannot last longer than its bytes at this rate.
 */
constexpr double kMinMp3BitsPerSecond = 8000.0;
/**
 * Largest decoded result (16-bit stereo): 30 minutes at 96 kHz (691 MB). A 30-minute file on a device of a higher rate
 * is refused. It does not grow with the device rate, so a tiny file of silence cannot ask for gigabytes (security
 * review of 2026-11-28).
 */
constexpr double kMaxOutputBytes = 30.0 * 60.0 * 96000.0 * 4.0;

bool startsWith(const unsigned char* data, std::size_t size, std::size_t offset, const char* text) noexcept
{
    const std::size_t length = std::strlen(text);
    return size >= offset + length && std::memcmp(data + offset, text, length) == 0;
}

/** An MPEG audio frame header: 11 sync bits, a version that is not reserved, a layer that is not reserved. */
bool isMpegFrameHeader(const unsigned char* data, std::size_t size) noexcept
{
    if (size < 4 || data[0] != 0xFF || (data[1] & 0xE0) != 0xE0)
        return false;
    const int version = (data[1] >> 3) & 3;
    const int layer = (data[1] >> 1) & 3;
    const int bitrate = (data[2] >> 4) & 15;
    const int rate = (data[2] >> 2) & 3;
    return version != 1 && layer != 0 && bitrate != 15 && rate != 3;
}

/**
 * The samples a gapless MP3 player drops at the start (LAME's "Info"/"Xing" frame with the LAME extension, which
 * encoders such as LAME and FFmpeg write): the encoder delay from the tag plus the decoder delay of 529 + 1 samples.
 * JUCE's MP3 decoder drops nothing, so without this the audio comes about 25 ms late (confirmed with a Guitar Pro 8
 * fixture: its first click decodes at sample 1106 = 576 + 529 + 1, and Guitar Pro 8 shows it at the start of the
 * audio). 0 when the file has no such tag (Guitar Pro's handling of those is UNVERIFIED).
 */
std::int64_t mp3GaplessSkip(const unsigned char* data, std::size_t size) noexcept
{
    std::size_t pos = 0;
    // An ID3v2 tag first: "ID3", version, flags, a 28-bit size in 4 syncsafe bytes (+ 10 for the header, + 10 for a
    // footer).
    if (size >= 10 && data[0] == 'I' && data[1] == 'D' && data[2] == '3')
    {
        if ((data[6] | data[7] | data[8] | data[9]) & 0x80)
            return 0;
        const std::size_t tagSize = (static_cast<std::size_t>(data[6]) << 21) |
                                    (static_cast<std::size_t>(data[7]) << 14) |
                                    (static_cast<std::size_t>(data[8]) << 7) | data[9];
        pos = 10 + tagSize + ((data[5] & 0x10) != 0 ? 10 : 0);
    }
    if (pos + 4 > size || !isMpegFrameHeader(data + pos, size - pos))
        return 0;
    if (((data[pos + 1] >> 1) & 3) != 1)
        return 0; // not layer III: no LAME tag
    // The tag sits after the side information of the first frame (its size depends on the version and the channels),
    // and after the 2 bytes of a CRC when the frame has one (protection bit 0).
    const bool mpeg1 = ((data[pos + 1] >> 3) & 3) == 3;
    const bool mono = ((data[pos + 3] >> 6) & 3) == 3;
    const std::size_t crc = (data[pos + 1] & 1) == 0 ? 2 : 0;
    const std::size_t xing = pos + 4 + crc + (mpeg1 ? (mono ? 17 : 32) : (mono ? 9 : 17));
    if (xing + 8 > size || !(startsWith(data, size, xing, "Xing") || startsWith(data, size, xing, "Info")))
        return 0;
    const unsigned flags = (static_cast<unsigned>(data[xing + 4]) << 24) |
                           (static_cast<unsigned>(data[xing + 5]) << 16) |
                           (static_cast<unsigned>(data[xing + 6]) << 8) | data[xing + 7];
    std::size_t lame = xing + 8;
    lame += (flags & 1u) ? 4 : 0;   // frames
    lame += (flags & 2u) ? 4 : 0;   // bytes
    lame += (flags & 4u) ? 100 : 0; // table of contents
    lame += (flags & 8u) ? 4 : 0;   // quality
    if (lame + 24 > size)
        return 0;
    // The extension starts with the encoder's name ("LAME3.100", "Lavc..."): four letters or digits.
    for (std::size_t i = 0; i < 4; ++i)
    {
        const auto c = data[lame + i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.'))
            return 0;
    }
    const auto* delayBytes = data + lame + 21;
    const std::int64_t encoderDelay = (static_cast<std::int64_t>(delayBytes[0]) << 4) | (delayBytes[1] >> 4);
    if (encoderDelay > 3000) // implausible: a damaged tag
        return 0;
    return encoderDelay + 529 + 1;
}

/**
 * The audio of a WAV file without its other chunks: a RIFF/RF64 + WAVE header, the "ds64" (RF64) and "fmt " chunks
 * copied, and a "data" chunk header, followed by the data bytes of the original file (not copied). JUCE's WAV reader
 * expands metadata chunks (LIST/adtl labels, cue points, ...) into strings with no overall bound (a small .gp could
 * make it use gigabytes for half a minute, and it cannot be cancelled; security review of 2026-11-28), so it never sees
 * them.
 */
struct AudioOnlyWav
{
    std::vector<unsigned char> header;
    const unsigned char* data = nullptr;
    std::size_t dataSize = 0;
};

constexpr std::size_t kMaxFmtChunkBytes = 1024;  // a real one is 16 to 40 bytes
constexpr std::size_t kMaxDs64ChunkBytes = 4096; // 28 bytes plus a table that is normally empty

std::uint32_t readLe32(const unsigned char* p) noexcept
{
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

void putLe32(std::vector<unsigned char>& out, std::size_t at, std::uint32_t value) noexcept
{
    for (int i = 0; i < 4; ++i)
        out[at + static_cast<std::size_t>(i)] = static_cast<unsigned char>((value >> (8 * i)) & 0xFF);
}

void appendChunk(std::vector<unsigned char>& out, const char* id, const unsigned char* body, std::size_t size)
{
    out.insert(out.end(), id, id + 4);
    const auto at = out.size();
    out.resize(out.size() + 4);
    putLe32(out, at, static_cast<std::uint32_t>(size));
    out.insert(out.end(), body, body + size);
    if (size & 1)
        out.push_back(0); // chunks are padded to an even length
}

/** Walks the RIFF chunks (polling `cancel`); nullopt without a usable "fmt " and "data" (and "ds64" for RF64). */
std::optional<AudioOnlyWav> audioOnlyWav(const unsigned char* bytes, std::size_t size,
                                         const core::CancellationToken* cancel)
{
    if (size < 12)
        return std::nullopt;
    const bool rf64 = std::memcmp(bytes, "RF64", 4) == 0;
    const unsigned char* fmt = nullptr;
    std::size_t fmtSize = 0;
    const unsigned char* ds64 = nullptr;
    std::size_t ds64Size = 0;
    const unsigned char* audio = nullptr;
    std::size_t audioSize = 0;
    std::size_t pos = 12;
    for (std::size_t n = 0; pos + 8 <= size; ++n)
    {
        if ((n & 4095) == 4095 && core::isCancelled(cancel))
            return std::nullopt;
        const std::size_t declared = readLe32(bytes + pos + 4);
        const std::size_t body = std::min(declared, size - pos - 8); // a chunk cut by the end of the file
        const auto is = [&](const char* id) { return std::memcmp(bytes + pos, id, 4) == 0; };
        if (is("fmt ") && fmt == nullptr)
        {
            fmt = bytes + pos + 8;
            fmtSize = body;
        }
        else if (is("ds64") && ds64 == nullptr)
        {
            ds64 = bytes + pos + 8;
            ds64Size = body;
        }
        else if (is("data"))
        {
            audio = bytes + pos + 8;
            // An RF64 data chunk says 0xFFFFFFFF and keeps its size in ds64 (chunks such as iXML may follow it);
            // without a size there it runs to the end of the file. Either way it ends at the end of the file at the
            // latest.
            audioSize = body;
            if (rf64 && declared == 0xFFFFFFFFu)
            {
                std::uint64_t ds64Data = 0;
                if (ds64 != nullptr && ds64Size >= 16)
                    ds64Data = static_cast<std::uint64_t>(readLe32(ds64 + 8)) |
                               (static_cast<std::uint64_t>(readLe32(ds64 + 12)) << 32);
                const std::size_t rest = size - pos - 8;
                audioSize = ds64Data > 0 ? static_cast<std::size_t>(std::min<std::uint64_t>(ds64Data, rest)) : rest;
            }
            break; // what follows the audio does not matter
        }
        pos += 8 + body + (body & 1);
    }
    if (fmt == nullptr || audio == nullptr || fmtSize < 16 || fmtSize > kMaxFmtChunkBytes || audioSize == 0 ||
        (rf64 && (ds64 == nullptr || ds64Size < 28 || ds64Size > kMaxDs64ChunkBytes)))
        return std::nullopt;

    AudioOnlyWav result;
    auto& h = result.header;
    h.reserve(12 + 8 + ds64Size + 1 + 8 + fmtSize + 1 + 8);
    h.insert(h.end(), bytes, bytes + 4);      // RIFF or RF64
    h.resize(8);                              // the RIFF size, set below
    h.insert(h.end(), bytes + 8, bytes + 12); // WAVE
    if (rf64)
    {
        // The ds64 sizes describe the original file: its data size becomes what is really there (the reader takes the
        // data size from here; the RIFF size and the sample count are not used for reading).
        const auto at = h.size() + 8;
        appendChunk(h, "ds64", ds64, ds64Size);
        const auto dataSize64 = static_cast<std::uint64_t>(audioSize);
        for (int i = 0; i < 8; ++i)
            h[at + 8 + static_cast<std::size_t>(i)] = static_cast<unsigned char>((dataSize64 >> (8 * i)) & 0xFF);
    }
    appendChunk(h, "fmt ", fmt, fmtSize);
    h.insert(h.end(), {'d', 'a', 't', 'a'});
    h.resize(h.size() + 4);
    if (rf64)
    {
        // JUCE takes the end of the chunks from the ds64 RIFF size and refuses a chunk longer than what remains, so
        // both say what is really there (the entry limit keeps the audio far below 4 GiB, so the data length fits too).
        putLe32(h, h.size() - 4, static_cast<std::uint32_t>(audioSize));
        putLe32(h, 4, 0xFFFFFFFFu);
        const auto riff64 = static_cast<std::uint64_t>(h.size() - 8 + audioSize);
        for (int i = 0; i < 8; ++i)
            h[20 + static_cast<std::size_t>(i)] = static_cast<unsigned char>((riff64 >> (8 * i)) & 0xFF);
    }
    else
    {
        // A plain RIFF cannot describe more than 4 GiB: the entry limit keeps the audio far below that.
        putLe32(h, h.size() - 4, static_cast<std::uint32_t>(std::min<std::size_t>(audioSize, 0xFFFFFFF0u)));
        putLe32(h, 4, static_cast<std::uint32_t>(std::min<std::size_t>(h.size() - 8 + audioSize, 0xFFFFFFF0u)));
    }
    result.data = audio;
    result.dataSize = audioSize;
    return result;
}

/** A read-only stream of a header followed by a range of other bytes (neither copied; both must outlive the stream). */
class JoinedInputStream final : public juce::InputStream
{
public:
    JoinedInputStream(const std::vector<unsigned char>& headerBytes, const unsigned char* bodyBytes,
                      std::size_t bodySize)
        : header(headerBytes)
        , body(bodyBytes)
        , bodyLength(bodySize)
    {
    }

    juce::int64 getTotalLength() override
    {
        return static_cast<juce::int64>(header.size() + bodyLength);
    }

    bool isExhausted() override
    {
        return position >= header.size() + bodyLength;
    }

    int read(void* destination, int maxBytes) override
    {
        if (maxBytes <= 0)
            return 0;
        auto* out = static_cast<unsigned char*>(destination);
        const auto wanted = static_cast<std::size_t>(maxBytes);
        std::size_t done = 0;
        if (position < header.size())
        {
            const auto n = std::min(wanted, header.size() - position);
            std::memcpy(out, header.data() + position, n);
            done += n;
            position += n;
        }
        if (done < wanted && position >= header.size())
        {
            const std::size_t offset = position - header.size();
            if (offset < bodyLength)
            {
                const auto n = std::min(wanted - done, bodyLength - offset);
                std::memcpy(out + done, body + offset, n);
                done += n;
                position += n;
            }
        }
        return static_cast<int>(done);
    }

    juce::int64 getPosition() override
    {
        return static_cast<juce::int64>(position);
    }

    bool setPosition(juce::int64 newPosition) override
    {
        position = static_cast<std::size_t>(std::clamp<juce::int64>(newPosition, 0, getTotalLength()));
        return true;
    }

private:
    const std::vector<unsigned char>& header;
    const unsigned char* body;
    std::size_t bodyLength;
    std::size_t position = 0;
};

DecodeResult failure(DecodeStatus status, AudioFileKind kind, std::string message)
{
    DecodeResult result;
    result.status = status;
    result.kind = kind;
    result.message = std::move(message);
    return result;
}

std::int16_t toPcm16(float value) noexcept
{
    if (!(value == value)) // NaN
        return 0;
    const float scaled = std::clamp(value, -1.0f, 1.0f) * 32767.0f;
    return static_cast<std::int16_t>(std::lrint(scaled));
}

/** Appends converted frames to the result, at most up to `limitFrames`. */
void appendFrames(DecodedAudio& out, const float* left, const float* right, int count, std::size_t limitFrames)
{
    const auto room = limitFrames > out.frames ? limitFrames - out.frames : 0;
    const auto n = std::min<std::size_t>(room, static_cast<std::size_t>(std::max(count, 0)));
    for (std::size_t i = 0; i < n; ++i)
    {
        out.samples.push_back(toPcm16(left[i]));
        out.samples.push_back(toPcm16(right[i]));
    }
    out.frames += n;
}

DecodeResult decode(const void* data, std::size_t size, double targetRate, const core::CancellationToken* cancel,
                    const DecodeLimits& limits)
{
    const auto kind = sniffAudioFile(data, size);
    switch (kind)
    {
    case AudioFileKind::Wav:
    case AudioFileKind::Mp3:
        break;
    case AudioFileKind::M4a:
        return failure(DecodeStatus::Unsupported, kind, "This audio format (AAC / M4A) is not supported yet.");
    case AudioFileKind::Ogg:
    case AudioFileKind::Flac:
    case AudioFileKind::Aiff:
        return failure(DecodeStatus::Unsupported, kind,
                       std::string("This audio format (") + audioFileKindName(kind) + ") is not supported.");
    case AudioFileKind::Unknown:
    default:
        return failure(DecodeStatus::Unreadable, kind, "The audio track is not in a format that can be read.");
    }
    if (!(targetRate >= limits.minSampleRate && targetRate <= kMaxTargetRate))
        return failure(DecodeStatus::OutOfRange, kind, "The sample rate of the audio device is not supported.");

    // The stream is handed to the reader, which deletes it (also when opening fails).
    // A WAV goes to JUCE without its metadata chunks (see AudioOnlyWav), and `wavOnly` outlives the reader.
    std::optional<AudioOnlyWav> wavOnly;
    std::size_t audioBytes = size;
    std::unique_ptr<juce::AudioFormatReader> reader;
    if (kind == AudioFileKind::Wav)
    {
        wavOnly = audioOnlyWav(static_cast<const unsigned char*>(data), size, cancel);
        if (core::isCancelled(cancel))
            return failure(DecodeStatus::Cancelled, kind, "Cancelled.");
        if (!wavOnly)
            return failure(DecodeStatus::Unreadable, kind, "The audio track cannot be read (no WAV audio found).");
        audioBytes = wavOnly->dataSize;
        reader.reset(juce::WavAudioFormat().createReaderFor(
            new JoinedInputStream(wavOnly->header, wavOnly->data, wavOnly->dataSize), true));
    }
    else
    {
        reader.reset(juce::MP3AudioFormat().createReaderFor(new juce::MemoryInputStream(data, size, false), true));
    }
    if (reader == nullptr)
        return failure(DecodeStatus::Unreadable, kind,
                       "The audio track cannot be read (damaged or an unsupported variant).");
    if (core::isCancelled(cancel))
        return failure(DecodeStatus::Cancelled, kind, "Cancelled.");

    const double sourceRate = reader->sampleRate;
    const int channels = static_cast<int>(reader->numChannels);
    auto length = reader->lengthInSamples;
    // A WAV header may declare more frames than the file holds (the reader then reads silence): count only what is
    // there.
    if (kind == AudioFileKind::Wav && reader->bitsPerSample > 0 && channels > 0)
    {
        const auto bytesPerFrame = static_cast<std::int64_t>(channels) * ((reader->bitsPerSample + 7) / 8);
        length = std::min<juce::int64>(length,
                                       static_cast<juce::int64>(audioBytes) / std::max<std::int64_t>(bytesPerFrame, 1));
    }
    if (!(sourceRate >= limits.minSampleRate && sourceRate <= limits.maxSampleRate))
        return failure(DecodeStatus::OutOfRange, kind, "The sample rate of the audio track is not supported.");
    if (channels < 1 || channels > limits.maxChannels)
        return failure(DecodeStatus::OutOfRange, kind, "The audio track has an unsupported number of channels.");
    // An MP3 length comes from its headers (a Xing header or the frames found): never trust more than its bytes can
    // hold.
    if (kind == AudioFileKind::Mp3 && sourceRate > 0.0)
    {
        const double maxSeconds = static_cast<double>(size) * 8.0 / kMinMp3BitsPerSecond;
        length = std::min<juce::int64>(length, static_cast<juce::int64>(std::ceil(maxSeconds * sourceRate)));
    }
    if (length <= 0)
        return failure(DecodeStatus::OutOfRange, kind, "The audio track is empty.");
    if (static_cast<double>(length) > limits.maxSeconds * sourceRate)
        return failure(DecodeStatus::TooLong, kind, "The audio track is longer than 30 minutes.");

    auto out = std::make_shared<DecodedAudio>();
    out->kind = kind;
    out->sampleRate = targetRate;
    out->sourceSampleRate = sourceRate;
    out->sourceChannels = channels;

    const bool convert = std::abs(sourceRate - targetRate) > 1.0e-6;
    const double ratio = sourceRate / targetRate; // input samples per output sample
    // A gapless MP3 starts after the encoder's and the decoder's delay (see mp3GaplessSkip).
    std::int64_t readPosition = 0;
    if (kind == AudioFileKind::Mp3)
        readPosition =
            std::min<std::int64_t>(mp3GaplessSkip(static_cast<const unsigned char*>(data), size), length - 1);
    out->durationSeconds = 0.0;

    // The result has exactly as many frames as the source lasts at the target rate (fewer when the source ends early).
    auto expectedFrames = static_cast<std::size_t>(std::llround(static_cast<double>(length - readPosition) / ratio));
    if (static_cast<double>(expectedFrames) * 4.0 > kMaxOutputBytes)
        return failure(DecodeStatus::TooLong, kind,
                       "The audio track is too long for the sample rate of the audio device.");
    // A WAV's length is exact (its bytes): reserved once, no doubling of a big vector. An MP3's is an estimate from its
    // headers (a small file can claim 30 minutes): only up to 64 MiB up front, the rest grows as it is decoded.
    out->samples.reserve(kind == AudioFileKind::Wav ? expectedFrames * 2
                                                    : std::min<std::size_t>(expectedFrames * 2, 32u * 1024u * 1024u));
    const bool mono = channels == 1;

    juce::AudioBuffer<float> chunk(channels, kChunkFrames);
    // Input waiting for the interpolator (left, right) and its output.
    const int inputCapacity = kChunkFrames + 512;
    std::vector<float> inLeft(static_cast<std::size_t>(inputCapacity)),
        inRight(static_cast<std::size_t>(inputCapacity));
    const int outputCapacity = static_cast<int>(std::ceil(inputCapacity / ratio)) + 16;
    std::vector<float> outLeft(static_cast<std::size_t>(outputCapacity)),
        outRight(static_cast<std::size_t>(outputCapacity));
    juce::WindowedSincInterpolator interpolatorLeft, interpolatorRight;
    // The interpolator answers after its latency (in input samples): drop that much of the start of the output.
    auto dropFrames =
        convert ? static_cast<std::int64_t>(std::llround(juce::WindowedSincInterpolator::getBaseLatency() / ratio)) : 0;
    int pending = 0; // input samples waiting in inLeft / inRight
    const std::int64_t firstPosition = readPosition;
    bool sourceDone = false;

    while (out->frames < expectedFrames)
    {
        if (core::isCancelled(cancel))
            return failure(DecodeStatus::Cancelled, kind, "Cancelled.");

        int got = 0;
        if (!sourceDone)
        {
            const auto want = static_cast<int>(std::min<std::int64_t>(kChunkFrames, length - readPosition));
            if (want <= 0 || !reader->read(&chunk, 0, want, readPosition, true, true))
            {
                sourceDone = true;
                // A source that ends before its declared length: the result ends where the source did.
                expectedFrames = std::min(
                    expectedFrames,
                    static_cast<std::size_t>(std::llround(static_cast<double>(readPosition - firstPosition) / ratio)));
            }
            else
            {
                got = want;
                readPosition += want;
            }
        }

        const float* left = chunk.getReadPointer(0);
        const float* right = chunk.getReadPointer(channels > 1 ? 1 : 0);
        if (out->frames >= expectedFrames)
            break;
        if (!convert)
        {
            if (got == 0)
                break;
            appendFrames(*out, left, right, got, expectedFrames);
            continue;
        }

        // Queue the new input (or, once the source is done, silence that pushes the interpolator's tail out).
        const int add = got > 0 ? got : std::min(512, inputCapacity - pending);
        for (int i = 0; i < add; ++i)
        {
            inLeft[static_cast<std::size_t>(pending + i)] = got > 0 ? left[i] : 0.0f;
            if (!mono)
                inRight[static_cast<std::size_t>(pending + i)] = got > 0 ? right[i] : 0.0f;
        }
        const int available = pending + add;
        // Ask only for what the available input surely covers (a small margin), so the interpolator never runs dry.
        const int produce = std::clamp(static_cast<int>(std::floor((available - 4) / ratio)), 0, outputCapacity);
        int used = 0;
        if (produce > 0)
        {
            // Both interpolators see the same input lengths and ratio, so they use the same number of samples. Mono is
            // converted once.
            used = interpolatorLeft.process(ratio, inLeft.data(), outLeft.data(), produce, available, 0);
            if (!mono)
            {
                const int usedRight =
                    interpolatorRight.process(ratio, inRight.data(), outRight.data(), produce, available, 0);
                used = std::max(used, usedRight);
            }
            used = std::clamp(used, 0, available);
        }
        if (used > 0)
        {
            std::move(inLeft.begin() + used, inLeft.begin() + available, inLeft.begin());
            if (!mono)
                std::move(inRight.begin() + used, inRight.begin() + available, inRight.begin());
        }
        pending = available - used;

        int skip = static_cast<int>(std::min<std::int64_t>(dropFrames, produce));
        dropFrames -= skip;
        appendFrames(*out, outLeft.data() + skip, (mono ? outLeft.data() : outRight.data()) + skip, produce - skip,
                     expectedFrames);
        if (sourceDone && produce == 0)
            break; // nothing more can come out (cannot happen with the silence above; a guard against a stall)
    }

    if (out->frames == 0)
        return failure(DecodeStatus::Unreadable, kind, "The audio track cannot be read (no audio was decoded).");
    out->samples.resize(out->frames * 2);
    if (out->samples.capacity() > out->samples.size() + out->samples.size() / 10)
        out->samples.shrink_to_fit(); // only when much is unused (a source that ended early): it copies everything
    out->durationSeconds = static_cast<double>(out->frames) / targetRate;

    DecodeResult result;
    result.status = DecodeStatus::Ok;
    result.kind = kind;
    result.audio = std::move(out);
    return result;
}

} // namespace

AudioFileKind sniffAudioFile(const void* data, std::size_t size) noexcept
{
    if (data == nullptr || size < 4)
        return AudioFileKind::Unknown;
    const auto* bytes = static_cast<const unsigned char*>(data);
    if ((startsWith(bytes, size, 0, "RIFF") || startsWith(bytes, size, 0, "RF64")) &&
        startsWith(bytes, size, 8, "WAVE"))
        return AudioFileKind::Wav;
    if (startsWith(bytes, size, 4, "ftyp"))
        return AudioFileKind::M4a;
    if (startsWith(bytes, size, 0, "OggS"))
        return AudioFileKind::Ogg;
    if (startsWith(bytes, size, 0, "fLaC"))
        return AudioFileKind::Flac;
    if (startsWith(bytes, size, 0, "FORM") &&
        (startsWith(bytes, size, 8, "AIFF") || startsWith(bytes, size, 8, "AIFC")))
        return AudioFileKind::Aiff;
    if (startsWith(bytes, size, 0, "ID3") || isMpegFrameHeader(bytes, size))
        return AudioFileKind::Mp3;
    return AudioFileKind::Unknown;
}

const char* audioFileKindName(AudioFileKind kind) noexcept
{
    switch (kind)
    {
    case AudioFileKind::Wav:
        return "WAV";
    case AudioFileKind::Mp3:
        return "MP3";
    case AudioFileKind::M4a:
        return "AAC / M4A";
    case AudioFileKind::Ogg:
        return "Ogg";
    case AudioFileKind::Flac:
        return "FLAC";
    case AudioFileKind::Aiff:
        return "AIFF";
    case AudioFileKind::Unknown:
    default:
        return "unknown";
    }
}

DecodeResult decodeEmbeddedAudio(const void* data, std::size_t size, double targetSampleRate,
                                 const core::CancellationToken* cancel, const DecodeLimits& limits)
{
    try
    {
        return decode(data, size, targetSampleRate, cancel, limits);
    }
    catch (const std::bad_alloc&)
    {
        return failure(DecodeStatus::OutOfMemory, sniffAudioFile(data, size), "Not enough memory for the audio track.");
    }
    catch (...)
    {
        return failure(DecodeStatus::Unreadable, sniffAudioFile(data, size), "The audio track cannot be read.");
    }
}

} // namespace tss::audio
