// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/StandaloneMetronome.h"

#include "core/timeline/TempoMap.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <numbers>

namespace tss::core
{

namespace
{

constexpr std::uint64_t kEnabledFlag = 1u;
constexpr std::uint64_t kManualFlag = 2u;
constexpr double kAttackSeconds = 0.0005;
constexpr double kEndLevel = 0.001; // the envelope after kClickSeconds: -60 dB

} // namespace

// ------------------------------------------------------------------------------------------------
// Message thread
// ------------------------------------------------------------------------------------------------

void StandaloneMetronome::setSchedule(ClickSource newSource, bool manualTempo, double manualBpm,
                                      std::uint64_t validFromSeekGeneration)
{
    const bool ownerChanges = source.owner != nullptr && newSource.owner.get() != source.owner.get();
    try
    {
        // Room for the entry first: after the new record is out, retiring the old owner must not be able to fail.
        if (ownerChanges)
            retired.reserve(retired.size() + 1);
    }
    catch (const std::bad_alloc&)
    {
        // Out of memory: stay on the old source, but silent (it does not match the new tempo base).
        source.size = 0;
        publish();
        return;
    }

    auto old = std::move(source);
    source = std::move(newSource);
    useManualTempo = manualTempo;
    const double bpm =
        std::isfinite(manualBpm) ? std::clamp(manualBpm, TempoMap::kMinBpm, TempoMap::kMaxBpm) : TempoMap::kDefaultBpm;
    secondsPerPpq = 60.0 / bpm;
    validFromGeneration = validFromSeekGeneration;
    publish(); // the last store is seq_cst: this comes before the counter read below in the total order

    if (ownerChanges)
    {
        // Blocks up to the counter value read here may still be using the old array; from the next one on, every block
        // reads the new record (see the class comment). One block of margin.
        retired.push_back(Retired{std::move(old.owner), blockCounter.load(std::memory_order_seq_cst) + 2});
    }
    collectRetired();
}

void StandaloneMetronome::setSettings(const MetronomeSettings& settings)
{
    currentSettings = sanitizedMetronome(settings);
    publish();
}

void StandaloneMetronome::collectRetired() noexcept
{
    if (retired.empty())
        return;
    if (audioStopped.load(std::memory_order_seq_cst))
    {
        // No audio callback can run: every retired source was replaced in the record before it was retired.
        retired.clear();
        return;
    }
    const std::uint64_t now = blockCounter.load(std::memory_order_seq_cst);
    // Releasing runs the destructor of the owner here, on the message thread, never on the audio thread.
    std::erase_if(retired, [now](const Retired& entry) { return now >= entry.releaseAtBlock; });
}

void StandaloneMetronome::publish() noexcept
{
    const std::uint64_t seq = sequence.load(std::memory_order_relaxed);
    sequence.store(seq + 1, std::memory_order_relaxed); // odd: write in progress
    std::atomic_thread_fence(std::memory_order_release);

    dataPointer.store(source.data, std::memory_order_relaxed);
    sizeValue.store(static_cast<std::uint64_t>(source.data != nullptr ? source.size : 0), std::memory_order_relaxed);
    flags.store((currentSettings.enabled ? kEnabledFlag : 0u) | (useManualTempo ? kManualFlag : 0u),
                std::memory_order_relaxed);
    secondsPerPpqBits.store(std::bit_cast<std::uint64_t>(secondsPerPpq), std::memory_order_relaxed);
    gainBits.store(std::bit_cast<std::uint64_t>(static_cast<double>(metronomeGain(currentSettings.volume))),
                   std::memory_order_relaxed);
    validFromBits.store(validFromGeneration, std::memory_order_relaxed);

    sequence.store(seq + 2, std::memory_order_seq_cst); // even: consistent
}

// ------------------------------------------------------------------------------------------------
// Audio thread
// ------------------------------------------------------------------------------------------------

bool StandaloneMetronome::readRecord(Record& out) const noexcept
{
    for (int attempt = 0; attempt < kMaxReadAttempts; ++attempt)
    {
        const std::uint64_t before = sequence.load(std::memory_order_seq_cst);
        if (before == 0)
            return false; // nothing has been sent yet
        if ((before & 1u) != 0)
            continue;

        Record copy;
        copy.data = dataPointer.load(std::memory_order_relaxed);
        copy.size = static_cast<std::size_t>(sizeValue.load(std::memory_order_relaxed));
        const auto flagBits = flags.load(std::memory_order_relaxed);
        copy.enabled = (flagBits & kEnabledFlag) != 0;
        copy.manualTempo = (flagBits & kManualFlag) != 0;
        copy.secondsPerPpq = std::bit_cast<double>(secondsPerPpqBits.load(std::memory_order_relaxed));
        copy.gain = static_cast<float>(std::bit_cast<double>(gainBits.load(std::memory_order_relaxed)));
        copy.validFromSeekGeneration = validFromBits.load(std::memory_order_relaxed);

        std::atomic_thread_fence(std::memory_order_acquire);
        if (sequence.load(std::memory_order_relaxed) == before)
        {
            out = copy;
            return true;
        }
    }
    return false;
}

void StandaloneMetronome::startVoice(bool accent, float gain, double sampleRate) noexcept
{
    const double hz = accent ? kAccentHz : kNormalHz;
    const double w = 2.0 * std::numbers::pi * hz / sampleRate;
    const int length = std::max(1, static_cast<int>(std::lround(kClickSeconds * sampleRate)));

    // y[n] = 2 cos(w) y[n-1] - y[n-2] with y[-1] = -sin(w), y[0] = 0 gives sin(w n): no sin() per sample.
    voice.coefficient = 2.0 * std::cos(w);
    voice.previous = -std::sin(w);
    voice.current = 0.0;
    voice.envelope = 1.0;
    voice.decay = std::pow(kEndLevel, 1.0 / static_cast<double>(length));
    voice.samplesLeft = length;
    voice.attackSamples = std::max(1, static_cast<int>(std::lround(kAttackSeconds * sampleRate)));
    voice.age = 0;
    voice.amplitude = gain * (accent ? kAccentLevel : kNormalLevel); // latched here: no zipper noise while it sounds
    voice.active = true;
    startedClicks.fetch_add(1, std::memory_order_relaxed);
}

void StandaloneMetronome::renderVoice(float* const* channels, int numChannels, int from, int to) noexcept
{
    if (!voice.active)
        return;
    for (int i = from; i < to && voice.active; ++i)
    {
        const double ramp = voice.age < voice.attackSamples
                                ? static_cast<double>(voice.age + 1) / static_cast<double>(voice.attackSamples)
                                : 1.0;
        const float value = static_cast<float>(voice.current * voice.envelope * ramp) * voice.amplitude;
        for (int channel = 0; channel < numChannels; ++channel)
            channels[channel][i] += value;

        const double next = voice.coefficient * voice.current - voice.previous;
        voice.previous = voice.current;
        voice.current = next;
        voice.envelope *= voice.decay;
        ++voice.age;
        if (--voice.samplesLeft <= 0)
            voice.active = false;
    }
}

void StandaloneMetronome::process(const MetronomeBlock& block, float* const* channels, int numChannels, int numSamples,
                                  double sampleRate) noexcept
{
    // Count the block BEFORE reading the record (the retire rule depends on this order).
    blockCounter.fetch_add(1, std::memory_order_seq_cst);

    if (channels == nullptr || numChannels <= 0 || numSamples <= 0 || !(sampleRate > 0.0) || !std::isfinite(sampleRate))
        return;

    int position = 0;
    Record record;
    const int segmentCount = std::clamp(block.segmentCount, 0, kMaxBlockSegments);
    const bool moves = std::any_of(block.segments.begin(), block.segments.begin() + segmentCount,
                                   [](const TransportSegment& segment) { return segment.endSeconds > segment.startSeconds; });
    const bool canClick = block.playing && block.rate > 0.0 && std::isfinite(block.rate) && moves &&
                          readRecord(record) && record.enabled && record.gain > 0.0f && record.data != nullptr &&
                          record.size > 0 && block.appliedSeekGeneration >= record.validFromSeekGeneration;
    if (canClick)
    {
        const auto timeOf = [&record](const ClickPoint& click)
        { return record.manualTempo ? click.ppq * record.secondsPerPpq : click.seconds; };
        const ClickPoint* const begin = record.data;
        const ClickPoint* const end = record.data + record.size;

        int started = 0;
        for (int s = 0; s < segmentCount && started < kMaxClicksPerBlock; ++s)
        {
            const TransportSegment& segment = block.segments[static_cast<std::size_t>(s)];
            if (!(segment.endSeconds > segment.startSeconds))
                continue;
            const double windowStart = segment.startSeconds - kToleranceSeconds;
            const double windowEnd = segment.endSeconds - kToleranceSeconds;
            const ClickPoint* it =
                std::lower_bound(begin, end, windowStart,
                                 [&timeOf](const ClickPoint& click, double value) { return timeOf(click) < value; });

            for (; it != end && started < kMaxClicksPerBlock; ++it, ++started)
            {
                const double time = timeOf(*it);
                if (!(time < windowEnd))
                    break;
                const double offsetSamples =
                    std::round(segment.startSample + (time - segment.startSeconds) / block.rate * sampleRate);
                const int offset = !(offsetSamples > 0.0)                                 ? 0
                                   : offsetSamples >= static_cast<double>(numSamples - 1) ? numSamples - 1
                                                                                          : static_cast<int>(offsetSamples);
                // The sound of the click that is sounding goes on up to where the next one starts.
                const int from = std::max(position, 0);
                renderVoice(channels, numChannels, from, std::max(from, offset));
                position = std::max(from, offset);
                startVoice(it->accent, record.gain, sampleRate);
            }
        }
    }
    renderVoice(channels, numChannels, position, numSamples);
}

} // namespace tss::core
