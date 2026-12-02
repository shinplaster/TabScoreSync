// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/HostIdentity.h"
#include "core/diag/DiagLogFormat.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

using namespace tss::core;

namespace
{

std::vector<std::string> columns(const std::string& row)
{
    REQUIRE_FALSE(row.empty());
    REQUIRE(row.back() == '\n');
    std::vector<std::string> result;
    std::string current;
    for (std::size_t i = 0; i + 1 < row.size(); ++i)
    {
        if (row[i] == '\t')
        {
            result.push_back(current);
            current.clear();
        }
        else
        {
            current.push_back(row[i]);
        }
    }
    result.push_back(current);
    return result;
}

double parseReal(const std::string& text)
{
    // The same reading as the writer's check (floating-point std::from_chars is missing from some libraries).
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    double value = 0.0;
    in >> value;
    REQUIRE_FALSE(in.fail());
    REQUIRE(in.peek() == std::istringstream::traits_type::eof()); // the whole text was read
    return value;
}

DiagBlockRecord playingRecord()
{
    DiagBlockRecord r;
    r.wallNs = 123456789;
    r.block = 42;
    r.samples = 256;
    r.sampleRate = 48000.0;
    r.flags = DiagFlags::kHasPlayHead | DiagFlags::kHasPositionInfo | DiagFlags::kHasPpq | DiagFlags::kHasBarStart |
              DiagFlags::kHostGaveBpm | DiagFlags::kHostGaveTimeSig | DiagFlags::kPlaying;
    r.present = DiagPresent::kPpq | DiagPresent::kBarStartPpq | DiagPresent::kTimeSamples | DiagPresent::kTimeSeconds;
    r.ppq = 1.5;
    r.barStartPpq = 0.0;
    r.bpm = 120.0;
    r.sigNum = 4;
    r.sigDen = 4;
    r.timeSamples = 96000;
    r.timeSeconds = 2.0;
    return r;
}

} // namespace

TEST_CASE("DiagFlags: the bit values are part of the format", "[diag]")
{
    CHECK(DiagFlags::kHasPlayHead == 1);
    CHECK(DiagFlags::kHasPositionInfo == 2);
    CHECK(DiagFlags::kHasPpq == 4);
    CHECK(DiagFlags::kPpqFromSeconds == 8);
    CHECK(DiagFlags::kHasBarStart == 16);
    CHECK(DiagFlags::kHostGaveBpm == 32);
    CHECK(DiagFlags::kHostGaveTimeSig == 64);
    CHECK(DiagFlags::kPlaying == 128);
    CHECK(DiagFlags::kLooping == 256);
    CHECK(DiagFlags::kRecording == 512);
    CHECK(DiagFlags::kHasLoopPoints == 1024);
    CHECK(DiagFlags::kBypassed == 2048);
    CHECK(DiagFlags::kOffline == 4096);
}

TEST_CASE("formatBlockRow: golden rows", "[diag]")
{
    CHECK(formatBlockRow(playingRecord()) == "B\t123456789\t42\t256\t48000\t247\t1.5\t0\t120\t4\t4\t96000\t2\t\t\t\n");

    // No play head, nothing known: the optional columns are empty, the defaults of BPM and the signature stay.
    DiagBlockRecord none;
    none.wallNs = 1;
    none.block = 2;
    none.samples = 64;
    none.sampleRate = 44100.0;
    CHECK(formatBlockRow(none) == "B\t1\t2\t64\t44100\t0\t\t\t120\t4\t4\t\t\t\t\t\n");

    // Looping, with loop points and the host time.
    auto looping = playingRecord();
    looping.flags |= DiagFlags::kLooping | DiagFlags::kHasLoopPoints | DiagFlags::kBypassed | DiagFlags::kOffline;
    looping.present |= DiagPresent::kLoopPoints | DiagPresent::kHostTimeNs;
    looping.loopStartPpq = 4.0;
    looping.loopEndPpq = 8.25;
    looping.hostTimeNs = -5;
    looping.bpm = 97.5;
    looping.sigNum = 7;
    looping.sigDen = 8;
    CHECK(formatBlockRow(looping) ==
          "B\t123456789\t42\t256\t48000\t" + std::to_string(247 + 256 + 1024 + 2048 + 4096) +
              "\t1.5\t0\t97.5\t7\t8\t96000\t2\t4\t8.25\t-5\n");
}

