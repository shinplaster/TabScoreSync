// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/ScrollPolicy.h"
#include "ui/ScoreFonts.h"

#include <functional>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

namespace tss::ui
{

/** One entry of the track menu: the text to show (already made safe to display) and whether it can be chosen. */
struct TrackChoice
{
    /** "N. name" with a 1-based N. */
    juce::String label;
    /** False for a drum kit or a track without strings: shown greyed out, never chosen. */
    bool selectable = true;

    bool operator==(const TrackChoice& other) const = default;
};

/**
 * A button that shows its text with the embedded font and cuts it with an ellipsis to the width of the
 * button, leaving room for the arrow of a drop-down. Used for the track name, which can be long and comes
 * from the score file.
 */
class DropDownButton final : public juce::TextButton
{
public:
    explicit DropDownButton(const ScoreFonts& fontsToUse);

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

private:
    const ScoreFonts& fonts;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DropDownButton)
};

/**
 * The toolbar, two compact rows.
 *  - Row 1 (view): Open, the track menu, zoom ([-], the percentage that opens a list, [+]), the auto-scroll
 *    mode (Page / Smooth), Back to cursor (only while auto-scroll is suspended), and the Info toggle that
 *    shows the diagnostics panel.
 *  - Row 2 (sync): Expand repeats, Follow, the sync anchor (button and DAW bar number field), a message about
 *    the last action, and the "Load from network" button (only for a saved score on a network path).
 *
 * None of the buttons or toggles takes keyboard focus. The bar number field has to, while the user
 * types; it gives the focus away again on Return, Escape and Apply. Because a click on a
 * non-focusable component does not move the focus, every button and toggle releases the focus in its
 * onClick, and a click on the blank part of the panel does the same (NFR-8). The pop-up menus (track, zoom)
 * are JUCE PopupMenus, whose windows never take the keyboard focus.
 *
 * The panel owns no state: the editor sets the values and reacts to the callbacks.
 */
class ControlPanel final : public juce::Component
{
public:
    static constexpr int kRowHeight = 28;
    static constexpr int kRowGap = 8;
    static constexpr int kPreferredHeight = 2 * kRowHeight + kRowGap;

    // Widths of the parts of the rows (logical pixels). The minimum width is what the rows need.
    static constexpr int kGap = 8;
    static constexpr int kOpenWidth = 80;
    static constexpr int kTrackWidth = 190;
    static constexpr int kZoomStepWidth = 30;
    static constexpr int kZoomValueWidth = 56;
    static constexpr int kScrollLabelWidth = 48;
    static constexpr int kPageWidth = 56;
    static constexpr int kSmoothWidth = 66;
    static constexpr int kBackToCursorWidth = 124;
    static constexpr int kInfoWidth = 60;
    static constexpr int kExpandWidth = 130;
    static constexpr int kFollowWidth = 80;
    static constexpr int kSetBarWidth = 224;
    static constexpr int kBarLabelWidth = 68;
    static constexpr int kBarFieldWidth = 56;
    static constexpr int kApplyWidth = 60;
    static constexpr int kNetworkWidth = 150;
    /** The least room of the message of row 2 (the network button, rarely shown, takes over this slot). */
    static constexpr int kMessageMinWidth = 200;
    /** The message is hidden while the network button leaves it less than this. */
    static constexpr int kMessageShownMinWidth = 60;

    static constexpr int kRow1Width = kOpenWidth + kGap + kTrackWidth + kGap + kZoomStepWidth + kZoomValueWidth +
                                      kZoomStepWidth + kGap + kScrollLabelWidth + kPageWidth + kSmoothWidth + kGap +
                                      kBackToCursorWidth + kGap + kInfoWidth;
    // The message gets whatever is left, at least kMessageMinWidth. The network button (shown only for a saved
    // score on a network path) is placed in the same slot, from the right; the message gets what remains of it.
    static constexpr int kRow2Width = kExpandWidth + kFollowWidth + kGap + kSetBarWidth + kGap + kBarLabelWidth +
                                      kBarFieldWidth + kGap + kApplyWidth + kGap + kMessageMinWidth;
    /** The narrowest width at which both rows fit. */
    static constexpr int kMinWidth = kRow1Width > kRow2Width ? kRow1Width : kRow2Width;

