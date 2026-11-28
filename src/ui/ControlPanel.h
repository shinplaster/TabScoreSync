// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutSettings.h"
#include "core/layout/ScrollPolicy.h"
#include "core/sync/MetronomeSettings.h"
#include "core/sync/StandaloneSettings.h"
#include "ui/ScoreFonts.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

namespace tss::ui
{

/**
 * One entry of the track list: the text to show (already made safe to display) and what the track allows. It describes
 * the score only; what the user chose (shown or not, in which notation) is a TrackShowState, which changes without the
 * list being rebuilt (a change of the list closes the open track menu).
 */
struct TrackChoice
{
    /** "N. name" with a 1-based N. */
    juce::String label;
    /** False for a track without a staff, which cannot be drawn: listed greyed out, never chosen. */
    bool selectable = true;
    /**
     * True for a track that can be shown as tablature; the others are standard notation only (the
     * TAB toggle is off and disabled).
     */
    bool canShowTab = false;

    bool operator==(const TrackChoice& other) const = default;
};

/** What the user chose for one track of the list: whether it is shown, and the notation it is drawn in. */
struct TrackShowState
{
    bool shown = false;
    core::NotationMode notation = core::NotationMode::Standard;

    bool operator==(const TrackShowState& other) const = default;
};

/**
 * A text field of the toolbar that starts editing only when the user clicks it (or reaches it with Tab).
 *
 * When the plug-in window is activated, for example by a click on a button of a window that was not active, JUCE gives
 * the keyboard focus to a component of its own choice (ComponentPeer::handleFocusGain: the one that had the focus when
 * the window lost it, or else the first one that wants the focus, which is a field of the toolbar). That put the caret
 * into the DAW bar number field on a click on [+] or [-]. Such a focus (cause focusChangedDirectly; the panel never
 * gives a field the focus itself) is handed back at once, so the host keeps its keys (NFR-8).
 */
class NumberField final : public juce::TextEditor
{
public:
    void focusGained(FocusChangeType cause) override;

    /**
     * Draws the frame (outlineColourId) while the field is disabled too. The look and feel leaves the frame of a
     * disabled field out; the BPM field keeps it, dimmed, while Tempo is Score. Off by default.
     */
    void setDrawsOutlineWhenDisabled(bool shouldDraw);
    void paintOverChildren(juce::Graphics& g) override;

private:
    bool outlineWhenDisabled = false;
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

    /**
     * A short text drawn after the button text, which is cut with the ellipsis instead of it (" +2" after a long track
     * name stays readable). Empty for none.
     */
    void setSuffix(const juce::String& newSuffix);

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

private:
    const ScoreFonts& fonts;
    juce::String suffix;
    // The widths of the texts as of the last paint (measuring shapes the text, so it is
    // done once per change of the text).
    juce::String measuredText;
    juce::String measuredSuffix;
    int measuredTextWidth = 0;
    int measuredSuffixWidth = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DropDownButton)
};

/**
 * A compact toggle button with a drawn face (Phase 4c): the TAB icon, the treble clef icon (both 14 x 14 toolbar icons,
 * the approved designs of 2026-11-29, also used by the rows of the track menu), or a pin. It clicks like a toggle (the
 * owner sees the new state in onClick) and is shown pressed while on.
 */
class GlyphToggleButton final : public juce::Button
{
public:
    enum class Face
    {
        Tab,
        Staff,
        Pin
    };

    explicit GlyphToggleButton(Face faceToDraw);

    /**
     * Shows the button in neither state ("mixed": several tracks that disagree): drawn off, dimmed, with an outline in
     * the colour of the on state. The toggle state itself is up to the owner (it keeps it off).
     */
    void setIndeterminate(bool shouldBeIndeterminate);

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

private:
    Face face;
    bool indeterminate = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GlyphToggleButton)
};

/**
 * A button that draws a transport symbol (skip to start, play, pause, repeat) itself, so that no font needs these
 * glyphs. As a toggle (setClickingTogglesState) it shows the on state with the "on" colour of a text button behind a
 * white symbol; the symbol itself does not change.
 */
