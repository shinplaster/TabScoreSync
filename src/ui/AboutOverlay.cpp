// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/AboutOverlay.h"

#include "core/Credits.h"

#include <TabScoreSyncImages.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>

namespace tss::ui
{

namespace
{

constexpr int kCardMaxWidth = 600;
constexpr int kCardPadding = 20;
constexpr int kParagraphGap = 10;
constexpr int kButtonWidth = 80;
constexpr int kButtonHeight = 26;
constexpr float kBodySize = 12.5f;
constexpr float kTitleSize = 20.0f;
// The VST Compatible logo at the top right of the card (Steinberg's usage guidelines: the About box should show it,
// 15 x 10 mm or larger; 64 x 41 px is 17 x 11 mm at 96 dpi). The artwork is 116.2 x 74.7 units (the viewBox of
// resources/vst/VST_Compatible_Logo_Steinberg.svg; drawWithin keeps the aspect ratio if a new version differs). Left out when the
// card is narrower than kLogoMinCardWidth; the attribution sentence below the title is always there.
constexpr float kLogoWidth = 64.0f;
constexpr float kLogoHeight = kLogoWidth * 74.7f / 116.2f;
constexpr float kLogoGap = 12.0f;
constexpr int kLogoMinCardWidth = 360;
// The scroll bar of the text, inside the right margin of the card (kCardPadding) so that it covers no text.
constexpr int kScrollBarThickness = 8;
// The viewport of the text starts this far below the top of the card (inside its padding, clear of the rounded corner).
constexpr int kTextTopInset = 6;
// The app icon at the top left of the card, beside the title and the build line: the 128 px export of the icon
// (resources/icon/png), drawn at 48 x 48 logical px (96 physical px on a 2x display, still a reduction). Left out
// together with the VST logo when the card is narrow.
constexpr float kIconSize = 48.0f;
constexpr float kIconGap = 12.0f;

const char* const kCopyright = "Copyright (C) 2026 Shin-plaster";
const char* const kNotice =
    "This program comes with ABSOLUTELY NO WARRANTY. It is free software: you can redistribute it and/or modify it "
    "under the terms of the GNU Affero General Public License, version 3 or (at your option) any later version. See "
    "https://www.gnu.org/licenses/agpl-3.0.html.";
// The additional term of the AGPLv3 section 7(e), in the words of README.md ("Trademarks") and THIRD_PARTY_NOTICES.txt.
const char* const kTrademarks =
    "As an additional term under section 7(e) of the AGPLv3, no rights under trademark law are granted for the name "
    "TabScoreSync or the TabScoreSync logo and app icon (including any lettering): a modified version "
    "must use a different name and icon.";
// Attribution of the third-party trademarks named by the product (as in THIRD_PARTY_NOTICES.txt). Steinberg's VST
// usage guidelines ask for this sentence in the credits, next to the VST Compatible logo, and for the registered sign
// on the first "VST" (UTF-8: \xc2\xae is U+00AE). Steinberg's ASIO usage guidelines (section 15) ask the same for
// "ASIO" (the ASIO SDK credit below; the ASIO devices of the Windows standalone app).
const char* const kOtherTrademarks = "VST\xc2\xae is a registered trademark of Steinberg Media Technologies GmbH. "
                                     "ASIO\xc2\xae is a registered trademark of Steinberg Media Technologies GmbH. "
                                     "Guitar Pro is a trademark of Arobas Music. TabScoreSync is not affiliated with "
                                     "either company.";
const char* const kSourceUrl = "https://github.com/shinplaster/TabScoreSync";
// The only support channel (owner's decision, 2026-11-26): questions and bug reports go to GitHub Issues.
const char* const kSupportUrl = "https://github.com/shinplaster/TabScoreSync/issues";


const juce::Colour kCardColour(0xff2a2a33);
const juce::Colour kCardBorder(0xff4a4a58);
const juce::Colour kTextColour(0xffe6e6ee);
const juce::Colour kDimTextColour(0xff9a9aaa);

juce::TextLayout makeLayout(const juce::String& text, const juce::Font& font, juce::Colour colour, float width)
{
    juce::AttributedString attributed;
    attributed.setJustification(juce::Justification::topLeft);
    attributed.setWordWrap(juce::AttributedString::byWord);
    attributed.append(text, font, colour);
    juce::TextLayout layout;
    layout.createLayout(attributed, width);
    return layout;
}

} // namespace

/** The text of the card, with the app icon and the VST logo: the view of the viewport, in card coordinates. */
class AboutOverlay::Content final : public juce::Component
{
public:
    explicit Content(const AboutOverlay& ownerToDrawFor)
        : owner(ownerToDrawFor)
    {
        makeNonFocusable(*this);
    }