    explicit ControlPanel(const ScoreFonts& fonts);

    std::function<void()> onOpenRequested;
    /** The user asked to load the score named by a restored network path. */
    std::function<void()> onLoadFromNetwork;
    std::function<void()> onSetCurrentBarAsOne;
    /** Called with the DAW bar number the user typed. */
    std::function<void(int)> onApplyBarNumber;
    std::function<void(bool)> onExpandRepeatsChanged;
    std::function<void(bool)> onFollowChanged;
    std::function<void(core::AutoScrollMode)> onScrollModeChanged;
    std::function<void()> onBackToCursor;
    std::function<void(bool)> onInfoToggled;
    /** The user chose a track (an index into the list given to setTracks, always a selectable one). */
    std::function<void(int)> onTrackSelected;
    /** The user chose a zoom (a step of core::kZoomPercentSteps) with the buttons or the list. */
    std::function<void(double)> onZoomSelected;

    /** Programmatic updates; they never call the callbacks. */
    void setExpandRepeats(bool enabled);
    void setFollow(bool enabled);
    void setScrollMode(core::AutoScrollMode mode);
    /**
     * The tracks of the score and the index of the one that is shown (-1: none). No tracks disables the track
     * button ("No score", or "No tracks" when `hasScore` is true). A change of the list closes the track menu if
     * it is open (what it offers is out of date) and drops a choice that was made in it just before.
     */
    void setTracks(std::vector<TrackChoice> choices, int current, bool hasScore);
    /** The zoom that is shown; enables and disables [-] and [+] at the ends of the range. */
    void setZoom(double zoom);
    /** Shows the "Back to cursor" button while auto-scroll is suspended. */
    void setBackToCursorVisible(bool visible);
    void setInfoShown(bool shown);
    /** Sets the number field unless the user is editing it right now. */
    void setBarNumberText(const juce::String& text);
    /** Shows or hides the "Load from network" button. */
    void setNetworkLoadVisible(bool visible);
    /** A short message about the last action (e.g. "Score bar 1 = DAW bar 5"). */
    void setFeedback(const juce::String& text, bool isError);

    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    void applyBarNumber();
    void showTrackMenu();
    void showZoomMenu();
    void stepZoom(int direction);
    void updateTrackButton();

    DropDownButton trackButton;
    juce::TextButton openButton{"Open..."};
    juce::TextButton zoomOutButton{"-"};
    juce::TextButton zoomValueButton{"100%"};
    juce::TextButton zoomInButton{"+"};
    juce::TextButton setCurrentBarButton{"Set current DAW bar as bar 1"};
    juce::TextButton loadNetworkButton{"Load from network"};
    juce::Label barNumberLabel;
    juce::TextEditor barNumberField;
    juce::TextButton applyButton{"Apply"};
    juce::ToggleButton expandRepeatsToggle{"Expand repeats"};
    juce::ToggleButton followToggle{"Follow"};
    juce::Label scrollLabel;
    juce::TextButton pageScrollButton{"Page"};
    juce::TextButton smoothScrollButton{"Smooth"};
    juce::TextButton backToCursorButton{"Back to cursor"};
    juce::TextButton infoButton{"Info"};
    juce::Label feedbackLabel;

    std::vector<TrackChoice> tracks;
    int currentTrack = -1;
    bool hasScore = false;
    // The track menu: open now, and the number of the list it was made from (a pick from an older list is ignored).
    bool trackMenuOpen = false;
    unsigned trackListGeneration = 0;
    double zoom = 1.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlPanel)
};

} // namespace tss::ui
