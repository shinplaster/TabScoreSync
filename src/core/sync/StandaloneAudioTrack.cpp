// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/StandaloneAudioTrack.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>

namespace tss::core
{

namespace
{

/** A read position that is this many frames off the expected one still counts as continuous (rounding of seconds). */
constexpr std::int64_t kContinuityFrames = 2;
constexpr float kSampleScale = 1.0f / 32768.0f;

/** round(x) as a frame number, saturated (x may be anything the transport and the mapping produce). */
std::int64_t frameOf(double x) noexcept
{
    if (!std::isfinite(x))
        return std::numeric_limits<std::int64_t>::min() / 2; // far outside any audio: silence
    constexpr double kLimit = 4.0e18;
    return static_cast<std::int64_t>(std::llround(std::clamp(x, -kLimit, kLimit)));
}

} // namespace

// ------------------------------------------------------------------------------------------------
// Message thread
// ------------------------------------------------------------------------------------------------

void StandaloneAudioTrack::setBuffer(AudioTrackBuffer buffer)
{
    const bool ownerChanges = currentBuffer.owner != nullptr && buffer.owner.get() != currentBuffer.owner.get();
    try
    {
        // Room for the entry first: after the new record is out, retiring the old owner must not be able to fail.
        if (ownerChanges)
            retired.reserve(retired.size() + 1);
    }
    catch (const std::bad_alloc&)
    {
        // Out of memory: keep the old buffer (still owned), but publish no audio.
        currentBuffer.samples = nullptr;
        currentBuffer.frames = 0;
        publish();
        return;
    }

    auto old = std::move(currentBuffer);
    currentBuffer = std::move(buffer);
    if (currentBuffer.samples == nullptr || !(currentBuffer.sampleRate > 0.0))
    {
        currentBuffer.samples = nullptr;
        currentBuffer.frames = 0;
    }
    publish(); // the last store is seq_cst: it comes before the counter read below in the total order

    if (ownerChanges)
        retired.push_back(Retired{std::move(old.owner), blockCounter.load(std::memory_order_seq_cst) + 2});
    collectRetired();
}

void StandaloneAudioTrack::setMapping(const AudioTrackMapping& mapping)
{
    currentMapping = mapping;
    if (!std::isfinite(currentMapping.offsetSeconds))
        currentMapping.playable = false;
    // The end of the free bars fails closed: anything but a number or +infinity (no limit) keeps the audio silent.
    if (std::isnan(currentMapping.endSeconds) || currentMapping.endSeconds == -std::numeric_limits<double>::infinity())
        currentMapping.playable = false;
    if (!std::isfinite(currentMapping.gain) || currentMapping.gain < 0.0f)
        currentMapping.gain = 0.0f;
    currentMapping.gain = std::min(currentMapping.gain, 1.0f);
    publish();
}

void StandaloneAudioTrack::collectRetired() noexcept
{
    if (retired.empty())
        return;
    if (audioStopped.load(std::memory_order_seq_cst))
    {
        retired.clear();
        return;
    }
    const std::uint64_t now = blockCounter.load(std::memory_order_seq_cst);
    std::erase_if(retired, [now](const Retired& entry) { return now >= entry.releaseAtBlock; });
}

void StandaloneAudioTrack::publish() noexcept
{
    const std::uint64_t seq = sequence.load(std::memory_order_relaxed);
    sequence.store(seq + 1, std::memory_order_relaxed); // odd: write in progress
    std::atomic_thread_fence(std::memory_order_release);

    samplesPointer.store(currentBuffer.samples, std::memory_order_relaxed);
    framesValue.store(static_cast<std::uint64_t>(currentBuffer.samples != nullptr ? currentBuffer.frames : 0),
                      std::memory_order_relaxed);
    bufferRateBits.store(std::bit_cast<std::uint64_t>(currentBuffer.sampleRate), std::memory_order_relaxed);
    bufferTokenValue.store(static_cast<std::uint64_t>(currentBuffer.scoreToken), std::memory_order_relaxed);
    playableValue.store(currentMapping.playable ? 1u : 0u, std::memory_order_relaxed);
    offsetBits.store(std::bit_cast<std::uint64_t>(currentMapping.offsetSeconds), std::memory_order_relaxed);
    gainBits.store(std::bit_cast<std::uint64_t>(static_cast<double>(currentMapping.gain)), std::memory_order_relaxed);
    mappingTokenValue.store(static_cast<std::uint64_t>(currentMapping.scoreToken), std::memory_order_relaxed);
    validFromValue.store(currentMapping.validFromSeekGeneration, std::memory_order_relaxed);
    endBits.store(std::bit_cast<std::uint64_t>(currentMapping.endSeconds), std::memory_order_relaxed);

    sequence.store(seq + 2, std::memory_order_seq_cst); // even: consistent
}

// ------------------------------------------------------------------------------------------------
// Audio thread
// ------------------------------------------------------------------------------------------------

bool StandaloneAudioTrack::readRecord(Record& out) const noexcept
{
    for (int attempt = 0; attempt < kMaxReadAttempts; ++attempt)
    {
        const std::uint64_t before = sequence.load(std::memory_order_seq_cst);
        if (before == 0)
            return false; // nothing has been sent yet
        if ((before & 1u) != 0)
            continue;

        Record copy;
        copy.samples = samplesPointer.load(std::memory_order_relaxed);
        copy.frames = static_cast<std::size_t>(framesValue.load(std::memory_order_relaxed));
        copy.bufferRate = std::bit_cast<double>(bufferRateBits.load(std::memory_order_relaxed));
        copy.bufferToken = static_cast<std::uintptr_t>(bufferTokenValue.load(std::memory_order_relaxed));
        copy.playable = playableValue.load(std::memory_order_relaxed) != 0;
        copy.offsetSeconds = std::bit_cast<double>(offsetBits.load(std::memory_order_relaxed));
        copy.gain = static_cast<float>(std::bit_cast<double>(gainBits.load(std::memory_order_relaxed)));
        copy.mappingToken = static_cast<std::uintptr_t>(mappingTokenValue.load(std::memory_order_relaxed));
        copy.validFromSeekGeneration = validFromValue.load(std::memory_order_relaxed);
        copy.endSeconds = std::bit_cast<double>(endBits.load(std::memory_order_relaxed));

        std::atomic_thread_fence(std::memory_order_acquire);
        if (sequence.load(std::memory_order_relaxed) == before)
        {
            out = copy;
            return true;
        }
    }
    return false;
}

void StandaloneAudioTrack::forgetPositions() noexcept
{
    main.active = false;
    tail.active = false;
    previousBlockSamples = nullptr;
}

void StandaloneAudioTrack::render(Reader& reader, float* const* channels, int numChannels, int from, int to,
                                  float gainFrom, float gainTo, int blockSamples, std::int64_t endFrame) noexcept
{
    if (!reader.active || from >= to)
        return;
    // Frames at or past endFrame (the end of the free bars) are silent, like those past the end of the audio.
    const auto frames = std::min(static_cast<std::int64_t>(reader.frames), endFrame);
    const float gainStep = blockSamples > 0 ? (gainTo - gainFrom) / static_cast<float>(blockSamples) : 0.0f;
    for (int i = from; i < to; ++i)
    {
        float fade = reader.fadeTo;
        if (reader.fadePosition < reader.fadeLength)
        {
            const float t = static_cast<float>(reader.fadePosition) / static_cast<float>(reader.fadeLength);
            fade = reader.fadeFrom + (reader.fadeTo - reader.fadeFrom) * t;
            ++reader.fadePosition;
        }
        const float level = fade * (gainFrom + gainStep * static_cast<float>(i));
        if (reader.frame >= 0 && reader.frame < frames && level != 0.0f)
        {
            const auto* frame = reader.samples + 2 * reader.frame;
            const float left = static_cast<float>(frame[0]) * kSampleScale * level;
            const float right = static_cast<float>(frame[1]) * kSampleScale * level;
            if (numChannels == 1)
                channels[0][i] += 0.5f * (left + right);
            else if (numChannels >= 2)
            {
                channels[0][i] += left;
                channels[1][i] += right;
            }
        }
        ++reader.frame;
        if (reader.fadeTo == 0.0f && reader.fadePosition >= reader.fadeLength)
        {
            reader.active = false; // faded out
            return;
        }
    }
}

void StandaloneAudioTrack::process(const MetronomeBlock& block, float* const* channels, int numChannels, int numSamples,
                                   double sampleRate) noexcept
{
    blockCounter.fetch_add(1, std::memory_order_seq_cst);
    // A new run of the device: the positions of the last run may point into buffers released while it was stopped.
    if (const auto epoch = runEpoch.load(std::memory_order_seq_cst); epoch != seenEpoch)
    {
        seenEpoch = epoch;
        forgetPositions();
    }
    if (numSamples <= 0 || channels == nullptr || !(sampleRate > 0.0))
    {
        forgetPositions(); // this block reads nothing, so the next one may not rely on it
        sounding.store(false, std::memory_order_relaxed);
        return;
    }

    Record record;
    const bool haveRecord = readRecord(record);
    const int fadeSamples = std::max(1, static_cast<int>(std::lround(kFadeSeconds * sampleRate)));

    const bool active = haveRecord && record.playable && record.samples != nullptr && record.frames > 0 &&
                        record.bufferToken != 0 && record.bufferToken == record.mappingToken &&
                        std::abs(record.bufferRate - sampleRate) <= kRateTolerance && block.playing &&
                        block.appliedSeekGeneration >= record.validFromSeekGeneration;

    // A buffer may be read in this block only if the record still holds it or the previous block read it.
    const auto held = [&](const std::int16_t* samples)
    { return samples != nullptr && ((haveRecord && samples == record.samples) || samples == previousBlockSamples); };

    const auto fadeLevel = [](const Reader& reader)
    {
        if (reader.fadePosition >= reader.fadeLength)
            return reader.fadeTo;
        return reader.fadeFrom + (reader.fadeTo - reader.fadeFrom) * static_cast<float>(reader.fadePosition) /
                                     static_cast<float>(reader.fadeLength);
    };
    // The main reader fades out from where it is (it becomes the tail).
    const auto retireMain = [&]
    {
        if (!main.active)
            return;
        tail = main;
        tail.fadeFrom = fadeLevel(main);
        tail.fadeTo = 0.0f;
        tail.fadePosition = 0;
        tail.fadeLength = fadeSamples;
        main.active = false;
    };
    const auto startMain = [&](std::int64_t frame)
    {
        retireMain();
        main.samples = record.samples;
        main.frames = record.frames;
        main.frame = frame;
        main.fadeFrom = 0.0f;
        main.fadeTo = 1.0f;
        main.fadePosition = 0;
        main.fadeLength = fadeSamples;
        main.active = true;
    };

    if (!active)
        retireMain();

    const float gainTo = haveRecord ? record.gain : lastGain;
    // A change of the volume ramps over the block; from silence the fade-in does that already.
    const float gainFrom = (main.active || tail.active) ? lastGain : gainTo;

    // The end of the free bars as a frame of the audio (the offset is the same for every segment).
    std::int64_t endFrame = std::numeric_limits<std::int64_t>::max();
    if (haveRecord && std::isfinite(record.endSeconds) && std::isfinite(record.offsetSeconds) &&
        record.bufferRate > 0.0)
        endFrame = frameOf((record.endSeconds + record.offsetSeconds) * record.bufferRate);

    const int segmentCount = std::clamp(block.segmentCount, 1, kMaxBlockSegments);
    int position = 0;
    for (int s = 0; s < segmentCount; ++s)
    {
        const auto& segment = block.segments[static_cast<std::size_t>(s)];
        int from = s == 0 ? 0 : static_cast<int>(std::lround(std::clamp(segment.startSample, 0.0, double(numSamples))));
        from = std::clamp(from, position, numSamples);
        int to = numSamples;
        if (s + 1 < segmentCount)
        {
            const double next = block.segments[static_cast<std::size_t>(s + 1)].startSample;
            to = std::clamp(static_cast<int>(std::lround(std::clamp(next, 0.0, double(numSamples)))), from, numSamples);
        }

        // Only a segment that moves the play head at rate 1 reads the audio: a count-in keeps it silent (design
        // decision Q6), and a wrap of the speed trainer may switch the rate inside the block (the segment's own rate).
        const double segmentRate = segment.rate > 0.0 && std::isfinite(segment.rate) ? segment.rate : block.rate;
        if (active && segment.moves() && std::abs(segmentRate - 1.0) < 1.0e-9)
        {
            const std::int64_t frame = frameOf((segment.startSeconds + record.offsetSeconds) * record.bufferRate);
            const bool continuous =
                main.active && main.samples == record.samples && std::abs(main.frame - frame) <= kContinuityFrames;
            if (!continuous)
                startMain(frame);
        }
        else
        {
            retireMain();
        }

        // A tail of a buffer that is no longer safe to read stops at once (only after a change of score).
        if (tail.active && !held(tail.samples))
            tail.active = false;
        if (main.active && !held(main.samples))
            main.active = false;

        render(main, channels, numChannels, from, to, gainFrom, gainTo, numSamples, endFrame);
        render(tail, channels, numChannels, from, to, gainFrom, gainTo, numSamples, endFrame);
        position = to;
    }

    lastGain = gainTo;
    previousBlockSamples = haveRecord ? record.samples : nullptr;
    sounding.store(main.active, std::memory_order_relaxed);
}

} // namespace tss::core
