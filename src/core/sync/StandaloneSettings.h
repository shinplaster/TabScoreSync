// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <array>
#include <optional>
#include <string_view>

namespace tss::core
{

/** Where the tempo of the standalone transport comes from. */
enum class TempoMode
{
    /** The tempo changes of the score (TempoMap). */
    Score,
    /** One constant tempo typed by the user. */
    Manual
};

inline constexpr double kMinManualBpm = 20.0;
inline constexpr double kMaxManualBpm = 400.0;
inline constexpr double kDefaultManualBpm = 120.0;
/** Playback rate: 1.0 = 100%. */
inline constexpr double kMinPlaybackRate = 0.1;
inline constexpr double kMaxPlaybackRate = 2.0;

/** The presets of the rate list, in percent. */
inline constexpr std::array<int, 12> kRatePercentSteps = {25, 50, 60, 70, 75, 80, 90, 100, 110, 125, 150, 200};

/** What the standalone transport is set to; persisted in the plugin state (and harmless in the plugin build). */
struct StandaloneSettings
{
    TempoMode tempoMode = TempoMode::Score;
    /** Constant tempo of TempoMode::Manual, quarter notes per minute, in [kMinManualBpm, kMaxManualBpm]. */
    double manualBpm = kDefaultManualBpm;
    /** Playback rate, in [kMinPlaybackRate, kMaxPlaybackRate]. */
    double rate = 1.0;

    bool operator==(const StandaloneSettings& other) const noexcept = default;
};

/** The settings with every value forced into range (a NaN tempo gives the default, a NaN rate 1.0). */
StandaloneSettings sanitizedStandalone(StandaloneSettings settings) noexcept;

/**
 * Strict parse of a number typed by the user: optional surrounding blanks, digits with at most one '.', and
 * an optional trailing '%'. Signs, exponents, other text, an empty string and more than 16 characters give
 * std::nullopt. Locale independent. The caller clamps the value to its range.
 */
std::optional<double> parseTypedNumber(std::string_view text) noexcept;

} // namespace tss::core
