// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/diag/DiagLogFormat.h"
#include "core/diag/DiagLogWriter.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

using namespace tss::core;

namespace
{

std::atomic<std::int64_t> fakeNow{1000};

/** A clock that moves on every call, so that the times of the rows differ. */
std::int64_t fakeClock() noexcept
{
    return fakeNow.fetch_add(10);
}

/** A scratch folder under the temp directory, removed (with everything in it) at the end of the test. */
struct ScratchFolder
{
    ScratchFolder()
        : folder(juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("tss_diag_test", ""))
    {
    }
    ~ScratchFolder() { folder.deleteRecursively(); }

    juce::File folder;
};

DiagLogOptions testOptions(const juce::File& folder)
{
    DiagLogOptions o;
    o.pluginVersion = "1.0.0";
    o.buildLine = "abc1234 - 2026-12-02 - local";
    o.wrapper = "VST3";
    o.hostDescription = "Test Host";
    o.hostKind = "sonar";
    o.os = "Test OS";
    o.startedLocal = juce::Time(2026, 11, 2, 13, 5, 9, 0, true);
    o.instanceId = "01deadbeef";
    o.outputFolder = folder;
    o.manual = true;
    o.clockNs = &fakeClock;
    return o;
}

DiagBlockRecord block(std::uint64_t number)
{
    DiagBlockRecord r;
    r.wallNs = static_cast<std::int64_t>(number) * 1000;
    r.block = number;
    r.samples = 256;
    r.sampleRate = 48000.0;
    r.flags = DiagFlags::kHasPlayHead | DiagFlags::kHasPositionInfo | DiagFlags::kHasPpq | DiagFlags::kPlaying;
    r.present = DiagPresent::kPpq;
    r.ppq = static_cast<double>(number) * 0.5;
    return r;
}

std::vector<std::string> readRows(const juce::File& file)
{
    std::vector<std::string> rows;
    const auto text = file.loadFileAsString().toStdString();
    std::string current;
    for (const char c : text)
    {
        if (c == '\n')
        {
            rows.push_back(current);
            current.clear();
        }
        else
        {
            current.push_back(c);
        }
    }
    if (!current.empty())
        rows.push_back(current); // an unterminated last row would be a bug; the tests compare counts
    return rows;
}

std::vector<std::string> split(const std::string& row)
{
    std::vector<std::string> cols;
    std::string current;
    for (const char c : row)
    {
        if (c == '\t')
        {
            cols.push_back(current);
            current.clear();
        }
        else
        {
            current.push_back(c);
        }
    }
    cols.push_back(current);
    return cols;
}

int countKind(const std::vector<std::string>& rows, char kind)
{
    int n = 0;
    for (const auto& row : rows)
        n += !row.empty() && row[0] == kind;
    return n;
}

juce::Array<juce::File> filesIn(const juce::File& folder)
{
    return folder.findChildFiles(juce::File::findFiles, false);
}

} // namespace

TEST_CASE("DiagLogWriter: no block, no file", "[diag]")
{
    ScratchFolder scratch;
    {
        DiagLogWriter writer(testOptions(scratch.folder));
        writer.postLine(5, formatSettingsEvent(5, 0.0, true, 0.0, true));
        writer.notePrepare(48000.0, 512);
        writer.drainOnce();
        writer.drainOnce();
        CHECK(writer.status().state == DiagLogState::WaitingForAudio);
        CHECK(describeDiagLogStatus(writer.status()) == "ON (waiting for audio)");
    }
    CHECK(filesIn(scratch.folder).isEmpty());
    CHECK_FALSE(scratch.folder.exists()); // not even the folder: the file is made only when a block arrives
}

