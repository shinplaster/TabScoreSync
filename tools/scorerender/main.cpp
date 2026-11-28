// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// scorerender: lays out a Guitar Pro 7/8 (.gp) file with the core library and draws the tab page into
// a PNG with the same ScoreRenderer as the plugin. Developer tool for looking at what the layout and
// the renderer produce without a DAW.
//
//   scorerender --toolbar <out.png> [width [network|save|mixed]]   (draws the toolbar, to check its layout)
//   scorerender --toolbar-standalone <out.png> [width [click volume %|score]]   (the same for the row 2 of the standalone app)
//   scorerender --track-rows <out.png> [capped]   (draws the rows of the track list; "capped" = 8 tracks shown)
//   scorerender --info <out.png> [width]   (draws the info panel with sample rows)
//   scorerender --about <out.png> [width [height]]   (draws the About box over an editor-coloured background)
//   scorerender --statusbar <out.png> [width]   (draws the status bar with the "host is not processing" hint)
//   scorerender --practice-panel <out.png> [height [whole|bars [audio state]]]   (the practice panel of the standalone app)
//   scorerender --countin-overlay <out.png>   (the countdown of a count-in)
//   scorerender --manual-screenshots <dir> [fixture.gp]   (the practice pictures of the user manual, from a fixture)
//   scorerender --perf <file.gp | synth:KIND> [--runs N] [--notation tab|standard|both] [--horizontal] [--tracks all]
//               [--width W] [--window H] [--scale S]   (times load, layout and first paint stage by stage)
//   scorerender <file.gp | synth:KIND> <out.png> [--width W] [--zoom Z] [--scale S] [--track N] [--cursor BAR[:PPQ]]
//               [--crop X,Y,W,H] [--canvas] [--dark] [--window H] [--text-cp HEX[,HEX...]]
//               [--horizontal [--pin-header-at X] [--view-x X] [--window-width W]]
//               [--notation tab|standard|both|auto]
//               [--tracks N,N,...|all] [--track-notation N=tab|standard|both,...]
//
// --tracks shows several tracks at once (Phase 6b; the first track of the list is the top one); a track without an entry of
// --track-notation is drawn in the notation of --notation (auto: the default of the track).
// synth:dense32, synth:combo32, synth:combo1024, synth:normal, synth:band8 and synth:drums are generated scores for stress measurements (see
// buildSynthScore). W is the page width in output units (default 900), Z the zoom (default 1.0), S the number of image
// pixels per output unit (default 1.0; 2 renders for a HiDPI display), N the track index (default:
// the first pitched track). --cursor draws the highlight and the cursor line like the plugin. --crop saves
// only the rectangle X,Y,W,H (in output units, before the scale) of the page, to look at details.
// --text-cp replaces the section names and the free text of the beats by a text that alternates the given code
// points with the letter a (a stress test of the text rendering, e.g. 2460 or 266D or 4E00).
// The time of the slowest system is always reported. --canvas paints the page through the plugin's
// ScoreCanvas (with its time budget per paint) in as many paints as it needs and reports every paint; --window H
// paints only the top H output units of the page (a window of that height: the first paint of a big editor).
// --dark draws with the colours of the dark score (the paper, the ink, the cursor and, with --canvas, the range).
// --horizontal lays the score out as one row (LayoutMode::Horizontal; the PNG is as wide as the row, use --crop to see a
// part of it). --pin-header-at X draws the pinned header (clefs, tuning names and capo) at x = X over the row, as the view
// does when it is scrolled to X. In --canvas mode --view-x X (may be fractional: sub-pixel scrolling) and --window-width W
// paint the part of the row that a window of that width shows when scrolled to X (the header pinned unless --no-pin).

#include "core/gpif/ScoreFileLoader.h"
#include "core/gpif/ScoreLoader.h"
#include "core/layout/CursorMapping.h"
#include "core/layout/LayoutDump.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/NotationDefaults.h"
#include "core/Version.h"
#include "core/score/LoadedScore.h"
#include "core/sync/AudioTrackStatus.h"
#include "ui/AboutOverlay.h"
#include "ui/ControlPanel.h"
#include "ui/CountInOverlay.h"
#include "ui/PracticePanel.h"
#include "ui/InfoPanel.h"
#include "ui/ScoreCanvas.h"
#include "ui/ScoreFonts.h"
#include "ui/ScoreRenderer.h"
#include "ui/StatusBar.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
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
//   drums       40 bars of a drum kit (two voices: 32nd notes, ghost notes, flams, rolls; Phase 6c)
//   band8       40 bars of 8 tracks to show together (--tracks all): guitars, a bass, a piano (grand staff), two tracks without
//               strings, with different rhythms (eighths, triplets, sixteenths) so that the columns of the tracks differ
// "KIND:N" makes N bars (e.g. synth:combo32:300).
// Returns std::nullopt for an unknown kind.
/** synth:band8: eight tracks that are drawn together (see buildSynthScore). */
tss::core::ScoreModel buildBand8Score(int barCount)
{
    using namespace tss::core;
    struct Part
    {
        const char* name;
        const char* shortName;
        int strings;     // 0: no strings (a piano, a voice)
        int staves;
        int onsets;      // per bar
        int chordNotes;  // notes per beat at most
        int divisor;     // beats start at i / divisor of the bar: 3 * k for triplets
    };
    static constexpr Part kParts[8] = {{"Rhythm Guitar", "Gtr", 6, 1, 8, 3, 8},   {"Lead Guitar", "Ld.", 6, 1, 16, 1, 16},
                                       {"Bass", "Bs", 4, 1, 4, 1, 4},             {"Piano", "Pno", 0, 2, 8, 2, 8},
                                       {"Vocals", "Vox", 0, 1, 6, 1, 6},          {"Acoustic Guitar", "Ac.", 6, 1, 12, 4, 12},
                                       {"Seven String", "Gt7", 7, 1, 8, 2, 8},    {"Strings", "Str", 0, 1, 16, 3, 16}};
    ScoreModel score;
    score.metadata.title = "synthetic band8";
    for (int b = 0; b < barCount; ++b)
    {
        MasterBar master;
        if (b == 0)
            master.section = Section{"A", "Intro"};
        score.masterBars.push_back(master);
    }
    for (const Part& part : kParts)
    {
        Track track;
        track.name = part.name;
        track.shortName = part.shortName;
        track.instrument = part.strings > 0 ? InstrumentKind::Guitar : InstrumentKind::Other;
        track.tabCapable = part.strings > 0;
        for (int s = 0; s < part.strings; ++s)
            track.tuningMidi.push_back(part.strings == 4 ? 43 - 5 * s : 64 - 5 * s);
        track.staves.resize(static_cast<std::size_t>(part.staves));
        for (int st = 0; st < part.staves; ++st)
            for (int b = 0; b < barCount; ++b)
            {
                Bar bar;
                Voice voice;
                for (int i = 0; i < part.onsets; ++i)
                {
                    Beat beat;
                    beat.start = Rational(i, part.divisor);
                    beat.duration = Rational(1, part.divisor);
                    beat.noteValue = Rational(1, part.divisor);
                    const int noteCount = 1 + (i + b) % part.chordNotes;
                    for (int n = 0; n < noteCount; ++n)
                    {
                        Note note;
                        if (part.strings > 0)
                        {
                            note.string = (n * 2 + i + b) % part.strings + 1;
                            note.fret = (i * 5 + n * 3 + b) % 20;
                            note.midiPitch = track.tuningMidi[static_cast<std::size_t>(note.string - 1)] + note.fret;
                        }
                        else
                            note.midiPitch = (st == 0 ? 67 : 48) + (i * 2 + n * 4 + b) % 14;
                        beat.notes.push_back(note);
                    }
                    voice.beats.push_back(std::move(beat));
                }
                bar.voices.push_back(std::move(voice));
                track.staves[static_cast<std::size_t>(st)].bars.push_back(std::move(bar));
            }
        score.tracks.push_back(std::move(track));
    }
    return score;
}

