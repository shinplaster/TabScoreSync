// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "plugin/PluginProcessor.h"

#include "ui/PluginEditor.h"

namespace tss::plugin
{

namespace
{

constexpr auto kStateTagName = "TabScoreSyncState";
constexpr auto kStateVersionAttribute = "version";
constexpr int kCurrentStateVersion = 1;

} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
}

void PluginProcessor::prepareToPlay(double, int)
{
}

void PluginProcessor::releaseResources()
{
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainOutput = layouts.getMainOutputChannelSet();
    if (mainOutput != juce::AudioChannelSet::mono() && mainOutput != juce::AudioChannelSet::stereo())
    {
        return false;
    }

    // Pure pass-through: the input layout must match the output layout.
    return mainOutput == layouts.getMainInputChannelSet();
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // The host hands us one buffer that holds the input and is used as the output (in-place), so
    // pass-through needs no work. Only channels that have no matching input must be silenced.
    const auto numInputChannels = getTotalNumInputChannels();
    const auto numOutputChannels = getTotalNumOutputChannels();
    for (int channel = numInputChannels; channel < numOutputChannels; ++channel)
    {
        buffer.clear(channel, 0, buffer.getNumSamples());
    }
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    // JUCE takes ownership of the returned editor.
    return new ui::PluginEditor(*this);
}

bool PluginProcessor::hasEditor() const
{
    return true;
}

const juce::String PluginProcessor::getName() const
{
    return JucePlugin_Name;
}

bool PluginProcessor::acceptsMidi() const
{
    return false;
}

bool PluginProcessor::producesMidi() const
{
    return false;
}

bool PluginProcessor::isMidiEffect() const
{
    return false;
}

double PluginProcessor::getTailLengthSeconds() const
{
    return 0.0;
}

int PluginProcessor::getNumPrograms()
{
    // Some hosts misbehave when a plugin reports zero programs, so always report one.
    return 1;
}

int PluginProcessor::getCurrentProgram()
{
    return 0;
}

void PluginProcessor::setCurrentProgram(int)
{
}

const juce::String PluginProcessor::getProgramName(int)
{
    return {};
}

void PluginProcessor::changeProgramName(int, const juce::String&)
{
}

void PluginProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    juce::XmlElement xml(kStateTagName);
    xml.setAttribute(kStateVersionAttribute, kCurrentStateVersion);
    copyXmlToBinary(xml, destData);
}

void PluginProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    // Phase 0 has no persistent state, so there is nothing to restore.
    //
    // Deliberately no parsing here: hosts may call this on the audio thread, and parsing XML
    // allocates. Per the design, setStateInformation only stores values. Later phases will copy the
    // raw bytes into a pre-sized buffer and hand it off to the message thread, which parses it
    // tolerantly (unknown or corrupt data is ignored) and migrates by version.
    juce::ignoreUnused(data, sizeInBytes);
}

} // namespace tss::plugin

// Entry point required by the JUCE plugin wrappers; it must live in the global namespace.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new tss::plugin::PluginProcessor();
}