TEST_CASE("DiagLogWriter: blocks and events make one H, the rows, and one X shutdown", "[diag]")
{
    ScratchFolder scratch;
    const auto options = testOptions(scratch.folder);
    juce::File logFile;
    {
        DiagLogWriter writer(options);
        logFile = writer.logFile();
        CHECK(logFile.getFileName() == "tss-20261202-130509-sonar-01deadbeef.log");
        CHECK(writer.instanceId() == "01deadbeef");

        // An event before the first block is kept and written after the H row.
        writer.postLine(111, formatSettingsEvent(111, 4.0, true, 0.0, true));
        writer.drainOnce();
        CHECK_FALSE(logFile.exists());

        writer.notePrepare(48000.0, 512);
        writer.pushBlock(block(1));
        writer.pushBlock(block(2));
        writer.postLine(222, formatLicenseEvent(222, "Trial", 9));
        writer.drainOnce();
        CHECK(logFile.existsAsFile());
        CHECK(writer.status().state == DiagLogState::Writing);
        CHECK(describeDiagLogStatus(writer.status()) == "ON (writing)");

        writer.pushBlock(block(3));
        writer.drainOnce();
    }

    const auto rows = readRows(logFile);
    REQUIRE(rows.size() >= 8);
    CHECK(countKind(rows, 'H') == 1);
    CHECK(countKind(rows, 'B') == 3);
    CHECK(countKind(rows, 'E') == 3);
    CHECK(countKind(rows, 'X') == 1);
    CHECK(rows.front().rfind("H\t", 0) == 0);
    CHECK(rows.back().rfind("X\t", 0) == 0);

    const auto header = split(rows.front());
    REQUIRE(header.size() == 11);
    CHECK(header[2] == "1");
    CHECK(header[4] == "abc1234 - 2026-12-02 - local");
    CHECK(header[7] == "sonar");
    CHECK(header[9] == "01deadbeef");
    CHECK(header[10] == "2026-12-02T13:05:09");

    // The events carry the times they were posted with.
    bool sawSettings = false;
    bool sawLicense = false;
    bool sawPrepare = false;
    for (const auto& row : rows)
    {
        const auto cols = split(row);
        if (cols[0] != "E")
            continue;
        if (cols[2] == "settings")
        {
            CHECK(cols[1] == "111");
            sawSettings = true;
        }
        else if (cols[2] == "license")
        {
            CHECK(cols[1] == "222");
            sawLicense = true;
        }
        else if (cols[2] == "prepare")
        {
            CHECK(cols[3] == "48000");
            CHECK(cols[4] == "512");
            CHECK(cols[5] == "0");
            sawPrepare = true;
        }
    }
    CHECK(sawSettings);
    CHECK(sawLicense);
    CHECK(sawPrepare);

    // The B rows are in the order they were pushed, and are whole rows.
    std::vector<std::string> blockNumbers;
    for (const auto& row : rows)
    {
        const auto cols = split(row);
        if (cols[0] == "B")
        {
            CHECK(cols.size() == 16);
            blockNumbers.push_back(cols[2]);
        }
    }
    CHECK(blockNumbers == std::vector<std::string>{"1", "2", "3"});

    const auto end = split(rows.back());
    REQUIRE(end.size() == 8);
    CHECK(end[2] == "shutdown");
    CHECK(end[3] == std::to_string(rows.size() - 1)); // every row before X, H included
    CHECK(end[4] == "0");
    CHECK(end[5] == "0");
    CHECK_FALSE(end[6].empty());
    CHECK(end[7] == "01deadbeef");
}

TEST_CASE("DiagLogWriter: prepare, release and set-state-offthread rows; folded calls are counted", "[diag]")
{
    ScratchFolder scratch;
    juce::File logFile;
    {
        DiagLogWriter writer(testOptions(scratch.folder));
        logFile = writer.logFile();
        writer.notePrepare(44100.0, 128);
        writer.notePrepare(48000.0, 256); // folded into the previous one
        writer.noteRelease();
        writer.noteSetStateOffThread(100);
        writer.noteSetStateOffThread(70000);
        writer.noteSetStateOffThread(5);
        writer.pushBlock(block(1));
        writer.drainOnce();
    }
    const auto rows = readRows(logFile);
    int prepare = 0, release = 0, setState = 0;
    for (const auto& row : rows)
    {
        const auto cols = split(row);
        if (cols[0] != "E")
            continue;
        CHECK(std::stoll(cols[1]) > 0);
        if (cols[2] == "prepare")
        {
            ++prepare;
            CHECK(cols[3] == "48000"); // the last call wins
            CHECK(cols[4] == "256");
            CHECK(cols[5] == "1");     // one call was folded
        }
        else if (cols[2] == "release")
        {
            ++release;
            CHECK(cols[3] == "0");
        }
        else if (cols[2] == "set-state-offthread")
        {
            ++setState;
            CHECK(cols[3] == "3");
            CHECK(cols[4] == "5");
        }
    }
    CHECK(prepare == 1);
    CHECK(release == 1);
    CHECK(setState == 1);
}

