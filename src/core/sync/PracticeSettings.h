// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

namespace tss::core
{

/** What repeat playback repeats: the whole song, or the range of bars of PracticeSettings. */
enum class RepeatRangeMode
{
    WholeSong,
    Bars
};

/** Largest printed bar number that the practice settings keep (a score has far fewer bars). */
inline constexpr int kMaxPracticeBarNumber = 100000;

/**
 * The practice settings of the standalone app (persisted in the <Practice> element of the plugin state; the plugin
 * build reads and writes them but never uses them).
 */
struct PracticeSettings
{
    /** Repeat playback: at the end of the repeat range the play head goes on at its start. */
    bool repeat = false;
    /** The practice panel at the right of the score is shown. */
    bool panelShown = false;
    /** The whole song, or the bars fromBar..toBar (only while hasBars). */
    RepeatRangeMode rangeMode = RepeatRangeMode::WholeSong;
    /**
     * The bar range, in PRINTED bar numbers (core::printedBarNumber: 1 is the first full bar, a pickup is 0), from the
     * first to the last bar of the range (fromBar <= toBar). It belongs to the score that was open when it was chosen:
     * opening another file drops it (practiceAfterLoadingFile).
     */
    bool hasBars = false;
    int fromBar = 1;
    int toBar = 1;

    bool operator==(const PracticeSettings& other) const noexcept = default;

    /** True when the bar range is what repeats. */
    bool repeatsBars() const noexcept
    {
        return rangeMode == RepeatRangeMode::Bars && hasBars;
    }
};

/**
 * The settings with the bar numbers forced into [0, kMaxPracticeBarNumber] and in order (fromBar <= toBar); without a
 * bar range the mode is the whole song and the numbers are 1.
 */
PracticeSettings sanitizedPractice(PracticeSettings settings) noexcept;

} // namespace tss::core
