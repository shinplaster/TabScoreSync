// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/PluginEditor.h"

#include "core/Version.h"
#include "plugin/PluginProcessor.h"

namespace tss::ui
{

namespace
{

constexpr int kDefaultWidth = 900;
constexpr int kDefaultHeight = 600;
constexpr int kMinWidth = 480;
constexpr int kMinHeight = 320;
constexpr int kMaxWidth = 3840;
constexpr int kMaxHeight = 2160;

constexpr int kMargin = 24;
constexpr int kTitleHeight = 48;
constexpr int kLineHeight = 28;
constexpr float kTitleFontSize = 32.0f;
constexpr float kBodyFontSize = 18.0f;

} // namespace

PluginEditor::PluginEditor(plugin::PluginProcessor& owner)
    : AudioProcessorEditor(&owner)
    , wrapperDescription(juce::AudioProcessor::getWrapperTypeDescription(owner.wrapperType))
    , hostDescription(juce::PluginHostType().getHostDescription())
    , versionDescription(core::versionString())
{
    // Never take keyboard focus: the host (DAW) must keep receiving its shortcuts, such as space to
    // play/stop. Child components added in later phases must not request focus either.
    setWantsKeyboardFocus(false);

    setResizable(true, true);
    setResizeLimits(kMinWidth, kMinHeight, kMaxWidth, kMaxHeight);
    setSize(kDefaultWidth, kDefaultHeight);
}

void PluginEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff1e1e24));

    auto area = getLocalBounds().reduced(kMargin);

    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(kTitleFontSize, juce::Font::bold));
    g.drawText(JucePlugin_Name, area.removeFromTop(kTitleHeight), juce::Justification::centredLeft);

    g.setColour(juce::Colours::lightgrey);
    g.setFont(juce::FontOptions(kBodyFontSize));
    g.drawText("Version: " + versionDescription, area.removeFromTop(kLineHeight), juce::Justification::centredLeft);
    g.drawText("Format: " + wrapperDescription, area.removeFromTop(kLineHeight), juce::Justification::centredLeft);
    g.drawText("Host: " + hostDescription, area.removeFromTop(kLineHeight), juce::Justification::centredLeft);
}

void PluginEditor::resized()
{
}

} // namespace tss::ui
