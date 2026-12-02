// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/diag/DiagLogFormat.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace tss::core
{

namespace
{

void appendTab(std::string& out)
{
    out.push_back('\t');
}

void appendInt(std::string& out, std::int64_t value)
{
    std::array<char, 24> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    out.append(buffer.data(), result.ptr);
}

void appendUInt(std::string& out, std::uint64_t value)
{
    std::array<char, 24> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    out.append(buffer.data(), result.ptr);
}

bool appendNonFinite(std::string& out, double value)
{
    if (std::isnan(value))
    {
        out += "nan";
        return true;
    }
    if (std::isinf(value))
    {
        out += value < 0.0 ? "-inf" : "inf";
        return true;
    }
    return false;
}

// Floating-point std::to_chars is not available in every standard library we build with (libc++ before macOS 13.3), so
// reals go through a stream that is imbued with the classic locale: the text never depends on the user's locale.

/** True when the classic-locale reading of `text` gives exactly `value`. */
bool readsBackAs(const std::string& text, double value)
{
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    double parsed = 0.0;
    in >> parsed;
    return !in.fail() && parsed == value;
}

void appendReal(std::string& out, double value)
{
    if (appendNonFinite(out, value))
        return;
    // The shortest of 15, 16 and 17 significant digits that reads back to the same value (17 always does).
    std::string text;
    for (const int precision : {15, 16, 17})
    {
        std::ostringstream stream;
        stream.imbue(std::locale::classic());
        stream << std::setprecision(precision) << value;
        text = stream.str();
        if (readsBackAs(text, value))
            break;
    }
    out += text;
}

void appendFixed3(std::string& out, double value)
{
    if (appendNonFinite(out, value))
        return;
    // The largest finite double has 309 digits before the point; the stream grows as needed.
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::fixed << std::setprecision(3) << value;
    out += stream.str();
}

void appendBool(std::string& out, bool value)
{
    out.push_back(value ? '1' : '0');
}

/** A column that this code produced itself: tab, CR and LF cannot get through. */
void appendPlain(std::string& out, std::string_view text)
{
    for (const char c : text)
        out.push_back(c == '\t' || c == '\r' || c == '\n' ? '?' : c);
}

void appendSanitized(std::string& out, std::string_view text)
{
    out += sanitizeText(text);
}

template <typename T, typename Append>
void appendOptional(std::string& out, const std::optional<T>& value, Append append)
{
    if (value.has_value())
        append(out, *value);
}

/** Starts a row: kind, tab, time. */
std::string startRow(char kind, std::int64_t ns)
{
    std::string row;
    row.reserve(160);
    row.push_back(kind);
    appendTab(row);
    appendInt(row, ns);
    return row;
}

std::string startEvent(std::int64_t ns, std::string_view name)
{
    std::string row = startRow('E', ns);
    appendTab(row);
    row += name;
    return row;
}

bool isSafeChar(char c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '.' ||
           c == '-' || c == '_' || c == '(' || c == ')' || c == '+';
}

std::string safeNamePart(std::string_view text)
{
    std::string result;
    for (const char c : text)
    {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        result.push_back(ok ? c : '_');
    }
    return result;
}

bool isDigits(std::string_view text) noexcept
{
    for (const char c : text)
        if (c < '0' || c > '9')
            return false;
    return !text.empty();
}

constexpr std::size_t kMaxTextLength = 64;

} // namespace

const char* toString(DiagStopReason reason) noexcept
{
    switch (reason)
    {
    case DiagStopReason::None:
        return "none";
    case DiagStopReason::Shutdown:
        return "shutdown";
    case DiagStopReason::FileCap:
        return "file-cap";
    case DiagStopReason::LowDisk:
        return "low-disk";
    case DiagStopReason::NameCollision:
        return "name-collision";
    case DiagStopReason::CreateFailed:
        return "create-failed";
    case DiagStopReason::WriteError:
        return "write-error";
    }
    return "none";
}

DiagDisplayStatus diagDisplayStatusFromText(std::string_view utf8) noexcept
{
    if (utf8 == "No score")
        return DiagDisplayStatus::NoScore;
    if (utf8 == "Loading\xE2\x80\xA6")
        return DiagDisplayStatus::Loading;
    if (utf8 == "No host transport")
        return DiagDisplayStatus::NoHostTransport;
    if (utf8 == "Host is not processing audio")
        return DiagDisplayStatus::HostNotProcessing;
    if (utf8 == "Follow paused")
        return DiagDisplayStatus::FollowPaused;
    if (utf8 == "Waiting for bar 1 (before start)")
        return DiagDisplayStatus::WaitingForBar1;
    if (utf8 == "End of score")
        return DiagDisplayStatus::EndOfScore;
    if (utf8 == "Following")
        return DiagDisplayStatus::Following;
    return DiagDisplayStatus::Other;
}

DiagDisplayStatus diagDisplayStatusFromJuceText(const juce::String& text)
{
    return diagDisplayStatusFromText(std::string_view(text.toRawUTF8()));
}

std::string sanitizeText(std::string_view utf8)
{
    std::string result;
    result.reserve(std::min(utf8.size(), kMaxTextLength));
    int continuation = 0; // continuation bytes still expected for the current multi-byte character
    for (const char raw : utf8)
    {
        if (result.size() >= kMaxTextLength)
            break;
        const auto byte = static_cast<unsigned char>(raw);
        if (byte < 0x80)
        {
            continuation = 0;
            result.push_back(isSafeChar(raw) ? raw : '?');
        }
        else if (byte >= 0x80 && byte <= 0xBF)
        {
            if (continuation > 0)
                --continuation; // the rest of a character that already produced its '?'
            else
                result.push_back('?'); // a stray continuation byte
        }
        else
        {
            continuation = byte >= 0xF8 ? 0 : byte >= 0xF0 ? 3 : byte >= 0xE0 ? 2 : 1;
            result.push_back('?');
        }
    }
    return result;
}

std::string sanitizeJuceText(const juce::String& text)
{
    return sanitizeText(std::string_view(text.toRawUTF8()));
}

std::string formatReal(double value)
{
    std::string out;
    appendReal(out, value);
    return out;
}

std::string formatFixed3(double value)
{
    std::string out;
    appendFixed3(out, value);
    return out;
}

std::string formatLocalTimestamp(const juce::Time& time)
{
    return time.formatted("%Y-%m-%dT%H:%M:%S").toStdString();
}

std::string formatInstanceId(unsigned counter, std::uint32_t random)
{
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string id;
    id.push_back(kDigits[(counter >> 4) & 0xF]);
    id.push_back(kDigits[counter & 0xF]);
    for (int shift = 28; shift >= 0; shift -= 4)
        id.push_back(kDigits[(random >> shift) & 0xF]);
    return id;
}

std::string makeDiagLogFileName(const juce::Time& startedLocal, std::string_view hostShort, std::string_view instanceId)
{
    std::string name = startedLocal.formatted("tss-%Y%m%d-%H%M%S-").toStdString();
    name += safeNamePart(hostShort);
    name.push_back('-');
    name += safeNamePart(instanceId);
    name += ".log";
    return name;
}

bool isDiagLogFileName(std::string_view name) noexcept
{
    // tss-YYYYMMDD-HHMMSS-<host>-<instance>.log
    constexpr std::string_view prefix = "tss-";
    constexpr std::string_view suffix = ".log";
    if (name.size() < prefix.size() + 8 + 1 + 6 + 1 + 3 + suffix.size() || name.substr(0, prefix.size()) != prefix ||
        name.substr(name.size() - suffix.size()) != suffix)
        return false;
    const auto date = name.substr(4, 8);
    const auto time = name.substr(13, 6);
    if (!isDigits(date) || name[12] != '-' || !isDigits(time) || name[19] != '-')
        return false;
    const auto rest = name.substr(20, name.size() - 20 - suffix.size());
    bool hasDash = false;
    for (const char c : rest)
    {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok)
            return false;
        hasDash = hasDash || c == '-';
    }
    return hasDash && !rest.empty() && rest.front() != '-' && rest.back() != '-';
}

