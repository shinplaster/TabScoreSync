// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutSettings.h"
#include "core/layout/ScrollPolicy.h"
#include "core/sync/StandaloneSettings.h"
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
 * A compact toggle button with a drawn face (Phase 4c): the text "TAB", the treble clef of the music font, or a
 * pin. It clicks like a toggle (the owner sees the new state in onClick) and is shown pressed while on.
 */
class GlyphToggleButton final : public juce::Button
{
public:
    enum class Face
    {
        TabText,
        TrebleClef,
        Pin
    };

    GlyphToggleButton(Face faceToDraw, const ScoreFonts& fontsToUse);

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

private:
    Face face;
    const ScoreFonts& fonts;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GlyphToggleButton)
};

/** A button that draws a transport symbol (skip to start, play, pause) itself, so that no font needs these glyphs. */
class TransportIconButton final : public juce::Button
{
public:
    enum class Icon
    {
        Start,
        Play,
        Pause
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
 * The toolbar, two compact rows.
 *  - Row 1 (view): Open, the track menu, the notation toggles ([TAB] and the treble clef: one on = that notation
 *    only, both on = both; the last one on cannot be turned off), zoom ([-], the percentage that opens a list, [+]), the layout
 *    (View: Page / Row) and, while the row is chosen, the toggle that pins its header, the auto-scroll
 *    mode (Scroll: Page / Smooth), Back to cursor (only while auto-scroll is suspended), and the Info toggle
 *    that shows the diagnostics panel.
 *  - Row 2 (sync): Expand repeats, Follow, Embed score in project, the sync anchor (button and DAW bar number
 *    field), the display offset ("Offset [ +0 ] ms [-][+]": a whole number of milliseconds, signed; [-] and [+]
 *    step by 5 ms, by 1 ms with Shift held; limited to +-2000 ms), a message about the last action, and the
 *    "Load from network" button (only for a saved score on a network path).
 *
 * None of the buttons or toggles takes keyboard focus. The bar number field and the offset field have to, while
 * the user types; they give the focus away again on Return, Escape and (the bar number field) Apply. The offset
 * field commits what was typed on Return, when it loses the focus (a click elsewhere) and when [-] or [+] is
 * clicked (at once, before the step); Escape drops what was typed. Because a click on a
 * non-focusable component does not move the focus, every button and toggle releases the focus in its
 * onClick, and a click on the blank part of the panel does the same (NFR-8). The pop-up menus (track, zoom)
 * are JUCE PopupMenus, whose windows never take the keyboard focus.
 *
 * The standalone app (`standaloneMode`) has a different row 2, because it has no host transport and no anchor:
 * [Start] [Play/Pause] Tempo: [Score|Manual] [BPM] x[rate field and list], then Expand repeats, Follow and the
 * message. The anchor controls, the display offset (no host latency to make up for) and "Load from network" are
 * hidden. The BPM and rate fields take the keyboard focus while the user types, like the bar number field, and
 * give it back on Return, Escape or a click elsewhere.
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
    static constexpr int kViewLabelWidth = 36;
    static constexpr int kViewPageWidth = 48;
    static constexpr int kViewRowWidth = 44;
    static constexpr int kNotationButtonWidth = 30; // [TAB] and [treble clef]: two buttons side by side
    static constexpr int kPinHeaderWidth = 28;      // the pin icon: a toggle, shown only for the row layout
    static constexpr int kScrollLabelWidth = 48;
    static constexpr int kPageWidth = 56;
    static constexpr int kSmoothWidth = 66;
    static constexpr int kBackToCursorWidth = 124;
    static constexpr int kInfoWidth = 60;
    static constexpr int kExpandWidth = 130;
    static constexpr int kFollowWidth = 80;
    static constexpr int kEmbedWidth = 172; // "Embed score in project" (plugin build only)
    static constexpr int kSetBarWidth = 224;
    static constexpr int kBarLabelWidth = 68;
    static constexpr int kBarFieldWidth = 52; // the same width as the offset field: the two number fields of row 2 match
    static constexpr int kApplyWidth = 60;
    static constexpr int kNetworkWidth = 130; // "Load from network"
    static constexpr int kSaveVersionWidth = 112; // "Save in project"
    // The display offset (plugin build only): "Offset [ +0 ] ms [-][+]".
    static constexpr int kOffsetLabelWidth = 44;
    static constexpr int kOffsetFieldWidth = kBarFieldWidth; // "-2000" fits
    static constexpr int kOffsetUnitWidth = 24;
    static constexpr int kOffsetStepWidth = 24; // [-] and [+]: two buttons side by side
    static constexpr int kOffsetWidth = kOffsetLabelWidth + kOffsetFieldWidth + kOffsetUnitWidth + 2 * kOffsetStepWidth;
    /** The step of [-] and [+] in milliseconds, and the step with Shift held. */
    static constexpr int kOffsetStepMs = 5;
    static constexpr int kOffsetFineStepMs = 1;
    // The standalone row 2.
    static constexpr int kStartWidth = 34;
    static constexpr int kPlayWidth = 40;
    static constexpr int kTempoLabelWidth = 48;
    static constexpr int kTempoScoreWidth = 54;
    static constexpr int kTempoManualWidth = 64;
    static constexpr int kBpmFieldWidth = 54;
    static constexpr int kBpmUnitWidth = 36;
    static constexpr int kRateLabelWidth = 16;
    static constexpr int kRateFieldWidth = 56;
    static constexpr int kRateMenuWidth = 24;
    /** The least room of the message of row 2 (the network button, rarely shown, takes over this slot). */
    static constexpr int kMessageMinWidth = 130;
    /** The message is hidden while the network button leaves it less than this. */
    static constexpr int kMessageShownMinWidth = 60;