class TransportIconButton final : public juce::Button
{
public:
    enum class Icon
    {
        Start,
        Play,
        Pause,
        Repeat
    };

    explicit TransportIconButton(Icon initialIcon);

    void setIcon(Icon newIcon);
    Icon getIcon() const noexcept
    {
        return icon;
    }

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

private:
    Icon icon;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TransportIconButton)
};

/**
 * A toolbar button that shows a 14 x 14 monochrome icon instead of a text (the approved toolbar icons, 2026-11-28 and
 * 2026-11-29). The shapes are the path data of the SVG files, parsed in code (no image files), each path element with
 * the fill rule of its SVG element. Drawn like the transport buttons: the button text colour, white on the "on" colour
 * while toggled on, 50% while disabled. The shape does not change with the state. The accessible name and the tooltip
 * are the owner's to set.
 */
class ToolbarIconButton final : public juce::Button
{
public:
    enum class Icon
    {
        Open,
        ZoomOut,
        ZoomIn,
        ViewPage,
        ViewRow,
        Info,
        Click,
        CountIn,
        Tab,           // the notation toggles (GlyphToggleButton)
        Staff,
        Practice,      // with its text (IconTextButton)
        ExpandRepeats,
        ScrollPage,
        ScrollSmooth,
        TempoScore,
        TempoManual,
        Follow,  // the plugin row 2
        Embed,
        SetBar1, // with its text (IconTextButton)
        Apply,
        DarkScore // keep last: the cache of the parsed paths is sized by it
    };

    ToolbarIconButton(Icon iconToDraw, const juce::String& accessibleName);

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

private:
    Icon icon;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ToolbarIconButton)
};

/**
 * A toolbar button that shows a 14 x 14 icon (one of ToolbarIconButton::Icon) followed by its text, the two centred
 * together: Practice (standalone) and Set bar 1 (plugin). A text button otherwise: the look and feel's background
 * and text font and colours (the icon takes the text colour), 50% while disabled. widthFor() gives the width such a button needs.
 */
class IconTextButton final : public juce::TextButton
{
public:
    IconTextButton(ToolbarIconButton::Icon iconToDraw, const juce::String& text);

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    /** The room between the icon and the text, and between the button's edges and the two of them (at least). */
    static constexpr int kIconTextGap = 5;
    static constexpr int kPadding = 8;
    static constexpr int kIconSize = 14;
    /** The width of such a button whose text is `textWidth` pixels wide. */
    static constexpr int widthFor(int textWidth)
    {
        return 2 * kPadding + kIconSize + kIconTextGap + textWidth;
    }

private:
    ToolbarIconButton::Icon icon;
    // The width of the text as of the last paint (measuring shapes the text, so it is done once per change).
    juce::String measuredText;
    float measuredFontHeight = 0.0f;
    int measuredTextWidth = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(IconTextButton)
};

/**
 * A loudspeaker drawn in code (no image), beside the click volume slider so that it reads as a volume control. The
 * number of sound waves follows the level (0 to 3; a cross at 0 = silent). Dimmed while the click is off. It only ever
 * draws: no mouse clicks, no keyboard focus.
 */
class VolumeIcon final : public juce::Component
{
public:
    VolumeIcon();

    /** `level` in [0, 1] (the slider position); `active` = the click is on. Repaints only on a change. */
    void setState(double level, bool active);

    void paint(juce::Graphics& g) override;

private:
    int waves = 0; // 0 = silent (a cross)
    bool active = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VolumeIcon)
};

