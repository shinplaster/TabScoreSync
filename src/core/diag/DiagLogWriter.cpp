// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/diag/DiagLogWriter.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace tss::core
{

namespace
{

using Clock = std::chrono::steady_clock;

constexpr auto kLoopInterval = std::chrono::milliseconds(100);
constexpr auto kFlushInterval = std::chrono::seconds(5);
/** Room kept free in a file for the final X row, so the cap holds for the whole file. */
constexpr std::uint64_t kEndRowReserve = 256;

std::atomic<unsigned> instanceCounter{0};

std::uint32_t packStatus(DiagLogStatus status) noexcept
{
    return static_cast<std::uint32_t>(status.state) | (static_cast<std::uint32_t>(status.reason) << 8);
}

DiagLogStatus unpackStatus(std::uint32_t word) noexcept
{
    DiagLogStatus status;
    status.state = static_cast<DiagLogState>(word & 0xFF);
    status.reason = static_cast<DiagStopReason>((word >> 8) & 0xFF);
    return status;
}

std::filesystem::path toPath(const juce::File& file)
{
    // Via UTF-8, so that a non-ASCII user name works on every platform.
    const char* utf8 = file.getFullPathName().toRawUTF8();
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(utf8)));
}

} // namespace

std::string describeDiagLogStatus(DiagLogStatus status)
{
    switch (status.state)
    {
    case DiagLogState::WaitingForAudio:
        return "ON (waiting for audio)";
    case DiagLogState::Writing:
        return "ON (writing)";
    case DiagLogState::Stopped:
        return std::string("ON (stopped: ") + toString(status.reason) + ")";
    }
    return "ON";
}

// ----------------------------------------------------------------------------------------------------------------------
// The shared state: everything the writer thread and the owner both use. The thread holds a shared_ptr to it, so it
// stays valid when the owner is gone.
// ----------------------------------------------------------------------------------------------------------------------

struct DiagLogWriter::State
{
    explicit State(DiagLogOptions o)
        : opts(std::move(o)),
          fifo(static_cast<int>(std::max<std::size_t>(opts.ringCapacity, 2))),
          ring(std::max<std::size_t>(opts.ringCapacity, 2)) // value-initialised: every page is touched here
    {
        if (opts.instanceId.empty())
        {
            const auto random = static_cast<std::uint32_t>(juce::Random::getSystemRandom().nextInt());
            opts.instanceId = formatInstanceId(instanceCounter.fetch_add(1), random);
        }
        opts.keepCount = std::max(opts.keepCount, 1);
    }

    std::int64_t now() const noexcept
    {
        return opts.clockNs != nullptr ? opts.clockNs() : DiagLogWriter::steadyNowNs();
    }

    /** The free space of the output folder's volume (options.freeBytes, or the real one). */
    std::int64_t freeBytes() const
    {
        return opts.freeBytes != nullptr ? opts.freeBytes(opts.outputFolder) : opts.outputFolder.getBytesFreeOnVolume();
    }

    // The audio-thread-facing note* functions and pushBlock must never take a lock, even in a library that emulates atomics.
    static_assert(std::atomic<std::int64_t>::is_always_lock_free);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    static_assert(std::atomic<int>::is_always_lock_free);
    static_assert(std::atomic<double>::is_always_lock_free);

    // ---- shared with the audio thread ----

    void setStatus(DiagLogState state, DiagStopReason reason) noexcept
    {
        statusWord.store(packStatus({state, reason}), std::memory_order_release);
    }

    // ---- the writer side (all of it under drainMutex) ----

