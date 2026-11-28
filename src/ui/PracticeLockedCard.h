// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "ui/DisplayModel.h"
#include "ui/ScoreFonts.h"

#include <functional>

namespace tss::ui
{

/**
 * Standalone, after the trial: the small card that the Practice button (and P) shows below the button instead of the
 * practice panel (standalone polish 2.8): "Practice needs a license", a short text and the buttons "Buy..." and
 * "Enter license...". The score is not laid out again; everything else keeps working while it is open.
 *
 * It closes with Escape (the editor's keyPressed), Practice or P again, a click anywhere outside it (a global mouse
 * listener while it is shown; a click on the component given to setToggleComponent() is left to that component, which
 * toggles the card itself), or when the lock goes away. Never takes the keyboard focus.
 */
class PracticeLockedCard final : public juce::Component
{
public:
    static constexpr int kWidth = 340;

    explicit PracticeLockedCard(const ScoreFonts& fonts);
    ~PracticeLockedCard() override;

    std::function<void()> onBuy;
    std::function<void()> onEnterLicense;

    /** The Practice button: a click on it does not close the card from here (its own click toggles the card). */
    void setToggleComponent(juce::Component* component)
    {
        toggleComponent = component;
    }

    /** Shows the card with its top right corner at `topRight` (editor coordinates), within `limits`. */
    void open(juce::Point<int> topRight, juce::Rectangle<int> limits);
    void close();
    bool isOpen() const noexcept
    {
        return isVisible();
    }

    /** The height the card needs at its width. */
    int preferredHeight() const;

    void paint(juce::Graphics& g) override;
    void resized() override;
    /** Its own clicks and, while it is open, every click in the app (the global mouse listener). */
    void mouseDown(const juce::MouseEvent& event) override;

private:
    juce::Font titleFont;
    juce::Font bodyFont;
    juce::TextButton buyButton{"Buy..."};
    juce::TextButton licenseButton{"Enter license..."};
    juce::Component* toggleComponent = nullptr;
    bool listening = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PracticeLockedCard)
};

} // namespace tss::ui