std::string formatHeaderRow(std::int64_t ns, const DiagHeader& header)
{
    std::string row = startRow('H', ns);
    appendTab(row);
    row += '1'; // format version
    appendTab(row);
    appendSanitized(row, header.pluginVersion);
    appendTab(row);
    appendSanitized(row, header.buildLine);
    appendTab(row);
    appendSanitized(row, header.wrapper);
    appendTab(row);
    appendSanitized(row, header.hostDescription);
    appendTab(row);
    appendPlain(row, header.hostKind);
    appendTab(row);
    appendSanitized(row, header.os);
    appendTab(row);
    appendPlain(row, header.instanceId);
    appendTab(row);
    appendPlain(row, header.startedLocal);
    row.push_back('\n');
    return row;
}

void appendBlockRow(std::string& out, const DiagBlockRecord& r)
{
    out.push_back('B');
    appendTab(out);
    appendInt(out, r.wallNs);
    appendTab(out);
    appendUInt(out, r.block);
    appendTab(out);
    appendInt(out, r.samples);
    appendTab(out);
    appendReal(out, r.sampleRate);
    appendTab(out);
    appendUInt(out, r.flags);
    appendTab(out);
    if ((r.present & DiagPresent::kPpq) != 0)
        appendReal(out, r.ppq);
    appendTab(out);
    if ((r.present & DiagPresent::kBarStartPpq) != 0)
        appendReal(out, r.barStartPpq);
    appendTab(out);
    appendReal(out, r.bpm);
    appendTab(out);
    appendInt(out, r.sigNum);
    appendTab(out);
    appendInt(out, r.sigDen);
    appendTab(out);
    if ((r.present & DiagPresent::kTimeSamples) != 0)
        appendInt(out, r.timeSamples);
    appendTab(out);
    if ((r.present & DiagPresent::kTimeSeconds) != 0)
        appendReal(out, r.timeSeconds);
    appendTab(out);
    if ((r.present & DiagPresent::kLoopPoints) != 0)
        appendReal(out, r.loopStartPpq);
    appendTab(out);
    if ((r.present & DiagPresent::kLoopPoints) != 0)
        appendReal(out, r.loopEndPpq);
    appendTab(out);
    if ((r.present & DiagPresent::kHostTimeNs) != 0)
        appendInt(out, r.hostTimeNs);
    out.push_back('\n');
}

