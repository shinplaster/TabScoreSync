// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/diag/DiagBlockRecord.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <juce_core/juce_core.h>

namespace tss::core
{

/*
 * Wire format of the diagnostic log (format version 1). UTF-8, one record per line, columns separated by a tab, lines
 * end with LF. Column 1 is the kind (H, B, E, D, X), column 2 is the time in ns of the steady clock. Integers are
 * decimal; reals use the shortest of 15, 16 and 17 significant digits that reads back to the same value (written through
 * a stream in the classic locale), except where a fixed number of digits is documented; an absent value is an empty
 * column; non-finite reals are "nan", "inf" and "-inf"; booleans
 * are 0 and 1. Every function here returns a whole row ending with '\n'. None of them touches the disk.
 */

/** Why the writer stopped (the "reason" column of the X row; also what the Info panel shows). */
enum class DiagStopReason : std::uint8_t
{
    None,
    Shutdown,
    FileCap,
    LowDisk,
    NameCollision,
    CreateFailed,
    WriteError,
};

/** The text of the reason: "shutdown", "file-cap", "low-disk", "name-collision", "create-failed", "write-error", "none". */
const char* toString(DiagStopReason reason) noexcept;

/** The number in the "status" column of a D row. It matches the left text of the status bar one to one. */
enum class DiagDisplayStatus : int
{
    NoScore = 0,
    Loading = 1,
    NoHostTransport = 2,
    HostNotProcessing = 3,
    FollowPaused = 4,
    WaitingForBar1 = 5,
    EndOfScore = 6,
    Following = 7,
    Other = 8, // any other text (a new status was added)
};

/** Maps the exact English status text (UTF-8; "Loading" ends with U+2026) to its number; anything else is Other. */
DiagDisplayStatus diagDisplayStatusFromText(std::string_view utf8) noexcept;
DiagDisplayStatus diagDisplayStatusFromJuceText(const juce::String& text);

// ---- strings and numbers ----

/**
 * Makes a string safe for a column: ASCII letters and digits, space and . - _ ( ) + are kept, every other character
 * (a UTF-8 sequence counts as one character, a tab or a newline as one) becomes '?', and the result is cut at 64
 * characters. Malformed UTF-8 never throws; each stray byte becomes '?'.
 */
std::string sanitizeText(std::string_view utf8);
std::string sanitizeJuceText(const juce::String& text);

/** The shortest decimal that reads back to the same value; "nan", "inf" or "-inf" for a non-finite value. */
std::string formatReal(double value);
/** Fixed notation with 3 digits after the point; "nan", "inf" or "-inf" for a non-finite value. */
std::string formatFixed3(double value);

/** "YYYY-MM-DDTHH:MM:SS" in local time. */
std::string formatLocalTimestamp(const juce::Time& time);

/** Two hex digits (the counter, modulo 256) followed by eight hex digits (the random number), lower case. */
std::string formatInstanceId(unsigned counter, std::uint32_t random);

/**
 * "tss-YYYYMMDD-HHMMSS-<hostShort>-<instanceId>.log" (local time). Any character of hostShort or instanceId other than
 * a letter, a digit, '-' or '_' becomes '_', so the name can never contain a path separator.
 */
std::string makeDiagLogFileName(const juce::Time& startedLocal, std::string_view hostShort, std::string_view instanceId);

/** True for a name of the shape makeDiagLogFileName produces (what the pruning of old logs touches; nothing else). */
bool isDiagLogFileName(std::string_view name) noexcept;

// ---- rows ----

/** The static values of the H row (all written sanitized). */
struct DiagHeader
{
    std::string pluginVersion;
    std::string buildLine;
    std::string wrapper;         // "VST3" or "AU"
    std::string hostDescription;
    std::string hostKind;        // core::shortName(HostKind)
    std::string os;
    std::string instanceId;
    std::string startedLocal;    // formatLocalTimestamp
};

std::string formatHeaderRow(std::int64_t ns, const DiagHeader& header);

/** Appends the B row of the record (the record's wallNs is the time column). */
void appendBlockRow(std::string& out, const DiagBlockRecord& record);
std::string formatBlockRow(const DiagBlockRecord& record);

/** E prepare: sample rate, maximum block size and how many calls were folded into this one ("coalesced"). */
std::string formatPrepareEvent(std::int64_t ns, double sampleRate, int maxBlock, std::uint64_t coalesced);
/** E release. */
std::string formatReleaseEvent(std::int64_t ns, std::uint64_t coalesced);
/** E set-state-offthread: the number of such calls so far and the size in bytes of the last one. */
std::string formatSetStateOffThreadEvent(std::int64_t ns, std::uint64_t totalCalls, std::uint64_t lastBytes);

struct DiagStateApplied
{
    double anchorPpq = 0.0;
    bool expandRepeats = true;
    double offsetMs = 0.0;
    bool follow = true;
    int restoreStart = 0; // Clear 0, LoadFile 1, LoadFileOrEmbedded 2, ShowEmbedded 3
    int visibleTracks = 0; // the saved count as is (0: the default track)
    double zoom = 1.0;
    std::string paper; // "light" or "dark"
    std::uint64_t stateDrops = 0;
};
/** E state-applied. */
std::string formatStateAppliedEvent(std::int64_t ns, const DiagStateApplied& fields);

/** E settings: anchor PPQ, Expand repeats, Offset (ms), Follow. */
std::string formatSettingsEvent(std::int64_t ns, double anchorPpq, bool expandRepeats, double offsetMs, bool follow);

struct DiagScoreLoaded
{
    std::string result; // "ok", "ok-embedded" (the embedded copy was shown: the saved file was missing, its path was unusable, or the embedded copy was chosen) or core::toString(LoadError); never the text of an error message
    std::optional<int> bars; // empty for a failure
    std::optional<int> expandedBars;
    std::optional<int> unexpandedBars;
    std::string sha12; // first 12 characters of the file's SHA-256, or empty
};
/** E score-loaded. */
std::string formatScoreLoadedEvent(std::int64_t ns, const DiagScoreLoaded& fields);

/** E license: "Licensed", "Trial" or "Limited", and the days left (Trial only). */
std::string formatLicenseEvent(std::int64_t ns, std::string_view mode, std::optional<int> daysLeft);

/** The values of a D row. Position-dependent values are empty when there is no position. */
struct DiagDisplay
{
    DiagDisplayStatus status = DiagDisplayStatus::NoScore;
    std::optional<int> syncStatus; // SyncStatus: NoScore 0, BeforeStart 1, Inside 2, AfterEnd 3
    std::optional<std::int64_t> entry; // 1-based
    std::int64_t entries = 0;
    std::optional<int> bar;  // 0 for a pickup
    std::optional<int> pass;
    std::optional<int> beat; // 1-based
    std::optional<double> beatFraction; // written with 3 digits
    std::optional<double> displayPpq;
    std::optional<double> staleSeconds; // written with 3 digits
    bool warnTimeSig = false;
    bool hintSilence = false;
    bool follow = true;
};
std::string formatDisplayRow(std::int64_t ns, const DiagDisplay& fields);

/**
 * The X row. `shutdownMs` is set only for the reason Shutdown (the time from the stop request to this row).
 * `linesWritten` counts the rows written to the file before this one (the H row included).
 */
std::string formatEndRow(std::int64_t ns, DiagStopReason reason, std::uint64_t linesWritten, std::uint64_t ringDrops,
                         std::uint64_t queueDrops, std::optional<std::int64_t> shutdownMs, std::string_view instanceId);

} // namespace tss::core