    /** Looks at the generation counters the audio-side note* functions bump, and makes the rows for the changes. */
    void collectAtomicEvents(std::vector<std::string>& rows)
    {
        if (const auto calls = prepareCalls.load(std::memory_order_acquire); calls != seenPrepare)
        {
            std::int64_t ns = 0;
            double rate = 0.0;
            int maxBlock = 0;
            auto stable = calls;
            for (int attempt = 0; attempt < 4; ++attempt) // a new call in the middle of the read: read again
            {
                ns = prepareNs.load(std::memory_order_relaxed);
                rate = prepareRate.load(std::memory_order_relaxed);
                maxBlock = prepareMaxBlock.load(std::memory_order_relaxed);
                const auto again = prepareCalls.load(std::memory_order_acquire);
                if (again == stable)
                    break;
                stable = again;
            }
            rows.push_back(formatPrepareEvent(ns, rate, maxBlock, stable - seenPrepare - 1));
            seenPrepare = stable;
        }
        if (const auto calls = releaseCalls.load(std::memory_order_acquire); calls != seenRelease)
        {
            std::int64_t ns = 0;
            auto stable = calls;
            for (int attempt = 0; attempt < 4; ++attempt)
            {
                ns = releaseNs.load(std::memory_order_relaxed);
                const auto again = releaseCalls.load(std::memory_order_acquire);
                if (again == stable)
                    break;
                stable = again;
            }
            rows.push_back(formatReleaseEvent(ns, stable - seenRelease - 1));
            seenRelease = stable;
        }
        if (const auto calls = setStateCalls.load(std::memory_order_acquire); calls != seenSetState)
        {
            std::int64_t ns = 0;
            std::uint64_t bytes = 0;
            auto stable = calls;
            for (int attempt = 0; attempt < 4; ++attempt)
            {
                ns = setStateNs.load(std::memory_order_relaxed);
                bytes = setStateBytes.load(std::memory_order_relaxed);
                const auto again = setStateCalls.load(std::memory_order_acquire);
                if (again == stable)
                    break;
                stable = again;
            }
            rows.push_back(formatSetStateOffThreadEvent(ns, stable, bytes));
            seenSetState = stable;
        }
    }

    /** Stops without a file or after the file is closed: from now on everything is drained and thrown away. */
    void stopQuietly(DiagStopReason reason) noexcept
    {
        stopped = true;
        setStatus(DiagLogState::Stopped, reason);
    }

    /** Writes the X row, closes the file and stops. Only once. */
    void finishFile(DiagStopReason reason, std::optional<std::int64_t> shutdownMs)
    {
        if (!stopped && fileOpen)
        {
            const auto row = formatEndRow(now(), reason, linesWritten, ringDrops.load(std::memory_order_relaxed),
                                          queueDrops.load(std::memory_order_relaxed), shutdownMs, opts.instanceId);
            file.write(row.data(), static_cast<std::streamsize>(row.size()));
            file.flush();
            file.close();
        }
        fileOpen = false;
        stopQuietly(reason);
    }

    /** A write failed (or something threw): a best-effort X row (it may fail too, for the same reason), then close. */
    void failFile() noexcept
    {
        try
        {
            if (fileOpen)
            {
                if (!stopped)
                {
                    try
                    {
                        file.clear();
                        // A row cut short by the failed write must not swallow the X row.
                        file.write("\n", 1);
                        const auto row = formatEndRow(now(), DiagStopReason::WriteError, linesWritten,
                                                      ringDrops.load(std::memory_order_relaxed),
                                                      queueDrops.load(std::memory_order_relaxed), std::nullopt, opts.instanceId);
                        file.write(row.data(), static_cast<std::streamsize>(row.size()));
                        file.flush();
                    }
                    catch (...)
                    {
                    }
                }
                file.close();
            }
        }
        catch (...)
        {
        }
        fileOpen = false;
        stopQuietly(DiagStopReason::WriteError);
    }

    /** Writes one row, or the X row when the file cap would be crossed. */
    void writeLine(const std::string& row)
    {
        if (stopped || !fileOpen)
            return;
        if (bytesWritten + row.size() + kEndRowReserve > opts.fileCapBytes)
        {
            finishFile(DiagStopReason::FileCap, std::nullopt);
            return;
        }
        file.write(row.data(), static_cast<std::streamsize>(row.size()));
        if (!file)
        {
            failFile();
            return;
        }
        bytesWritten += row.size();
        ++linesWritten;
    }

    void stashPending(std::vector<std::string>& rows)
    {
        for (auto& row : rows)
        {
            if (pending.size() >= opts.pendingCapacity)
                queueDrops.fetch_add(1, std::memory_order_relaxed);
            else
                pending.push_back(std::move(row));
        }
        rows.clear();
    }