TEST_CASE("DiagLogWriter: a full ring drops records and says how many", "[diag]")
{
    ScratchFolder scratch;
    auto options = testOptions(scratch.folder);
    options.ringCapacity = 4;
    juce::File logFile;
    {
        DiagLogWriter writer(options);
        logFile = writer.logFile();
        for (std::uint64_t i = 1; i <= 10; ++i)
            writer.pushBlock(block(i));
        CHECK(writer.ringDrops() > 0);
        writer.drainOnce();
        // The ring is free again.
        writer.pushBlock(block(11));
        writer.drainOnce();
    }
    const auto rows = readRows(logFile);
    const auto end = split(rows.back());
    REQUIRE(end.size() == 8);
    const auto drops = std::stoull(end[4]);
    CHECK(drops > 0);
    CHECK(static_cast<std::uint64_t>(countKind(rows, 'B')) + drops == 11);
    // The oldest records are the ones that were kept.
    CHECK(split(rows[1])[2] == "1");
}

TEST_CASE("DiagLogWriter: the file cap ends the file with X file-cap and nothing after", "[diag]")
{
    ScratchFolder scratch;
    auto options = testOptions(scratch.folder);
    options.fileCapBytes = 1200;
    juce::File logFile;
    std::string afterCap;
    {
        DiagLogWriter writer(options);
        logFile = writer.logFile();
        for (std::uint64_t i = 1; i <= 100; ++i)
            writer.pushBlock(block(i));
        writer.drainOnce();
        CHECK(writer.status().state == DiagLogState::Stopped);
        CHECK(writer.status().reason == DiagStopReason::FileCap);
        CHECK(describeDiagLogStatus(writer.status()) == "ON (stopped: file-cap)");
        afterCap = logFile.loadFileAsString().toStdString();

        // Later records and events are drained and thrown away.
        for (std::uint64_t i = 101; i <= 150; ++i)
            writer.pushBlock(block(i));
        writer.postLine(1, formatReleaseEvent(1, 0));
        writer.drainOnce();
        CHECK(writer.ringDrops() == 0);
    }
    CHECK(logFile.getSize() <= 1200);
    CHECK(logFile.loadFileAsString().toStdString() == afterCap);
    const auto rows = readRows(logFile);
    CHECK(countKind(rows, 'X') == 1);
    CHECK(countKind(rows, 'H') == 1);
    CHECK(countKind(rows, 'B') > 0);
    CHECK(countKind(rows, 'B') < 100);
    const auto end = split(rows.back());
    REQUIRE(end.size() == 8);
    CHECK(end[2] == "file-cap");
    CHECK(end[6].empty());
}

TEST_CASE("DiagLogWriter: a file that already has the name is neither used nor overwritten", "[diag]")
{
    ScratchFolder scratch;
    const auto options = testOptions(scratch.folder);
    juce::File logFile;
    {
        DiagLogWriter writer(options);
        logFile = writer.logFile();
        REQUIRE(scratch.folder.createDirectory().wasOk());
        REQUIRE(logFile.replaceWithText("keep me"));
        writer.pushBlock(block(1));
        writer.drainOnce();
        CHECK(writer.status().state == DiagLogState::Stopped);
        CHECK(writer.status().reason == DiagStopReason::NameCollision);
        writer.pushBlock(block(2));
        writer.drainOnce();
    }
    CHECK(logFile.loadFileAsString() == "keep me");
    CHECK(filesIn(scratch.folder).size() == 1);
}

TEST_CASE("DiagLogWriter: low free space on the disk means no file", "[diag]")
{
    ScratchFolder scratch;
    auto options = testOptions(scratch.folder);
    options.minFreeBytes = std::numeric_limits<std::int64_t>::max();
    {
        DiagLogWriter writer(options);
        writer.pushBlock(block(1));
        writer.drainOnce();
        CHECK(writer.status().state == DiagLogState::Stopped);
        CHECK(writer.status().reason == DiagStopReason::LowDisk);
        CHECK(writer.ringDrops() == 0);
    }
    CHECK(filesIn(scratch.folder).isEmpty());
}

namespace
{
std::atomic<std::int64_t> fakeFreeBytes{0};

std::int64_t fakeFree(const juce::File&) noexcept
{
    return fakeFreeBytes.load();
}
} // namespace