    void paint(juce::Graphics& g) override
    {
        owner.paintContent(g);
    }

private:
    const AboutOverlay& owner;
};

AboutOverlay::AboutOverlay(const ScoreFonts& fontsToUse)
    : fonts(fontsToUse)
    , vstLogo(juce::Drawable::createFromImageData(tss_images::VST_Compatible_Logo_Steinberg_svg,
                                                  tss_images::VST_Compatible_Logo_Steinberg_svgSize))
    , appIcon(juce::ImageFileFormat::loadFrom(tss_images::TabScoreSync128_png, tss_images::TabScoreSync128_pngSize))
{
    // Hidden and without keyboard focus until open(): a closed overlay never sees a key.
    setVisible(false);
    makeNonFocusable(*this);
    makeNonFocusable(closeButton);
    addAndMakeVisible(closeButton);
    closeButton.onClick = [this] { close(); };

    // The text scrolls when it does not fit the editor even at the smallest size (a small editor with the Info drawer
    // open): a vertical scroll bar in the right margin of the card, the mouse wheel and, in the standalone app, the
    // keys. The Close button stays below it.
    content = std::make_unique<Content>(*this);
    viewport.setViewedComponent(content.get(), false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(kScrollBarThickness);
    viewport.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, kDimTextColour.withAlpha(0.6f));
    for (juce::Component* component : {static_cast<juce::Component*>(&viewport),
                                       static_cast<juce::Component*>(&viewport.getVerticalScrollBar()),
                                       static_cast<juce::Component*>(&viewport.getHorizontalScrollBar())})
        makeNonFocusable(*component);
    addAndMakeVisible(viewport);
}

AboutOverlay::~AboutOverlay()
{
    viewport.setViewedComponent(nullptr, false);
}

void AboutOverlay::setProductInfo(const juce::String& newVersion, const juce::String& newBuildLine)
{
    version = newVersion;
    buildLine = newBuildLine;
    if (isVisible()) // open() lays out when it shows the box
        layoutBlocks();
    repaint();
}

void AboutOverlay::setStatusLine(const juce::String& text)
{
    statusLine = text;
    if (isVisible())
        layoutBlocks();
    repaint();
}

void AboutOverlay::open(bool takeKeyboardFocus)
{
    layoutBlocks();
    viewport.setViewPosition(0, 0);
    setVisible(true);
    toFront(false);
    if (takeKeyboardFocus)
    {
        setWantsKeyboardFocus(true);
        grabKeyboardFocus();
    }
}

void AboutOverlay::close()
{
    const bool hadFocus = hasKeyboardFocus(true);
    setWantsKeyboardFocus(false);
    setVisible(false);
    // Standalone: the editor takes the focus back (Space plays). Plugin: it never had it, nobody takes it.
    if (hadFocus)
        releaseKeyboardFocus();
}

void AboutOverlay::layoutBlocks()
{
    const int cardWidth = juce::jmin(kCardMaxWidth, juce::jmax(200, getWidth() - 24));
    const float textWidth = static_cast<float>(cardWidth - 2 * kCardPadding);
    const bool showLogo = vstLogo != nullptr && cardWidth >= kLogoMinCardWidth;
    logoBounds = showLogo ? juce::Rectangle<float>(static_cast<float>(cardWidth - kCardPadding) - kLogoWidth,
                                                   static_cast<float>(kCardPadding), kLogoWidth, kLogoHeight)
                          : juce::Rectangle<float>();
    const bool showIcon = appIcon.isValid() && cardWidth >= kLogoMinCardWidth;
    iconBounds = showIcon ? juce::Rectangle<float>(static_cast<float>(kCardPadding), static_cast<float>(kCardPadding),
                                                   kIconSize, kIconSize)
                          : juce::Rectangle<float>();
    const auto build = [&](float bodySize) -> float
    {
    blocks.clear();
    float y = static_cast<float>(kCardPadding);
    // The title and the build line stand between the icon and the logo, the rest of the text below both.
    const float headerIndent = showIcon ? kIconSize + kIconGap : 0.0f;
    float x = static_cast<float>(kCardPadding) + headerIndent;
    float width = (showLogo ? textWidth - kLogoWidth - kLogoGap : textWidth) - headerIndent;
    const auto add = [&](const juce::String& text, const juce::Font& font, juce::Colour colour, int gapAfter)
    {
        Block block;
        block.layout = makeLayout(text, font, colour, width);
        const float height = std::ceil(block.layout.getHeight());
        block.bounds = {x, y, width, height};
        blocks.push_back(std::move(block));
        y += height + static_cast<float>(gapAfter);
    };

    add("TabScoreSync " + version, fonts.bold(kTitleSize), kTextColour, 2);
    if (buildLine.isNotEmpty())
        add("Build: " + buildLine, fonts.regular(bodySize), kDimTextColour, kParagraphGap);
    if (showLogo)
        y = juce::jmax(y, std::ceil(logoBounds.getBottom()) + static_cast<float>(kParagraphGap));
    if (showIcon)
        y = juce::jmax(y, std::ceil(iconBounds.getBottom()) + static_cast<float>(kParagraphGap));
    x = static_cast<float>(kCardPadding);
    width = textWidth;
    add(kCopyright, fonts.regular(bodySize), kTextColour, kParagraphGap);
    add(kNotice, fonts.regular(bodySize), kTextColour, kParagraphGap);
    add(kTrademarks, fonts.regular(bodySize), kTextColour, 2);
    add(juce::String::fromUTF8(kOtherTrademarks), fonts.regular(bodySize), kDimTextColour, kParagraphGap);
    add(juce::String("Source code: ") + kSourceUrl +
            (buildLine.isNotEmpty() ? juce::String(" (commit ") + buildLine.upToFirstOccurrenceOf(" ", false, false) + ")"
                                    : juce::String()),
        fonts.regular(bodySize), kTextColour, 2);
    add(juce::String("Support and bug reports: ") + kSupportUrl, fonts.regular(bodySize), kTextColour, kParagraphGap);
    add("Third-party software", fonts.bold(bodySize), kTextColour, 2);
    // The credits come from core::thirdPartyCredits() (checked against packaging/THIRD_PARTY_NOTICES.txt). The libraries
    // bundled in JUCE share one line.
    juce::StringArray bundled;
    for (const auto& credit : core::thirdPartyCredits())
    {
        const auto nameAndVersion = credit.version.isEmpty() ? credit.name : credit.name + " " + credit.version;
        if (credit.bundledInJuce)
        {
            bundled.add(nameAndVersion);
            continue;
        }
        auto line = nameAndVersion + " - " + credit.licence;
        if (credit.usedIn.isNotEmpty())
            line << " (" << credit.usedIn << ")";
        add(line, fonts.regular(bodySize), kDimTextColour, 1);
    }
    add("Bundled in JUCE: " + bundled.joinIntoString(", ") + " - licences in THIRD_PARTY_NOTICES.txt",
        fonts.regular(bodySize), kDimTextColour, 1);
    // (the gap above the Close button is added by the caller)
    if (statusLine.isNotEmpty())
    {
        // Reserved place for a licence or trial status.
        add(statusLine, fonts.regular(bodySize), kTextColour, kParagraphGap);
    }

    return y;
    };

    // The Close button has a row of its own under the text, with a paragraph gap above it. If the box would be taller
    // than the editor (the smallest editor), the text is set a little smaller, down to 10.5 px.
    const int availableHeight = getHeight() > 0 ? getHeight() - 12 : 100000;
    const int chrome = kParagraphGap + kButtonHeight + kCardPadding;
    float y = 0.0f;
    for (const float bodySize : {kBodySize, 11.5f, 10.5f})
    {
        y = build(bodySize);
        if (static_cast<int>(y) + chrome <= availableHeight)
            break;
    }
    const int textHeight = static_cast<int>(std::ceil(y));
    const int cardHeight = juce::jmin(availableHeight, textHeight + chrome);
    card = juce::Rectangle<int>(cardWidth, cardHeight).withCentre(getLocalBounds().getCentre());
    closeButton.setBounds(card.getRight() - kCardPadding - kButtonWidth, card.getBottom() - kCardPadding - kButtonHeight,
                          kButtonWidth, kButtonHeight);
    // The text above the Close button's row; it scrolls when it is taller (at 10.5 px, in a small editor). Opening the
    // box shows its top.
    // Inside the border, and below the rounded corner at the top so that the scroll bar stays within the card.
    const auto textArea = card.withTrimmedBottom(chrome).withTrimmedTop(kTextTopInset).reduced(1, 0);
    viewport.setBounds(textArea);
    content->setSize(textArea.getWidth(), juce::jmax(textHeight - kTextTopInset, textArea.getHeight()));
    // The blocks and the images are in card coordinates: the content starts at (1, kTextTopInset) of the card.
    contentOrigin = {-1.0f, -static_cast<float>(kTextTopInset)};
}

void AboutOverlay::resized()
{
    if (isVisible()) // open() lays out when it shows the box
        layoutBlocks();
}

void AboutOverlay::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xc0101014));
    g.setColour(kCardColour);
    g.fillRoundedRectangle(card.toFloat(), 8.0f);
    g.setColour(kCardBorder);
    g.drawRoundedRectangle(card.toFloat().reduced(0.5f), 8.0f, 1.0f);
}