    /** Keeps the newest `keepCount` log files of the folder (the one just made always among them); a log changed in the last 10 minutes is never deleted. */
    void pruneOldLogs(const juce::File& current) const
    {
        auto files = opts.outputFolder.findChildFiles(juce::File::findFiles, false, "tss-*.log");
        std::vector<std::pair<juce::Time, juce::File>> candidates;
        for (const auto& candidate : files)
        {
            if (candidate == current || !isDiagLogFileName(candidate.getFileName().toStdString()))
                continue;
            candidates.emplace_back(candidate.getLastModificationTime(), candidate);
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const auto& a, const auto& b)
                  {
                      if (a.first != b.first)
                          return a.first > b.first;
                      return a.second.getFileName() > b.second.getFileName();
                  });
        const auto recentLimit = juce::Time::getCurrentTime() - juce::RelativeTime::minutes(10);
        const auto keepOthers = static_cast<std::size_t>(opts.keepCount - 1);
        for (std::size_t i = keepOthers; i < candidates.size(); ++i)
        {
            // A log changed in the last 10 minutes may still be written by another instance (on macOS, unlinking an
            // open file succeeds), so it is never deleted, even beyond the newest `keepCount`.
            if (candidates[i].first > recentLimit)
                continue;
            candidates[i].second.deleteFile();
        }
    }

    /** The checks and the creation of the file (3.2). Stops the writer and returns false when it cannot be made. */
    bool createFile()
    {
        const auto folder = opts.outputFolder;
        if (folder == juce::File() || !folder.createDirectory().wasOk())
        {
            stopQuietly(DiagStopReason::CreateFailed);
            return false;
        }
        // A folder that is a symbolic link or a junction could send the log anywhere: no log then.
        std::error_code linkError;
        if (folder.isSymbolicLink() || std::filesystem::is_symlink(std::filesystem::symlink_status(toPath(folder), linkError)) ||
            linkError)
        {
            stopQuietly(DiagStopReason::CreateFailed);
            return false;
        }
        if (freeBytes() < opts.minFreeBytes)
        {
            stopQuietly(DiagStopReason::LowDisk);
            return false;
        }
        const auto file0 = folder.getChildFile(juce::String(
            makeDiagLogFileName(opts.startedLocal, opts.hostKind, opts.instanceId)));
        const auto path = toPath(file0);
        std::error_code ec;
        const bool exists = std::filesystem::exists(path, ec);
        if (ec)
        {
            stopQuietly(DiagStopReason::CreateFailed);
            return false;
        }
        if (exists)
        {
            stopQuietly(DiagStopReason::NameCollision);
            return false;
        }
        file.open(path, std::ios::out | std::ios::binary);
        if (!file.is_open())
        {
            stopQuietly(DiagStopReason::CreateFailed);
            return false;
        }
        fileOpen = true;
        bytesWritten = 0;
        linesWritten = 0;
        setStatus(DiagLogState::Writing, DiagStopReason::None);
        lastFlush = Clock::now();

        DiagHeader header;
        header.pluginVersion = opts.pluginVersion;
        header.buildLine = opts.buildLine;
        header.wrapper = opts.wrapper;
        header.hostDescription = opts.hostDescription;
        header.hostKind = opts.hostKind;
        header.os = opts.os;
        header.instanceId = opts.instanceId;
        header.startedLocal = formatLocalTimestamp(opts.startedLocal);
        writeLine(formatHeaderRow(now(), header));
        for (const auto& row : pending)
            writeLine(row);
        pending.clear();
        pending.shrink_to_fit();
        pruneOldLogs(file0);
        return true;
    }

    /** One round of the writer loop. Never throws. */
    void drainOnce() noexcept
    {
        try
        {
            const std::lock_guard<std::mutex> guard(drainMutex);
            drainLocked();
        }
        catch (...)
        {
            // An allocation failed or a stream threw. The file (if any) is closed; the loop goes on discarding.
            failFile();
        }
    }

    void drainLocked()
    {
        std::vector<std::string> rows;
        collectAtomicEvents(rows);
        {
            std::vector<std::pair<std::int64_t, std::string>> posted;
            {
                const juce::ScopedLock lock(queueLock);
                posted.swap(queue);
            }
            for (auto& entry : posted)
                rows.push_back(std::move(entry.second));
        }

        const int ready = fifo.getNumReady();
        if (stopped)
        {
            discardRing(ready);
            return;
        }
        if (!fileOpen)
        {
            // The file is made by the first block or by the first D row (only an open editor posts those, so an instance
            // that nobody looks at, such as one in a plugin scan, still makes no file). D rows therefore never wait in
            // `pending`: they are written right after the H row.
            const bool hasDisplayRow = std::any_of(rows.begin(), rows.end(),
                                                   [](const std::string& row) { return !row.empty() && row[0] == 'D'; });
            if (ready == 0 && !hasDisplayRow)
            {
                stashPending(rows);
                return;
            }
            if (!createFile())
            {
                discardRing(ready);
                return;
            }
        }

        for (const auto& row : rows)
            writeLine(row);
        writeBlocks(ready);
        flushIfDue();
    }

    void discardRing(int count) noexcept
    {
        if (count > 0)
        {
            int s1 = 0, n1 = 0, s2 = 0, n2 = 0;
            fifo.prepareToRead(count, s1, n1, s2, n2);
            fifo.finishedRead(n1 + n2);
        }
    }

    void writeBlocks(int count)
    {
        if (count <= 0)
            return;
        int s1 = 0, n1 = 0, s2 = 0, n2 = 0;
        fifo.prepareToRead(count, s1, n1, s2, n2);
        std::string row;
        row.reserve(256);
        const auto writeRange = [&](int start, int number)
        {
            for (int i = 0; i < number; ++i)
            {
                if (stopped)
                    break;
                row.clear();
                appendBlockRow(row, ring[static_cast<std::size_t>(start + i)]);
                writeLine(row);
            }
        };
        writeRange(s1, n1);
        writeRange(s2, n2);
        fifo.finishedRead(n1 + n2); // also the ones not written because the file was closed meanwhile
    }

    void flushIfDue()
    {
        if (!fileOpen)
            return;
        if (opts.manual || Clock::now() - lastFlush >= kFlushInterval)
        {
            file.flush();
            if (!file)
            {
                failFile();
                return;
            }
            lastFlush = Clock::now();
            // The space is looked at again with every flush: a log that fills the disk stops with an X row.
            if (freeBytes() < opts.minFreeBytes)
                finishFile(DiagStopReason::LowDisk, std::nullopt);
        }
    }

    /** The last round: drain, then the X row. */
    void finish() noexcept
    {
        try
        {
            const std::lock_guard<std::mutex> guard(drainMutex);
            drainLocked();
            if (fileOpen && !stopped)
            {
                const auto requested = stopRequestNs.load(std::memory_order_relaxed);
                const auto elapsedMs = requested == 0 ? 0 : std::max<std::int64_t>(0, (now() - requested) / 1000000);
                finishFile(DiagStopReason::Shutdown, elapsedMs);
            }
            else if (!stopped)
            {
                setStatus(DiagLogState::Stopped, DiagStopReason::Shutdown);
            }
        }
        catch (...)
        {
            failFile();
        }
    }

    void run() noexcept
    {
        for (;;)
        {
            {
                std::unique_lock<std::mutex> lock(syncMutex);
                wake.wait_for(lock, kLoopInterval, [this] { return exitRequested; });
                if (exitRequested)
                    break;
            }
            drainOnce();
        }
        finish();
        {
            const std::lock_guard<std::mutex> lock(syncMutex);
            done = true;
        }
        doneCv.notify_all();
    }

    DiagLogOptions opts;

    juce::AbstractFifo fifo;
    std::vector<DiagBlockRecord> ring;
    std::atomic<std::uint64_t> ringDrops{0};
    std::atomic<std::uint64_t> queueDrops{0};
    std::atomic<std::uint32_t> statusWord{packStatus({DiagLogState::WaitingForAudio, DiagStopReason::None})};

    // prepare / release / set-state-offthread: values first (relaxed), then the call counter (release).
    std::atomic<std::int64_t> prepareNs{0};
    std::atomic<double> prepareRate{0.0};
    std::atomic<int> prepareMaxBlock{0};
    std::atomic<std::uint64_t> prepareCalls{0};
    std::atomic<std::int64_t> releaseNs{0};
    std::atomic<std::uint64_t> releaseCalls{0};
    std::atomic<std::int64_t> setStateNs{0};
    std::atomic<std::uint64_t> setStateBytes{0};
    std::atomic<std::uint64_t> setStateCalls{0};
    std::atomic<std::int64_t> stopRequestNs{0};

    // The queue of rows from the message thread.
    juce::CriticalSection queueLock;
    std::vector<std::pair<std::int64_t, std::string>> queue;

    // The writer side. drainMutex serialises the loop, drainOnce() and finish().
    std::mutex drainMutex;
    std::ofstream file;
    bool fileOpen = false;
    bool stopped = false;
    std::uint64_t bytesWritten = 0;
    std::uint64_t linesWritten = 0;
    std::vector<std::string> pending;
    Clock::time_point lastFlush = Clock::now();
    std::uint64_t seenPrepare = 0;
    std::uint64_t seenRelease = 0;
    std::uint64_t seenSetState = 0;

    // The shutdown handshake.
    std::mutex syncMutex;
    std::condition_variable wake;
    std::condition_variable doneCv;
    bool exitRequested = false;
    bool done = false;
};