TEST_CASE("DiagLogWriter: the free space is looked at again at every flush", "[diag]")
{
    ScratchFolder scratch;
    auto options = testOptions(scratch.folder);
    options.freeBytes = &fakeFree;
    options.minFreeBytes = 1000;
    fakeFreeBytes = 5000;
    juce::File logFile;
    {
        DiagLogWriter writer(options);
        logFile = writer.logFile();
        writer.pushBlock(block(1));
        writer.drainOnce();
        CHECK(writer.status().state == DiagLogState::Writing);

        fakeFreeBytes = 999; // the disk filled up meanwhile
        writer.pushBlock(block(2));
        writer.drainOnce();
        CHECK(writer.status().state == DiagLogState::Stopped);
        CHECK(writer.status().reason == DiagStopReason::LowDisk);

        // Everything after it is drained and thrown away.
        writer.pushBlock(block(3));
        writer.drainOnce();
        CHECK(writer.ringDrops() == 0);
    }
    const auto rows = readRows(logFile);
    CHECK(countKind(rows, 'B') == 2);
    CHECK(countKind(rows, 'X') == 1);
    const auto end = split(rows.back());
    REQUIRE(end.size() == 8);
    CHECK(end[0] == "X");
    CHECK(end[2] == "low-disk");
}

TEST_CASE("DiagLogWriter: an injected free space decides about making the file", "[diag]")
{
    ScratchFolder scratch;
    auto options = testOptions(scratch.folder);
    options.freeBytes = &fakeFree;
    options.minFreeBytes = 1000;
    fakeFreeBytes = 999;
    {
        DiagLogWriter writer(options);
        writer.pushBlock(block(1));
        writer.drainOnce();
        CHECK(writer.status().reason == DiagStopReason::LowDisk);
    }
    CHECK(filesIn(scratch.folder).isEmpty());
}

TEST_CASE("DiagLogWriter: an output folder that is a symbolic link means create-failed", "[diag]")
{
    ScratchFolder scratch;
    REQUIRE(scratch.folder.createDirectory().wasOk());
    const auto target = scratch.folder.getChildFile("target");
    REQUIRE(target.createDirectory().wasOk());
    const auto link = scratch.folder.getChildFile("link");
    bool linked = juce::File::createSymbolicLink(link, target.getFullPathName(), false);
#if JUCE_WINDOWS
    if (!linked) // a junction needs no privilege
    {
        juce::ChildProcess process;
        linked = process.start(juce::StringArray{"cmd.exe", "/c", "mklink", "/J", link.getFullPathName(), target.getFullPathName()}) &&
                 process.waitForProcessToFinish(10000) && process.getExitCode() == 0;
    }
#endif
    if (!linked || !link.isSymbolicLink())
    {
        WARN("a symbolic link cannot be made here; the test is skipped");
        return;
    }
    DiagLogWriter writer(testOptions(link));
    writer.pushBlock(block(1));
    writer.drainOnce();
    CHECK(writer.status().state == DiagLogState::Stopped);
    CHECK(writer.status().reason == DiagStopReason::CreateFailed);
    CHECK(filesIn(target).isEmpty());
}

TEST_CASE("DiagLogWriter: an output folder that cannot be made means create-failed", "[diag]")
{
    ScratchFolder scratch;
    REQUIRE(scratch.folder.createDirectory().wasOk());
    const auto blocker = scratch.folder.getChildFile("blocker");
    REQUIRE(blocker.replaceWithText("a file where the folder should be"));
    auto options = testOptions(blocker.getChildFile("sub"));
    DiagLogWriter writer(options);
    writer.pushBlock(block(1));
    writer.drainOnce();
    CHECK(writer.status().state == DiagLogState::Stopped);
    CHECK(writer.status().reason == DiagStopReason::CreateFailed);
}

TEST_CASE("DiagLogWriter: only the newest 20 log files are kept; other files are not touched", "[diag]")
{
    ScratchFolder scratch;
    REQUIRE(scratch.folder.createDirectory().wasOk());
    const auto base = juce::Time::getCurrentTime() - juce::RelativeTime::hours(48);

    std::vector<juce::File> old;
    for (int i = 0; i < 25; ++i)
    {
        const auto name = juce::String::formatted("tss-20260101-0000%02d-sonar-01aabbccdd.log", i);
        const auto file = scratch.folder.getChildFile(name);
        REQUIRE(file.replaceWithText("old"));
        REQUIRE(file.setLastModificationTime(base + juce::RelativeTime::minutes(i)));
        old.push_back(file);
    }
    const auto notes = scratch.folder.getChildFile("notes.txt");
    const auto lookalike = scratch.folder.getChildFile("tss-notes.log");
    REQUIRE(notes.replaceWithText("mine"));
    REQUIRE(lookalike.replaceWithText("mine too"));
    REQUIRE(notes.setLastModificationTime(base - juce::RelativeTime::days(30)));
    REQUIRE(lookalike.setLastModificationTime(base - juce::RelativeTime::days(30)));

    juce::File logFile;
    {
        DiagLogWriter writer(testOptions(scratch.folder));
        logFile = writer.logFile();
        writer.pushBlock(block(1));
        writer.drainOnce();
    }

    CHECK(logFile.existsAsFile());
    for (int i = 0; i < 25; ++i)
    {
        INFO("old file " << i);
        CHECK(old[static_cast<std::size_t>(i)].existsAsFile() == (i >= 6)); // the newest 19 of them, plus the new file
    }
    CHECK(notes.existsAsFile());
    CHECK(lookalike.existsAsFile());
    CHECK(filesIn(scratch.folder).size() == 20 + 2);
}