/**
 * synth:drums: one drum track of two voices (Phase 6c). Voice 1 plays a 32nd note on every onset of the bar (hi-hat, an open hi-hat,
 * a crash, a china, a ride bell on a ledger line), ghost notes, a flam (a grace note) every 16th and a tremolo (roll) on some notes;
 * voice 2 plays the kick and the snare on the quarter notes, with a rim shot and a tom, and a rest.
 */
tss::core::ScoreModel buildDrumsScore(int barCount)
{
    using namespace tss::core;
    ScoreModel score;
    score.metadata.title = "synthetic drums";
    for (int b = 0; b < barCount; ++b)
    {
        MasterBar master;
        if (b == 0)
            master.section = Section{"A", "Intro"};
        score.masterBars.push_back(master);
    }
    Track track;
    track.name = "Drumkit";
    track.shortName = "dr.";
    track.instrument = InstrumentKind::Drums;
    track.instrumentType = "drumKit";
    track.tabCapable = false;
    using Head = DrumNotehead;
    const auto add = [&](const char* type, int staffLine, std::array<Head, 3> heads, int midi)
    {
        DrumArticulation a;
        a.elementType = type;
        a.staffLine = staffLine;
        a.noteheads = heads;
        a.outputMidi = midi;
        track.drumKit.push_back(a);
        track.articulationMidi.push_back(midi);
        return static_cast<int>(track.drumKit.size()) - 1;
    };
    const int snare = add("snare", 3, {Head::Black, Head::Half, Head::Whole}, 38);
    const int rimShot = add("snare", 3, {Head::DiamondWhite, Head::DiamondWhite, Head::DiamondWhite}, 38);
    const int hatClosed = add("hiHat", -1, {Head::XBlack, Head::XBlack, Head::XBlack}, 42);
    const int hatOpen = add("hiHat", -1, {Head::CircleX, Head::CircleX, Head::CircleX}, 46);
    const int kick = add("kickDrum", 7, {Head::Black, Head::Half, Head::Whole}, 36);
    const int crash = add("cymbal", -2, {Head::HeavyX, Head::HeavyX, Head::HeavyX}, 49);
    const int tom = add("tom", 4, {Head::Black, Head::Half, Head::Whole}, 47);
    const int china = add("cymbal", -3, {Head::HeavyXHat, Head::HeavyXHat, Head::HeavyXHat}, 52);
    const int bell = add("cymbal", 0, {Head::DiamondWhite, Head::DiamondWhite, Head::DiamondWhite}, 53);
    const int golpe = add("golpe", -21, {Head::Null, Head::Null, Head::Null}, 62);
    track.staves.resize(1);
    constexpr int kOnsets = 32;
    for (int b = 0; b < barCount; ++b)
    {
        Bar bar;
        Voice upper;
        for (int i = 0; i < kOnsets; ++i)
        {
            const auto makeNote = [&](int articulation)
            {
                Note note;
                note.articulation = articulation;
                note.midiPitch = track.articulationMidi[static_cast<std::size_t>(articulation)];
                return note;
            };
            if (i % 16 == 7)
            {
                // A flam: a snare grace note before the beat.
                Beat grace;
                grace.start = Rational(i, kOnsets);
                grace.duration = Rational(1, 32);
                grace.noteValue = Rational(1, 32);
                grace.grace = GraceType::BeforeBeat;
                grace.notes.push_back(makeNote(snare));
                upper.beats.push_back(std::move(grace));
            }
            Beat beat;
            beat.start = Rational(i, kOnsets);
            beat.duration = Rational(1, kOnsets);
            beat.noteValue = Rational(1, kOnsets);
            int articulation = hatClosed;
            if (i % 16 == 0)
                articulation = (b % 2 == 0) ? crash : china;
            else if (i % 8 == 4)
                articulation = hatOpen;
            else if (i % 16 == 10)
                articulation = bell;
            beat.notes.push_back(makeNote(articulation));
            if (i % 8 == 3)
            {
                Note ghost = makeNote(snare);
                ghost.effects.ghost = true;
                beat.notes.push_back(ghost);
            }
            if (i % 8 == 6)
                beat.notes.push_back(makeNote(golpe));
            if (i % 12 == 5)
                beat.effects.tremoloSlashes = 2;
            upper.beats.push_back(std::move(beat));
        }
        Voice lower;
        for (int q = 0; q < 4; ++q)
        {
            Beat beat;
            beat.start = Rational(q, 4);
            beat.duration = Rational(1, 4);
            beat.noteValue = Rational(1, 4);
            if (q == 3 && b % 4 == 3)
            {
                beat.isRest = true; // (a rest of the lower voice: not drawn)
            }
            else if (q % 2 == 0)
            {
                Note note;
                note.articulation = kick;
                note.midiPitch = 36;
                beat.notes.push_back(note);
            }
            else
            {
                Note note;
                note.articulation = (b % 2 == 0) ? snare : rimShot;
                note.midiPitch = 38;
                beat.notes.push_back(note);
                if (q == 3)
                {
                    Note t;
                    t.articulation = tom;
                    t.midiPitch = 47;
                    beat.notes.push_back(t);
                }
            }
            lower.beats.push_back(std::move(beat));
        }
        bar.voices.push_back(std::move(upper));
        bar.voices.push_back(std::move(lower));
        track.staves[0].bars.push_back(std::move(bar));
    }
    score.tracks.push_back(std::move(track));
    return score;
}

