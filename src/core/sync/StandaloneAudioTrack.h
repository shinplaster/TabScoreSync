// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/StandaloneMetronome.h"
#include "core/sync/TimeStretcher.h"

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

namespace tss::core
{

/**
 * Decoded audio of an audio track, ready for the audio thread: 16-bit stereo, interleaved (left, right), at
 * `sampleRate` (the rate of the audio device it was converted for). `samples` points into something that `owner` owns.
 */
struct AudioTrackBuffer
{
    std::shared_ptr<const void> owner;
    const std::int16_t* samples = nullptr;
    /** Number of frames (a frame = one left and one right sample). */
    std::size_t frames = 0;
    double sampleRate = 0.0;
    /** Which score the audio belongs to (LoadedScore::loadId; see AudioTrackMapping::scoreToken); 0 for none. */
    std::uint64_t scoreToken = 0;
    /**
     * The stretchers for speeds other than 100 %, made for `sampleRate`, owned by `owner` like the samples (only the
     * audio thread uses them once published). Null: the audio plays at 100 % only.
     */
    AudioStretchKit* stretch = nullptr;
};

/** How the score maps to the audio, from the editor (see StandaloneAudioTrack). */
struct AudioTrackMapping
{
    /**
     * True when the audio may play: the audio track is switched on and the tempo comes from the sync points of the play
     * order (Tempo: Score, Expand repeats on, AudioSyncMap::audioAligned()). False keeps it silent.
     */
    bool playable = false;
    /** Audio seconds = score seconds + offsetSeconds (AudioSyncMap::audioOffsetSeconds()). */
    double offsetSeconds = 0.0;
    /** Linear gain of the audio (already shaped from the volume setting). */
    float gain = 0.0f;
    /** The score the mapping is for; the audio plays only when the buffer has the same token. */
    std::uint64_t scoreToken = 0;
    /** Silent until the transport has applied this seek (see scheduleValidFromGeneration). */
    std::uint64_t validFromSeekGeneration = 0;
    /**
     * Score seconds from which the audio is silent (the end of the free bars in the limited mode, where the transport
     * stops; it stops a little late, from the editor's tick). +Infinity: no limit; NaN or -infinity keep it silent.
     */
    double endSeconds = std::numeric_limits<double>::infinity();
};

/**
 * The audio track of the standalone app on the audio thread (embedded audio PR 6, time-stretching PR 7): reads the
 * decoded audio of the score at the position of the transport and adds it to the output. Nothing plays in the plugin
 * build (the processor calls process() only in the standalone app).
 *
 * Message thread -> audio thread. The same protocol as StandaloneMetronome: one record in a SeqLock (the buffer, the
 * mapping, the seek generation it waits for), read with a bounded number of attempts; a block whose read fails plays
 * nothing new (only the fade-out of what it played before, see below). The buffer belongs to an owner that the message
 * thread keeps; a replaced owner goes into a retire list and is released in collectRetired() once the block counter
 * shows that the audio thread cannot be using it any more (at the counter value read after the publication + 2), or
 * at once while the audio is stopped (setAudioRunning(false); the same reasoning as in StandaloneMetronome). Unlike the
 * metronome, the audio thread keeps read positions (and their buffer pointers) from block to block, so every new run
 * (setAudioRunning(true)) starts a new epoch, and the first block of an epoch forgets every position before it reads: a
 * buffer released while the audio was stopped is never read again. A block of no samples forgets them, too (it does not
 * count as the "previous block" a fading tail may rely on).
 *
 * Playing. The audio plays when the mapping is playable, the buffer belongs to the same score (scoreToken), its sample
 * rate is the device's and the transport plays and has applied the seek the record waits for; then every segment of
 * the block that moves the play head (TransportSegment::moves()) reads the audio at the segment's own rate (a wrap of
 * the speed trainer may switch it inside a block). A wrap of the repeat range starts a new segment at the sample of
 * the wrap; there the position in the audio is (segment start seconds + offset) * sampleRate, and it advances by
 * `rate` frames per sample. Frames outside the audio (before its start, after its end, after the end of the free bars)
 * are silence. A segment that does not move (a count-in: only the clicks sound there, design decision Q6) fades the
 * audio out.
 *  - At rate 1 the audio is read directly, one frame per sample.
 *  - At any other rate it goes through a TimeStretcher of the buffer's AudioStretchKit (pitch kept), in chunks of
 *    AudioStretchKit::kChunkSamples. Its latencies are taken out: after a jump to position P the stretcher is start()ed
 *    on the audio from P (it forgets what it had and computes its pre-roll, so its next output is the audio at P), and
 *    every chunk feeds it the input up to (position at the end of the chunk) + outputLatency * rate + inputLatency.
 *    A buffer without a kit is silent at other rates.
 *  - Going from rate 1 to another rate (or back), and from one stretched rate to another (also at a wrap of the speed
 *    trainer), is a jump, with the crossfade below (the latency taken out depends on the rate).
 *  - Cost: a stretched jump computes the stretcher's pre-roll in its block (about 1.5-1.8 ms on an i5-12400F: 60 % of a
 *    128-sample block, 17 % of 512); a repeat range shorter than a block could make up to kMaxBlockSegments jumps in
 *    one (real ranges are at least a beat long).
 *
 * Without clicks. Every jump of the read position (start, seek, a wrap of the repeat range, a new buffer, a change
 * between direct and stretched reading) fades the new position in over kFadeSeconds, and the old position, if it was
 * playing, goes on for the same time while it fades out (a crossfade). The kit has two stretchers so that a stretched
 * old position can fade out while the new one starts. Stopping fades the audio out the same way. A fading tail only
 * reads a buffer that the current record still holds, or, in the very next block, the one the previous block read (it
 * cannot have been released before the counter has passed the block after the one that last read it). Changes of the
 * gain ramp over one block.
 *
 * Output. Stereo audio goes to the first two channels; a single channel gets the average. The sound is added to what
 * the buffer holds (the metronome), so the caller limits the sum.
 *
 * Threads. setBuffer, setMapping, collectRetired and the getters are for the MESSAGE thread only (a single writer);
 * process() is for the AUDIO thread only. It never allocates, locks, logs or does I/O.
 */
class StandaloneAudioTrack
{
public:
    static constexpr int kMaxReadAttempts = 16;
    /** Length of a fade (in, out, and both halves of a crossfade). */
    static constexpr double kFadeSeconds = 0.005;
    /** The sample rate of the buffer must equal the device's within this (in Hz). */
    static constexpr double kRateTolerance = 1.0e-6;