TEST_CASE("formatBlockRow: every row has 16 columns and reals read back exactly", "[diag]")
{
    auto r = playingRecord();
    r.present |= DiagPresent::kLoopPoints | DiagPresent::kHostTimeNs;
    r.ppq = 0.1 + 0.2; // 0.30000000000000004
    r.barStartPpq = 1.0 / 3.0;
    r.bpm = 133.3333333333;
    r.timeSeconds = 1e-9;
    r.loopStartPpq = 1e21;
    r.loopEndPpq = -0.0;
    r.sampleRate = 44100.5;
    r.hostTimeNs = std::numeric_limits<std::int64_t>::max();
    const auto cols = columns(formatBlockRow(r));
    REQUIRE(cols.size() == 16);
    CHECK(cols[0] == "B");
    CHECK(parseReal(cols[6]) == r.ppq);
    CHECK(parseReal(cols[7]) == r.barStartPpq);
    CHECK(parseReal(cols[8]) == r.bpm);
    CHECK(parseReal(cols[12]) == r.timeSeconds);
    CHECK(parseReal(cols[13]) == r.loopStartPpq);
    CHECK(parseReal(cols[14]) == r.loopEndPpq);
    CHECK(std::signbit(parseReal(cols[14])));
    CHECK(parseReal(cols[4]) == r.sampleRate);
    CHECK(cols[15] == "9223372036854775807");
}

TEST_CASE("formatBlockRow: non-finite values", "[diag]")
{
    auto r = playingRecord();
    r.ppq = std::numeric_limits<double>::quiet_NaN();
    r.barStartPpq = std::numeric_limits<double>::infinity();
    r.bpm = -std::numeric_limits<double>::infinity();
    const auto cols = columns(formatBlockRow(r));
    REQUIRE(cols.size() == 16);
    CHECK(cols[6] == "nan");
    CHECK(cols[7] == "inf");
    CHECK(cols[8] == "-inf");
    CHECK(formatReal(std::numeric_limits<double>::quiet_NaN()) == "nan");
    CHECK(formatFixed3(-std::numeric_limits<double>::infinity()) == "-inf");
}

TEST_CASE("formatFixed3: three digits", "[diag]")
{
    CHECK(formatFixed3(0.5) == "0.500");
    CHECK(formatFixed3(1.0) == "1.000");
    CHECK(formatFixed3(12.34567) == "12.346");
    CHECK(formatFixed3(1e300).size() > 300); // does not overflow the buffer
}

TEST_CASE("formatHeaderRow: golden row and sanitizing", "[diag]")
{
    DiagHeader h;
    h.pluginVersion = "1.0.0";
    h.buildLine = juce::String(juce::CharPointer_UTF8("78fe44a \xC2\xB7 2026-11-30 \xC2\xB7 CI")).toStdString();
    h.wrapper = "VST3";
    h.hostDescription = "Cakewalk Sonar";
    h.hostKind = "sonar";
    h.os = "Windows 11";
    h.instanceId = "01deadbeef";
    h.startedLocal = "2026-12-02T10:11:12";
    CHECK(formatHeaderRow(77, h) ==
          "H\t77\t1\t1.0.0\t78fe44a ? 2026-11-30 ? CI\tVST3\tCakewalk Sonar\tsonar\tWindows 11\t01deadbeef\t2026-12-02T10:11:12\n");

    h.hostDescription = "Evil\tHost\r\nC:\\Users\\someone";
    const auto cols = columns(formatHeaderRow(1, h));
    REQUIRE(cols.size() == 11);
    CHECK(cols[6] == "Evil?Host??C??Users?someone");
}