/**
 * The toolbar, two compact rows.
 *  - Row 1 (view): Open (an icon), the track menu (a checklist, see below), the notation toggles (the TAB and treble
 *    clef icons: one on = that notation only, both on = both; the last one on cannot be turned off; with several tracks
 *    they act on all the shown tracks that can show tablature, and show neither state while those disagree), zoom ([-],
 *    the percentage that opens a list, [+]; icons), the layout (Page / Row, two icons) and, while the row is chosen,
 *    the toggle that pins its header, the auto-scroll mode (Scroll: Page / Smooth, two icons), Back to cursor (only
 *    while auto-scroll is suspended), and the Info toggle (an icon) that shows the diagnostics panel.
 *  - Row 2 (sync): three icon toggles, Expand repeats, Follow and Embed score in project; the sync anchor ("Set bar 1"
 *    with an icon, the DAW bar number field and Apply, a check mark), the display offset ("Offset [ +0 ] ms [-][+]": a
 *    whole number of milliseconds, signed; [-] and [+], the zoom icons, step by 5 ms, by 1 ms with Shift held; limited
 *    to +-2000 ms), a message about the last action, and the "Load from network" button (only for a saved score on a
 *    network path); at the right end, the dark score toggle (a moon).
 *
 * None of the buttons or toggles takes keyboard focus. The bar number field and the offset field have to, while
 * the user types; they give the focus away again on Return, Escape and (the bar number field) Apply. The offset
 * field commits what was typed on Return, when it loses the focus (a click elsewhere) and when [-] or [+] is
 * clicked (at once, before the step); Escape drops what was typed. Because a click on a
 * non-focusable component does not move the focus, every button and toggle releases the focus in its
 * onClick, and a click on the blank part of the panel does the same (NFR-8). The pop-up menus (track, zoom)
 * are JUCE PopupMenus, whose windows never take the keyboard focus.
 *
 * The track menu is a checklist (Phase 6b): one row per track with a check box, the name, and its own TAB and treble
 * clef toggles (the same icons as the toolbar's). The rows are custom menu components that are not triggered by a
 * click, so the menu stays open while the user ticks tracks and chooses notations; each change is reported at once
 * (onTrackToggled, onTrackNotationChanged) and the editor answers with setTracks(), which updates the open rows. A
 * click on a name shows that track only (onTrackSelected) and closes the menu. The last shown track cannot be
 * unticked; at core::kMaxShownTracks shown tracks the other rows are disabled; tracks that cannot be drawn are listed
 * and disabled.
 *
 * The standalone app (`standaloneMode`) has a different row 2, because it has no host transport and no anchor:
 * [Start] [Play/Pause] [Repeat] Tempo: [Score|Manual] (two icons) [BPM] x[rate field and list] [Count-in] [Click] and
 * the click volume, then Expand repeats (an icon toggle), the message and the dark score toggle. It has no Follow
 * toggle: the app always follows its own playback. The anchor controls, the display offset (no host latency to make
 * up for) and "Load from network" are hidden. The BPM and rate fields take the keyboard focus while the user types,
 * like the bar number field, and give it back on Return, Escape or a click elsewhere.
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
    static constexpr int kOpenWidth = 34; // the icon buttons of the toolbar are 34 px wide
    static constexpr int kTrackWidth = 190;
    static constexpr int kZoomStepWidth = 30;
    static constexpr int kZoomValueWidth = 56;
    static constexpr int kViewPageWidth = 34;
    static constexpr int kViewRowWidth = 34;
    static constexpr int kNotationButtonWidth = 30; // the TAB and treble clef icons: two buttons side by side
    static constexpr int kPinHeaderWidth = 28;      // the pin icon: a toggle, shown only for the row layout
    // Scroll: Page / Smooth are two icons after the label "Scroll" (and Tempo: Score / Manual after "Tempo").
    static constexpr int kScrollLabelWidth = 48;
    static constexpr int kPageWidth = 34;
    static constexpr int kSmoothWidth = 34;
    static constexpr int kBackToCursorWidth = 124;
    static constexpr int kInfoWidth = 34;
    /**
     * Standalone only, left of Info: the gauge icon and "Practice" (about 51 px wide in the button font, 16 px, on
     * Windows), with room to spare for a font that measures wider.
     */
    static constexpr int kPracticeWidth = IconTextButton::widthFor(62);
    static constexpr int kExpandWidth = 34; // the Expand repeats toggle (an icon)
    // The plugin row 2 starts with three toggles (icons, 4 px apart): Expand repeats, Follow, Embed score in project.
    static constexpr int kToggleGap = 4;
    static constexpr int kFollowWidth = 34;
    static constexpr int kEmbedWidth = 34; // plugin build only
    /** The flag icon and "Set bar 1" (about 60 px wide in the button font), with room to spare. */
    static constexpr int kSetBarWidth = IconTextButton::widthFor(68);
    static constexpr int kBarLabelWidth = 68;
    static constexpr int kBarFieldWidth = 52; // the same width as the offset field: the two number fields of row 2 match
    static constexpr int kApplyWidth = 34; // a check mark
    static constexpr int kNetworkWidth = 130; // "Load from network"
    static constexpr int kSaveVersionWidth = 112; // "Save in project"
    // The display offset (plugin build only): "Offset [ +0 ] ms [-][+]".
    static constexpr int kOffsetLabelWidth = 44;
    static constexpr int kOffsetFieldWidth = kBarFieldWidth; // "-2000" fits
    static constexpr int kOffsetUnitWidth = 24;
    static constexpr int kOffsetStepWidth = 24; // [-] and [+]: two buttons side by side (the zoom icons)
    static constexpr int kOffsetWidth = kOffsetLabelWidth + kOffsetFieldWidth + kOffsetUnitWidth + 2 * kOffsetStepWidth;
    /** The step of [-] and [+] in milliseconds, and the step with Shift held. */
    static constexpr int kOffsetStepMs = 5;
    static constexpr int kOffsetFineStepMs = 1;
    // The standalone row 2.
    static constexpr int kStartWidth = 34;
    static constexpr int kPlayWidth = 40;
    static constexpr int kRepeatWidth = 34; // the repeat toggle (an icon, like Start)
    static constexpr int kTempoLabelWidth = 48;
    static constexpr int kTempoScoreWidth = 34; // Score and Manual: two icons
    static constexpr int kTempoManualWidth = 34;
    static constexpr int kBpmFieldWidth = 54;
    static constexpr int kBpmUnitWidth = 36;
    static constexpr int kRateLabelWidth = 16;
    static constexpr int kRateFieldWidth = 56;
    static constexpr int kRateMenuWidth = 24;
    /** The count-in toggle, left of the click (an icon; the same setting as the Count-in check box of the practice panel). */
    static constexpr int kCountInWidth = 34;
    /** The metronome (Phase 6d): the click toggle (an icon), a loudspeaker icon, the volume slider and its value ("70%"). */
    static constexpr int kClickWidth = 34;
    static constexpr int kVolumeIconWidth = 18;
    static constexpr int kVolumeWidth = 80;
    static constexpr int kVolumeValueWidth = 38;
    /** The least room of the message of row 2 (the network button, rarely shown, takes over this slot). */
    static constexpr int kMessageMinWidth = 130;
    /** The message is hidden while the network button leaves it less than this. */
    static constexpr int kMessageShownMinWidth = 60;
    /** The dark score toggle (the moon) at the right end of row 2, in both builds (after a gap). */
    static constexpr int kDarkWidth = 34;

    static constexpr int kRow1Width = kOpenWidth + kGap + kTrackWidth + kGap + 2 * kNotationButtonWidth + kGap +
                                      kZoomStepWidth + kZoomValueWidth + kZoomStepWidth + kGap + kViewPageWidth +
                                      kViewRowWidth + kGap + kPinHeaderWidth + kGap + kScrollLabelWidth +
                                      kPageWidth + kSmoothWidth + kGap + kBackToCursorWidth + kGap + kInfoWidth;
    /** Row 1 of the standalone app: the Practice toggle before Info. */
    static constexpr int kStandaloneRow1Width = kRow1Width + kPracticeWidth + kGap;
    // The message gets whatever is left, at least kMessageMinWidth. The network button (shown only for a saved
    // score on a network path) is placed in the same slot, from the right; the message gets what remains of it. The
    // dark score toggle is at the right end.
    static constexpr int kRow2Width = kExpandWidth + kToggleGap + kFollowWidth + kToggleGap + kEmbedWidth + kGap +
                                      kSetBarWidth + kGap + kBarLabelWidth + kBarFieldWidth + kGap + kApplyWidth + kGap +
                                      kOffsetWidth + kGap + kMessageMinWidth + kGap + kDarkWidth;
    static_assert(kNetworkWidth <= kMessageMinWidth && kSaveVersionWidth <= kMessageMinWidth,
                  "each of the buttons that take the message's slot must fit the slot at the minimum width");
    static constexpr int kStandaloneMessageMinWidth = 150;
    // The standalone app has no Follow toggle (it always follows its own playback).
    static constexpr int kStandaloneRow2Width =
        kStartWidth + 4 + kPlayWidth + 4 + kRepeatWidth + kGap + kTempoLabelWidth + kTempoScoreWidth + kTempoManualWidth +
        kGap + kBpmFieldWidth + kBpmUnitWidth + kGap + kRateLabelWidth + kRateFieldWidth + kRateMenuWidth + kGap +
        kCountInWidth + 4 + kClickWidth + 4 + kVolumeIconWidth + kVolumeWidth + kVolumeValueWidth + kGap + kExpandWidth +
        kGap + kStandaloneMessageMinWidth + kGap + kDarkWidth;
    /**
     * The narrowest width of the panel. It stays where it was before the toolbar got its icons (1124 px, a window of
     * 1148 px): every row fits it.
     */
    static constexpr int kMinWidth = 1124;
    static_assert(kRow1Width <= kMinWidth, "row 1 must fit the minimum width");
    static_assert(kRow2Width <= kMinWidth, "the plugin row 2 must fit the minimum width");
    static_assert(kStandaloneRow2Width <= kMinWidth, "the standalone row 2 must fit the same minimum width");
    static_assert(kStandaloneRow1Width <= kMinWidth, "the standalone row 1 must fit the same minimum width");

    /** `standaloneMode` selects the row 2 of the standalone app (see above). */
    ControlPanel(const ScoreFonts& fontsToUse, bool standaloneMode);
    /**
     * Closes the track menu if it is open: the menu is a window of its own and its rows use the fonts of the editor.
     */
    ~ControlPanel() override;

    std::function<void()> onOpenRequested;
    /** The user asked to load the score named by a restored network path. */
    std::function<void()> onLoadFromNetwork;
    /** The user pressed "Save in project" (copy the shown score into the DAW project; plugin build only). */
    std::function<void()> onSaveVersion;
    std::function<void()> onSetCurrentBarAsOne;
    /** Called with the DAW bar number the user typed. */
    std::function<void(int)> onApplyBarNumber;
    std::function<void(bool)> onExpandRepeatsChanged;
    std::function<void(bool)> onFollowChanged;
    /** The user switched "Embed score in project" (plugin build only). */
    std::function<void(bool)> onEmbedChanged;
    /**
     * The user changed the display offset (plugin build only): the new value in milliseconds, a whole number
     * within +-core::kMaxStateDisplayOffsetMs. Called only when the value differs from the one shown.
     */
    std::function<void(double)> onDisplayOffsetChanged;
    std::function<void(core::AutoScrollMode)> onScrollModeChanged;
    /** The user chose the page or the row layout. */
    std::function<void(core::LayoutMode)> onLayoutModeChanged;
    /** The user switched "Pin header" (row layout only). */
    std::function<void(bool)> onPinHeaderChanged;
    /**
     * The user changed the notation toggles of the shown track: the mode that they now stand for (Tab, Standard or
     * Both).
     */
    std::function<void(core::NotationMode)> onNotationChanged;
    std::function<void()> onBackToCursor;
    std::function<void(bool)> onInfoToggled;
    /** Standalone: the Practice toggle (shows or hides the practice panel). */
    std::function<void(bool)> onPracticeToggled;
    /**
     * The user clicked the name of a track: show that track only (an index into the list given to
     * setTracks, always a selectable one).
     */
    std::function<void(int)> onTrackSelected;
    /** The user ticked (true) or unticked a track (an index into the list, always a selectable one). */
    std::function<void(int, bool)> onTrackToggled;
    /**
     * The user chose a notation for one track with the toggles of its row (an index into the list,
     * a track that can show tablature).
     */
    std::function<void(int, core::NotationMode)> onTrackNotationChanged;
    /** The user chose a zoom (a step of core::kZoomPercentSteps) with the buttons or the list. */
    std::function<void(double)> onZoomSelected;
    // Standalone only.
    std::function<void()> onStartRequested;
    std::function<void()> onPlayPauseRequested;
    /** The user switched repeat playback with the toolbar toggle (the new state). */
    std::function<void(bool)> onRepeatToggled;
    /** The user switched the count-in with the toolbar toggle (the new state). */
    std::function<void(bool)> onCountInToggled;
    /** Both builds: the user switched the dark score with the moon toggle (the new state). */
    std::function<void(bool)> onDarkScoreToggled;
    std::function<void(core::TempoMode)> onTempoModeChanged;
    /** A manual tempo that the user typed (already forced into [kMinManualBpm, kMaxManualBpm]). */
    std::function<void(double)> onManualBpmApplied;
    /** A rate that the user typed or chose (already forced into [kMinPlaybackRate, kMaxPlaybackRate]; 1.0 = 100%). */
    std::function<void(double)> onRateApplied;
    /** The user switched the metronome or moved the volume (the whole setting, the volume already in [0, 1]). */
    std::function<void(const core::MetronomeSettings&)> onMetronomeChanged;

    /** Programmatic updates; they never call the callbacks. */
    void setExpandRepeats(bool enabled);
    void setFollow(bool enabled);
    void setEmbedEnabled(bool enabled);
    /**
     * Shows the display offset in milliseconds (forced into the range and rounded to a whole number for the field).
     * The field is left alone while the user is editing it; the value is taken over once the user is done.
     */
    void setDisplayOffset(double milliseconds);
    void setScrollMode(core::AutoScrollMode mode);
    /** Shows the layout and whether the header is pinned; the pin toggle is shown only for the row layout. */
    void setLayoutMode(core::LayoutMode mode);
    void setPinHeader(bool pinned);
    /**
     * Shows the notation of the shown tracks on the toggles. `available` false (no score, or no shown track that can
     * show tablature) disables both. `mixed` (the tracks disagree) shows both in neither state; clicking one then sets
     * that notation for all of them (the owner is told through onNotationChanged as usual).
     */
    void setNotation(core::NotationMode mode, bool available, bool mixed = false);
    /**
     * The tracks of the score and what the user chose for each (`states` has one entry per choice; a missing one counts
     * as not shown). No tracks disables the track button ("No score", or "No tracks" when `hasScore` is true). A change
     * of the LIST closes the track menu if it is open (what it offers is out of date); a change of `states` alone
     * updates the rows of an open menu.
     */
    void setTracks(std::vector<TrackChoice> choices, std::vector<TrackShowState> states, bool hasScore);
    /**
     * One row of the track list for track `index` of the list given to setTracks (null for an index that is not in it):
     * the component that the track menu is made of. Public so that the developer tool can draw it.
     */
    std::unique_ptr<juce::PopupMenu::CustomComponent> createTrackRow(int index);
    /** The zoom that is shown; enables and disables [-] and [+] at the ends of the range. */
    void setZoom(double zoom);
    /** Shows the "Back to cursor" button while auto-scroll is suspended. */
    void setBackToCursorVisible(bool visible);
    void setInfoShown(bool shown);
    /** Standalone: shows whether the practice panel is open. */
    void setPracticeShown(bool shown);
    /** Sets the number field unless the user is editing it right now. */
    void setBarNumberText(const juce::String& text);
    /** Standalone: shows the play button as "pause" while playing. */
    void setPlaying(bool playing);
    /** Standalone: shows whether repeat playback is on. */
    void setRepeat(bool enabled);
    /** Standalone: shows whether the count-in is on. */
    void setCountIn(bool enabled);
    /** Shows whether the score is drawn on dark paper. */
    void setDarkScore(bool enabled);
    /**
     * Standalone, after the trial (core::license::practiceLocked): the toolbar's practice toggles are dimmed and refuse
     * clicks, with a tooltip that says why; the Practice button stays usable (it opens the card that explains the lock)
     * with its own tooltip. Every toolbar control of a practice feature (Repeat, and the Count-in toggle) is greyed
     * here.
     */
    void setPracticeLocked(bool locked);
    /** Standalone: the Practice button, under which the editor shows the card of the practice lock. */
    juce::Component& getPracticeButton() noexcept
    {
        return practiceButton;
    }
    /** Standalone: shows the tempo mode, manual tempo and rate (a field that the user is editing is left alone). */
    void setStandaloneSettings(const core::StandaloneSettings& settings);
    /**
     * Standalone: while the speed trainer controls the speed (`trainerRate` set), the rate field only shows it (no
     * typing, no list, a blue frame and a tooltip that says so); empty gives the field back with the user's rate.
     */
    void setTrainerRate(std::optional<double> trainerRate);
    /** Standalone: shows the metronome switch and volume (the slider is left alone while the user drags it). */
    void setMetronomeSettings(const core::MetronomeSettings& settings);
    /** Shows or hides the "Load from network" button (never shown in the standalone app). */
    void setNetworkLoadVisible(bool visible);
    /** Shows or hides "Save in project" (never shown in the standalone app). */
    void setSaveVersionVisible(bool visible);
    /** A short message about the last action (e.g. "Score bar 1 = DAW bar 5"). */
    void setFeedback(const juce::String& text, bool isError);

    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    void applyBarNumber();
    void setBpmFieldText(const juce::String& text);
    /** Shows the slider position in the value label and the icon (after any change of the switch or the volume). */
    void updateVolumeReadout();
    void setRateFieldText(const juce::String& text);
    void commitBpmField();
    /** The number field whose complaint the message shows (a bad or a clamped value), if any. */
    enum class FeedbackField
    {
        None,
        Bpm,
        Rate,
        Offset
    };
    /** Shows a message about what was typed into `field`. */
    void setFieldFeedback(FeedbackField field, const juce::String& text, bool isError);
    /** Removes the message if it is `field`'s (the user has since entered a good value there). */
    void clearFieldFeedback(FeedbackField field);
    void commitRateField();
    void setOffsetFieldText(const juce::String& text);
    /** Commits what the user typed in the offset field (if anything); safe to call at any time, any number of times. */
    void commitOffsetField();
    /** Applies a new offset (already a whole number in range): shows it and calls the callback if it changed. */
    void applyDisplayOffset(double milliseconds);
    void stepDisplayOffset(int direction);
    void showRateMenu();
    void updateRowVisibility();
    void showTrackMenu();
    void showZoomMenu();
    void stepZoom(int direction);
    void updateTrackButton();
    void notationButtonClicked(GlyphToggleButton& clicked);
    /** Brings the rows of the open track menu up to date with `tracks` and `trackStates`. */
    void refreshTrackRows();
    /**
     * Closes the open track menu (and only that menu) if there is one: its rows draw
     * with the fonts that the editor owns.
     */
    void dismissTrackMenu();
    /** The state of track `index` of the list (not shown when it has none). */
    TrackShowState trackStateAt(std::size_t index) const;
    std::size_t shownTrackCount() const;

    class TrackRow;

    DropDownButton trackButton;
    ToolbarIconButton openButton{ToolbarIconButton::Icon::Open, "Open"};
    ToolbarIconButton zoomOutButton{ToolbarIconButton::Icon::ZoomOut, "Zoom out"};
    juce::TextButton zoomValueButton{"100%"};
    ToolbarIconButton zoomInButton{ToolbarIconButton::Icon::ZoomIn, "Zoom in"};
    IconTextButton setCurrentBarButton{ToolbarIconButton::Icon::SetBar1, "Set bar 1"};
    juce::TextButton loadNetworkButton{"Load from network"};
    juce::TextButton saveVersionButton{"Save in project"};
    juce::Label barNumberLabel;
    NumberField barNumberField;
    ToolbarIconButton applyButton{ToolbarIconButton::Icon::Apply, "Apply"};
    juce::Label offsetLabel;
    NumberField offsetField;
    juce::Label offsetUnitLabel;
    ToolbarIconButton offsetMinusButton{ToolbarIconButton::Icon::ZoomOut, "Offset minus"};
    ToolbarIconButton offsetPlusButton{ToolbarIconButton::Icon::ZoomIn, "Offset plus"};
    ToolbarIconButton expandRepeatsButton{ToolbarIconButton::Icon::ExpandRepeats, "Expand repeats"};
    ToolbarIconButton followToggle{ToolbarIconButton::Icon::Follow, "Follow"};
    ToolbarIconButton embedToggle{ToolbarIconButton::Icon::Embed, "Embed score in project"};
    ToolbarIconButton pageViewButton{ToolbarIconButton::Icon::ViewPage, "View: Page"};
    ToolbarIconButton rowViewButton{ToolbarIconButton::Icon::ViewRow, "View: Row"};
    GlyphToggleButton tabNotationButton;
    GlyphToggleButton staffNotationButton;
    GlyphToggleButton pinHeaderToggle;
    juce::Label scrollLabel;
    ToolbarIconButton pageScrollButton{ToolbarIconButton::Icon::ScrollPage, "Scroll: Page"};
    ToolbarIconButton smoothScrollButton{ToolbarIconButton::Icon::ScrollSmooth, "Scroll: Smooth"};
    juce::TextButton backToCursorButton{"Back to cursor"};
    ToolbarIconButton infoButton{ToolbarIconButton::Icon::Info, "Info"};
    bool practiceLocked = false;
    IconTextButton practiceButton{ToolbarIconButton::Icon::Practice, "Practice"}; // standalone only, left of Info
    juce::Label feedbackLabel;

    // Standalone row 2.
    TransportIconButton startButton{TransportIconButton::Icon::Start};
    TransportIconButton playPauseButton{TransportIconButton::Icon::Play};
    TransportIconButton repeatButton{TransportIconButton::Icon::Repeat};
    juce::Label tempoLabel;
    ToolbarIconButton scoreTempoButton{ToolbarIconButton::Icon::TempoScore, "Tempo: Score"};
    ToolbarIconButton manualTempoButton{ToolbarIconButton::Icon::TempoManual, "Tempo: Manual"};
    NumberField bpmField;
    juce::Label bpmUnitLabel;
    juce::Label rateLabel;
    NumberField rateField;
    juce::ArrowButton rateMenuButton{"rate", 0.25f, juce::Colour(0xffc8c8d0)};
    ToolbarIconButton countInButton{ToolbarIconButton::Icon::CountIn, "Count-in"};
    ToolbarIconButton metronomeButton{ToolbarIconButton::Icon::Click, "Click"};
    ToolbarIconButton darkScoreButton{ToolbarIconButton::Icon::DarkScore, "Dark score"}; // both builds
    VolumeIcon volumeIcon;
    juce::Slider volumeSlider{juce::Slider::LinearHorizontal, juce::Slider::NoTextBox};
    juce::Label volumeValueLabel; // always shows the slider position ("70%"); a bubble shows it too while dragging

    // The text last written into the fields by the panel; a field is committed only when the user changed it.
    juce::String bpmShownText;
    juce::String rateShownText;
    juce::String offsetShownText;
    // The user changed the text of the offset field and it is not committed (or dropped) yet. While it is set the field
    // is not rewritten from outside, whether or not it still has the focus (a loss of focus commits late).
    bool offsetEditing = false;
    FeedbackField feedbackField = FeedbackField::None; // whose message the feedback label shows
    double displayOffsetMs = 0.0; // the offset that the panel stands at (what the callback last reported or was set to)
    std::optional<double> trainerRateShown; // the speed trainer controls the rate (see setTrainerRate)

    const bool standaloneMode;
    core::StandaloneSettings standaloneSettings;
    bool networkLoadVisible = false;
    bool saveVersionVisible = false;

    const ScoreFonts& fonts;
    std::vector<TrackChoice> tracks;
    std::vector<TrackShowState> trackStates;
    bool hasScore = false;
    // The track menu: open now, and the rows that it shows (to update them when the choice changes).
    bool trackMenuOpen = false;
    // The number of the menu that was opened last: the callback of an older menu is ignored.
    unsigned trackMenuGeneration = 0;
    std::vector<juce::Component::SafePointer<juce::Component>> trackRows;
    double zoom = 1.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlPanel)
};

} // namespace tss::ui