    // ---- Message thread ----

    /** Publishes the decoded audio (an empty buffer for none). The previous owner is retired. */
    void setBuffer(AudioTrackBuffer buffer);
    /** Publishes how the score maps to the audio. */
    void setMapping(const AudioTrackMapping& mapping);

    const AudioTrackBuffer& buffer() const noexcept
    {
        return currentBuffer;
    }

    const AudioTrackMapping& mapping() const noexcept
    {
        return currentMapping;
    }

    /** See StandaloneMetronome::setAudioRunning (any thread). */
    void setAudioRunning(bool running) noexcept
    {
        if (running)
            runEpoch.fetch_add(1, std::memory_order_seq_cst); // before the flag: the first block of the run sees it
        audioStopped.store(!running, std::memory_order_seq_cst);
    }

    /** Releases the retired buffers the audio thread cannot be using any more (message thread). */
    void collectRetired() noexcept;

    std::size_t retiredCount() const noexcept
    {
        return retired.size();
    }

    /** True when the last block played audio (diagnostic; any thread). */
    bool isSounding() const noexcept
    {
        return sounding.load(std::memory_order_relaxed);
    }

    // ---- Audio thread ----

    /** Adds the audio of `block` to the `numChannels` channels (`channels[c]` has `numSamples` samples). */
    void process(const MetronomeBlock& block, float* const* channels, int numChannels, int numSamples,
                 double sampleRate) noexcept;

private:
    friend struct StandaloneAudioTrackTestAccess;