std::optional<tss::core::ScoreModel> buildSynthScore(const std::string& spec)
{
    using namespace tss::core;
    // "KIND" or "KIND:BARS" (a different number of bars).
    const auto colon = spec.find(':');
    const std::string kind = spec.substr(0, colon);
    const int barsOverride = colon == std::string::npos ? 0 : std::atoi(spec.c_str() + colon + 1);
    if (kind == "band8")
        return buildBand8Score(barsOverride > 0 ? std::min(barsOverride, 5000) : 40);
    if (kind == "drums")
        return buildDrumsScore(barsOverride > 0 ? std::min(barsOverride, 5000) : 40);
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
/**
 * scorerender --perf FILE.gp|synth:KIND [--runs N] [--notation tab|standard|both] [--horizontal] [--tracks all]
 *               [--width W] [--window H] [--scale S]
 *
 * Times "load and first display" stage by stage, as the plugin does it (ScoreLoadService::runRestore, then LayoutService, then the
 * first paints of ScoreCanvas): read + hash + parse of the file (loadScoreFile, bytes kept like the plugin does), buildLoadedScore
 * (both timelines, no tempo maps: the plugin build), layoutScore of the whole score, and the paints of a W x H window (default
 * 876 x 450, the score area of the default editor) with a fresh canvas until nothing is pending. One line per run; "first paint" is
 * the first pass, "display" all passes. The paints go into a software image (not createComponentSnapshot: that clears a native
 * image, which on Windows with Direct2D can wait for the GPU for hundreds of milliseconds and says nothing about the plugin).
 */
int runPerf(int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: scorerender --perf <file.gp | synth:KIND> [options]\n");
        return 2;
    }
    const std::string input = argv[2];
    int runs = 5;
    double width = 876.0;
    double windowHeight = 450.0;
    double scale = 1.0;
    bool horizontal = false;
    std::string tracksArg;
    tss::core::NotationMode notation = tss::core::NotationMode::Tab;
    for (int i = 3; i < argc; ++i)
    {
        std::string value;
        if (takeValue(argc, argv, i, "--runs", value))
            runs = std::max(1, std::atoi(value.c_str()));
        else if (takeValue(argc, argv, i, "--width", value))
            width = std::atof(value.c_str());
        else if (takeValue(argc, argv, i, "--window", value))
            windowHeight = std::atof(value.c_str());
        else if (takeValue(argc, argv, i, "--scale", value))
            scale = std::atof(value.c_str());
        else if (takeValue(argc, argv, i, "--tracks", value))
            tracksArg = value;
        else if (takeValue(argc, argv, i, "--notation", value))
            notation = value == "standard" ? tss::core::NotationMode::Standard
                       : value == "both"   ? tss::core::NotationMode::Both
                                           : tss::core::NotationMode::Tab;
        else if (std::string(argv[i]) == "--horizontal")
            horizontal = true;
        else
        {
            std::fprintf(stderr, "unknown --perf argument: %s\n", argv[i]);
            return 2;
        }
    }

    auto stageStart = Clock::now();
    const tss::ui::ScoreFonts fonts;
    const tss::ui::ScoreRenderer renderer(fonts);
    std::printf("fonts constructed: %.1f ms (once per process)\n", millisecondsSince(stageStart));
    // The first native image of a process can take a long time (Direct2D device creation on Windows). It is timed apart and kept
    // alive, so that the runs below measure the steady state (the plugin keeps images in its canvas cache the same way).
    stageStart = Clock::now();
    const juce::Image keepDeviceWarm(juce::Image::RGB, 64, 64, false);
    std::printf("first native image: %.1f ms (once per process)\n", millisecondsSince(stageStart));

    for (int run = 1; run <= runs; ++run)
    {
        const auto runStart = Clock::now();
        // 1. File read, hash and parse.
        stageStart = Clock::now();
        tss::core::LoadResult loaded;
        std::shared_ptr<const juce::MemoryBlock> bytes;
        if (input.rfind("synth:", 0) == 0)
            loaded.score = buildSynthScore(input.substr(6));
        else
        {
            auto file = tss::core::loadScoreFile(juce::File::getCurrentWorkingDirectory().getChildFile(input), true);
            loaded = std::move(file.load);
            bytes = std::move(file.bytes);
        }
        if (!loaded.ok())
        {
            std::fprintf(stderr, "load failed: %s\n", loaded.message.c_str());
            return 1;
        }
        const double parseMs = millisecondsSince(stageStart);

        // 2. The LoadedScore (both timelines).
        stageStart = Clock::now();
        tss::core::ScoreSource source;
        source.bytes = bytes;
        const auto score = tss::core::buildLoadedScore(juce::File(), std::move(loaded), nullptr, false, std::move(source));
        const double buildMs = millisecondsSince(stageStart);
        if (score == nullptr)
            return 1;

        // 3. The layout of the whole score (what LayoutService runs on its thread).
        tss::core::LayoutSettings settings;
        settings.trackIndex = tss::core::firstTabTrackIndex(score->model);
        settings.availableWidth = width;
        settings.mode = horizontal ? tss::core::LayoutMode::Horizontal : tss::core::LayoutMode::Page;
        settings.notation = notation;
        if (tracksArg == "all")
            for (std::size_t t = 0; t < score->model.tracks.size() && t < tss::core::kMaxShownTracks; ++t)
                settings.tracks.push({static_cast<int>(t), notation});
        settings = settings.normalized();
        stageStart = Clock::now();
        auto laidOut = tss::core::layoutScore(score->model, settings, fonts.metrics());
        const double layoutMs = millisecondsSince(stageStart);
        if (!laidOut || !laidOut->ok())
        {
            std::fprintf(stderr, "nothing to draw\n");
            return 1;
        }
        // Moved into the shared pointer the way LayoutService publishes it (no copy).
        const std::shared_ptr<const tss::core::LayoutResult> layout =
            std::make_shared<const tss::core::LayoutResult>(std::move(*laidOut));

        // 4. The paints of the first display (a fresh canvas: nothing cached).
        stageStart = Clock::now();
        tss::ui::ScoreCanvas canvas(renderer);
        const int logicalWidth = static_cast<int>(std::ceil(layout->pageWidth));
        const int logicalHeight = static_cast<int>(std::ceil(static_cast<double>(layout->totalHeight)));
        canvas.setBounds(0, 0, logicalWidth, logicalHeight);
        const auto area = juce::Rectangle<int>(0, 0, horizontal ? std::min(logicalWidth, static_cast<int>(width)) : logicalWidth,
                                               std::min(logicalHeight, static_cast<int>(windowHeight)));
        canvas.setVisibleArea(area);
        canvas.setLayout(layout);
        juce::Component holder;
        holder.setBounds(area);
        if (horizontal)
        {
            holder.addAndMakeVisible(canvas);
            canvas.setTopLeftPosition(0, 0);
        }
        const int pixelWidth = static_cast<int>(std::ceil(area.getWidth() * scale));
        const int pixelHeight = static_cast<int>(std::ceil(area.getHeight() * scale));
        int passes = 0;
        double firstPassMs = 0.0;
        do
        {
            const auto passStart = Clock::now();
            juce::Image target(juce::Image::RGB, pixelWidth, pixelHeight, false, juce::SoftwareImageType());
            juce::Graphics g(target);
            g.addTransform(juce::AffineTransform::scale(static_cast<float>(scale)));
            if (horizontal)
                holder.paintEntireComponent(g, true);
            else
                canvas.paintEntireComponent(g, true);
            if (++passes == 1)
                firstPassMs = millisecondsSince(passStart);
            if (run == 1)
                std::printf("  paint %d: %d rendered, %d left, canvas paint %.1f ms\n", passes, canvas.getLastPaintStats().rendered,
                            canvas.getLastPaintStats().deferred, canvas.getLastPaintStats().milliseconds);
        } while (canvas.hasPendingSystems() && passes < 100000);
        const double paintMs = millisecondsSince(stageStart);
        const double totalMs = millisecondsSince(runStart);
        std::printf("run %d: parse %.1f | loaded %.1f | layout %.1f (%zu systems) | first paint %.1f, display %.1f (%d paints) | "
                    "TOTAL %.1f ms\n",
                    run, parseMs, buildMs, layoutMs, layout->systems.size(), firstPassMs, paintMs, passes, totalMs);
    }
    return 0;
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

    if (std::string(argv[1]) == "--perf")
        return runPerf(argc, argv);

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
            // A fourth argument "score" draws Tempo: Score (the BPM field and its unit dimmed).
            const bool scoreTempo = argc > 4 && std::string(argv[4]) == "score";
            panel.setStandaloneSettings(
                {scoreTempo ? tss::core::TempoMode::Score : tss::core::TempoMode::Manual, 87.5, 0.75});
            panel.setPlaying(true);
            panel.setCountIn(true); // the toggle in its "on" state
            // Otherwise a fourth argument turns the click on at that volume in percent (the icon and the value beside
            // the slider); without it the click is off at the default volume.
            if (argc > 4 && !scoreTempo)
                panel.setMetronomeSettings({true, std::atoi(argv[4]) / 100.0});
        }
        panel.setBounds(0, 0, panelWidth, tss::ui::ControlPanel::kPreferredHeight);
        // A fourth argument "mixed" shows three tracks that disagree on the notation (the "+2" of the track button, and
        // the toolbar toggles in neither state).
        const bool mixed = argc > 4 && std::string(argv[4]) == "mixed";
        using tss::core::NotationMode;
        panel.setTracks({{"1. Drums", false, false},
                         {"2. Lead guitar with a very long name that has to be cut by the button", true, true},
                         {"3. Bass", true, true},
                         {"4. Piano", true, false}},
                        {{false, NotationMode::Tab},
                         {true, NotationMode::Both},
                         {mixed, NotationMode::Tab},
                         {mixed, NotationMode::Standard}},
                        true);
        panel.setNotation(NotationMode::Both, true, mixed);
        panel.setZoom(1.25);
        panel.setScrollMode(tss::core::AutoScrollMode::Smooth);
        panel.setLayoutMode(tss::core::LayoutMode::Horizontal); // shows the pin toggle
        panel.setBackToCursorVisible(true);
        panel.setExpandRepeats(true); // the icon toggles in their "on" state (the defaults)
        panel.setFollow(true);
        // A fourth argument shows the network button, or the "Save in project" button when it is "save".
        const bool saveShown = argc > 4 && std::string(argv[4]) == "save";
        panel.setNetworkLoadVisible(argc > 4 && !saveShown && !mixed);
        panel.setSaveVersionVisible(saveShown);
        panel.setDisplayOffset(-40.0);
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

    if (std::string(argv[1]) == "--practice-panel")
    {
        // Developer check of the practice panel of the standalone app:
        // "--practice-panel out.png [HEIGHT] [whole|bars] [AUDIO]" draws it at its width and the given height (default
        // 620; a low one shows the scrolling gradient) with the bar range 5-10 and repeat on, or the whole song. AUDIO
        // is the state of the Audio track section: ready (default), off, stretch, notempo, loading, none or failed.
        const int height = argc > 3 ? std::atoi(argv[3]) : 620;
        const bool whole = argc > 4 && std::string(argv[4]) == "whole";
        const std::string audioState = argc > 5 ? argv[5] : "ready";
        const tss::ui::ScoreFonts panelFonts;
        tss::ui::PracticePanel panel(panelFonts);
        tss::core::PracticeSettings practice;
        practice.repeat = true;
        practice.panelShown = true;
        practice.hasBars = true;
        practice.fromBar = 5;
        practice.toBar = 10;
        practice.rangeMode = whole ? tss::core::RepeatRangeMode::WholeSong : tss::core::RepeatRangeMode::Bars;
        practice.countIn = true;
        practice.countInBars = 2;
        practice.countInEveryPass = true;
        practice.trainer = true;
        panel.setPractice(practice, true, "Entries 5-13 of the playback order");
        panel.setTrainerProgress(true, 3, 0.70, 2, 9, {});
        {
            using namespace tss::core;
            AudioLoadStatus status{AudioLoadState::Ready, "WAV \xC2\xB7 48 kHz \xC2\xB7 3:58"};
            AudioBlocker blocker = AudioBlocker::None;
            double rate = 1.0;
            tss::ui::AudioTrackView view;
            if (audioState == "off")
            {
                blocker = AudioBlocker::SwitchedOff;
                view.settings.enabled = false;
            }
            else if (audioState == "stretch")
                rate = 0.7;
            else if (audioState == "notempo")
                blocker = AudioBlocker::NeedsTempoScore;
            else if (audioState == "loading")
                status = {AudioLoadState::Loading, {}};
            else if (audioState == "none")
                status = {AudioLoadState::NoTrack, {}};
            else if (audioState == "failed")
                status = {AudioLoadState::Failed, "This audio format (AAC / M4A) is not supported yet."};
            const auto text = audioPanelText(status, blocker, 14, rate);
            view.available = text.available;
            view.playable = text.playable;
            view.format = juce::String::fromUTF8(text.format.c_str());
            view.state = juce::String::fromUTF8(text.state.c_str());
            view.warning = text.warning;
            panel.setAudioTrack(view);
        }
        panel.setBounds(0, 0, tss::ui::PracticePanel::kWidth, height);
        const juce::Image image = panel.createComponentSnapshot(panel.getLocalBounds(), false, 2.0f);
        const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat png;
        if (!stream.openedOk() || !png.writeImageToStream(image, stream))
            return 1;
        std::printf("%s: practice panel %d x %d\n", argv[2], image.getWidth(), image.getHeight());
        return 0;
    }

    if (std::string(argv[1]) == "--countin-overlay")
    {
        // Developer check of the countdown that the standalone app shows over the score during a count-in.
        const tss::ui::ScoreFonts overlayFonts;
        tss::ui::CountInOverlay overlay(overlayFonts);
        overlay.setContent(3, juce::String::fromUTF8("Bar 5 \xc2\xb7 4/4 \xc2\xb7 84 BPM (70%)"));
        overlay.setBounds(0, 0, tss::ui::CountInOverlay::kWidth, tss::ui::CountInOverlay::kHeight);
        const juce::Image snapshot = overlay.createComponentSnapshot(overlay.getLocalBounds(), false, 2.0f);
        juce::Image image(juce::Image::RGB, snapshot.getWidth(), snapshot.getHeight(), true);
        {
            juce::Graphics g(image);
            g.fillAll(juce::Colour(0xfffbfaf4)); // the paper of the score
            g.drawImageAt(snapshot, 0, 0);
        }
        const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat png;
        if (!stream.openedOk() || !png.writeImageToStream(image, stream))
            return 1;
        std::printf("%s: count-in overlay\n", argv[2]);
        return 0;
    }

    if (std::string(argv[1]) == "--manual-screenshots")
    {
        // The screenshots of the user manual (docs/manual/images/), drawn with the app's own components laid out as the
        // standalone editor lays them out (toolbar, score, practice panel, status bar), from a fixture of the repository:
        // "--manual-screenshots OUTDIR [FIXTURE.gp]" (default tests/fixtures/audio_wav_syncpoints.gp). Writes
        // practice.png (repeat range 5-8, the speed trainer at pass 3, the audio track time-stretched) and count-in.png
        // (the countdown before bar 5). Only fixtures: never a commercial song.
        const juce::File outDir = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
        const std::string input = argc > 3 ? argv[3] : "tests/fixtures/audio_wav_syncpoints.gp";
        auto file = tss::core::loadScoreFile(juce::File::getCurrentWorkingDirectory().getChildFile(input), true);
        if (!file.load.ok())
        {
            std::fprintf(stderr, "load failed: %s\n", file.load.message.c_str());
            return 1;
        }
        tss::core::ScoreSource source;
        source.bytes = file.bytes;
        const auto score = tss::core::buildLoadedScore(juce::File(), std::move(file.load), nullptr, true, std::move(source));
        if (score == nullptr || score->model.masterBars.size() < 8 || score->timeline(true).entries().size() < 8)
        {
            std::fprintf(stderr, "the fixture needs at least 8 bars, played in order\n");
            return 1;
        }
        outDir.createDirectory();

        constexpr int kWindowWidth = 1148;
        constexpr int kWindowHeight = 760;
        constexpr int kToolbarPadding = 8;
        constexpr int kToolbarHeight = tss::ui::ControlPanel::kPreferredHeight + 2 * kToolbarPadding;
        const tss::ui::ScoreFonts shotFonts;
        const tss::ui::ScoreRenderer shotRenderer(shotFonts);
        const int trackIndex = std::max(0, tss::core::firstTabTrackIndex(score->model));
        const auto& track = score->model.tracks[static_cast<std::size_t>(trackIndex)];
        const auto notation = tss::core::defaultNotationFor(track);

        // The score area: the window less the practice panel; its layout width leaves room for the scroll bar.
        const juce::Rectangle<int> scoreArea(0, kToolbarHeight, kWindowWidth - tss::ui::PracticePanel::kWidth,
                                             kWindowHeight - kToolbarHeight - tss::ui::StatusBar::kHeight);
        tss::core::LayoutSettings settings;
        settings.trackIndex = trackIndex;
        settings.notation = notation;
        settings.availableWidth = static_cast<double>(scoreArea.getWidth() - 10);
        settings = settings.normalized();
        auto laidOut = tss::core::layoutScore(score->model, settings, shotFonts.metrics());
        if (!laidOut || !laidOut->ok())
        {
            std::fprintf(stderr, "nothing to draw\n");
            return 1;
        }
        const std::shared_ptr<const tss::core::LayoutResult> layout =
            std::make_shared<const tss::core::LayoutResult>(std::move(*laidOut));
        const auto& timeline = score->timeline(true);
        const double barFivePpq = timeline.entries()[4].startPpq;
        const double bpmAtFive = score->tempoMap(true).bpmAt(barFivePpq);

        const auto shoot = [&](const juce::String& name, bool countIn) -> bool
        {
            juce::Component window;
            window.setSize(kWindowWidth, kWindowHeight);
            window.setOpaque(true);

            tss::ui::ControlPanel toolbar(shotFonts, true);
            toolbar.setStandaloneSettings({tss::core::TempoMode::Score, 120.0, 1.0});
            toolbar.setTracks({{juce::String("1. ") + juce::String::fromUTF8(track.name.c_str()), true, true}},
                              {{true, notation}}, true);
            toolbar.setNotation(notation, true);
            toolbar.setPlaying(true);
            toolbar.setExpandRepeats(true);
            toolbar.setFollow(true);
            toolbar.setRepeat(true);
            toolbar.setPracticeShown(true);
            toolbar.setMetronomeSettings({true, 0.7});
            toolbar.setTrainerRate(0.70);
            toolbar.setBounds(12, kToolbarPadding, kWindowWidth - 24, tss::ui::ControlPanel::kPreferredHeight);

            juce::Component scoreHolder; // plays the viewport: clips the page to the score area
            scoreHolder.setBounds(scoreArea);
            tss::ui::ScoreCanvas canvas(shotRenderer);
            const int pageHeight = static_cast<int>(std::ceil(static_cast<double>(layout->totalHeight)));
            canvas.setBounds(0, 0, scoreArea.getWidth() - 10, std::max(pageHeight, scoreArea.getHeight()));
            canvas.setVisibleArea(juce::Rectangle<int>(0, 0, canvas.getWidth(), scoreArea.getHeight()));
            canvas.setLayout(layout);
            canvas.setRangeBand(tss::ui::RangeBand{4, 7, true});
            canvas.setCursor(tss::core::locateCursor(*layout, countIn ? 4 : 5, countIn ? 0.0 : 1.6));
            scoreHolder.addAndMakeVisible(canvas);

            tss::ui::PracticePanel panel(shotFonts);
            tss::core::PracticeSettings practice;
            practice.repeat = true;
            practice.panelShown = true;
            practice.hasBars = true;
            practice.fromBar = tss::core::printedBarNumber(score->model, 4);
            practice.toBar = tss::core::printedBarNumber(score->model, 7);
            practice.rangeMode = tss::core::RepeatRangeMode::Bars;
            practice.countIn = true;
            practice.countInBars = 1;
            practice.trainer = true;
            panel.setPractice(practice, true, juce::String::fromUTF8("Entries 5\xE2\x80\x93" "8 of the playback order"));
            panel.setTrainerProgress(true, 3, 0.70, 2, 9, {});
            {
                using namespace tss::core;
                const AudioLoadStatus status{AudioLoadState::Ready, "WAV \xC2\xB7 48 kHz \xC2\xB7 0:25"};
                const auto text = audioPanelText(status, AudioBlocker::None, 4, 0.70);
                tss::ui::AudioTrackView view;
                view.available = text.available;
                view.playable = text.playable;
                view.format = juce::String::fromUTF8(text.format.c_str());
                view.state = juce::String::fromUTF8(text.state.c_str());
                view.warning = text.warning;
                panel.setAudioTrack(view);
            }
            panel.setBounds(scoreArea.getRight(), kToolbarHeight, tss::ui::PracticePanel::kWidth, scoreArea.getHeight());

            tss::ui::StatusBar statusBar(shotFonts);
            tss::ui::PositionModel model;
            model.bar = countIn ? "Bar 5" : "Bar 6";
            model.beat = countIn ? "Beat 1 / 4   +0.00" : "Beat 2 / 4   +0.60";
            model.pass = "Pass 1";
            const juce::String entries(static_cast<int>(timeline.entries().size()));
            model.entry = (countIn ? "Entry 5 / " : "Entry 6 / ") + entries;
            model.tempo = "Tempo " + juce::String(bpmAtFive * 0.7, 1) + " BPM (x0.70)";
            model.status = countIn ? juce::String::fromUTF8("Count-in 3 of 4 \xC2\xB7 Bar 5") : juce::String("Playing");
            model.statusTone = tss::ui::Tone::Good;
            model.detail = juce::String::fromUTF8("Repeat bars 5\xE2\x80\x93" "8 \xC2\xB7 Pass 3 \xC2\xB7 70%");
            model.progressPermille = countIn ? 0 : 400;
            statusBar.setModel(model);
            statusBar.setBounds(0, kWindowHeight - tss::ui::StatusBar::kHeight, kWindowWidth, tss::ui::StatusBar::kHeight);

            tss::ui::CountInOverlay overlay(shotFonts);
            overlay.setContent(3, juce::String::fromUTF8("Bar 5 \xC2\xB7 4/4 \xC2\xB7 ") +
                                      juce::String(juce::roundToInt(bpmAtFive * 0.7)) + " BPM (70%)");
            overlay.setBounds(scoreArea.withSizeKeepingCentre(tss::ui::CountInOverlay::kWidth,
                                                              tss::ui::CountInOverlay::kHeight));
            overlay.setVisible(countIn);

            for (juce::Component* child : {static_cast<juce::Component*>(&toolbar), static_cast<juce::Component*>(&scoreHolder),
                                           static_cast<juce::Component*>(&panel), static_cast<juce::Component*>(&statusBar),
                                           static_cast<juce::Component*>(&overlay)})
                window.addChildComponent(*child);
            for (juce::Component* child : {static_cast<juce::Component*>(&toolbar), static_cast<juce::Component*>(&scoreHolder),
                                           static_cast<juce::Component*>(&panel), static_cast<juce::Component*>(&statusBar)})
                child->setVisible(true);

            juce::Image image;
            int passes = 0;
            do
            {
                image = juce::Image(juce::Image::RGB, kWindowWidth, kWindowHeight, true);
                juce::Graphics g(image);
                g.fillAll(juce::Colour(0xff1e1e24));
                window.paintEntireComponent(g, true);
            } while (canvas.hasPendingSystems() && ++passes < 1000);

            const auto out = outDir.getChildFile(name);
            out.deleteFile();
            juce::FileOutputStream stream(out);
            juce::PNGImageFormat png;
            if (!stream.openedOk() || !png.writeImageToStream(image, stream))
                return false;
            std::printf("%s: %d x %d\n", out.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
            return true;
        };
        return shoot("practice.png", false) && shoot("count-in.png", true) ? 0 : 1;
    }

    if (std::string(argv[1]) == "--track-rows")
    {
        // Developer check of the track list (the rows of the track menu): every kind of row, one under the other. With
        // "capped" eight tracks are shown, so the rest are disabled with the reason.
        const bool capped = argc > 3 && std::string(argv[3]) == "capped";
        using tss::core::NotationMode;
        const tss::ui::ScoreFonts rowFonts;
        tss::ui::ControlPanel panel(rowFonts, false);
        std::vector<tss::ui::TrackChoice> choices{{"1. Drumkit", false, false},
                                                  {"2. Lead guitar with a very long name that has to be cut by the row", true, true},
                                                  {"3. Rhythm", true, true},
                                                  {"4. Bass", true, true},
                                                  {"5. Piano", true, false},
                                                  {"6. Strings", true, true},
                                                  {"7. Organ", true, false},
                                                  {"8. Synth", true, true},
                                                  {"9. Choir", true, true},
                                                  {"10. Fx", true, true}};
        std::vector<tss::ui::TrackShowState> states{{false, NotationMode::Tab},      {true, NotationMode::Both},
                                                    {true, NotationMode::Tab},       {false, NotationMode::Standard},
                                                    {true, NotationMode::Standard},  {capped, NotationMode::Both},
                                                    {capped, NotationMode::Standard}, {capped, NotationMode::Tab},
                                                    {capped, NotationMode::Tab},     {capped, NotationMode::Both}};
        panel.setTracks(choices, states, true);
        std::vector<std::unique_ptr<juce::PopupMenu::CustomComponent>> rows;
        int totalHeight = 0;
        int width = 0;
        for (int i = 0; i < static_cast<int>(choices.size()); ++i)
        {
            rows.push_back(panel.createTrackRow(i));
            int w = 0, h = 0;
            rows.back()->getIdealSize(w, h);
            rows.back()->setBounds(0, totalHeight, w, h);
            totalHeight += h;
            width = std::max(width, w);
        }
        juce::Image background(juce::Image::RGB, width, totalHeight, true);
        {
            juce::Graphics g(background);
            g.fillAll(juce::Colour(0xff2a2a32));
            for (const auto& row : rows)
            {
                juce::Image rowImage = row->createComponentSnapshot(row->getLocalBounds(), false, 1.0f);
                g.drawImageAt(rowImage, row->getX(), row->getY());
            }
        }
        const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat png;
        if (!stream.openedOk() || !png.writeImageToStream(background, stream))
            return 1;
        std::printf("%s: track rows %d x %d\n", argv[2], width, totalHeight);
        return 0;
    }

    if (std::string(argv[1]) == "--info" || std::string(argv[1]) == "--about")
    {
        // Developer check of the info panel (--info <out.png> [width]) and of the About box over the editor
        // (--about <out.png> [width [height]]) with sample content.
        const bool about = std::string(argv[1]) == "--about";
        const int width = argc > 3 ? std::atoi(argv[3]) : (about ? 900 : 1148);
        const tss::ui::ScoreFonts panelFonts;
        const auto buildLine = tss::core::formatBuildLine(tss::core::buildStamp());
        juce::Image image;
        if (!about)
        {
            using tss::ui::Tone;
            tss::ui::InfoPanel panel(panelFonts);
            const int height = tss::ui::InfoPanel::kFullHeight;
            panel.setBounds(0, 0, width, height);
            tss::ui::InfoModel rows{
                {"Load", "OK"},
                {"DAW position", "12.000 PPQ"},
                {"Score position", "12.000 PPQ"},
                {"DAW tempo", "120.0 BPM"},
                {"DAW time sig", "4/4"},
                {"Transport", "Playing, not looping"},
                {"Anchor", "0.000 PPQ (DAW bar 1)"},
                {"Display offset", "0 ms"},
                {"Audio callbacks", "OK"},
                {"Host", "Bitwig Studio (identified from BitwigPluginHost64.exe)"},
                {"Plugin", "TabScoreSync " + tss::core::versionString() + " (VST3)"},
                {"Build", buildLine},
            };
            panel.setModel(rows);
            const auto snapshot = panel.createComponentSnapshot(panel.getLocalBounds(), false, 1.0f);
            image = juce::Image(juce::Image::ARGB, width + 24, height + 16, true);
            juce::Graphics g(image);
            g.fillAll(juce::Colour(0xff1e1e24));
            g.drawImageAt(snapshot, 12, 8);
        }
        else
        {
            const int height = argc > 4 ? std::atoi(argv[4]) : 520;
            tss::ui::AboutOverlay overlay(panelFonts);
            overlay.setProductInfo(tss::core::versionString(), buildLine);
            overlay.setBounds(0, 0, width, height);
            overlay.open(false);
            const auto snapshot = overlay.createComponentSnapshot(overlay.getLocalBounds(), false, 1.0f);
            image = juce::Image(juce::Image::ARGB, width, height, true);
            juce::Graphics g(image);
            g.fillAll(juce::Colour(0xff1e1e24));
            g.drawImageAt(snapshot, 0, 0);
        }
        const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat png;
        if (!stream.openedOk() || !png.writeImageToStream(image, stream))
            return 1;
        std::printf("%s: %s %d x %d\n", argv[2], about ? "about box" : "info panel", image.getWidth(), image.getHeight());
        return 0;
    }

    if (std::string(argv[1]) == "--statusbar")
    {
        // Developer check of the status bar at the given width (default: the minimum editor width) with the
        // "host is not processing" hint shown, to see whether the text fits.
        const int barWidth = argc > 3 ? std::atoi(argv[3]) : 1148;
        const tss::ui::ScoreFonts barFonts;
        tss::ui::StatusBar bar(barFonts);
        bar.setBounds(0, 0, barWidth, tss::ui::StatusBar::kHeight);
        tss::ui::PositionModel model;
        model.bar = "Bar 12 / 64";
        model.beat = "Beat 3.50";
        model.pass = "Pass 1/2";
        model.entry = "Entry 2";
        model.status = "Host is not processing audio";
        model.statusTone = tss::ui::Tone::Warning;
        model.detail = tss::ui::kHostSilenceHintText;
        model.detailTone = tss::ui::Tone::Warning;
        bar.setModel(model);
        juce::Image image = bar.createComponentSnapshot(bar.getLocalBounds(), false, 1.0f);
        const tss::ui::ScoreFonts& f = barFonts;
        std::printf("hint text width: %.1f px (font 12.5)\n",
                    static_cast<double>(juce::GlyphArrangement::getStringWidth(f.regular(12.5f), model.detail)));
        const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat png;
        if (!stream.openedOk() || !png.writeImageToStream(image, stream))
            return 1;
        std::printf("%s: status bar %d x %d\n", argv[2], image.getWidth(), image.getHeight());
        return 0;
    }

    if (std::string(argv[1]) == "--viewport-check")
    {
        // Developer check of sub-pixel scrolling: a juce::Viewport that holds a ScoreCanvas must report the same view
        // position whatever sub-pixel offset the canvas is drawn with (a Component transform would change it by a pixel).
        const tss::ui::ScoreFonts checkFonts;
        const tss::ui::ScoreRenderer checkRenderer(checkFonts);
        juce::Viewport viewport;
        tss::ui::ScoreCanvas canvas(checkRenderer);
        canvas.setBounds(0, 0, 100000, 100);
        viewport.setScrollBarsShown(false, true);
        viewport.setViewedComponent(&canvas, false);
        viewport.setSize(800, 200);
        int mismatches = 0;
        for (const float offset : {0.0f, 0.4f, 0.99f, 0.0f})
        {
            canvas.setSubPixelOffset(offset);
            for (const int position : {5000, 5001, 0, 99200})
            {
                viewport.setViewPosition(position, 0);
                const bool ok = viewport.getViewPositionX() == position && viewport.getViewArea().getX() == position &&
                                canvas.getX() == -position;
                mismatches += ok ? 0 : 1;
                std::printf("offset %.2f: setViewPosition(%d) -> viewX %d, area.x %d, canvas.x %d  %s\n",
                            static_cast<double>(offset), position, viewport.getViewPositionX(), viewport.getViewArea().getX(),
                            canvas.getX(), ok ? "ok" : "MISMATCH");
            }
        }
        std::printf("viewport-check: %d mismatches\n", mismatches);
        return mismatches == 0 ? 0 : 1;
    }

    double width = 900.0;
    double zoom = 1.0;
    double scale = 1.0;
    int track = -1;
    int cursorBar = -1;
    double cursorPpq = 0.0;
    bool crop = false;
    bool canvasMode = false;
    bool darkPaper = false; // --dark: the colours of the dark score
    std::optional<tss::ui::RangeBand> rangeBand; // --range FROM-TO[:off] (master bar indices; --canvas only)
    bool horizontal = false;
    tss::core::NotationMode notation = tss::core::NotationMode::Tab;
    bool autoNotation = false; // --notation auto: the default of the file for the rendered track
    bool noPin = false;
    std::string tracksArg;          // --tracks: "N,N,..." or "all"
    std::string trackNotationArg;   // --track-notation: "N=mode,..."
    std::string dumpPath; // --dump FILE: the text of the layout (LayoutDump), to compare two builds
    double pinHeaderAt = -1.0;
    double viewX = 0.0;
    double windowWidth = 0.0;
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
        else if (std::string(argv[i]) == "--dark")
            darkPaper = true;
        else if (std::string(argv[i]) == "--horizontal")
            horizontal = true;
        else if (takeValue(argc, argv, i, "--notation", value))
        {
            if (value == "tab")
                notation = tss::core::NotationMode::Tab;
            else if (value == "standard")
                notation = tss::core::NotationMode::Standard;
            else if (value == "both")
                notation = tss::core::NotationMode::Both;
            else if (value == "auto")
                autoNotation = true;
            else
            {
                std::fprintf(stderr, "invalid --notation (expected tab, standard, both or auto)\n");
                return 2;
            }
        }
        else if (std::string(argv[i]) == "--no-pin")
            noPin = true;
        else if (takeValue(argc, argv, i, "--tracks", value))
            tracksArg = value;
        else if (takeValue(argc, argv, i, "--track-notation", value))
            trackNotationArg = value;
        else if (takeValue(argc, argv, i, "--dump", value))
            dumpPath = value;
        else if (takeValue(argc, argv, i, "--pin-header-at", value))
            pinHeaderAt = std::atof(value.c_str());
        else if (takeValue(argc, argv, i, "--view-x", value))
            viewX = std::atof(value.c_str());
        else if (takeValue(argc, argv, i, "--window-width", value))
            windowWidth = std::atof(value.c_str());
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
        else if (takeValue(argc, argv, i, "--range", value))
        {
            // The repeat range band of the standalone app, drawn by the canvas: "4-9" (repeat on) or "4-9:off".
            const auto dash = value.find('-');
            if (dash == std::string::npos)
            {
                std::fprintf(stderr, "invalid --range (expected FROM-TO[:off])\n");
                return 2;
            }
            rangeBand = tss::ui::RangeBand{std::atoi(value.c_str()), std::atoi(value.c_str() + dash + 1),
                                           value.find(":off") == std::string::npos};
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
            std::fprintf(stderr, "unknown synthetic score (dense32, combo32, combo1024, normal, band8, drums)\n");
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
    const tss::ui::ScoreRenderer renderer(fonts, darkPaper ? tss::ui::ScorePalette::dark() : tss::ui::ScorePalette::light());

    tss::core::LayoutSettings settings;
    settings.trackIndex = track >= 0 ? track : tss::core::firstTabTrackIndex(*loaded.score);
    settings.zoom = zoom;
    settings.availableWidth = width;
    settings.mode = horizontal ? tss::core::LayoutMode::Horizontal : tss::core::LayoutMode::Page;
    settings.notation = notation;
    if (autoNotation && settings.trackIndex >= 0 &&
        static_cast<std::size_t>(settings.trackIndex) < loaded.score->tracks.size())
        settings.notation =
            tss::core::defaultNotationFor(loaded.score->tracks[static_cast<std::size_t>(settings.trackIndex)]);
    if (!tracksArg.empty())
    {
        // Several tracks: the list of --tracks (or every track), each in its own notation (--track-notation) or in the common one.
        std::vector<int> indices;
        if (tracksArg == "all")
            for (std::size_t t = 0; t < loaded.score->tracks.size(); ++t)
                indices.push_back(static_cast<int>(t));
        else
            for (const char* cursor = tracksArg.c_str(); *cursor != 0;)
            {
                char* next = nullptr;
                indices.push_back(static_cast<int>(std::strtol(cursor, &next, 10)));
                if (next == cursor)
                {
                    std::fprintf(stderr, "invalid --tracks (expected N,N,... or all)\n");
                    return 2;
                }
                cursor = *next == ',' ? next + 1 : next;
            }
        if (indices.size() > tss::core::kMaxShownTracks)
            std::fprintf(stderr, "warning: --tracks lists %zu tracks; a layout shows at most %zu (the first ones of the list)\n",
                         indices.size(), tss::core::kMaxShownTracks);
        std::vector<std::pair<int, tss::core::NotationMode>> overrides;
        for (const char* cursor = trackNotationArg.c_str(); *cursor != 0;)
        {
            char* next = nullptr;
            const int index = static_cast<int>(std::strtol(cursor, &next, 10));
            const std::string rest = next;
            const auto comma = rest.find(',');
            const std::string mode = rest.substr(0, comma);
            if (next == cursor || mode.empty() || mode[0] != '=')
            {
                std::fprintf(stderr, "invalid --track-notation (expected N=tab|standard|both,...)\n");
                return 2;
            }
            if (mode == "=tab")
                overrides.emplace_back(index, tss::core::NotationMode::Tab);
            else if (mode == "=standard")
                overrides.emplace_back(index, tss::core::NotationMode::Standard);
            else if (mode == "=both")
                overrides.emplace_back(index, tss::core::NotationMode::Both);
            else
            {
                std::fprintf(stderr, "invalid --track-notation (expected N=tab|standard|both,...)\n");
                return 2;
            }
            cursor = comma == std::string::npos ? next + rest.size() : next + comma + 1;
        }
        for (const int index : indices)
        {
            tss::core::NotationMode mode = notation;
            if (autoNotation && index >= 0 && static_cast<std::size_t>(index) < loaded.score->tracks.size())
                mode = tss::core::defaultNotationFor(loaded.score->tracks[static_cast<std::size_t>(index)]);
            for (const auto& [overridden, overrideMode] : overrides)
                if (overridden == index)
                    mode = overrideMode;
            settings.tracks.push({index, mode});
        }
    }
    settings = settings.normalized();
    stageStart = Clock::now();
    const auto layout = tss::core::layoutScore(*loaded.score, settings, fonts.metrics());
    if (!layout || !layout->ok())
    {
        std::fprintf(stderr, "nothing to draw (layout status %d)\n", layout ? static_cast<int>(layout->status) : -1);
        return 1;
    }
    if (!dumpPath.empty())
    {
        std::ofstream dump(dumpPath, std::ios::binary | std::ios::trunc);
        dump << tss::core::dumpLayout(*layout);
    }

    constexpr double kMaxPixels = 64.0e6;
    constexpr double kMaxSide = 32000.0;
    // The image: the whole page, or only the cropped part of it (the page of a row can be a million pixels wide).
    const double originX = crop ? std::floor(cropRect[0] * scale) : 0.0;
    const double originY = crop ? std::floor(cropRect[1] * scale) : 0.0;
    const double wantedWidth = crop ? std::floor(cropRect[2] * scale) : std::ceil(layout->pageWidth * scale);
    const double wantedHeight = crop ? std::floor(cropRect[3] * scale)
                                     : std::ceil(static_cast<double>(layout->totalHeight) * scale);
    if (wantedWidth < 1.0 || wantedHeight < 1.0 || wantedWidth > kMaxSide || wantedHeight > kMaxSide ||
        wantedWidth * wantedHeight > kMaxPixels)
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
            // Only the systems that reach into the image.
            const auto& bounds = layout->systems[i].bounds;
            if (crop && ((bounds.right() + 1.0f) * scale < originX || (bounds.x - 1.0f) * scale > originX + wantedWidth ||
                         (bounds.bottom() + 1.0f) * scale < originY || (bounds.y - 1.0f) * scale > originY + wantedHeight))
                continue;
            const auto systemStart = Clock::now();
            const auto system = renderer.renderSystem(*layout, i, static_cast<float>(scale));
            const double systemMs = millisecondsSince(systemStart);
            if (systemMs > slowestMs)
            {
                slowestMs = systemMs;
                slowestIndex = i;
            }
            // The renderer may have drawn at a lower scale than asked (big systems): stretch the image back like the canvas.
            const float ratio = static_cast<float>(scale) / system.scale;
            g.drawImage(system.image,
                        juce::Rectangle<float>(static_cast<float>(system.firstColumn) * ratio - static_cast<float>(originX),
                                               static_cast<float>(system.firstRow) * ratio - static_cast<float>(originY),
                                               static_cast<float>(system.image.getWidth()) * ratio,
                                               static_cast<float>(system.image.getHeight()) * ratio));
        }

        // The overlay and the pinned header are drawn in page coordinates.
        g.addTransform(juce::AffineTransform::translation(static_cast<float>(-originX / scale), static_cast<float>(-originY / scale))
                           .scaled(static_cast<float>(scale)));
        if (cursorBar >= 0)
        {
            if (const auto place = tss::core::locateCursor(*layout, cursorBar, cursorPpq))
            {
                g.setColour(renderer.palette().highlight);
                g.fillRect(juce::Rectangle<float>(place->barRect.x, place->barRect.y, place->barRect.w,
                                                  place->barRect.h));
                g.setColour(renderer.palette().cursor);
                g.fillRect(juce::Rectangle<float>(place->x - 1.0f, place->lineTop - 3.0f, 2.0f,
                                                  place->lineBottom - place->lineTop + 6.0f));
            }
        }
        if (pinHeaderAt >= 0.0 && layout->pinnedHeaderWidth > 0.0f)
        {
            // As the canvas does: the one strip of the layout.
            const auto header = layout->pinnedHeader
                                    ? renderer.renderStrip(*layout->pinnedHeader, static_cast<float>(scale), layout->pinnedHeaderWidth)
                                    : renderer.renderSystem(*layout, 0, static_cast<float>(scale), layout->pinnedHeaderWidth);
            if (header.image.isValid())
            {
                const float inverse = 1.0f / header.scale;
                g.drawImage(header.image, juce::Rectangle<float>(static_cast<float>(pinHeaderAt), static_cast<float>(header.firstRow) * inverse,
                                                                 static_cast<float>(header.image.getWidth()) * inverse,
                                                                 static_cast<float>(header.image.getHeight()) * inverse));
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
        // A row: the view can be at a fractional x (sub-pixel scrolling). The viewport holds the whole pixels and the canvas
        // shifts its content by the fraction; here a holder component plays the viewport.
        const int grabX = horizontal ? static_cast<int>(std::floor(viewX)) : 0;
        const float viewFraction = horizontal ? static_cast<float>(viewX - std::floor(viewX)) : 0.0f;
        const int grabWidth = windowWidth > 0.0 ? std::min(logicalWidth - grabX, static_cast<int>(windowWidth)) : logicalWidth - grabX;
        const auto grabArea = juce::Rectangle<int>(grabX, 0, grabWidth,
                                                   windowHeight > 0.0 ? std::min(logicalHeight, static_cast<int>(windowHeight))
                                                                      : logicalHeight);
        canvas.setVisibleArea(grabArea);
        if (noPin)
            canvas.setHeaderPinned(false); // otherwise the default of the plugin: pinned
        canvas.setLayout(std::make_shared<const tss::core::LayoutResult>(*layout));
        canvas.setRangeBand(rangeBand);
        if (cursorBar >= 0)
            canvas.setCursor(tss::core::locateCursor(*layout, cursorBar, cursorPpq));
        juce::Component holder;
        if (horizontal)
        {
            holder.setBounds(0, 0, grabArea.getWidth(), grabArea.getHeight());
            holder.addAndMakeVisible(canvas);
            canvas.setTopLeftPosition(-grabX, 0);
            canvas.setSubPixelOffset(viewFraction);
        }
        int passes = 0;
        double longest = 0.0;
        double total = 0.0;
        do
        {
            const auto passStart = Clock::now();
            page = horizontal ? holder.createComponentSnapshot(holder.getLocalBounds(), false, static_cast<float>(scale))
                              : canvas.createComponentSnapshot(grabArea, false, static_cast<float>(scale));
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
    // Without --canvas the page is already only the cropped part; the snapshot of --canvas is of the window.
    juce::Image output = page;
    if (crop && canvasMode)
        output = page.getClippedImage(juce::Rectangle<int>(static_cast<int>(cropRect[0] * scale), static_cast<int>(cropRect[1] * scale),
                                                           static_cast<int>(cropRect[2] * scale), static_cast<int>(cropRect[3] * scale))
                                          .getIntersection(page.getBounds()));
    if (!png.writeImageToStream(output, stream))
    {
        std::fprintf(stderr, "PNG encoding failed\n");
        return 1;
    }

    if (horizontal)
    {
        std::printf("row: width %.1f, header %.1f, pinned header %.1f, segments (x ranges):", layout->totalWidth,
                    static_cast<double>(layout->headerWidth), static_cast<double>(layout->pinnedHeaderWidth));
        for (const auto& segment : layout->systems)
            std::printf(" [%.1f, %.1f]", static_cast<double>(segment.bounds.x), static_cast<double>(segment.bounds.right()));
        std::printf("\n");
    }
    std::size_t maxPrimitives = 0;
    std::size_t totalPrimitives = 0;
    for (const auto& system : layout->systems)
    {
        maxPrimitives = std::max(maxPrimitives, system.primitives.size());
        totalPrimitives += system.primitives.size();
    }
    std::printf("tracks:");
    for (const int shown : layout->shownTracks)
        std::printf(" %d", shown);
    std::printf(" | primitives: max %zu per system, total %zu\n", maxPrimitives, totalPrimitives);
    std::printf("%s: %zu systems, %d x %d px, strings=%d%s | load %.1f ms, layout %.1f ms, render %.1f ms, slowest system %.1f ms (#%zu)\n",
                argv[2], layout->systems.size(), imageWidth, imageHeight, layout->stringCount,
                layout->truncated ? ", TRUNCATED" : "", loadMs, layoutMs, renderMs, slowestMs, slowestIndex);
    return 0;
}