std::string formatBlockRow(const DiagBlockRecord& record)
{
    std::string row;
    row.reserve(200);
    appendBlockRow(row, record);
    return row;
}

std::string formatPrepareEvent(std::int64_t ns, double sampleRate, int maxBlock, std::uint64_t coalesced)
{
    std::string row = startEvent(ns, "prepare");
    appendTab(row);
    appendReal(row, sampleRate);
    appendTab(row);
    appendInt(row, maxBlock);
    appendTab(row);
    appendUInt(row, coalesced);
    row.push_back('\n');
    return row;
}

std::string formatReleaseEvent(std::int64_t ns, std::uint64_t coalesced)
{
    std::string row = startEvent(ns, "release");
    appendTab(row);
    appendUInt(row, coalesced);
    row.push_back('\n');
    return row;
}

std::string formatSetStateOffThreadEvent(std::int64_t ns, std::uint64_t totalCalls, std::uint64_t lastBytes)
{
    std::string row = startEvent(ns, "set-state-offthread");
    appendTab(row);
    appendUInt(row, totalCalls);
    appendTab(row);
    appendUInt(row, lastBytes);
    row.push_back('\n');
    return row;
}

std::string formatStateAppliedEvent(std::int64_t ns, const DiagStateApplied& f)
{
    std::string row = startEvent(ns, "state-applied");
    appendTab(row);
    appendReal(row, f.anchorPpq);
    appendTab(row);
    appendBool(row, f.expandRepeats);
    appendTab(row);
    appendReal(row, f.offsetMs);
    appendTab(row);
    appendBool(row, f.follow);
    appendTab(row);
    appendInt(row, f.restoreStart);
    appendTab(row);
    appendInt(row, f.visibleTracks);
    appendTab(row);
    appendReal(row, f.zoom);
    appendTab(row);
    appendSanitized(row, f.paper);
    appendTab(row);
    appendUInt(row, f.stateDrops);
    row.push_back('\n');
    return row;
}

