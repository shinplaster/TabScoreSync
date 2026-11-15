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
    juce::String status;
    Tone statusTone = Tone::Neutral;
    /** Error or hint shown below the status; may be empty. */
    juce::String detail;
    Tone detailTone = Tone::Neutral;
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

    bool operator==(const InfoRow& other) const = default;
};

using InfoModel = std::vector<InfoRow>;

/** Components of the editor never take keyboard focus, so the host keeps its shortcuts (NFR-8). */
inline void makeNonFocusable(juce::Component& component)
{
    component.setWantsKeyboardFocus(false);
    component.setMouseClickGrabsKeyboardFocus(false);
}

} // namespace tss::ui
