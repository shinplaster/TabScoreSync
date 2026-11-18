// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "ui/ScoreView.h"

#include "ui/ScoreCanvas.h"
#include "ui/ScoreViewport.h"

#include <algorithm>
#include <cmath>

namespace tss::ui
{

namespace
{

constexpr int kScrollBarThickness = 10;

/** Dark variants of the tones for text on the light page. */
juce::Colour placeholderColour(Tone tone)
{
    switch (tone)
    {
    case Tone::Good:
        return juce::Colour(0xff1b7a43);
    case Tone::Warning:
        return juce::Colour(0xff9a5f00);
    case Tone::Error:
        return juce::Colour(0xffb3261e);
    case Tone::Neutral:
        break;
    }
    return juce::Colour(0xff4a4a55);
}

} // namespace

// ------------------------------------------------------------------------------------------------
// ScoreView
// ------------------------------------------------------------------------------------------------

ScoreView::ScoreView(const ScoreRenderer& rendererToUse)
    : renderer(rendererToUse)
    , viewport(std::make_unique<ScoreViewport>())
    , canvas(std::make_unique<ScoreCanvas>(rendererToUse))
{
    makeNonFocusable(*this);

    viewport->setScrollBarsShown(true, false);
    viewport->setScrollBarThickness(kScrollBarThickness);
    viewport->setViewedComponent(canvas.get(), false);
    viewport->onVisibleAreaChanged = [this](const juce::Rectangle<int>& area) { handleVisibleAreaChanged(area); };
    viewport->onZoomWheel = [this](int steps)
    {
        if (onZoomStepsRequested)
            onZoomStepsRequested(steps);
    };
    canvas->onBarClicked = [this](int masterBarIndex)
    {
        if (barClickEnabled && onBarClicked)
            onBarClicked(masterBarIndex);
    };
    viewport->setVisible(false);
    addAndMakeVisible(*viewport);
}

ScoreView::~ScoreView()
{
    // Nothing may call out of a view that is being destroyed: detaching the canvas below makes the viewport report a
    // visible-area change, which would suspend auto-scroll and notify the owner. The owner's members declared after
    // this view (the control panel) are already gone by then (a use after free that corrupted the host's heap when the
    // editor was closed while scrolled, e.g. after a resize).
    viewport->onVisibleAreaChanged = nullptr;
    viewport->onZoomWheel = nullptr;
    canvas->onBarClicked = nullptr;
    onAutoScrollSuspendedChanged = nullptr;
    onLayoutWidthChanged = nullptr;
    onZoomStepsRequested = nullptr;
    onBarClicked = nullptr;
    viewport->setViewedComponent(nullptr, false);
}

void ScoreView::mouseDown(const juce::MouseEvent&)
{
    releaseKeyboardFocus();
}

void ScoreView::paint(juce::Graphics& g)
{
    g.fillAll(renderer.palette().paper);
    if (layout != nullptr)
        return;

    auto area = getLocalBounds().reduced(32);
    g.setColour(placeholderColour(placeholderTone));
    // The embedded sans serif (see StatusBar): the default font lacks many characters of a file name.
    const auto& fonts = renderer.getFonts();
    g.setFont(fonts.bold(18.0f));
    const auto titleArea = area.withHeight(34).withY(area.getCentreY() - 40);
    // Not drawFittedText: it shapes the text again for every size it tries (ten times the cost), and some of
    // these strings contain a file name or a path. drawText shapes once and cuts with an ellipsis.
    g.drawText(placeholderTitle, titleArea, juce::Justification::centred, true);

    if (placeholderDetail.isNotEmpty())
    {
        g.setColour(placeholderColour(Tone::Neutral));
        g.setFont(fonts.regular(13.0f));
        const auto detailArea = area.withTop(titleArea.getBottom() + 8).withHeight(80);
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(detailArea);
        g.drawMultiLineText(placeholderDetail, detailArea.getX(), detailArea.getY() + 15, detailArea.getWidth(),
                            juce::Justification::centred);
    }
}

void ScoreView::resized()
{
    const juce::ScopedValueSetter<bool> guard(programmaticScroll, true);
    viewport->setBounds(getLocalBounds());
    updateCanvasSize();
    canvas->setVisibleArea(viewport->getViewPositionY(), viewport->getViewPositionY() + viewport->getViewHeight());

    const int width = std::max(0, getWidth() - kScrollBarThickness);
    if (width != layoutWidth)
    {
        layoutWidth = width;
        if (onLayoutWidthChanged)
            onLayoutWidthChanged(layoutWidth);
    }
    lastViewY = viewport->getViewPositionY();
}

void ScoreView::updateCanvasSize()
{
    const int width = std::max(1, getWidth() - kScrollBarThickness);
    const int pageHeight = layout != nullptr ? static_cast<int>(std::ceil(layout->totalHeight)) : 0;
    canvas->setSize(width, std::max(pageHeight, std::max(1, getHeight())));
}

void ScoreView::setPlaceholder(const juce::String& title, const juce::String& detail, Tone tone)
{
    if (placeholderTitle == title && placeholderDetail == detail && placeholderTone == tone)
        return;
    placeholderTitle = title;
    placeholderDetail = detail;
    placeholderTone = tone;
    if (layout == nullptr)
        repaint();
}

int ScoreView::topBarOfView() const
{
    if (layout == nullptr || layout->systems.empty())
        return -1;
    const float top = static_cast<float>(viewport->getViewPositionY());
    for (const auto& system : layout->systems)
        if (system.bounds.bottom() > top && !system.bars.empty())
            return system.bars.front().masterBarIndex;
    return layout->systems.back().bars.empty() ? -1 : layout->systems.back().bars.front().masterBarIndex;
}

void ScoreView::setLayout(std::shared_ptr<const core::LayoutResult> next)
{
    if (next == layout)
        return;

    const juce::ScopedValueSetter<bool> guard(programmaticScroll, true);

    // The bar at the top of the view, to keep it there when the page reflows.
    const int anchorBar = (layout != nullptr && next != nullptr) ? topBarOfView() : -1;

    layout = std::move(next);
    canvas->setLayout(layout);
    updateCanvasSize();
    viewport->setVisible(layout != nullptr);

    int newY = 0;
    if (layout != nullptr && anchorBar >= 0)
    {
        if (const auto placement = core::locateCursor(*layout, anchorBar, 0.0))
            newY = snapScroll(std::floor(placement->systemBounds.y));
        else if (!layout->systems.empty())
            newY = snapScroll(std::floor(layout->systems.back().bounds.y)); // the bar was cut off: the end of the page
    }
    viewport->setViewPosition(0, newY);
    lastViewY = viewport->getViewPositionY();

    animating = false;
    if (layout == nullptr || anchorBar < 0)
        setSuspended(false); // a new page: follow the cursor again
    repaint();
}

int ScoreView::snapScroll(double y) const
{
    // A scroll position puts the page at y * scale device pixels; when that is not a whole number the
    // system images are resampled and blur. Use the nearest position that is (every 2nd row at 150%,
    // every 4th at 125%).
    const double scale = canvas->getPhysicalScale();
    int step = 1;
    for (int k = 1; k <= 8; ++k)
    {
        const double pixels = k * scale;
        if (std::abs(pixels - std::round(pixels)) < 1.0e-4)
        {
            step = k;
            break;
        }
    }
    return static_cast<int>(std::lround(y / step)) * step;
}

void ScoreView::setSuspended(bool shouldSuspend)
{
    if (suspended == shouldSuspend)
        return;
    suspended = shouldSuspend;
    animating = false;
    if (onAutoScrollSuspendedChanged)
        onAutoScrollSuspendedChanged(suspended);
}

void ScoreView::handleVisibleAreaChanged(const juce::Rectangle<int>& area)
{
    const int y = area.getY();
    canvas->setVisibleArea(y, area.getBottom());
    if (!programmaticScroll && y != lastViewY && layout != nullptr)
        setSuspended(true); // the user scrolled
    lastViewY = y;
}

void ScoreView::setAutoScrollMode(core::AutoScrollMode mode)
{
    if (scrollMode == mode)
        return;
    scrollMode = mode;
    animating = false;
}

void ScoreView::resumeAutoScroll(bool bringIntoView)
{
    forcePageScroll = bringIntoView;
    setSuspended(false);
}

void ScoreView::update(const std::optional<core::CursorPlacement>& cursorPlace, double nowSeconds)
{
    const double dt = lastUpdateSeconds >= 0.0 ? std::clamp(nowSeconds - lastUpdateSeconds, 0.0, 0.1) : 0.0;
    lastUpdateSeconds = nowSeconds;

    canvas->setCursor(cursorPlace);
    if (layout == nullptr || !cursorPlace || suspended)
    {
        animating = false;
        return;
    }

    core::ScrollGeometry geometry;
    geometry.viewTop = static_cast<double>(viewport->getViewPositionY());
    geometry.viewHeight = static_cast<double>(viewport->getViewHeight());
    geometry.contentHeight = static_cast<double>(canvas->getHeight());
    geometry.systemTop = static_cast<double>(cursorPlace->systemBounds.y);
    geometry.systemBottom = static_cast<double>(cursorPlace->systemBounds.bottom());

    const bool force = forcePageScroll && scrollMode == core::AutoScrollMode::Page;
    forcePageScroll = false;
    const auto target =
        force ? core::forcedPageTarget(geometry) : core::autoScrollTarget(scrollMode, geometry);
    if (!target)
    {
        animating = false;
        return;
    }

    const juce::ScopedValueSetter<bool> guard(programmaticScroll, true);
    if (scrollMode == core::AutoScrollMode::Page)
    {
        const int y = snapScroll(*target);
        if (y != viewport->getViewPositionY())
            viewport->setViewPosition(0, y);
    }
    else
    {
        if (!animating)
        {
            smoothPosition = geometry.viewTop;
            animating = true;
        }
        smoothPosition = core::smoothScrollStep(smoothPosition, *target, dt);
        const int y = snapScroll(smoothPosition);
        if (y != viewport->getViewPositionY())
            viewport->setViewPosition(0, y);
    }
    lastViewY = viewport->getViewPositionY();
}

} // namespace tss::ui