std::string formatSettingsEvent(std::int64_t ns, double anchorPpq, bool expandRepeats, double offsetMs, bool follow)
{
    std::string row = startEvent(ns, "settings");
    appendTab(row);
    appendReal(row, anchorPpq);
    appendTab(row);
    appendBool(row, expandRepeats);
    appendTab(row);
    appendReal(row, offsetMs);
    appendTab(row);
    appendBool(row, follow);
    row.push_back('\n');
    return row;
}

std::string formatScoreLoadedEvent(std::int64_t ns, const DiagScoreLoaded& f)
{
    std::string row = startEvent(ns, "score-loaded");
    appendTab(row);
    appendSanitized(row, f.result);
    appendTab(row);
    appendOptional(row, f.bars, [](std::string& o, int v) { appendInt(o, v); });
    appendTab(row);
    appendOptional(row, f.expandedBars, [](std::string& o, int v) { appendInt(o, v); });
    appendTab(row);
    appendOptional(row, f.unexpandedBars, [](std::string& o, int v) { appendInt(o, v); });
    appendTab(row);
    // A fingerprint: at most 12 hex digits. Anything else is cut by the sanitizer.
    appendSanitized(row, std::string_view(f.sha12).substr(0, 12));
    row.push_back('\n');
    return row;
}

std::string formatLicenseEvent(std::int64_t ns, std::string_view mode, std::optional<int> daysLeft)
{
    std::string row = startEvent(ns, "license");
    appendTab(row);
    appendSanitized(row, mode);
    appendTab(row);
    appendOptional(row, daysLeft, [](std::string& o, int v) { appendInt(o, v); });
    row.push_back('\n');
    return row;
}

std::string formatDisplayRow(std::int64_t ns, const DiagDisplay& f)
{
    std::string row = startRow('D', ns);
    appendTab(row);
    appendInt(row, static_cast<int>(f.status));
    appendTab(row);
    appendOptional(row, f.syncStatus, [](std::string& o, int v) { appendInt(o, v); });
    appendTab(row);
    appendOptional(row, f.entry, [](std::string& o, std::int64_t v) { appendInt(o, v); });
    appendTab(row);
    appendInt(row, f.entries);
    appendTab(row);
    appendOptional(row, f.bar, [](std::string& o, int v) { appendInt(o, v); });
    appendTab(row);
    appendOptional(row, f.pass, [](std::string& o, int v) { appendInt(o, v); });
    appendTab(row);
    appendOptional(row, f.beat, [](std::string& o, int v) { appendInt(o, v); });
    appendTab(row);
    appendOptional(row, f.beatFraction, [](std::string& o, double v) { appendFixed3(o, v); });
    appendTab(row);
    appendOptional(row, f.displayPpq, [](std::string& o, double v) { appendReal(o, v); });
    appendTab(row);
    appendOptional(row, f.staleSeconds, [](std::string& o, double v) { appendFixed3(o, v); });
    appendTab(row);
    appendBool(row, f.warnTimeSig);
    appendTab(row);
    appendBool(row, f.hintSilence);
    appendTab(row);
    appendBool(row, f.follow);
    row.push_back('\n');
    return row;
}

std::string formatEndRow(std::int64_t ns, DiagStopReason reason, std::uint64_t linesWritten, std::uint64_t ringDrops,
                         std::uint64_t queueDrops, std::optional<std::int64_t> shutdownMs, std::string_view instanceId)
{
    std::string row = startRow('X', ns);
    appendTab(row);
    row += toString(reason);
    appendTab(row);
    appendUInt(row, linesWritten);
    appendTab(row);
    appendUInt(row, ringDrops);
    appendTab(row);
    appendUInt(row, queueDrops);
    appendTab(row);
    appendOptional(row, shutdownMs, [](std::string& o, std::int64_t v) { appendInt(o, v); });
    appendTab(row);
    appendPlain(row, instanceId);
    row.push_back('\n');
    return row;
}

} // namespace tss::core
