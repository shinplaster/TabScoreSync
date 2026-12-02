// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/diag/DiagBlockRecord.h"
#include "core/diag/DiagLogFormat.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>

#include <juce_core/juce_core.h>

namespace tss::core
{

/** What the writer is doing, for the Info panel. */
enum class DiagLogState : std::uint8_t
{
    WaitingForAudio, // no file exists yet: no block and no display (D) row has arrived
    Writing,
    Stopped, // see DiagLogStatus::reason
};

struct DiagLogStatus
{
    DiagLogState state = DiagLogState::WaitingForAudio;
    DiagStopReason reason = DiagStopReason::None; // meaningful when state is Stopped
};

/** "ON (waiting for audio)", "ON (writing)" or "ON (stopped: <reason>)" (no file name, no path). */
std::string describeDiagLogStatus(DiagLogStatus status);

/** Settings of a DiagLogWriter. The caps are the product values by default; tests make them small. */
struct DiagLogOptions
{
    // The static values of the H row.
    std::string pluginVersion;
    std::string buildLine;
    std::string wrapper;
    std::string hostDescription;
    std::string hostKind; // core::shortName(HostKind)
    std::string os;
    /** When the writer was created (local time): the H row's started_local and the date in the file name. */
    juce::Time startedLocal = juce::Time::getCurrentTime();
    /** Empty: a fresh id (a process-wide counter and a random number) is made. */
    std::string instanceId;

    /** The folder the log file goes in (see diagLogOutputFolder()). Created by the writer when the file is made. */
    juce::File outputFolder;

    std::size_t ringCapacity = 8192;
    std::uint64_t fileCapBytes = 100ull * 1024 * 1024;
    int keepCount = 20;
    std::int64_t minFreeBytes = 2ll * 1024 * 1024 * 1024;
    /** Lines postLine() keeps for the writer; more are dropped and counted. */
    std::size_t queueCapacity = 10000;
    /** Lines kept while no file exists yet (no block and no D row has arrived). */
    std::size_t pendingCapacity = 1000;
    /** Free bytes of the volume of the given folder. nullptr: juce::File::getBytesFreeOnVolume(). For tests. */
    std::int64_t (*freeBytes)(const juce::File& folder) noexcept = nullptr;
    /** How long the destructor waits for the final X row. */
    int shutdownWaitMs = 1000;

    /** No thread: the owner calls drainOnce(), and the destructor writes the X row itself. For tests. */
    bool manual = false;
    /** The clock used for all times the writer takes. nullptr: std::chrono::steady_clock in ns. For tests. */
    std::int64_t (*clockNs)() noexcept = nullptr;
};

/**
 * The diagnostic log (design 6.8): turns the transport the host handed to processBlock, and what the editor shows, into a
 * text file. Three kinds of callers:
 *
 *  - The AUDIO thread calls pushBlock() only (and notePrepare / noteRelease / noteSetStateOffThread, which can come from
 *    any thread). They never allocate, lock, or touch the file system: a record is copied into a ring that was filled in
 *    the constructor, or counted as dropped when the ring is full; the note* functions write atomics.
 *  - The MESSAGE thread calls postLine() with rows built by the format functions. NEVER call it from the audio thread.
 *  - A writer thread (std::thread, normal priority) turns the ring and the atomics into rows, creates the file when the
 *    first block or the first D row arrives, and writes. The file is only ever created by it.
 *
 * No function throws. The destructor waits up to shutdownWaitMs for the X row and then detaches the thread; the thread
 * keeps the shared state alive, so it is safe either way (it is never terminated).
 */
class DiagLogWriter
{
public:
    explicit DiagLogWriter(DiagLogOptions options) noexcept;
    ~DiagLogWriter();

    DiagLogWriter(const DiagLogWriter&) = delete;
    DiagLogWriter& operator=(const DiagLogWriter&) = delete;

    /** Audio thread. Copies the record into the ring, or counts a drop. */
    void pushBlock(const DiagBlockRecord& record) noexcept;

    /** prepareToPlay. Records the time, the values and bumps a generation; the writer thread makes the E row. */
    void notePrepare(double sampleRate, int maxBlock) noexcept;
    /** releaseResources. Same method. */
    void noteRelease() noexcept;
    /** A setStateInformation call from a thread other than the message thread. Same method. */
    void noteSetStateOffThread(std::size_t bytes) noexcept;

    /**
     * Message thread. Queues a complete row (built by a format function, ending with '\n'); `ns` is the time in it. Caught
     * allocation failures and a full queue only count a drop.
     */
    void postLine(std::int64_t ns, std::string line) noexcept;

    /**
     * Message thread. Takes the time from nowNs(), builds the row with `makeRow(ns)` (a format function returning the whole
     * row) and queues it. Anything the builder throws (out of memory) only drops the row; nothing escapes.
     */
    template <typename MakeRow>
    void postTimedLine(MakeRow&& makeRow) noexcept
    {
        try
        {
            const auto ns = nowNs();
            postLine(ns, makeRow(ns));
        }
        catch (...)
        {
        }
    }

    /** Lock-free; the state of the writer. */
    DiagLogStatus status() const noexcept;

    /** The id in the file name and the H and X rows. */
    const std::string& instanceId() const noexcept;

    /** The file the writer will create (or created). Nothing is touched on the disk. */
    juce::File logFile() const;

    /** The clock of the writer (options.clockNs, or steady_clock in ns); message-thread callers take row times from it. */
    std::int64_t nowNs() const noexcept;

    /** std::chrono::steady_clock in ns: the same clock as TransportState::wallTimeNs. */
    static std::int64_t steadyNowNs() noexcept;

    std::uint64_t ringDrops() const noexcept;
    std::uint64_t queueDrops() const noexcept;

    /** One round of the writer loop (the thread does it every 100 ms). Safe to call from any thread; meant for tests. */
    void drainOnce() noexcept;

private:
    struct State;
    std::shared_ptr<State> state;
    State* raw = nullptr; // state.get(); null when even the allocation failed
    std::thread worker;
};

} // namespace tss::core