// ----------------------------------------------------------------------------------------------------------------------

DiagLogWriter::DiagLogWriter(DiagLogOptions options) noexcept
{
    try
    {
        state = std::make_shared<State>(std::move(options));
        raw = state.get();
    }
    catch (...)
    {
        state.reset();
        raw = nullptr;
        return;
    }
    if (raw->opts.manual)
        return;
    try
    {
        auto shared = state;
        worker = std::thread([shared = std::move(shared)] { shared->run(); });
    }
    catch (...)
    {
        // No thread: the ring is filled and never read, so blocks are only counted as dropped.
        raw->stopQuietly(DiagStopReason::CreateFailed);
    }
}

DiagLogWriter::~DiagLogWriter()
{
    if (raw == nullptr)
        return;
    try
    {
        raw->stopRequestNs.store(raw->now(), std::memory_order_relaxed);
        if (raw->opts.manual)
        {
            raw->finish();
            return;
        }
        if (!worker.joinable())
            return;
        {
            const std::lock_guard<std::mutex> lock(raw->syncMutex);
            raw->exitRequested = true;
        }
        raw->wake.notify_all();
        bool finished = false;
        {
            std::unique_lock<std::mutex> lock(raw->syncMutex);
            finished = raw->doneCv.wait_for(lock, std::chrono::milliseconds(raw->opts.shutdownWaitMs),
                                            [this] { return raw->done; });
        }
        if (finished)
            worker.join();
        else
            worker.detach(); // never terminate it; it owns a reference to the state and ends by itself
    }
    catch (...)
    {
    }
}

