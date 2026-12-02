// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstdint>
#include <type_traits>

namespace tss::core
{

/** Bits of DiagBlockRecord::flags (the "flags" column of a B row; format version 1). */
namespace DiagFlags
{
constexpr std::uint32_t kHasPlayHead = 1u << 0;        // getPlayHead() != nullptr
constexpr std::uint32_t kHasPositionInfo = 1u << 1;     // getPosition() returned a value
constexpr std::uint32_t kHasPpq = 1u << 2;              // TransportState::hasPosition
constexpr std::uint32_t kPpqFromSeconds = 1u << 3;      // the PPQ was derived from seconds and BPM
constexpr std::uint32_t kHasBarStart = 1u << 4;         // the PPQ of the last bar start is known
constexpr std::uint32_t kHostGaveBpm = 1u << 5;
constexpr std::uint32_t kHostGaveTimeSig = 1u << 6;
constexpr std::uint32_t kPlaying = 1u << 7;
constexpr std::uint32_t kLooping = 1u << 8;
constexpr std::uint32_t kRecording = 1u << 9;
constexpr std::uint32_t kHasLoopPoints = 1u << 10;
constexpr std::uint32_t kBypassed = 1u << 11;           // processBlockBypassed
constexpr std::uint32_t kOffline = 1u << 12;            // isNonRealtime()
} // namespace DiagFlags

/** Bits of DiagBlockRecord::present: which optional columns carry a value (an absent column is written empty). */
namespace DiagPresent
{
constexpr std::uint32_t kPpq = 1u << 0;
constexpr std::uint32_t kBarStartPpq = 1u << 1;
constexpr std::uint32_t kTimeSamples = 1u << 2;
constexpr std::uint32_t kTimeSeconds = 1u << 3;
constexpr std::uint32_t kLoopPoints = 1u << 4; // both loop columns
constexpr std::uint32_t kHostTimeNs = 1u << 5;
} // namespace DiagPresent

/**
 * What the audio thread knows about one processBlock call, for the diagnostic log. A plain value: it is copied into a
 * fixed-size ring (DiagLogWriter::pushBlock) and turned into a B row by the writer thread.
 */
struct DiagBlockRecord
{
    /** Monotonic clock (steady_clock) in ns; the same value as TransportState::wallTimeNs. */
    std::int64_t wallNs = 0;
    /** TransportState::blockCounter. */
    std::uint64_t block = 0;
    std::int32_t samples = 0;
    double sampleRate = 0.0;
    /** DiagFlags bits. */
    std::uint32_t flags = 0;
    /** DiagPresent bits. */
    std::uint32_t present = 0;
    double ppq = 0.0;
    double barStartPpq = 0.0;
    double bpm = 120.0;
    std::int32_t sigNum = 4;
    std::int32_t sigDen = 4;
    std::int64_t timeSamples = 0;
    double timeSeconds = 0.0;
    double loopStartPpq = 0.0;
    double loopEndPpq = 0.0;
    std::int64_t hostTimeNs = 0;
};

static_assert(std::is_trivially_copyable_v<DiagBlockRecord>, "the audio thread copies the record into the ring");
static_assert(std::is_standard_layout_v<DiagBlockRecord>);

} // namespace tss::core