TEST_CASE("DiagLogWriter: postLine is noexcept, has a cap, and counts what it drops", "[diag]")
{
    static_assert(noexcept(std::declval<DiagLogWriter&>().postLine(0, std::string())));
    static_assert(noexcept(std::declval<DiagLogWriter&>().pushBlock(DiagBlockRecord())));
    static_assert(noexcept(std::declval<DiagLogWriter&>().notePrepare(0.0, 0)));
    static_assert(noexcept(std::declval<DiagLogWriter&>().noteRelease()));
    static_assert(noexcept(std::declval<DiagLogWriter&>().noteSetStateOffThread(0)));

    ScratchFolder scratch;
    auto options = testOptions(scratch.folder);
    options.queueCapacity = 3;
    juce::File logFile;
    {
        DiagLogWriter writer(options);
        logFile = writer.logFile();
        for (int i = 0; i < 5; ++i)
            writer.postLine(i, formatReleaseEvent(i, 0));
        writer.postLine(99, std::string(1 << 20, 'x')); // a huge line does not throw either (and is dropped: queue full)
        CHECK(writer.queueDrops() == 3);
        writer.pushBlock(block(1));
        writer.drainOnce();
        // The queue has room again.
        writer.postLine(7, formatReleaseEvent(7, 0));
        writer.drainOnce();
    }
    const auto rows = readRows(logFile);
    CHECK(countKind(rows, 'E') == 4);
    CHECK(split(rows.back())[5] == "3");
}

TEST_CASE("DiagLogWriter: events kept before the first block are limited", "[diag]")
{
    ScratchFolder scratch;
    auto options = testOptions(scratch.folder);
    options.pendingCapacity = 2;
    juce::File logFile;
    {
        DiagLogWriter writer(options);
        logFile = writer.logFile();
        for (int i = 0; i < 5; ++i)
        {
            writer.postLine(i, formatReleaseEvent(i, 0));
            writer.drainOnce();
        }
        writer.pushBlock(block(1));
        writer.drainOnce();
    }
    const auto rows = readRows(logFile);
    CHECK(countKind(rows, 'E') == 2);
    CHECK(split(rows.back())[5] == "3");
    // The ones kept are the first ones, and they come right after the H row.
    CHECK(split(rows[1])[1] == "0");
    CHECK(split(rows[2])[1] == "1");
}

TEST_CASE("DiagLogWriter: a D row alone makes the file; D rows do not use up the room for events", "[diag]")
{
    ScratchFolder scratch;
    auto options = testOptions(scratch.folder);
    options.pendingCapacity = 2;
    juce::File logFile;
    {
        DiagLogWriter writer(options);
        logFile = writer.logFile();
        CHECK(writer.status().state == DiagLogState::WaitingForAudio);
        // An event first: it waits (there is no block and no D row yet).
        writer.postLine(1, formatReleaseEvent(1, 0));
        writer.drainOnce();
        CHECK(filesIn(scratch.folder).isEmpty());
        CHECK(writer.status().state == DiagLogState::WaitingForAudio);

        // Many D rows and one more event, with no block at all: the file is made and nothing is dropped.
        for (int i = 0; i < 10; ++i)
            writer.postLine(10 + i, formatDisplayRow(10 + i, DiagDisplay{}));
        writer.postLine(30, formatReleaseEvent(30, 0));
        writer.drainOnce();
        CHECK(writer.status().state == DiagLogState::Writing);
        CHECK(writer.queueDrops() == 0);
    }
    const auto rows = readRows(logFile);
    CHECK(countKind(rows, 'H') == 1);
    CHECK(countKind(rows, 'D') == 10);
    CHECK(countKind(rows, 'E') == 2); // the one that waited and the one after the D rows
    CHECK(countKind(rows, 'B') == 0);
    CHECK(split(rows[1])[1] == "1"); // what waited comes right after the H row
    CHECK(countKind(rows, 'X') == 1);
}