    struct Record
    {
        const std::int16_t* samples = nullptr;
        std::size_t frames = 0;
        double bufferRate = 0.0;
        std::uint64_t bufferToken = 0;
        bool playable = false;
        double offsetSeconds = 0.0;
        float gain = 0.0f;
        std::uint64_t mappingToken = 0;
        std::uint64_t validFromSeekGeneration = 0;
        double endSeconds = 0.0;
        AudioStretchKit* stretch = nullptr;
    };

    struct Retired
    {
        std::shared_ptr<const void> owner;
        std::uint64_t releaseAtBlock = 0;
    };

    /** A read position of the audio thread. */
    struct Reader
    {
        const std::int16_t* samples = nullptr;
        std::size_t frames = 0;
        /** Direct reading: the next frame. */
        std::int64_t frame = 0;
        /** Stretched reading (stretcher not null): the position in the audio at the next output sample, and the next
           input frame to feed. */
        double position = 0.0;
        std::int64_t inputFrame = 0;
        /** Stretched reading: the rate it was started with (another rate starts it again). */
        double rate = 1.0;
        AudioStretchKit* kit = nullptr;
        TimeStretcher* stretcher = nullptr;
        /** Fade: the gain goes from fadeStart to fadeEnd over fadeLength samples (fadePosition counts up). */
        int fadePosition = 0;
        int fadeLength = 0;
        float fadeFrom = 1.0f;
        float fadeTo = 1.0f;
        bool active = false;
    };

    void publish() noexcept;
    bool readRecord(Record& out) const noexcept;
    /** Adds samples [from, to) of `reader` (moving it on) at `gain`, with its fade. Ends a reader that faded to 0. */
    static void render(Reader& reader, float* const* channels, int numChannels, int from, int to, float gainFrom,
                       float gainTo, int blockSamples, std::int64_t endFrame) noexcept;
    /** Copies `count` frames from `firstFrame` on into the kit's input room (silence outside [0, endFrame)). */
    static void fillInput(const Reader& reader, std::int64_t firstFrame, int count, std::int64_t endFrame) noexcept;
    /** Forgets every read position (a new run of the device, or a block without samples). */
    void forgetPositions() noexcept;

    // ---- Message thread only ----
    AudioTrackBuffer currentBuffer;
    AudioTrackMapping currentMapping;
    std::vector<Retired> retired;

    // ---- The record in the SeqLock ----
    std::atomic<std::uint64_t> sequence{0};
    std::atomic<const std::int16_t*> samplesPointer{nullptr};
    std::atomic<std::uint64_t> framesValue{0};
    std::atomic<std::uint64_t> bufferRateBits{0};
    std::atomic<std::uint64_t> bufferTokenValue{0};
    std::atomic<std::uint64_t> playableValue{0};
    std::atomic<std::uint64_t> offsetBits{0};
    std::atomic<std::uint64_t> gainBits{0};
    std::atomic<std::uint64_t> mappingTokenValue{0};
    std::atomic<std::uint64_t> validFromValue{0};
    std::atomic<std::uint64_t> endBits{0};
    std::atomic<AudioStretchKit*> stretchPointer{nullptr};

    std::atomic<std::uint64_t> blockCounter{0};
    std::atomic<bool> audioStopped{false};
    // Incremented by setAudioRunning(true); the audio thread forgets its read positions when it changes.
    std::atomic<std::uint64_t> runEpoch{0};
    std::atomic<bool> sounding{false};

    // ---- Audio thread only ----
    Reader main;
    Reader tail;
    float lastGain = 0.0f;
    /** The buffer the previous block read (a tail may use it in the very next block, see the class comment). */
    const std::int16_t* previousBlockSamples = nullptr;
    std::uint64_t seenEpoch = 0;
};

} // namespace tss::core
