// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/LicensePanel.h"

#include "core/license/SessionPolicy.h"
#include "ui/LicenseText.h"

namespace tss::ui
{

namespace
{

constexpr int kCardWidth = 520;
constexpr int kPadding = 20;
constexpr int kRowHeight = 26;
constexpr int kGap = 10;
constexpr float kTitleSize = 20.0f;
constexpr float kBodySize = 12.5f;

const juce::Colour kCardColour(0xff2a2a33);
const juce::Colour kCardBorder(0xff4a4a58);
const juce::Colour kTextColour(0xffe6e6ee);
const juce::Colour kDimTextColour(0xff9a9aaa);

} // namespace

LicensePanel::LicensePanel(const ScoreFonts& fontsToUse)
    : fonts(fontsToUse)
{
    setVisible(false);
    makeNonFocusable(*this);

    input.setTextToShowWhenEmpty("License key, BOOTH order number or activation code", kDimTextColour);
    input.setFont(fonts.regular(kBodySize + 1.0f));
    input.setSelectAllWhenFocused(true);
    input.setEscapeAndReturnKeysConsumed(true);
    input.onReturnKey = [this] { activateButton.triggerClick(); };
    input.onEscapeKey = [this] { close(); };
    addAndMakeVisible(input);

    for (auto* button : {&activateButton, &buyButton, &deactivateButton, &copyIdButton, &closeButton})
    {
        makeNonFocusable(*button);
        addAndMakeVisible(*button);
    }
    activateButton.onClick = [this]
    {
        releaseKeyboardFocus();
        if (onActivate && input.getText().trim().isNotEmpty())
            onActivate(input.getText());
    };
    buyButton.onClick = [this]
    {
        if (onBuy)
            onBuy();
    };
    deactivateButton.onClick = [this]
    {
        // Two clicks: a deactivation uses one of the deactivations the server allows per month.
        if (!deactivateArmed)
        {
            deactivateArmed = true;
            deactivateButton.setButtonText("Click again to deactivate");
            return;
        }
        deactivateArmed = false;
        deactivateButton.setButtonText("Deactivate this computer");
        if (onDeactivate)
            onDeactivate();
    };
    copyIdButton.setTooltip("For a computer without internet access: send this ID to get an activation code");
    copyIdButton.onClick = [this] { juce::SystemClipboard::copyTextToClipboard(model.machineId); };
    closeButton.onClick = [this] { close(); };
    updateControls();
}

void LicensePanel::setModel(const LicensePanelModel& next)
{
    const bool becameLicensed = next.status.mode == core::license::LicenseMode::Licensed &&
                                model.status.mode != core::license::LicenseMode::Licensed;
    model = next;
    if (becameLicensed)
        input.clear();
    updateControls();
    resized();
    repaint();
}

void LicensePanel::updateControls()
{
    const bool licensed = model.status.mode == core::license::LicenseMode::Licensed;
    input.setVisible(!licensed);
    activateButton.setVisible(!licensed);
    buyButton.setVisible(!licensed);
    deactivateButton.setVisible(licensed);
    copyIdButton.setVisible(!licensed && model.machineId.isNotEmpty());
    // Not while only the watchdog's "records unavailable" is shown: a job would queue behind the stuck start-up job.
    activateButton.setEnabled(model.evaluated && core::license::activationAllowed(model.recordsRead, model.busy));
    deactivateButton.setEnabled(!model.busy);
    input.setEnabled(!model.busy);
    activateButton.setButtonText(model.busy ? "Please wait..." : "Activate");
}

void LicensePanel::open(bool takeKeyboardFocus)
{
    setVisible(true);
    toFront(false);
    resized();
    if (takeKeyboardFocus)
    {
        setWantsKeyboardFocus(true);
        grabKeyboardFocus();
    }
}

void LicensePanel::close()
{
    deactivateArmed = false;
    deactivateButton.setButtonText("Deactivate this computer");
    const bool hadFocus = hasKeyboardFocus(true);
    setWantsKeyboardFocus(false);
    setVisible(false);
    if (hadFocus)
        releaseKeyboardFocus();
}

void LicensePanel::resized()
{
    const int width = juce::jmin(kCardWidth, juce::jmax(240, getWidth() - 24));
    const int textWidth = width - 2 * kPadding;

    // Height of the text: title, explanation, message.
    const auto measure = [&](const juce::String& text, const juce::Font& font)
    {
        juce::AttributedString attributed;
        attributed.setWordWrap(juce::AttributedString::byWord);
        attributed.append(text, font, kTextColour);
        juce::TextLayout layout;
        layout.createLayout(attributed, static_cast<float>(textWidth));
        return static_cast<int>(std::ceil(layout.getHeight()));
    };
    int textHeight = measure("License", fonts.bold(kTitleSize)) + kGap;
    textHeight +=
        measure(model.evaluated ? licenseExplanation(model.status, model.standalone) : juce::String("Checking..."),
                fonts.regular(kBodySize)) +
        kGap;
    if (model.message.isNotEmpty())
        textHeight += measure(model.message, fonts.regular(kBodySize)) + kGap;

    const bool licensed = model.status.mode == core::license::LicenseMode::Licensed;
    const int controlsHeight = licensed ? kRowHeight : 3 * kRowHeight + 2 * kGap;
    const int height = kPadding + textHeight + controlsHeight + kGap + kRowHeight + kPadding;
    card = juce::Rectangle<int>(width, height).withCentre(getLocalBounds().getCentre());
    textArea = card.reduced(kPadding).withHeight(textHeight);

    auto area = card.reduced(kPadding).withTrimmedTop(textHeight);
    if (licensed)
    {
        deactivateButton.setBounds(area.removeFromTop(kRowHeight).withWidth(200));
    }
    else
    {
        input.setBounds(area.removeFromTop(kRowHeight));
        area.removeFromTop(kGap);
        auto row = area.removeFromTop(kRowHeight);
        activateButton.setBounds(row.removeFromLeft(120));
        row.removeFromLeft(kGap);
        buyButton.setBounds(row.removeFromLeft(100));
        area.removeFromTop(kGap);
        copyIdButton.setBounds(area.removeFromTop(kRowHeight).withWidth(160));
    }
    closeButton.setBounds(card.reduced(kPadding).removeFromBottom(kRowHeight).removeFromRight(80));
}

void LicensePanel::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black.withAlpha(0.55f));
    g.setColour(kCardColour);
    g.fillRoundedRectangle(card.toFloat(), 6.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(card.toFloat().reduced(0.5f), 6.0f, 1.0f);

    auto area = textArea;
    const auto draw = [&](const juce::String& text, const juce::Font& font, juce::Colour colour)
    {
        juce::AttributedString attributed;
        attributed.setWordWrap(juce::AttributedString::byWord);
        attributed.append(text, font, colour);
        juce::TextLayout layout;
        layout.createLayout(attributed, static_cast<float>(area.getWidth()));
        const int height = static_cast<int>(std::ceil(layout.getHeight()));
        layout.draw(g, area.removeFromTop(height).toFloat());
        area.removeFromTop(kGap);
    };
    draw("License", fonts.bold(kTitleSize), kTextColour);
    draw(model.evaluated ? licenseExplanation(model.status, model.standalone) : juce::String("Checking..."),
         fonts.regular(kBodySize), kTextColour);
    if (model.message.isNotEmpty())
        draw(model.message, fonts.regular(kBodySize), toneColour(model.messageTone));

    if (copyIdButton.isVisible())
    {
        g.setColour(kDimTextColour);
        g.setFont(fonts.regular(kBodySize - 1.0f));
        auto idArea = copyIdButton.getBounds().withX(copyIdButton.getRight() + kGap);
        idArea.setRight(card.getRight() - kPadding);
        g.drawText("ID " + model.machineId, idArea, juce::Justification::centredLeft, true);
    }
}

void LicensePanel::mouseDown(const juce::MouseEvent& event)
{
    if (!card.contains(event.getPosition()))
        close();
    else
        releaseKeyboardFocus(); // a click on the card outside the field ends typing
}

bool LicensePanel::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
        close();
    return true; // swallow every key while open (Space must not play behind the panel)
}

} // namespace tss::ui
