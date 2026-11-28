// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/PracticeLockedCard.h"

#include "core/license/PracticeLock.h"

#include <cmath>

namespace tss::ui
{

namespace
{

constexpr int kPadding = 12;
constexpr int kTitleHeight = 20;
constexpr int kButtonHeight = 26;
constexpr int kGap = 8;

juce::String bodyText()
{
    return core::license::kPracticeLockedBody;
}

} // namespace

PracticeLockedCard::PracticeLockedCard(const ScoreFonts& fonts)
    : titleFont(fonts.bold(14.0f))
    , bodyFont(fonts.regular(13.0f))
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
        close();
        if (onBuy)
            onBuy();
    };
    licenseButton.onClick = [this]
    {
        close();
        if (onEnterLicense)
            onEnterLicense();
    };
}

PracticeLockedCard::~PracticeLockedCard()
{
    if (listening)
        juce::Desktop::getInstance().removeGlobalMouseListener(this);
}

int PracticeLockedCard::preferredHeight() const
{
    juce::AttributedString text;
    text.append(bodyText(), bodyFont, juce::Colours::white);
    juce::TextLayout layout;
    layout.createLayout(text, static_cast<float>(kWidth - 2 * kPadding));
    const int body = static_cast<int>(std::ceil(layout.getHeight()));
    return kPadding + kTitleHeight + body + kGap + kButtonHeight + kPadding;
}

void PracticeLockedCard::open(juce::Point<int> topRight, juce::Rectangle<int> limits)
{
    auto bounds = juce::Rectangle<int>(kWidth, preferredHeight()).withPosition(topRight.x - kWidth, topRight.y);
    setBounds(bounds.constrainedWithin(limits));
    setVisible(true); // its place among the editor's children keeps it below the About box and the license panel
    if (!listening)
    {
        juce::Desktop::getInstance().addGlobalMouseListener(this);
        listening = true;
    }
}

void PracticeLockedCard::close()
{
    if (listening)
    {
        juce::Desktop::getInstance().removeGlobalMouseListener(this);
        listening = false;
    }
    setVisible(false);
}

void PracticeLockedCard::mouseDown(const juce::MouseEvent& event)
{
    if (!isVisible())
        return;
    auto* target = event.eventComponent;
    if (target == nullptr)
        return;
    if (target == this || isParentOf(target))
        return;
    if (toggleComponent != nullptr && (target == toggleComponent || toggleComponent->isParentOf(target)))
        return; // the Practice button toggles the card itself
    close();
}

void PracticeLockedCard::resized()
{
    auto buttons = getLocalBounds().reduced(kPadding).removeFromBottom(kButtonHeight);
    buyButton.setBounds(buttons.removeFromLeft(70));
    buttons.removeFromLeft(6);
    licenseButton.setBounds(buttons.removeFromLeft(120));
}

void PracticeLockedCard::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(juce::Colour(0xf62a2620));
    g.fillRoundedRectangle(bounds, 6.0f);
    g.setColour(juce::Colour(0xffd9a441));
    g.drawRoundedRectangle(bounds, 6.0f, 1.0f);

    g.setColour(juce::Colour(0xfff0e6d0));
    g.setFont(titleFont);
    g.drawText(core::license::kPracticeLockedTitle, kPadding, kPadding, getWidth() - 2 * kPadding, kTitleHeight,
               juce::Justification::centredLeft, true);

    juce::AttributedString text;
    text.append(bodyText(), bodyFont, juce::Colour(0xffe6dcc6));
    juce::TextLayout layout;
    layout.createLayout(text, static_cast<float>(getWidth() - 2 * kPadding));
    layout.draw(g, juce::Rectangle<float>(static_cast<float>(kPadding), static_cast<float>(kPadding + kTitleHeight),
                                          static_cast<float>(getWidth() - 2 * kPadding),
                                          static_cast<float>(buyButton.getY() - kGap - kPadding - kTitleHeight)));
}

} // namespace tss::ui
