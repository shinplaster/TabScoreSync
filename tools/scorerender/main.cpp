// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// scorerender: lays out a Guitar Pro 7/8 (.gp) file with the core library and draws the tab page into
// a PNG with the same ScoreRenderer as the plugin. Developer tool for looking at what the layout and
// the renderer produce without a DAW.
//
//   scorerender --toolbar <out.png> [width [network]]   (draws the toolbar, to check its layout)
//   scorerender --toolbar-standalone <out.png> [width]   (the same for the row 2 of the standalone app)
//   scorerender <file.gp | synth:KIND> <out.png> [--width W] [--zoom Z] [--scale S] [--track N] [--cursor BAR[:PPQ]]
//               [--crop X,Y,W,H] [--canvas] [--window H] [--text-cp HEX[,HEX...]]
//
// synth:dense32, synth:combo32, synth:combo1024 and synth:normal are generated scores for stress measurements (see
// buildSynthScore). W is the page width in output units (default 900), Z the zoom (default 1.0), S the number of image
// pixels per output unit (default 1.0; 2 renders for a HiDPI display), N the track index (default:
// the first pitched track). --cursor draws the highlight and the cursor line like the plugin. --crop saves
// only the rectangle X,Y,W,H (in output units, before the scale) of the page, to look at details.
// --text-cp replaces the section names and the free text of the beats by a text that alternates the given code
// points with the letter a (a stress test of the text rendering, e.g. 2460 or 266D or 4E00).
// The time of the slowest system is always reported. --canvas paints the page through the plugin's
// ScoreCanvas (with its time budget per paint) in as many paints as it needs and reports every paint; --window H
// paints only the top H output units of the page (a window of that height: the first paint of a big editor).

#include "core/gpif/ScoreLoader.h"
#include "core/layout/CursorMapping.h"
#include "core/layout/LayoutEngine.h"
#include "ui/ControlPanel.h"
#include "ui/ScoreCanvas.h"
#include "ui/ScoreFonts.h"
#include "ui/ScoreRenderer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>

#include <juce_gui_basics/juce_gui_basics.h>

