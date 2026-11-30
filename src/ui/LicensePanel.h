// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/license/LicenseStatus.h"
#include "ui/ControlPanel.h"
#include "ui/DisplayModel.h"
#include "ui/ScoreFonts.h"

#include <functional>

namespace tss::ui
{

/** What the license panel shows. */
struct LicensePanelModel
{
    bool evaluated = false;
    bool recordsRead = false; // the start-up job read the records (false while only the watchdog's state is shown)
    core::license::LicenseStatus status;
    bool busy = false;
    juce::String machineId; // for an offline activation request
    juce::String message;   // the result of the last action
    Tone messageTone = Tone::Neutral;
    bool standalone = false; // the explanation names the practice features of the standalone app
};

/**
 * The license panel: the state of this computer, one field for a license key, a BOOTH order number or an offline
 * activation token, and the buttons Activate, Buy and (when licensed) Deactivate. Like the About box it is a child of
 * the editor that covers all of it; Close, Escape or a click outside the card closes it.
 *
 * Keyboard (NFR-8): the text field takes the keyboard focus only while the user types in it (a click outside the field
 * gives it back to the host), like the bar number field. In the standalone app the panel takes the focus while open.
 */
class LicensePanel final : public juce::Component
{
public:
    explicit LicensePanel(const ScoreFonts& fonts);

    void setModel(const LicensePanelModel& model);
    void open(bool takeKeyboardFocus);
    void close();
    bool isOpen() const noexcept
    {
        return isVisible();
    }

    std::function<void(const juce::String& input)> onActivate;
    std::function<void()> onDeactivate;
    std::function<void()> onBuy;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    void updateControls();

    const ScoreFonts& fonts;
    LicensePanelModel model;
    juce::Rectangle<int> card;
    juce::Rectangle<int> textArea;

    // The guard of NumberField: the focus that the window gives back when it is activated is handed back (NFR-8).
    NumberField input;
    bool deactivateArmed = false; // the first click of Deactivate asks for a second one
    juce::TextButton activateButton{"Activate"};
    juce::TextButton buyButton{"Buy..."};
    juce::TextButton deactivateButton{"Deactivate this computer"};
    juce::TextButton copyIdButton{"Copy computer ID"};
    juce::TextButton closeButton{"Close"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LicensePanel)
};

} // namespace tss::ui