    static constexpr int kRow1Width = kOpenWidth + kGap + kTrackWidth + kGap + 2 * kNotationButtonWidth + kGap +
                                      kZoomStepWidth + kZoomValueWidth + kZoomStepWidth + kGap + kViewLabelWidth +
                                      kViewPageWidth + kViewRowWidth + kGap + kPinHeaderWidth + kGap + kScrollLabelWidth +
                                      kPageWidth + kSmoothWidth + kGap + kBackToCursorWidth + kGap + kInfoWidth;
    // The message gets whatever is left, at least kMessageMinWidth. The network button (shown only for a saved
    // score on a network path) is placed in the same slot, from the right; the message gets what remains of it.
    static constexpr int kRow2Width = kExpandWidth + kFollowWidth + kEmbedWidth + kGap + kSetBarWidth + kGap +
                                      kBarLabelWidth + kBarFieldWidth + kGap + kApplyWidth + kGap + kOffsetWidth + kGap +
                                      kMessageMinWidth;
    static_assert(kNetworkWidth <= kMessageMinWidth && kSaveVersionWidth <= kMessageMinWidth,
                  "each of the buttons that take the message's slot must fit the slot at the minimum width");
    static constexpr int kStandaloneMessageMinWidth = 150;
    static constexpr int kStandaloneRow2Width = kStartWidth + 4 + kPlayWidth + kGap + kTempoLabelWidth +
                                                kTempoScoreWidth + kTempoManualWidth + kGap + kBpmFieldWidth +
                                                kBpmUnitWidth + kGap + kRateLabelWidth + kRateFieldWidth +
                                                kRateMenuWidth + kGap + kExpandWidth + kFollowWidth + kGap +
                                                kStandaloneMessageMinWidth;
    /** The narrowest width at which both rows fit (the standalone row 2 is narrower than the plugin one). */
    static constexpr int kMinWidth = kRow1Width > kRow2Width ? kRow1Width : kRow2Width;
    static_assert(kRow1Width <= kRow2Width,
                  "row 1 (with the notation buttons, the View buttons and the pin toggle) must not raise the minimum "
                  "width");
    static_assert(kStandaloneRow2Width <= kMinWidth, "the standalone row 2 must fit the same minimum width");