TEST_CASE("formatEvent rows: golden", "[diag]")
{
    CHECK(formatPrepareEvent(10, 48000.0, 512, 0) == "E\t10\tprepare\t48000\t512\t0\n");
    CHECK(formatPrepareEvent(10, 44100.5, 64, 3) == "E\t10\tprepare\t44100.5\t64\t3\n");
    CHECK(formatReleaseEvent(11, 2) == "E\t11\trelease\t2\n");
    CHECK(formatSetStateOffThreadEvent(12, 5, 70000) == "E\t12\tset-state-offthread\t5\t70000\n");

    DiagStateApplied s;
    s.anchorPpq = 8.0;
    s.expandRepeats = true;
    s.offsetMs = -25.0;
    s.follow = false;
    s.restoreStart = 2;
    s.visibleTracks = 3;
    s.zoom = 1.25;
    s.paper = "dark";
    s.stateDrops = 4;
    CHECK(formatStateAppliedEvent(13, s) == "E\t13\tstate-applied\t8\t1\t-25\t0\t2\t3\t1.25\tdark\t4\n");

    CHECK(formatSettingsEvent(14, 4.0, false, 10.5, true) == "E\t14\tsettings\t4\t0\t10.5\t1\n");

    DiagScoreLoaded loaded;
    loaded.result = "ok";
    loaded.bars = 100;
    loaded.expandedBars = 140;
    loaded.unexpandedBars = 100;
    loaded.sha12 = "0123456789abcdef"; // longer than 12: cut
    CHECK(formatScoreLoadedEvent(15, loaded) == "E\t15\tscore-loaded\tok\t100\t140\t100\t0123456789ab\n");
    loaded.result = "ok-embedded";
    CHECK(formatScoreLoadedEvent(15, loaded) == "E\t15\tscore-loaded\tok-embedded\t100\t140\t100\t0123456789ab\n");
    // A failure has no bar counts: the columns are empty, not 0.
    DiagScoreLoaded failed;
    failed.result = "FileNotFound";
    CHECK(formatScoreLoadedEvent(16, failed) == "E\t16\tscore-loaded\tFileNotFound\t\t\t\t\n");

    // The saved number of shown tracks is written as it is (0: the default track).
    s.visibleTracks = 0;
    CHECK(formatStateAppliedEvent(13, s) == "E\t13\tstate-applied\t8\t1\t-25\t0\t2\t0\t1.25\tdark\t4\n");

    CHECK(formatLicenseEvent(17, "Trial", 12) == "E\t17\tlicense\tTrial\t12\n");
    CHECK(formatLicenseEvent(18, "Licensed", std::nullopt) == "E\t18\tlicense\tLicensed\t\n");
}

TEST_CASE("formatDisplayRow: golden rows", "[diag]")
{
    DiagDisplay d;
    d.status = DiagDisplayStatus::Following;
    d.syncStatus = 2;
    d.entry = 5;
    d.entries = 32;
    d.bar = 4;
    d.pass = 1;
    d.beat = 3;
    d.beatFraction = 0.25;
    d.displayPpq = 14.5;
    d.staleSeconds = 0.0161;
    d.warnTimeSig = true;
    d.hintSilence = false;
    d.follow = true;
    CHECK(formatDisplayRow(99, d) == "D\t99\t7\t2\t5\t32\t4\t1\t3\t0.250\t14.5\t0.016\t1\t0\t1\n");

    // No score: only the status, the totals and the flags.
    DiagDisplay none;
    none.status = DiagDisplayStatus::NoScore;
    none.follow = false;
    CHECK(formatDisplayRow(100, none) == "D\t100\t0\t\t\t0\t\t\t\t\t\t\t0\t0\t0\n");
    CHECK(columns(formatDisplayRow(100, none)).size() == 15);
}

TEST_CASE("formatEndRow: golden rows", "[diag]")
{
    CHECK(formatEndRow(1000, DiagStopReason::Shutdown, 12, 3, 0, 7, "01deadbeef") == "X\t1000\tshutdown\t12\t3\t0\t7\t01deadbeef\n");
    CHECK(formatEndRow(1000, DiagStopReason::FileCap, 5, 0, 2, std::nullopt, "01deadbeef") == "X\t1000\tfile-cap\t5\t0\t2\t\t01deadbeef\n");
    CHECK(columns(formatEndRow(1, DiagStopReason::WriteError, 0, 0, 0, std::nullopt, "x")).size() == 8);
    CHECK(std::string(toString(DiagStopReason::LowDisk)) == "low-disk");
    CHECK(std::string(toString(DiagStopReason::NameCollision)) == "name-collision");
    CHECK(std::string(toString(DiagStopReason::CreateFailed)) == "create-failed");
}

TEST_CASE("sanitizeText", "[diag]")
{
    CHECK(sanitizeText("Cakewalk Sonar 1.2-3_(x)+y") == "Cakewalk Sonar 1.2-3_(x)+y");
    CHECK(sanitizeText("a\tb\nc\rd") == "a?b?c?d");
    CHECK(sanitizeText("C:\\Users\\name\\file.gp") == "C??Users?name?file.gp");
    CHECK(sanitizeText("a:b;c,d'e\"f*g") == "a?b?c?d?e?f?g");
    CHECK(sanitizeText("a/b") == "a?b"); // a slash is not kept: it could not be told from a path
    // One '?' for a whole multi-byte character (U+00B7, U+2026, U+3042, U+1F600).
    CHECK(sanitizeText("\xC2\xB7") == "?");
    CHECK(sanitizeText("x\xE2\x80\xA6y") == "x?y");
    CHECK(sanitizeText("\xE3\x81\x82\xE3\x81\x82") == "??");
    CHECK(sanitizeText("\xF0\x9F\x98\x80") == "?");
    // Malformed input never throws and never lets a control byte through.
    CHECK(sanitizeText("\x80\x80").size() == 2);
    CHECK(sanitizeText(std::string("a\0b", 3)) == "a?b");
    CHECK(sanitizeText("\xFF\xFE") == "??");
    // Cut at 64 characters.
    CHECK(sanitizeText(std::string(200, 'a')) == std::string(64, 'a'));
    CHECK(sanitizeText(std::string(63, 'a') + "\xE3\x81\x82xyz") == std::string(63, 'a') + "?");
    CHECK(sanitizeText("").empty());
}

