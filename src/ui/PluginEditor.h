// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace tss::plugin
{
class PluginProcessor;
}

namespace tss::ui
{

/** Plain, resizable editor that identifies the build and the host it is loaded in. */
class PluginEditor final : public juce::AudioProcessorEditor
{
public:
    explicit PluginEditor(plugin::PluginProcessor& owner);
    ~PluginEditor() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    juce::String wrapperDescription;
    juce::String hostDescription;
    juce::String versionDescription;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginEditor)
};

} // namespace tss::ui