void DiagLogWriter::pushBlock(const DiagBlockRecord& record) noexcept
{
    auto* s = raw;
    if (s == nullptr)
        return;
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    s->fifo.prepareToWrite(1, start1, size1, start2, size2);
    if (size1 > 0)
    {
        s->ring[static_cast<std::size_t>(start1)] = record;
        s->fifo.finishedWrite(1);
    }
    else
    {
        s->ringDrops.fetch_add(1, std::memory_order_relaxed);
    }
}

void DiagLogWriter::notePrepare(double sampleRate, int maxBlock) noexcept
{
    auto* s = raw;
    if (s == nullptr)
        return;
    s->prepareNs.store(s->now(), std::memory_order_relaxed);
    s->prepareRate.store(sampleRate, std::memory_order_relaxed);
    s->prepareMaxBlock.store(maxBlock, std::memory_order_relaxed);
    s->prepareCalls.fetch_add(1, std::memory_order_release);
}

void DiagLogWriter::noteRelease() noexcept
{
    auto* s = raw;
    if (s == nullptr)
        return;
    s->releaseNs.store(s->now(), std::memory_order_relaxed);
    s->releaseCalls.fetch_add(1, std::memory_order_release);
}

void DiagLogWriter::noteSetStateOffThread(std::size_t bytes) noexcept
{
    auto* s = raw;
    if (s == nullptr)
        return;
    s->setStateNs.store(s->now(), std::memory_order_relaxed);
    s->setStateBytes.store(static_cast<std::uint64_t>(bytes), std::memory_order_relaxed);
    s->setStateCalls.fetch_add(1, std::memory_order_release);
}

void DiagLogWriter::postLine(std::int64_t ns, std::string line) noexcept
{
    auto* s = raw;
    if (s == nullptr)
        return;
    try
    {
        const juce::ScopedLock lock(s->queueLock);
        if (s->queue.size() >= s->opts.queueCapacity)
        {
            s->queueDrops.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        s->queue.emplace_back(ns, std::move(line));
    }
    catch (...)
    {
        s->queueDrops.fetch_add(1, std::memory_order_relaxed);
    }
}

DiagLogStatus DiagLogWriter::status() const noexcept
{
    if (raw == nullptr)
        return {DiagLogState::Stopped, DiagStopReason::CreateFailed};
    return unpackStatus(raw->statusWord.load(std::memory_order_acquire));
}

const std::string& DiagLogWriter::instanceId() const noexcept
{
    static const std::string empty;
    return raw != nullptr ? raw->opts.instanceId : empty;
}

juce::File DiagLogWriter::logFile() const
{
    if (raw == nullptr)
        return {};
    return raw->opts.outputFolder.getChildFile(
        juce::String(makeDiagLogFileName(raw->opts.startedLocal, raw->opts.hostKind, raw->opts.instanceId)));
}

std::int64_t DiagLogWriter::nowNs() const noexcept
{
    return raw != nullptr ? raw->now() : steadyNowNs();
}

std::int64_t DiagLogWriter::steadyNowNs() noexcept
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
}

std::uint64_t DiagLogWriter::ringDrops() const noexcept
{
    return raw != nullptr ? raw->ringDrops.load(std::memory_order_relaxed) : 0;
}

std::uint64_t DiagLogWriter::queueDrops() const noexcept
{
    return raw != nullptr ? raw->queueDrops.load(std::memory_order_relaxed) : 0;
}

void DiagLogWriter::drainOnce() noexcept
{
    if (raw != nullptr)
        raw->drainOnce();
}

} // namespace tss::core
