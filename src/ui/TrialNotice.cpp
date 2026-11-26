// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/TrialNotice.h"

#include "ui/LicenseText.h"

namespace tss::ui
{

TrialNotice::TrialNotice(const ScoreFonts& fonts)
    : font(fonts.regular(13.0f))
{
    setVisible(false);
    makeNonFocusable(*this);
    for (auto* button : {&buyButton, &licenseButton})
    {
        makeNonFocusable(*button);
        addAndMakeVisible(*button);
    }
    buyButton.onClick = [this]
    {
        if (onBuy)
            onBuy();
    };
    licenseButton.onClick = [this]
    {
        if (onEnterLicense)
            onEnterLicense();
    };
}

void TrialNotice::resized()
{
    auto area = getLocalBounds().reduced(8, 5);
    licenseButton.setBounds(area.removeFromRight(120));
    area.removeFromRight(6);
    buyButton.setBounds(area.removeFromRight(70));
}

void TrialNotice::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xf03a3020));
    g.setColour(juce::Colour(0xffd9a441));
    g.fillRect(getLocalBounds().removeFromBottom(2));
    g.setColour(juce::Colour(0xfff0e6d0));
    g.setFont(font);
    auto text = getLocalBounds().reduced(12, 0);
    text.setRight(buyButton.getX() - 8);
    // Two lines when the editor is too narrow for one (the minimum width leaves about 480 px for the text).
    g.drawFittedText(kTrialLimitNotice, text, juce::Justification::centredLeft, 2, 1.0f);
}

} // namespace tss::ui