    /** `standaloneMode` selects the row 2 of the standalone app (see above). */
    ControlPanel(const ScoreFonts& fonts, bool standaloneMode);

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
    /** The user chose a track (an index into the list given to setTracks, always a selectable one). */
    std::function<void(int)> onTrackSelected;
    /** The user chose a zoom (a step of core::kZoomPercentSteps) with the buttons or the list. */
    std::function<void(double)> onZoomSelected;
    // Standalone only.
    std::function<void()> onStartRequested;
    std::function<void()> onPlayPauseRequested;
    std::function<void(core::TempoMode)> onTempoModeChanged;
    /** A manual tempo that the user typed (already forced into [kMinManualBpm, kMaxManualBpm]). */
    std::function<void(double)> onManualBpmApplied;
    /** A rate that the user typed or chose (already forced into [kMinPlaybackRate, kMaxPlaybackRate]; 1.0 = 100%). */
    std::function<void(double)> onRateApplied;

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
     * Shows the notation of the current track on the toggles. `available` false (no score, or a track that is not
     * drawn as a staff, such as drums) disables both; [TAB] is then shown on.
     */
    void setNotation(core::NotationMode mode, bool available);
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
    /** Standalone: shows the play button as "pause" while playing. */
    void setPlaying(bool playing);
    /** Standalone: shows the tempo mode, manual tempo and rate (a field that the user is editing is left alone). */
    void setStandaloneSettings(const core::StandaloneSettings& settings);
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
    void setRateFieldText(const juce::String& text);
    void commitBpmField();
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

    DropDownButton trackButton;
    juce::TextButton openButton{"Open..."};
    juce::TextButton zoomOutButton{"-"};
    juce::TextButton zoomValueButton{"100%"};
    juce::TextButton zoomInButton{"+"};
    juce::TextButton setCurrentBarButton{"Set current DAW bar as bar 1"};
    juce::TextButton loadNetworkButton{"Load from network"};
    juce::TextButton saveVersionButton{"Save in project"};
    juce::Label barNumberLabel;
    NumberField barNumberField;
    juce::TextButton applyButton{"Apply"};
    juce::Label offsetLabel;
    NumberField offsetField;
    juce::Label offsetUnitLabel;
    juce::TextButton offsetMinusButton{"-"};
    juce::TextButton offsetPlusButton{"+"};
    juce::ToggleButton expandRepeatsToggle{"Expand repeats"};
    juce::ToggleButton followToggle{"Follow"};
    juce::ToggleButton embedToggle{"Embed score in project"};
    juce::Label viewLabel;
    juce::TextButton pageViewButton{"Page"};
    juce::TextButton rowViewButton{"Row"};
    GlyphToggleButton tabNotationButton;
    GlyphToggleButton staffNotationButton;
    GlyphToggleButton pinHeaderToggle;
    juce::Label scrollLabel;
    juce::TextButton pageScrollButton{"Page"};
    juce::TextButton smoothScrollButton{"Smooth"};
    juce::TextButton backToCursorButton{"Back to cursor"};
    juce::TextButton infoButton{"Info"};
    juce::Label feedbackLabel;

    // Standalone row 2.
    TransportIconButton startButton{TransportIconButton::Icon::Start};
    TransportIconButton playPauseButton{TransportIconButton::Icon::Play};
    juce::Label tempoLabel;
    juce::TextButton scoreTempoButton{"Score"};
    juce::TextButton manualTempoButton{"Manual"};
    NumberField bpmField;
    juce::Label bpmUnitLabel;
    juce::Label rateLabel;
    NumberField rateField;
    juce::ArrowButton rateMenuButton{"rate", 0.25f, juce::Colour(0xffc8c8d0)};

    // The text last written into the fields by the panel; a field is committed only when the user changed it.
    juce::String bpmShownText;
    juce::String rateShownText;
    juce::String offsetShownText;
    // The user changed the text of the offset field and it is not committed (or dropped) yet. While it is set the field
    // is not rewritten from outside, whether or not it still has the focus (a loss of focus commits late).
    bool offsetEditing = false;
    double displayOffsetMs = 0.0; // the offset that the panel stands at (what the callback last reported or was set to)

    const bool standaloneMode;
    core::StandaloneSettings standaloneSettings;
    bool networkLoadVisible = false;
    bool saveVersionVisible = false;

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
