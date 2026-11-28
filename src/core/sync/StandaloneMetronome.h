// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/ClickSchedule.h"
#include "core/sync/MetronomeSettings.h"
#include "core/sync/StandaloneTransport.h"

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tss::core
{

/**
 * An array of clicks and the object that keeps it alive. `data` points into something that `owner` owns (a
 * LoadedScore), so the array lives as long as a reference to `owner` does.
 */
struct ClickSource
{
    std::shared_ptr<const void> owner;
    const ClickPoint* data = nullptr;
    std::size_t size = 0;
};

/**
 * The seek generation from which a click schedule is valid (see "Seek consistency" in StandaloneMetronome). The editor
 * publishes the schedule BEFORE it seeks: if a seek follows, the schedule waits for it (the generation that the seek
 * will get, issued + 1); otherwise it is valid as soon as the seeks issued so far have been applied (`issued`).
 * `issuedGeneration` is StandaloneTransport::command().seekGeneration; the first form equals
 * StandaloneTransport::nextSeekGeneration().
 */
inline std::uint64_t scheduleValidFromGeneration(bool seekFollows, std::uint64_t issuedGeneration) noexcept
{
    return seekFollows ? issuedGeneration + 1 : issuedGeneration;
}

/** One block of the standalone transport, as StandaloneTransport::advanceBlock() reports it. */
struct MetronomeBlock
{
    /** Score seconds per second of audio (the playback rate). */
    double rate = 1.0;
    bool playing = false;
    /** The number of the last seek that the transport has applied (TransportState::seekGeneration). */
    std::uint64_t appliedSeekGeneration = 0;
    /**
     * The stretches of score seconds that the block played, in order (see StandaloneBlock): one without a wrap of the
     * repeat range, one more for every wrap. Each is half-open, [startSeconds, endSeconds).
     */
    int segmentCount = 1;
    std::array<TransportSegment, kMaxBlockSegments> segments{};

    /** A block without a wrap: the score seconds [startSeconds, endSeconds) from the first sample on. */
    static MetronomeBlock continuous(double startSeconds, double endSeconds, double blockRate, bool isPlaying,
                                     std::uint64_t seekGeneration) noexcept
    {
        MetronomeBlock block;
        block.rate = blockRate;
        block.playing = isPlaying;
        block.appliedSeekGeneration = seekGeneration;
        block.segments[0] = TransportSegment{startSeconds, endSeconds, 0.0};
        return block;
    }

    /** The block that the transport has just advanced. */
    static MetronomeBlock fromTransport(const StandaloneBlock& advanced) noexcept
    {
        MetronomeBlock block;
        block.rate = advanced.state.rate;
        block.playing = advanced.state.isPlaying;
        block.appliedSeekGeneration = advanced.state.seekGeneration;
        block.segmentCount = advanced.segmentCount;
        block.segments = advanced.segments;
        return block;
    }
};

/**
 * The metronome of the standalone app (Phase 6d): picks the clicks that fall inside each audio block and
 * synthesises them. Nothing is played in the plugin build (the processor calls process() only in the standalone app).
 *
 * Message thread -> audio thread. The message thread publishes ONE small record (a SeqLock, the protocol of
 * StandaloneTransport in the same direction): the pointer and length of the click array, the time base (the seconds
 * of the score, or ppq times a constant for a manual tempo), the on/off switch, the gain and the seek generation from
 * which the array is valid. The audio thread reads it with a bounded number of attempts. When none succeeds it plays
 * NO click in that block (it does not keep the previous record: its array may be retired by then, see below), so a
 * failed read costs at most one click and never a stale pointer.
 *
 * Lifetime of the click array. The array belongs to a LoadedScore, which the message thread owns; the audio thread
 * only reads through the raw pointer and never frees anything. A replaced `owner` goes into a retire list and is
 * released later, on the message thread, in collectRetired(), once the audio thread has certainly stopped using the
 * array:
 *  - process() first increments `blockCounter` (seq_cst), THEN reads the record (its first load of the sequence is
 *    seq_cst, too);
 *  - the message thread publishes the new record (its last store, of the sequence, is seq_cst), THEN reads the counter
 *    (seq_cst) and retires the old owner with `release at counter + 2`.
 *  All of these operations are in the single total order of seq_cst operations. If the message thread reads counter
 *  value c, the increment to c + 1 comes after that read, hence after the publication, so the block c + 1 and every
 * later block read the new record (or fail to read, and play nothing). The block c may still have been using the old
 * array, but it is over when the counter has reached c + 1, because the audio thread runs one block at a time. Waiting
 * for c + 2 is one block of margin. collectRetired() reads the counter (seq_cst) and releases the entries that are due.
 *  A stopped device leaves the entries in the list (a few shared pointers); they are released the next time the audio
 *  runs or when the metronome is destroyed.
 *
 * A stopped audio device. While no audio callback can run (the device is stopped or failed), the retire list would
 * only grow with every new score. The processor calls setAudioRunning(false) from releaseResources() and
 * setAudioRunning(true) from prepareToPlay(); while it is false, collectRetired() releases EVERYTHING in the list. That
 * is safe because (1) every retired source was replaced in the record BEFORE it was retired (the seq_cst publish comes
 * first), and (2) in the JUCE standalone app prepareToPlay() and releaseResources() are called by AudioProcessorPlayer
 * under the same lock that its audio callback holds around processBlock() (checked in the JUCE sources), so no
 * process() runs between a releaseResources() and the next prepareToPlay(), and the first process() of the next run
 * happens after the flag was cleared (seq_cst) and so reads the current record, never an old one: if the message thread
 * has seen "stopped" (seq_cst load), the clearing store comes after that load in the total order, hence after the
 * publish. The flag may be written from any thread (which thread calls prepareToPlay depends on the device), the
 * release itself is always done by collectRetired() on the message thread. The audio thread never frees anything.
 *
 * Seek consistency. A change of the tempo base (a new score, the tempo mode, the manual tempo, "expand repeats")
 * changes what a position means in seconds, and the editor then seeks. The schedule is published BEFORE the seek and
 * tagged with the generation that the seek will get (StandaloneTransport::nextSeekGeneration()); process() plays no
 * click until the transport reports an applied generation that is at least that, so a block that mixes the old
 * position with the new array can never produce a misplaced click.
 *
 * Block boundaries. A block covers the half-open range [startSeconds, endSeconds) of each of its segments, and the
 * next block starts at the very double that this one ended at (StandaloneTransport::advanceBlock()), so a click is
 * picked by exactly one block. Both ends are moved down by kToleranceSeconds, which keeps that property and also
 * catches a click that a seek lands on with a rounding error (a position computed by another route, 1e-12 s short).
 * A wrap of the repeat range splits the block into segments [s0, loopEnd) and [loopStart, ...): the click at the end
 * of the range (the first beat of the bar after it) is not played, the one at its start is, in the sample of the wrap.
 *
 * Count-in. A count-in segment of the block (see TransportSegment) plays a click on every whole beat in it, the first of
 * each bar accented, whether the metronome is switched on or not (design 3.3), at the volume of the metronome. It needs
 * the record (for the gain) but not the schedule.
 *
 * Threads. setSchedule, setSettings, collectRetired and the getters are for the MESSAGE thread only (a single
 * writer); process() is for the AUDIO thread only. It never allocates, locks, logs or does I/O.
 */
class StandaloneMetronome
{
public:
    /** Reader attempts of the audio thread before it plays no click in the block. */
    static constexpr int kMaxReadAttempts = 16;
    /** Most clicks that one block starts (a hostile score cannot keep the audio thread busy). */
    static constexpr int kMaxClicksPerBlock = 256;
    /** The window of a block is [start - tolerance, end - tolerance). */
    static constexpr double kToleranceSeconds = 1.0e-9;
    /** The same for the beats of a count-in segment. */
    static constexpr double kToleranceBeats = 1.0e-9;

    /** Length of a click in seconds. */
    static constexpr double kClickSeconds = 0.030;
    static constexpr double kNormalHz = 1000.0;
    static constexpr double kAccentHz = 1600.0;
    /** Amplitude (before the gain) of a normal click and of an accent. */
    static constexpr float kNormalLevel = 0.55f;
    static constexpr float kAccentLevel = 0.9f;

    // ---- Message thread ----

    /**
     * Publishes the clicks to play. `manualTempo` false: the clicks are placed in seconds of the score
     * (ClickPoint::seconds); true: seconds are ppq * 60 / manualBpm (the bpm is forced into [1, 1000]). The clicks are
     * silent until the transport has applied the seek `validFromSeekGeneration` (0: valid at once). The previous
     * source is retired (see the class comment). An out-of-memory failure leaves the old source in place and
     * publishes it empty (silent).
     */
    void setSchedule(ClickSource source, bool manualTempo, double manualBpm, std::uint64_t validFromSeekGeneration);

    /** Switches the metronome and sets the volume (forced into range). Republishes the record. */
    void setSettings(const MetronomeSettings& settings);

    MetronomeSettings settings() const noexcept
    {
        return currentSettings;
    }

    /**
     * Tells the metronome whether audio callbacks can run: false from releaseResources() (and at the start, before
     * the first prepareToPlay()), true from prepareToPlay(), before any process() of the run. Any thread; it only
     * stores a flag (see "A stopped audio device" above). A metronome that is never told counts as running.
     */
    void setAudioRunning(bool running) noexcept
    {
        audioStopped.store(!running, std::memory_order_seq_cst);
    }

    /**
     * Releases the retired sources that the audio thread cannot be using any more: the ones that the block counter
     * has passed, or all of them while the audio is stopped. Message thread; the release happens here.
     */
    void collectRetired() noexcept;

    /** Number of sources waiting to be released (for tests and diagnostics). */
    std::size_t retiredCount() const noexcept
    {
        return retired.size();
    }

    /** The number of clicks that process() has started (a diagnostic counter, safe to read from any thread). */
    std::uint64_t startedClickCount() const noexcept
    {
        return startedClicks.load(std::memory_order_relaxed);
    }

    /** The number of count-in clicks that process() has started (included in startedClickCount()). */
    std::uint64_t countInClickCount() const noexcept
    {
        return countInClicks.load(std::memory_order_relaxed);
    }

    /** The number of blocks that process() has started. */
    std::uint64_t blockCount() const noexcept
    {
        return blockCounter.load(std::memory_order_seq_cst);
    }

    // ---- Audio thread ----

    /**
     * Starts the clicks that begin inside `block`, and adds the sound of the click that is playing to every one of the
     * `numChannels` channels (`channels[c]` has `numSamples` samples), from the sample where each click starts. The
     * tail of a click goes on while the transport is stopped. `sampleRate` is the rate of the audio device.
     */
    void process(const MetronomeBlock& block, float* const* channels, int numChannels, int numSamples,
                 double sampleRate) noexcept;

private:
    friend struct StandaloneMetronomeTestAccess; // lets a test hold the SeqLock in the "write in progress" state

    static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "64-bit atomics must be lock-free");
    static_assert(std::atomic<const ClickPoint*>::is_always_lock_free, "pointer atomics must be lock-free");

    struct Record
    {
        const ClickPoint* data = nullptr;
        std::size_t size = 0;
        bool enabled = false;
        bool manualTempo = false;
        double secondsPerPpq = 0.5;
        float gain = 0.0f;
        std::uint64_t validFromSeekGeneration = 0;
    };

    struct Retired
    {
        std::shared_ptr<const void> owner;
        std::uint64_t releaseAtBlock = 0;
    };

    /** The synthesiser: one voice (a new click replaces the one that is still sounding). Audio thread only. */
    struct Voice
    {
        bool active = false;
        int samplesLeft = 0;
        int attackSamples = 1;
        int age = 0;
        double previous = 0.0;
        double current = 0.0;
        double coefficient = 0.0;
        double envelope = 1.0;
        double decay = 1.0;
        float amplitude = 0.0f;
    };

    void publish() noexcept;
    bool readRecord(Record& out) const noexcept;
    void startVoice(bool accent, float gain, double sampleRate) noexcept;
    void renderVoice(float* const* channels, int numChannels, int from, int to) noexcept;

    // ---- Message thread only ----
    ClickSource source;
    bool useManualTempo = false;
    double secondsPerPpq = 0.5;
    std::uint64_t validFromGeneration = 0;
    MetronomeSettings currentSettings;
    std::vector<Retired> retired;

    // ---- The record in the SeqLock ----
    std::atomic<std::uint64_t> sequence{0};
    std::atomic<const ClickPoint*> dataPointer{nullptr};
    std::atomic<std::uint64_t> sizeValue{0};
    std::atomic<std::uint64_t> flags{0};
    std::atomic<std::uint64_t> secondsPerPpqBits{0};
    std::atomic<std::uint64_t> gainBits{0};
    std::atomic<std::uint64_t> validFromBits{0};

    // Incremented by the audio thread at the start of every block (see the class comment).
    std::atomic<std::uint64_t> blockCounter{0};
    std::atomic<std::uint64_t> startedClicks{0};
    std::atomic<std::uint64_t> countInClicks{0};
    // True while no audio callback can run (see setAudioRunning()); written by any thread, read by the message thread.
    std::atomic<bool> audioStopped{false};

    // ---- Audio thread only ----
    Voice voice;
};

} // namespace tss::core
