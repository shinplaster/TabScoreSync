// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

namespace tss::ui
{

/** How a line of text is coloured. */
enum class Tone
{
    Neutral,
    Good,
    Warning,
    Error
};

/** Colour used for a tone on the dark background. */
inline juce::Colour toneColour(Tone tone)
{
    switch (tone)
    {
    case Tone::Good:
        return juce::Colour(0xff5fd38d);
    case Tone::Warning:
        return juce::Colour(0xffe8b04a);
    case Tone::Error:
        return juce::Colour(0xffff6b6b);
    case Tone::Neutral:
        break;
    }
    return juce::Colour(0xffc8c8d0);
}

/** Everything the big position readout shows. The editor rebuilds it every frame and only hands it
    to the component when it changed, so nothing is repainted needlessly. */
struct PositionModel
{
    juce::String bar;
    juce::String beat;
    juce::String pass;
    juce::String entry;
    /** Current tempo ("120.0 BPM", "90.0 BPM (x0.75)") of the standalone transport; empty in the plugin build. */
    juce::String tempo;
    juce::String status;
    Tone statusTone = Tone::Neutral;
    /** Error or hint shown below the status; may be empty. */
    juce::String detail;
    Tone detailTone = Tone::Neutral;
    /** Tooltip of the detail text (shown over the status bar); empty for none. */
    juce::String detailTooltip;
    /** Progress through the current bar in 1/1000; negative hides the progress bar. */
    int progressPermille = -1;

    bool operator==(const PositionModel& other) const = default;
};

/** One "label: value" line of the diagnostics panel. */
struct InfoRow
{
    juce::String label;
    juce::String value;
    Tone tone = Tone::Neutral;
    /** Personal data (a title, a file name, an error that may name a file): left out of "Copy diagnostics". */
    bool personal = false;

    bool operator==(const InfoRow& other) const = default;
};

using InfoModel = std::vector<InfoRow>;

/** Components of the editor never take keyboard focus, so the host keeps its shortcuts (NFR-8). */
inline void makeNonFocusable(juce::Component& component)
{
    component.setWantsKeyboardFocus(false);
    component.setMouseClickGrabsKeyboardFocus(false);
}

/**
 * The component that takes the keyboard focus back when something releases it. Only the standalone app sets one
 * (the editor, which handles Space and Home); in the plugin build it stays empty, so releasing the focus leaves
 * it with nobody and the host keeps its shortcuts (NFR-8). Message thread only.
 */
inline juce::Component::SafePointer<juce::Component>& keyboardFocusHome()
{
    static juce::Component::SafePointer<juce::Component> home;
    return home;
}

/** Ends editing of a text field: nobody keeps the keyboard focus, except the focus home of the standalone app. */
inline void releaseKeyboardFocus()
{
    juce::Component::unfocusAllComponents();
    if (auto* home = keyboardFocusHome().getComponent())
        home->grabKeyboardFocus();
}

} // namespace tss::ui