namespace
{

using Clock = std::chrono::steady_clock;

double millisecondsSince(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

bool takeValue(int argc, char** argv, int& i, const char* name, std::string& out)
{
    if (std::string(argv[i]) != name || i + 1 >= argc)
        return false;
    out = argv[++i];
    return true;
}


// A synthetic score for stress measurements ("synth:KIND" instead of a file name):
//   dense32     8 bars of 32 onsets (32nd notes), a six-string chord on every onset
//   combo32     like dense32, every note with a technique (hammer-on, slide, bend, palm mute, vibrato, ...)
//               and a text on every beat
//   combo1024   4 bars of 1024 onsets (the limit of the layout), 12 strings, techniques on all of them
//   normal      40 bars of ordinary eighth notes, single notes and some chords (a typical page)
// "KIND:N" makes N bars (e.g. synth:combo32:300).
// Returns std::nullopt for an unknown kind.
std::optional<tss::core::ScoreModel> buildSynthScore(const std::string& spec)
{
    using namespace tss::core;
    // "KIND" or "KIND:BARS" (a different number of bars).
    const auto colon = spec.find(':');
    const std::string kind = spec.substr(0, colon);
    const int barsOverride = colon == std::string::npos ? 0 : std::atoi(spec.c_str() + colon + 1);
    int onsets = 0;
    int barCount = 0;
    int strings = 6;
    bool techniques = false;
    bool chords = true;
    if (kind == "dense32")
    {
        onsets = 32;
        barCount = 8;
    }
    else if (kind == "combo32")
    {
        onsets = 32;
        barCount = 8;
        techniques = true;
    }
    else if (kind == "combo1024")
    {
        onsets = 1024;
        barCount = 4;
        strings = 12;
        techniques = true;
    }
    else if (kind == "normal")
    {
        onsets = 8;
        barCount = 40;
        chords = false;
    }
    else
        return std::nullopt;

    if (barsOverride > 0)
        barCount = std::min(barsOverride, 5000);

    ScoreModel score;
    score.metadata.title = "synthetic " + kind;
    Track track;
    track.name = "Synth";
    track.instrument = InstrumentKind::Guitar;
    for (int s = 0; s < strings; ++s)
        track.tuningMidi.push_back(64 - 5 * s);
    track.staves.emplace_back();

    for (int b = 0; b < barCount; ++b)
    {
        MasterBar master;
        if (b == 0)
            master.section = Section{"A", "Intro"};
        score.masterBars.push_back(master);

        Bar bar;
        Voice voice;
        for (int i = 0; i < onsets; ++i)
        {
            Beat beat;
            beat.start = Rational(i, onsets);
            beat.duration = Rational(1, onsets);
            beat.noteValue = Rational(1, onsets);
            const int noteCount = chords ? strings : (i % 4 == 0 ? 3 : 1);
            for (int n = 0; n < noteCount; ++n)
            {
                Note note;
                note.string = chords ? n + 1 : ((i + b) % strings) + 1;
                if (!chords && i % 4 == 0)
                    note.string = n * 2 + 1;
                note.fret = (i * 7 + n * 3 + b) % 22;
                if (techniques)
                {
                    const int k = (i + n) % 8;
                    note.effects.hammerOnOrigin = k == 0;
                    note.effects.hammerOnDestination = k == 1;
                    note.effects.slides = k == 2 ? SlideFlag::kShift : (k == 3 ? SlideFlag::kLegato : 0u);
                    note.effects.bendKind = k == 4 ? BendKind::Bend : BendKind::None;
                    note.effects.palmMute = k <= 4;
                    note.effects.vibrato = k == 5 ? Vibrato::Wide : Vibrato::None;
                    note.effects.letRing = k >= 5;
                    note.effects.harmonic = k == 6 ? HarmonicType::Natural : HarmonicType::None;
                    note.effects.deadNote = k == 7;
                }
                beat.notes.push_back(note);
            }
            if (techniques)
                beat.effects.text = "t" + std::to_string(i % 100);
            voice.beats.push_back(std::move(beat));
        }
        bar.voices.push_back(std::move(voice));
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    return score;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr,
                     "usage: scorerender <file.gp> <out.png> [--width W] [--zoom Z] [--scale S] [--track N] "
                     "[--cursor BAR[:PPQ]]\n");
        return 2;
    }

    const juce::ScopedJuceInitialiser_GUI juceInit;

    if (std::string(argv[1]) == "--toolbar" || std::string(argv[1]) == "--toolbar-standalone")
    {
        // Developer check of the toolbar: draws the ControlPanel at the given width (default: its minimum) with
        // sample tracks, a long track name and every optional button shown. "--toolbar-standalone" draws the
        // row 2 of the standalone app (manual tempo, 75% rate).
        const bool standalone = std::string(argv[1]) == "--toolbar-standalone";
        const int panelWidth = argc > 3 ? std::atoi(argv[3]) : tss::ui::ControlPanel::kMinWidth;
        const tss::ui::ScoreFonts toolbarFonts;
        tss::ui::ControlPanel panel(toolbarFonts, standalone);
        if (standalone)
        {
            panel.setStandaloneSettings({tss::core::TempoMode::Manual, 87.5, 0.75});
            panel.setPlaying(true);
        }
        panel.setBounds(0, 0, panelWidth, tss::ui::ControlPanel::kPreferredHeight);
        panel.setTracks({{"1. Drums", false},
                         {"2. Lead guitar with a very long name that has to be cut by the button", true},
                         {"3. Bass", true}},
                        1, true);
        panel.setZoom(1.25);
        panel.setScrollMode(tss::core::AutoScrollMode::Smooth);
        panel.setBackToCursorVisible(true);
        panel.setNetworkLoadVisible(argc > 4);
        panel.setFeedback("Score bar 1 = DAW bar 5", false);
        juce::Image image = panel.createComponentSnapshot(panel.getLocalBounds(), false, 1.0f);
        juce::Image background(juce::Image::RGB, image.getWidth(), image.getHeight(), true);
        {
            juce::Graphics g(background);
            g.fillAll(juce::Colour(0xff1e1e24));
            g.drawImageAt(image, 0, 0);
        }
        const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat png;
        if (!stream.openedOk() || !png.writeImageToStream(background, stream))
            return 1;
        std::printf("%s: toolbar %d x %d\n", argv[2], image.getWidth(), image.getHeight());
        return 0;
    }

    double width = 900.0;
    double zoom = 1.0;
    double scale = 1.0;
    int track = -1;
    int cursorBar = -1;
    double cursorPpq = 0.0;
    bool crop = false;
    bool canvasMode = false;
    double windowHeight = 0.0; // --window: the height of the visible area in --canvas mode (0 = the whole page)
    std::string textCodePoints;
    double cropRect[4] = {0.0, 0.0, 0.0, 0.0};
    for (int i = 3; i < argc; ++i)
    {
        std::string value;
        if (takeValue(argc, argv, i, "--width", value))
            width = std::atof(value.c_str());
        else if (takeValue(argc, argv, i, "--zoom", value))
            zoom = std::atof(value.c_str());
        else if (takeValue(argc, argv, i, "--scale", value))
            scale = std::atof(value.c_str());
        else if (takeValue(argc, argv, i, "--track", value))
            track = std::atoi(value.c_str());
        else if (takeValue(argc, argv, i, "--text-cp", value))
            textCodePoints = value;
        else if (takeValue(argc, argv, i, "--window", value))
            windowHeight = std::atof(value.c_str());
        else if (std::string(argv[i]) == "--canvas")
            canvasMode = true;
        else if (takeValue(argc, argv, i, "--crop", value))
        {
            const char* cursor = value.c_str();
            crop = true;
            for (int k = 0; k < 4 && crop; ++k)
            {
                char* next = nullptr;
                cropRect[k] = std::strtod(cursor, &next);
                crop = next != cursor && (k == 3 || *next == ',');
                if (crop && k < 3)
                    cursor = next + 1; // past the comma (never past the end of the string)
            }
            if (!crop)
            {
                std::fprintf(stderr, "invalid --crop (expected X,Y,W,H)\n");
                return 2;
            }
        }
        else if (takeValue(argc, argv, i, "--cursor", value))
        {
            cursorBar = std::atoi(value.c_str());
            const auto colon = value.find(':');
            if (colon != std::string::npos)
                cursorPpq = std::atof(value.c_str() + colon + 1);
        }
        else
        {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return 2;
        }
    }

    // Sane ranges: the layout clamps width and zoom itself; the scale and the size of the PNG are the tool's.
    if (!std::isfinite(width) || !std::isfinite(zoom) || !std::isfinite(scale) || scale < 0.25 || scale > 8.0)
    {
        std::fprintf(stderr, "invalid --width, --zoom or --scale (scale must be 0.25 to 8)\n");
        return 2;
    }
    width = std::clamp(width, tss::core::LayoutSettings::kMinWidth, 20000.0);
    zoom = std::clamp(zoom, tss::core::LayoutSettings::kMinZoom, tss::core::LayoutSettings::kMaxZoom);

    auto stageStart = Clock::now();
    tss::core::LoadResult loaded;
    const std::string input = argv[1];
    if (input.rfind("synth:", 0) == 0)
    {
        loaded.score = buildSynthScore(input.substr(6));
        if (!loaded.score)
        {
            std::fprintf(stderr, "unknown synthetic score (dense32, combo32, combo1024, normal)\n");
            return 2;
        }
    }
    else
        loaded = tss::core::loadScore(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
    if (!loaded.ok())
    {
        std::fprintf(stderr, "load failed: %s\n", loaded.message.c_str());
        return 1;
    }

    if (!textCodePoints.empty())
    {
        juce::String pattern;
        for (int rep = 0; rep < 60; ++rep)
        {
            const char* cursor = textCodePoints.c_str();
            while (*cursor != 0)
            {
                char* next = nullptr;
                pattern += juce::String::charToString(static_cast<juce::juce_wchar>(std::strtol(cursor, &next, 16)));
                pattern += "a";
                cursor = *next == ',' ? next + 1 : next;
                if (next == cursor && *next != 0)
                    break;
            }
        }
        const std::string text = pattern.toStdString();
        for (auto& master : loaded.score->masterBars)
            master.section = tss::core::Section{text, text};
        for (auto& scoreTrack : loaded.score->tracks)
            for (auto& staff : scoreTrack.staves)
                for (auto& bar : staff.bars)
                    for (auto& voice : bar.voices)
                        for (auto& beat : voice.beats)
                            beat.effects.text = text;
    }

    const double loadMs = millisecondsSince(stageStart);
    const tss::ui::ScoreFonts fonts;
    const tss::ui::ScoreRenderer renderer(fonts);

    tss::core::LayoutSettings settings;
    settings.trackIndex = track >= 0 ? track : tss::core::firstTabTrackIndex(*loaded.score);
    settings.zoom = zoom;
    settings.availableWidth = width;
    stageStart = Clock::now();
    const auto layout = tss::core::layoutScore(*loaded.score, settings, fonts.metrics());
    if (!layout || !layout->ok())
    {
        std::fprintf(stderr, "nothing to draw (layout status %d)\n", layout ? static_cast<int>(layout->status) : -1);
        return 1;
    }

    constexpr double kMaxPixels = 64.0e6;
    constexpr double kMaxSide = 32000.0;
    const double wantedWidth = std::ceil(layout->pageWidth * scale);
    const double wantedHeight = std::ceil(static_cast<double>(layout->totalHeight) * scale);
    if (wantedWidth > kMaxSide || wantedHeight > kMaxSide || wantedWidth * wantedHeight > kMaxPixels)
    {
        std::fprintf(stderr, "the image would be %.0f x %.0f px: too big (limit %.0f px per side, %.0f million px)\n",
                     wantedWidth, wantedHeight, kMaxSide, kMaxPixels / 1.0e6);
        return 1;
    }
    const double layoutMs = millisecondsSince(stageStart);
    const int imageWidth = static_cast<int>(wantedWidth);
    const int imageHeight = static_cast<int>(wantedHeight);
    stageStart = Clock::now();
    double slowestMs = 0.0;
    std::size_t slowestIndex = 0;
    juce::Image page(juce::Image::RGB, imageWidth, imageHeight, true);
    {
        juce::Graphics g(page);
        g.fillAll(renderer.palette().paper);
        // The first render loads the fonts: do it once before timing the systems.
        (void) renderer.renderSystem(*layout, 0, static_cast<float>(scale));
        for (std::size_t i = 0; i < layout->systems.size(); ++i)
        {
            const auto systemStart = Clock::now();
            const auto system = renderer.renderSystem(*layout, i, static_cast<float>(scale));
            const double systemMs = millisecondsSince(systemStart);
            if (systemMs > slowestMs)
            {
                slowestMs = systemMs;
                slowestIndex = i;
            }
            g.drawImageAt(system.image, 0, system.firstRow);
        }

        if (cursorBar >= 0)
        {
            if (const auto place = tss::core::locateCursor(*layout, cursorBar, cursorPpq))
            {
                g.addTransform(juce::AffineTransform::scale(static_cast<float>(scale)));
                g.setColour(renderer.palette().highlight);
                g.fillRect(juce::Rectangle<float>(place->barRect.x, place->barRect.y, place->barRect.w,
                                                  place->barRect.h));
                g.setColour(renderer.palette().cursor);
                g.fillRect(juce::Rectangle<float>(place->x - 1.0f, place->lineTop - 3.0f, 2.0f,
                                                  place->lineBottom - place->lineTop + 6.0f));
            }
        }
    }

    const double renderMs = millisecondsSince(stageStart);

    if (canvasMode)
    {
        // The plugin's path: ScoreCanvas renders the systems of a paint one by one until its time budget is
        // used up and asks for another paint for the rest. Here the repaints are done by hand.
        tss::ui::ScoreCanvas canvas(renderer);
        const int logicalWidth = static_cast<int>(std::ceil(layout->pageWidth));
        const int logicalHeight = static_cast<int>(std::ceil(static_cast<double>(layout->totalHeight)));
        canvas.setBounds(0, 0, logicalWidth, logicalHeight);
        const auto grabArea = juce::Rectangle<int>(0, 0, logicalWidth,
                                                   windowHeight > 0.0 ? std::min(logicalHeight, static_cast<int>(windowHeight))
                                                                      : logicalHeight);
        canvas.setLayout(std::make_shared<const tss::core::LayoutResult>(*layout));
        int passes = 0;
        double longest = 0.0;
        double total = 0.0;
        do
        {
            const auto passStart = Clock::now();
            page = canvas.createComponentSnapshot(grabArea, false, static_cast<float>(scale));
            const double passMs = millisecondsSince(passStart);
            const auto& stats = canvas.getLastPaintStats();
            std::printf("  paint %d: %d rendered, %d left, canvas paint %.1f ms (with the snapshot: %.1f ms)\n", ++passes,
                        stats.rendered, stats.deferred, stats.milliseconds, passMs);
            longest = std::max(longest, passMs);
            total += passMs;
        } while (canvas.hasPendingSystems() && passes < 100000);
        std::printf("canvas: %d paints, longest %.1f ms, total %.1f ms\n", passes, longest, total);
    }
    const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
    out.deleteFile();
    juce::FileOutputStream stream(out);
    if (!stream.openedOk())
    {
        std::fprintf(stderr, "cannot write %s\n", argv[2]);
        return 1;
    }
    juce::PNGImageFormat png;
    juce::Image output = page;
    if (crop)
        output = page.getClippedImage(juce::Rectangle<int>(static_cast<int>(cropRect[0] * scale), static_cast<int>(cropRect[1] * scale),
                                                           static_cast<int>(cropRect[2] * scale), static_cast<int>(cropRect[3] * scale))
                                          .getIntersection(page.getBounds()));
    if (!png.writeImageToStream(output, stream))
    {
        std::fprintf(stderr, "PNG encoding failed\n");
        return 1;
    }

    std::printf("%s: %zu systems, %d x %d px, strings=%d%s | load %.1f ms, layout %.1f ms, render %.1f ms, slowest system %.1f ms (#%zu)\n",
                argv[2], layout->systems.size(), imageWidth, imageHeight, layout->stringCount,
                layout->truncated ? ", TRUNCATED" : "", loadMs, layoutMs, renderMs, slowestMs, slowestIndex);
    return 0;
}