void AboutOverlay::paintContent(juce::Graphics& g) const
{
    const auto origin = contentOrigin;
    for (const auto& block : blocks)
        block.layout.draw(g, block.bounds + origin);
    if (vstLogo != nullptr && !logoBounds.isEmpty())
        vstLogo->drawWithin(g, logoBounds + origin, juce::RectanglePlacement::centred, 1.0f);
    if (appIcon.isValid() && !iconBounds.isEmpty())
    {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(appIcon, iconBounds + origin, juce::RectanglePlacement::centred);
    }
}

void AboutOverlay::mouseDown(const juce::MouseEvent& event)
{
    if (!card.contains(event.getPosition()))
        close();
}

bool AboutOverlay::keyPressed(const juce::KeyPress& key)
{
    // Only reached while the box has the focus (standalone). It swallows every key, so the editor behind it (Space,
    // Home) does not act. The arrows, PageUp / PageDown, Home and End scroll a text that does not fit.
    if (key == juce::KeyPress::escapeKey)
    {
        close();
        return true;
    }
    const int y = viewport.getViewPositionY();
    const int page = juce::jmax(1, viewport.getViewHeight() - 40);
    const int line = 24;
    std::optional<int> target;
    if (key == juce::KeyPress::upKey)
        target = y - line;
    else if (key == juce::KeyPress::downKey)
        target = y + line;
    else if (key == juce::KeyPress::pageUpKey)
        target = y - page;
    else if (key == juce::KeyPress::pageDownKey)
        target = y + page;
    else if (key == juce::KeyPress::homeKey)
        target = 0;
    else if (key == juce::KeyPress::endKey)
        target = content->getHeight();
    if (target)
        viewport.setViewPosition(0, *target); // the viewport keeps it within the text
    return true;
}

} // namespace tss::ui
