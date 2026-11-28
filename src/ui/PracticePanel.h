// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/sync/AudioTrackSettings.h"
#include "core/sync/PracticeSettings.h"
#include "ui/ControlPanel.h"
#include "ui/ScoreFonts.h"

#include <functional>
#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace tss::ui
{

/** A small button that draws a 12 x 12 icon from an SVG path (icon 4 of the practice design), in the text colour. */
class PathIconButton final : public juce::Button
{
public:
    /** `svgPath` is in a 12 x 12 box. */
    explicit PathIconButton(const juce::String& svgPath);

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

private:
    juce::Path icon;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PathIconButton)
};

/** What the Audio track section of the practice panel shows (design 6.4). The words come from core::audioPanelText. */
struct AudioTrackView
{
    core::AudioTrackSettings settings;
    /** There is audio to switch and to set the volume of; false dims the section and disables its controls. */
    bool available = false;
    /** Nothing but the switch keeps it silent (the waveform icon); false shows the crossed-out icon. */
    bool playable = false;
    /** "WAV · 48 kHz · 3:58 · 14 sync points", or empty. */
    juce::String format;
    /** "Audio needs Tempo: Score", "This file has no audio track", ..., or empty. */
    juce::String state;
    /** `state` is a problem (the warning colour). */
    bool warning = false;

    bool operator==(const AudioTrackView& other) const = default;
};

/**
 * The practice panel of the standalone app (design 6): a column of fixed width at the right of the score, shown and
 * hidden with the Practice button of the toolbar or the P key. A heading that never scrolls ("Practice", "P to show /
 * hide"), then the sections in a vertical viewport (the panel is cut at the top of the Info drawer and scrolls; a thin
 * gradient at the bottom shows that more is below).
 *
 * The Repeat section: the repeat switch (L), the range (Whole song, or Bars [from] - [to] with the two buttons that put
 * the cursor bar at the start or the end, [ and ]), and a line that explains the mouse. The Count-in section: the
 * switch, Bars [n] with a menu of 1 / 2 / 4, and "Before every pass". The bar numbers are the
 * printed ones. The fields take the keyboard focus while the user types and give it back on Return, Escape or a click
 * elsewhere, like the number fields of the toolbar (NFR-8); a field commits on Return and when it loses the focus.
 *
 * The Audio track section (embedded audio): the switch, the audio icon (3a, or 3b when the audio cannot play), the
 * volume slider and its value, what the audio is and what keeps it silent. Without audio the section stays, dimmed,
 * with one line (the sections keep their places for every file).
 *
 * The panel owns no state: the editor sets the values and reacts to the callbacks. Message thread only.
 */
class PracticePanel final : public juce::Component, private juce::ScrollBar::Listener
{
public:
    /** Width of the column (owner's decision N3). */
    static constexpr int kWidth = 300;
    static constexpr int kHeadingHeight = 30;

    explicit PracticePanel(const ScoreFonts& fonts);
    ~PracticePanel() override;

    std::function<void(bool)> onRepeatToggled;
    std::function<void(core::RepeatRangeMode)> onRangeModeChosen;
    /** The user typed bar numbers (printed numbers, in the order of the fields). */
    std::function<void(int fromBar, int toBar)> onBarsTyped;
    std::function<void()> onSetStartAtCursor;
    std::function<void()> onSetEndAtCursor;
    std::function<void(bool)> onAudioToggled;
    /** The volume slider moved (a position in [0, 1]). */
    std::function<void(double)> onAudioVolumeChanged;
    /** The Count-in section: the switch, the number of bars (1-8, typed or chosen from 1 / 2 / 4), "Before every pass". */
    std::function<void(bool)> onCountInToggled;
    std::function<void(int)> onCountInBarsChosen;
    std::function<void(bool)> onCountInEveryPassToggled;
    /** The Speed trainer section: the switch, the settings (From, To, Step in percent, every n passes, Stop at the end) and Restart. */
    std::function<void(bool)> onTrainerToggled;
    std::function<void(int from, int to, int step, int every, bool stopAtEnd)> onTrainerSettingsChanged;
    std::function<void()> onTrainerRestart;

    /**
     * Shows the settings. `hasScore` false disables the range controls. `rangeTooltip` describes the range in the
     * playback order ("Entries 5-13"); empty for none. A field that the user is editing is left alone.
     */
    void setPractice(const core::PracticeSettings& settings, bool hasScore, const juce::String& rangeTooltip);

    /** Shows the audio track; the same view again does nothing (it is set at the frame rate). */
    void setAudioTrack(const AudioTrackView& view);
    /**
     * The progress of the speed trainer: "Pass 3 · 70%" and a gauge of `steps` segments with `step` + 1 filled while it
     * runs (`running`); `text` replaces the line otherwise ("Off", "Done", "Needs repeat"...).
     */
    void setTrainerProgress(bool running, int pass, double rate, int step, int steps, const juce::String& text);

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    class Content;

    void commitBars();
    void commitCountInBars();
    void commitTrainer(std::optional<bool> chosenStopAtEnd = std::nullopt);
    /** The bottom gradient follows the scroll position. */
    void scrollBarMoved(juce::ScrollBar* bar, double newRangeStart) override;

    const ScoreFonts& fonts;
    std::unique_ptr<Content> content;
    juce::Viewport viewport;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PracticePanel)
};

} // namespace tss::ui