TEST_CASE("file names", "[diag]")
{
    CHECK(formatInstanceId(1, 0xDEADBEEF) == "01deadbeef");
    CHECK(formatInstanceId(0x1ff, 0) == "ff00000000");

    const juce::Time t(2026, 11, 2, 13, 5, 9, 0, true); // 2026-12-02 13:05:09 local
    CHECK(formatLocalTimestamp(t) == "2026-12-02T13:05:09");
    const auto name = makeDiagLogFileName(t, "sonar", "01deadbeef");
    CHECK(name == "tss-20261202-130509-sonar-01deadbeef.log");
    CHECK(isDiagLogFileName(name));

    // A hostile part cannot add a path separator.
    const auto hostile = makeDiagLogFileName(t, "..\\x/y", "a:b");
    CHECK(hostile.find('/') == std::string::npos);
    CHECK(hostile.find('\\') == std::string::npos);
    CHECK(hostile.find(':') == std::string::npos);
    CHECK(isDiagLogFileName(hostile));

    CHECK_FALSE(isDiagLogFileName(""));
    CHECK_FALSE(isDiagLogFileName("tss-1.log"));
    CHECK_FALSE(isDiagLogFileName("tss-foo.log"));
    CHECK_FALSE(isDiagLogFileName("notes.txt"));
    CHECK_FALSE(isDiagLogFileName("tss-20261202-130509-sonar-01deadbeef.txt"));
    CHECK_FALSE(isDiagLogFileName("TSS-20261202-130509-sonar-01deadbeef.log"));
    CHECK_FALSE(isDiagLogFileName("tss-2026120a-130509-sonar-01deadbeef.log"));
    CHECK_FALSE(isDiagLogFileName("tss-20261202-130509-sonar 01deadbeef.log"));
    CHECK_FALSE(isDiagLogFileName("tss-20261202-130509-sonar.log")); // no instance part
}

TEST_CASE("status text to number", "[diag]")
{
    CHECK(diagDisplayStatusFromText("No score") == DiagDisplayStatus::NoScore);
    CHECK(diagDisplayStatusFromText("Loading\xE2\x80\xA6") == DiagDisplayStatus::Loading);
    CHECK(diagDisplayStatusFromText("No host transport") == DiagDisplayStatus::NoHostTransport);
    CHECK(diagDisplayStatusFromText("Host is not processing audio") == DiagDisplayStatus::HostNotProcessing);
    CHECK(diagDisplayStatusFromText("Follow paused") == DiagDisplayStatus::FollowPaused);
    CHECK(diagDisplayStatusFromText("Waiting for bar 1 (before start)") == DiagDisplayStatus::WaitingForBar1);
    CHECK(diagDisplayStatusFromText("End of score") == DiagDisplayStatus::EndOfScore);
    CHECK(diagDisplayStatusFromText("Following") == DiagDisplayStatus::Following);
    CHECK(diagDisplayStatusFromText("Playing") == DiagDisplayStatus::Other);
    CHECK(diagDisplayStatusFromText("Loading...") == DiagDisplayStatus::Other); // three dots, not U+2026
    CHECK(diagDisplayStatusFromText("") == DiagDisplayStatus::Other);

    // The numbers are part of the format.
    CHECK(static_cast<int>(DiagDisplayStatus::NoScore) == 0);
    CHECK(static_cast<int>(DiagDisplayStatus::Loading) == 1);
    CHECK(static_cast<int>(DiagDisplayStatus::Following) == 7);
    CHECK(static_cast<int>(DiagDisplayStatus::Other) == 8);

    // The juce::String overload, as the editor calls it ("Loading" + ellipsis()).
    CHECK(diagDisplayStatusFromJuceText(juce::String("Loading") + juce::String::fromUTF8("\xE2\x80\xA6")) == DiagDisplayStatus::Loading);
    CHECK(diagDisplayStatusFromJuceText(juce::String("Following")) == DiagDisplayStatus::Following);
}
