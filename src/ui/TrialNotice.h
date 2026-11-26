// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "ui/DisplayModel.h"
#include "ui/ScoreFonts.h"

#include <functional>

namespace tss::ui
{

/**
 * A strip over the top of the score, shown while the limited mode holds the cursor at the end of the free bars (or the
 * standalone transport refused to play past it): the notice and the buttons "Buy..." and "Enter license...". The score
 * stays visible below it. Never takes the keyboard focus.
 */
class TrialNotice final : public juce::Component
{
public:
    static constexpr int kHeight = 34;

    explicit TrialNotice(const ScoreFonts& fonts);

    std::function<void()> onBuy;
    std::function<void()> onEnterLicense;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    juce::Font font;
    juce::TextButton buyButton{"Buy..."};
    juce::TextButton licenseButton{"Enter license..."};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrialNotice)
};

} // namespace tss::ui