TEST_CASE("DiagLogWriter: a row whose text has a tab or newline cannot split a row of its own events", "[diag]")
{
    // The format functions sanitize free text, so a posted line made by them stays one row.
    DiagScoreLoaded loaded;
    loaded.result = "bad\tname\nwith C:\\Users\\x";
    loaded.sha12 = "abc\tdef";
    const auto row = formatScoreLoadedEvent(1, loaded);
    CHECK(std::count(row.begin(), row.end(), '\n') == 1);
    CHECK(std::count(row.begin(), row.end(), '\t') == 7);
}

TEST_CASE("DiagLogWriter: with its own thread, a pushed block ends up in a file closed by an X row", "[diag]")
{
    ScratchFolder scratch;
    auto options = testOptions(scratch.folder);
    options.manual = false;
    options.clockNs = nullptr; // the real clock
    options.instanceId.clear();
    juce::File logFile;
    {
        DiagLogWriter writer(options);
        CHECK(writer.instanceId().size() == 10);
        logFile = writer.logFile();
        for (std::uint64_t i = 1; i <= 20; ++i)
            writer.pushBlock(block(i));
        writer.postLine(writer.nowNs(), formatSettingsEvent(writer.nowNs(), 0.0, true, 0.0, true));
    } // the destructor drains and writes the X row

    REQUIRE(logFile.existsAsFile());
    const auto rows = readRows(logFile);
    CHECK(countKind(rows, 'H') == 1);
    CHECK(countKind(rows, 'B') == 20);
    CHECK(countKind(rows, 'X') == 1);
    CHECK(split(rows.back())[2] == "shutdown");
}

TEST_CASE("DiagLogWriter: with its own thread and no block there is no file", "[diag]")
{
    ScratchFolder scratch;
    auto options = testOptions(scratch.folder);
    options.manual = false;
    options.clockNs = nullptr;
    {
        DiagLogWriter writer(options);
        writer.postLine(1, formatReleaseEvent(1, 0));
        writer.notePrepare(48000.0, 64);
    }
    CHECK(filesIn(scratch.folder).isEmpty());
}

TEST_CASE("DiagLogWriter: two instances in one folder get different files", "[diag]")
{
    ScratchFolder scratch;
    auto options = testOptions(scratch.folder);
    options.instanceId.clear();
    juce::File first, second;
    {
        DiagLogWriter a(options);
        DiagLogWriter b(options);
        CHECK(a.instanceId() != b.instanceId());
        first = a.logFile();
        second = b.logFile();
        a.pushBlock(block(1));
        b.pushBlock(block(1));
        a.drainOnce();
        b.drainOnce();
    }
    CHECK(first != second);
    CHECK(first.existsAsFile());
    CHECK(second.existsAsFile());
}

TEST_CASE("DiagLogWriter: a log changed in the last 10 minutes is never deleted by the pruning", "[diag]")
{
    ScratchFolder scratch;
    REQUIRE(scratch.folder.createDirectory().wasOk());
    const auto now = juce::Time::getCurrentTime();

    // 22 recent logs (another instance may still write them) and 3 old ones: only the old ones go, although the
    // recent ones are more than the newest 19 that the rule would keep.
    std::vector<juce::File> recent;
    std::vector<juce::File> old;
    for (int i = 0; i < 25; ++i)
    {
        const auto name = juce::String::formatted("tss-20260101-0000%02d-sonar-01aabbccdd.log", i);
        const auto file = scratch.folder.getChildFile(name);
        REQUIRE(file.replaceWithText("x"));
        if (i < 22)
        {
            REQUIRE(file.setLastModificationTime(now - juce::RelativeTime::minutes(2) - juce::RelativeTime::seconds(i)));
            recent.push_back(file);
        }
        else
        {
            REQUIRE(file.setLastModificationTime(now - juce::RelativeTime::hours(48) - juce::RelativeTime::minutes(i)));
            old.push_back(file);
        }
    }

    juce::File logFile;
    {
        DiagLogWriter writer(testOptions(scratch.folder));
        logFile = writer.logFile();
        writer.pushBlock(block(1));
        writer.drainOnce();
    }

    CHECK(logFile.existsAsFile());
    for (const auto& file : recent)
        CHECK(file.existsAsFile());
    for (const auto& file : old)
        CHECK_FALSE(file.existsAsFile());
}
