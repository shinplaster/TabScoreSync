// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/CountInOverlay.h"

#include "ui/DisplayModel.h"

namespace tss::ui
{

CountInOverlay::CountInOverlay(const ScoreFonts& fontsToUse)
    : fonts(fontsToUse)
{
    makeNonFocusable(*this);
    setInterceptsMouseClicks(false, false);
}

void CountInOverlay::setContent(int beatOfBar, const juce::String& detail)
{
    if (beat == beatOfBar && detailText == detail)
        return;
    beat = beatOfBar;
    detailText = detail;
    repaint();
}

void CountInOverlay::paint(juce::Graphics& g)
{
    const auto box = getLocalBounds().toFloat().reduced(1.0f);
    g.setColour(juce::Colour(0xe62a2a32));
    g.fillRoundedRectangle(box, 12.0f);
    g.setColour(juce::Colour(0xff3a3a44));
    g.drawRoundedRectangle(box, 12.0f, 1.0f);

    auto area = getLocalBounds().reduced(12, 8);
    g.setColour(juce::Colour(0xffc8c8d0));
    g.setFont(fonts.regular(13.0f));
    g.drawText("Count-in", area.removeFromTop(20), juce::Justification::centred, true);
    const auto detailArea = area.removeFromBottom(20);
    g.setColour(juce::Colours::white);
    g.setFont(fonts.bold(60.0f));
    g.drawText(juce::String(beat), area, juce::Justification::centred, false);
    g.setColour(juce::Colour(0xffc8c8d0));
    g.setFont(fonts.regular(13.0f));
    g.drawText(detailText, detailArea, juce::Justification::centred, true);
}

} // namespace tss::ui
