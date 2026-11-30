// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "fuzz/FuzzPipeline.h"

#include "core/gpif/GpArchiveReader.h"
#include "core/gpif/GpifParser.h"
#include "core/gpif/Utf8Text.h"
#include "core/gpif/XmlPrescan.h"
#include "core/gpif/ScoreLoader.h"
#include "core/hash/Sha256.h"
#include "core/layout/FontMetrics.h"
#include "core/layout/LayoutEngine.h"
#include "core/layout/LayoutSettings.h"
#include "core/layout/StaffSlots.h"
#include "core/layout/TrackSelection.h"
#include "core/license/TrialLimit.h"
#include "core/score/LoadedScore.h"
#include "core/state/EmbedPolicy.h"
#include "core/state/NotationOverrides.h"
#include "core/state/PluginState.h"
#include "core/state/PluginStateBytes.h"
#include "core/state/RestoreDecision.h"
#include "core/state/RestorePathPolicy.h"
#include "core/sync/BarRange.h"
#include "core/sync/CountInPlan.h"
#include "core/sync/PracticeSettings.h"
#include "core/sync/SpeedTrainer.h"
#include "core/sync/SyncMapper.h"
#include "core/sync/SyncSettings.h"
#include "core/timeline/BarNavigation.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <limits>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <juce_core/juce_core.h>

namespace tss::fuzz
{

bool exhaustiveLayouts = false;
double practiceStageSeconds = 0.0;

namespace
{

using namespace tss::core;

/** Lays the score out for one request, like the editor does; the result is only inspected for its size. */
std::size_t layoutOnce(const ScoreModel& score, const LayoutSettings& settings, const FontMetrics& metrics)
{
    const auto layout = layoutScore(score, settings, metrics);
    return layout ? layout->systems.size() : 0;
}

/**
 * The layouts a user can reach: both modes, all three notations, one track and several, extreme zoom and width. A
 * layout is expensive, so a fuzz run does two of them per input, picked by `selector` (a hash of the input: the same
 * input always does the same work); the regression test sets exhaustiveLayouts and does all of them.
 */
void layoutSettingsMatrix(const ScoreModel& score, int firstTrack, const TrackViewList& several,
                          const FontMetrics& metrics, std::uint32_t selector)
{
    std::vector<LayoutSettings> all;

    LayoutSettings page;
    page.trackIndex = firstTrack;
    page.notation = NotationMode::Tab;
    all.push_back(page);

    LayoutSettings row = page;
    row.mode = LayoutMode::Horizontal;
    row.notation = NotationMode::Standard;
    all.push_back(row);

    LayoutSettings both = page;
    both.notation = NotationMode::Both;
    both.zoom = 2.0;
    both.availableWidth = 300.0;
    all.push_back(both);

    if (!several.empty())
    {
        LayoutSettings multiPage = page;
        multiPage.tracks = several;
        all.push_back(multiPage);

        LayoutSettings multiRow = multiPage;
        multiRow.mode = LayoutMode::Horizontal;
        multiRow.zoom = 0.5;
        all.push_back(multiRow);
    }

    if (exhaustiveLayouts)
    {
        for (const auto& settings : all)
            layoutOnce(score, settings, metrics);
        return;
    }
    layoutOnce(score, all[selector % all.size()], metrics);
    layoutOnce(score, all[(selector / 7 + 1) % all.size()], metrics);
}

/** Reports a disagreement between the pre-scan and the real XML parser and aborts, so that libFuzzer saves the input. */
[[noreturn]] void disagreement(const char* what)
{
    std::fprintf(stderr, "XML PRESCAN DISAGREEMENT: %s\n", what);
    std::fflush(stderr);
    std::abort();
}

/**
 * Differential check. The pre-scan (XmlPrescan.cpp) is what keeps hostile documents away from juce::XmlDocument, but it
 * only protects if both read the document the same way. When the pre-scan accepts a text and juce parses it, the tree must
 * stay inside what the pre-scan allows (the XmlLimits) and inside what the text can hold: an element needs a '<', an
 * attribute needs a '='. A tree that is bigger shows that the two disagree about where the markup is.
 */
void checkPrescanAgreement(const std::string& text)
{
    // The same preparation as GpifParser (BOM, NUL, strict UTF-8), so that only texts the product would scan are checked.
    std::string_view view(text);
    if (view.size() >= 3 && view.substr(0, 3) == "\xEF\xBB\xBF")
        view.remove_prefix(3);
    if (view.empty() || std::memchr(view.data(), 0, view.size()) != nullptr || !isValidUtf8(view))
        return;
    const XmlLimits limits;
    if (!prescanXml(view, limits).ok())
        return;
    const auto doc = juce::XmlDocument::parse(juce::String::fromUTF8(view.data(), static_cast<int>(view.size())));
    if (doc == nullptr)
        return;

    const auto lessThanCount = static_cast<std::size_t>(std::count(view.begin(), view.end(), '<'));
    const auto equalsCount = static_cast<std::size_t>(std::count(view.begin(), view.end(), '='));
    std::size_t elements = 0;
    std::size_t attributes = 0;
    std::unordered_set<std::string> names;

    struct Frame
    {
        const juce::XmlElement* element;
        int depth;
    };
    std::vector<Frame> stack{{doc.get(), 1}};
    while (!stack.empty())
    {
        const auto [element, depth] = stack.back();
        stack.pop_back();
        if (element->isTextElement())
            continue;
        // A self-closing element is never open for the pre-scan, so a leaf may sit one level below the limit.
        if (depth > limits.maxDepth + 1 || (depth > limits.maxDepth && element->getFirstChildElement() != nullptr))
            disagreement("the tree is deeper than the pre-scan allows");
        ++elements;
        if (elements > lessThanCount)
            disagreement("more elements than '<' characters");
        const auto tag = element->getTagName().toStdString();
        if (tag.size() > limits.maxNameLength)
            disagreement("an element name is longer than the pre-scan allows");
        names.insert(tag);
        const int count = element->getNumAttributes();
        if (count > limits.maxAttributesPerElement)
            disagreement("an element has more attributes than the pre-scan allows");
        attributes += static_cast<std::size_t>(count);
        if (attributes > equalsCount)
            disagreement("more attributes than '=' characters");
        for (int i = 0; i < count; ++i)
        {
            const auto name = element->getAttributeName(i).toStdString();
            if (name.size() > limits.maxNameLength)
                disagreement("an attribute name is longer than the pre-scan allows");
            names.insert(name);
            if (element->getAttributeValue(i).getNumBytesAsUTF8() > limits.maxAttributeValueBytes)
                disagreement("an attribute value is longer than the pre-scan allows");
        }
        if (names.size() > limits.maxDistinctNames)
            disagreement("more distinct names than the pre-scan allows");
        for (const auto* child = element->getFirstChildElement(); child != nullptr; child = child->getNextElement())
            stack.push_back({child, depth + 1});
    }
}

/** FNV-1a: a cheap fingerprint of the input to choose the layouts by. */
std::uint32_t fingerprint(const std::uint8_t* data, std::size_t size)
{
    std::uint32_t h = 2166136261u;
    for (std::size_t i = 0; i < size; ++i)
        h = (h ^ data[i]) * 16777619u;
    return h;
}

/** Every track of the score at once (up to the limit), the notation rotating through the three modes. */
TrackViewList allTracks(const ScoreModel& score)
{
    TrackViewList list;
    const NotationMode modes[] = {NotationMode::Both, NotationMode::Standard, NotationMode::Tab};
    for (std::size_t i = 0; i < score.tracks.size() && i < kMaxShownTracks; ++i)
    {
        TrackView view;
        view.trackIndex = static_cast<int>(i);
        view.notation = modes[i % 3];
        list.push(view);
    }
    return list;
}

/** Reports a broken invariant of the audio track and aborts, so that libFuzzer saves the input. */
[[noreturn]] void audioInvariant(const char* what)
{
    std::fprintf(stderr, "AUDIO TRACK INVARIANT: %s\n", what);
    std::fflush(stderr);
    std::abort();
}

/**
 * What the audio track parts promise for any input: an embedded path is a plain name below Content/Assets/, and the kept sync
 * points move forward on both axes and are reproduced by the map (the audio of the standalone app is read at score seconds
 * plus a constant offset, so a broken map would play the audio out of time).
 */
void checkAudioSync(const LoadedScore& loaded)
{
    if (const auto& bt = loaded.model.backingTrack)
    {
        const std::string_view path(bt->embeddedFilePath);
        if (!path.empty() && (path.rfind("Content/Assets/", 0) != 0 || path.find("..") != std::string_view::npos ||
                              path.find_first_of("\\:", 0) != std::string_view::npos ||
                              path.find('/', std::string_view("Content/Assets/").size()) != std::string_view::npos))
            audioInvariant("embedded path outside Content/Assets");
    }
    for (const bool expand : {true, false})
    {
        const auto& map = loaded.audioSyncMap(expand);
        const auto points = map.points();
        for (std::size_t i = 0; i < points.size(); ++i)
        {
            const auto& p = points[i];
            if (i > 0 && !(p.ppq > points[i - 1].ppq))
                audioInvariant("sync points not strictly increasing on the timeline");
            const auto audio = map.audioSecondsAtPpq(p.ppq);
            if (audio.has_value() != map.audioAligned() || (!expand && map.audioAligned()))
                audioInvariant("only the play order is aligned with the audio");
            if (!audio)
                continue;
            if (i > 0 && !(p.audioSeconds > points[i - 1].audioSeconds))
                audioInvariant("sync points not strictly increasing in the audio");
            if (!std::isfinite(*audio) ||
                std::abs(*audio - p.audioSeconds) > 1.0e-6 * std::max(1.0, std::abs(p.audioSeconds)))
                audioInvariant("sync point not reproduced by the map");
        }
        if (!map.empty() && loaded.tempoMap(expand).size() != map.tempoMap().size())
            audioInvariant("the timeline's tempo map is not the sync points' map");
    }
}

/** Reports a broken invariant of a practice computation and aborts, so that libFuzzer saves the input. */
[[noreturn]] void practiceInvariant(const char* what)
{
    std::fprintf(stderr, "PRACTICE INVARIANT: %s\n", what);
    std::fflush(stderr);
    std::abort();
}

void practiceRequire(bool condition, const char* what)
{
    if (!condition)
        practiceInvariant(what);
}

/** A small deterministic generator, seeded by the input (the same input always does the same work). */
struct PracticeRng
{
    std::uint32_t state;

    std::uint32_t next()
    {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    }

    /** An int from the whole range, with the extremes over-represented. */
    int anyInt()
    {
        switch (next() % 8)
        {
            case 0: return std::numeric_limits<int>::min();
            case 1: return std::numeric_limits<int>::max();
            case 2: return -1;
            case 3: return 0;
            default: return static_cast<int>(next() % 40) - 3;
        }
    }

    /** A bar number from the score's own range, or anywhere. */
    int barNumber(int bars)
    {
        return next() % 4 == 0 ? anyInt() : static_cast<int>(next() % static_cast<std::uint32_t>(std::max(bars, 1))) + 1;
    }
};

bool finiteIn(double value, double low, double high)
{
    return std::isfinite(value) && value >= low && value <= high;
}

/** A target position the keys give: the start of a bar of the timeline. */
void requireTarget(const std::optional<double>& target, const PlaybackTimeline& timeline, const char* what)
{
    if (target)
        practiceRequire(finiteIn(*target, 0.0, timeline.totalLengthPpq()), what);
}

/** Positions to press the keys at: in, between and around the entries, and the values that are not positions. */
std::vector<double> practicePositions(const PlaybackTimeline& timeline, PracticeRng& rng)
{
    std::vector<double> positions{-1.0, 0.0, timeline.totalLengthPpq(), timeline.totalLengthPpq() + 1.0,
                                  std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
                                  -std::numeric_limits<double>::infinity()};
    const auto& entries = timeline.entries();
    for (int i = 0; i < 6 && !entries.empty(); ++i)
    {
        const auto& entry = entries[rng.next() % entries.size()];
        positions.push_back(entry.startPpq);
        positions.push_back(entry.startPpq + entry.lengthPpq * 0.5);
        positions.push_back(entry.startPpq + entry.lengthPpq - 1.0e-9);
    }
    return positions;
}

/** The bar ranges of the practice panel: printed numbers to bars, placed on the order, and held within the trial's limit. */
void practiceBarRanges(const LoadedScore& loaded, const PlaybackTimeline& timeline, PracticeRng& rng)
{
    const auto& score = loaded.model;
    const int bars = static_cast<int>(score.masterBars.size());
    const auto& entries = timeline.entries();
    const auto trial = license::trialLimitEntry(timeline, score);
    if (trial)
        practiceRequire(*trial < entries.size(), "the trial limit is not an entry of the order");

    for (int i = 0; i < 12; ++i)
    {
        const auto range = barRangeFromPrinted(score, rng.barNumber(bars), rng.barNumber(bars));
        practiceRequire(range.has_value() == (bars > 0), "barRangeFromPrinted: a range exists only for a score with bars");
        if (!range)
            continue;
        practiceRequire(0 <= range->fromIndex && range->fromIndex <= range->toIndex && range->toIndex < bars,
                        "barRangeFromPrinted: the range is not in order inside the score");

        const auto placement = placeBarRange(timeline, *range);
        if (placement)
        {
            practiceRequire(placement->startEntry <= placement->endEntry && placement->endEntry < entries.size(),
                            "placeBarRange: the entries are not in order inside the timeline");
            const int startBar = entries[placement->startEntry].masterBarIndex;
            const int endBar = entries[placement->endEntry].masterBarIndex;
            practiceRequire(range->fromIndex <= startBar && startBar <= range->toIndex && range->fromIndex <= endBar &&
                                endBar <= range->toIndex,
                            "placeBarRange: the bars of the placement are outside the range");
            practiceRequire(finiteIn(placement->ppq.startPpq, 0.0, timeline.totalLengthPpq()) &&
                                finiteIn(placement->ppq.endPpq, 0.0, timeline.totalLengthPpq()) &&
                                placement->ppq.startPpq < placement->ppq.endPpq,
                            "placeBarRange: the placement in PPQ is not finite, inside the song and ordered");
        }

        // The trial's limit, and a few others (a short one, one past the end, one far beyond it).
        std::optional<std::size_t> limits[] = {std::nullopt, trial, std::size_t{0}, std::size_t{1},
                                               static_cast<std::size_t>(rng.next() % (entries.size() + 2)),
                                               entries.size() + 5};
        for (const auto& limit : limits)
        {
            const auto limited = limitBarRange(timeline, *range, limit);
            practiceRequire(0 <= limited.range.fromIndex && limited.range.fromIndex <= limited.range.toIndex &&
                                limited.range.toIndex < bars,
                            "limitBarRange: the range is not in order inside the score");
            if (!limited.clamped)
            {
                practiceRequire(limited.range == *range, "limitBarRange: an unchanged range differs from the input");
                continue;
            }
            if (!limit || *limit == 0 || *limit > entries.size())
                practiceInvariant("limitBarRange: clamped without a limit inside the order");
            if (const auto again = placeBarRange(timeline, limited.range))
                practiceRequire(again->endEntry < *limit, "limitBarRange: the clamped range reaches the limit");
        }
    }
}

/** The keys of the standalone app, the count-in and the trial limit, at positions that the input picks. */
void practiceNavigation(const LoadedScore& loaded, bool expand, PracticeRng& rng)
{
    const auto& score = loaded.model;
    const auto& timeline = loaded.timeline(expand);
    const auto& entries = timeline.entries();
    const double total = timeline.totalLengthPpq();

    requireTarget(lastBarTarget(timeline), timeline, "lastBarTarget: not a position of the song");
    for (const double ppq : practicePositions(timeline, rng))
    {
        for (const bool playing : {false, true})
        {
            const double tolerance = headTolerancePpq(score, timeline, ppq, playing);
            practiceRequire(std::isfinite(tolerance) && tolerance > 0.0, "headTolerancePpq: not a positive number");

            requireTarget(previousBarTarget(timeline, ppq, tolerance), timeline, "previousBarTarget: not a position of the song");
            const auto previous = previousSectionTarget(score, timeline, ppq, tolerance);
            requireTarget(previous.ppq, timeline, "previousSectionTarget: not a position of the song");
            const auto rangeEnd = entries.empty() ? std::optional<std::size_t>()
                                                  : std::optional<std::size_t>(rng.next() % (entries.size() + 1));
            requireTarget(endTarget(timeline, rangeEnd, ppq, tolerance), timeline, "endTarget: not a position of the song");
        }
        requireTarget(nextBarTarget(timeline, ppq), timeline, "nextBarTarget: not a position of the song");
        const auto next = nextSectionTarget(score, timeline, ppq);
        requireTarget(next.ppq, timeline, "nextSectionTarget: not a position of the song");
        practiceRequire(!next.noSections || !next.ppq, "nextSectionTarget: no sections, yet a target");

        // The count-in: 0 to 9 bars asked for (forced into 1..8), with and without the lead-in of a pickup.
        const auto plan = planCountIn(timeline, score, loaded.tempoMap(expand), ppq, static_cast<int>(rng.next() % 10) - 1,
                                      rng.next() % 2 == 0);
        practiceRequire(plan.has_value() == !entries.empty(), "planCountIn: a plan exists only for a non-empty order");
        if (plan)
        {
            practiceRequire(finiteIn(plan->startPpq, 0.0, total), "planCountIn: the start is not inside the song");
            practiceRequire(0 <= plan->masterBarIndex && plan->masterBarIndex < static_cast<int>(score.masterBars.size()),
                            "planCountIn: the bar is not a bar of the score");
            practiceRequire(isUsableCountIn(plan->countIn), "planCountIn: the transport cannot play the count-in");
        }
    }

    // The trial's limit on positions that a host sends, with the free bars the app uses and a few others.
    for (const int freeBars : {0, 1, 3, license::kTrialFreeBars})
    {
        const auto limit = license::trialLimitEntry(timeline, score, freeBars);
        if (!limit)
            continue;
        practiceRequire(*limit < entries.size(), "trialLimitEntry: not an entry of the order");
        practiceRequire(finiteIn(license::trialLimitPpq(timeline, *limit), 0.0, total), "trialLimitPpq: not inside the song");
        SyncSettings sync;
        sync.expandRepeats = expand;
        sync.anchorDawPpq = rng.next() % 3 == 0 ? static_cast<double>(rng.next() % 64) : 0.0;
        const SyncMapper mapper(timeline, score, sync);
        for (const double ppq : practicePositions(timeline, rng))
        {
            const auto held = license::applyTrialLimit(mapper.map(ppq), timeline, score, *limit);
            if (held.status == SyncStatus::NoScore)
                continue;
            practiceRequire(held.entryIndex < entries.size(), "applyTrialLimit: the entry is not in the order");
            practiceRequire(std::isfinite(held.inBarPpq) && held.inBarPpq >= 0.0, "applyTrialLimit: the position is not finite");
            if (held.trialLimited && *limit > 0)
                practiceRequire(held.entryIndex == *limit - 1, "applyTrialLimit: not held at the last free bar");
            if (std::isfinite(ppq))
                practiceRequire(std::isfinite(endTargetWithinLimit(timeline, ppq, limit)),
                                "endTargetWithinLimit: not a position of the song");
        }
    }
}

/** The speed trainer over a few passes with settings from the input (any numbers: the rules sanitize them first). */
void practiceSpeedTrainer(PracticeRng& rng)
{
    for (int round = 0; round < 6; ++round)
    {
        PracticeSettings settings;
        settings.trainer = true;
        settings.trainerFrom = rng.anyInt();
        settings.trainerTo = rng.anyInt();
        settings.trainerStep = rng.anyInt();
        settings.trainerEvery = rng.anyInt();
        settings.trainerStopAtEnd = rng.next() % 2 == 0;
        const auto clean = sanitizedPractice(settings);

        const int count = trainerStepCount(settings);
        practiceRequire(count >= 1, "trainerStepCount: less than one step");
        double lastRate = 0.0;
        for (const int pass : {std::numeric_limits<int>::min(), -1, 0, 1, 2, 3, 7, 20, 60, 400, std::numeric_limits<int>::max()})
        {
            const int step = trainerStepOfPass(settings, pass);
            practiceRequire(0 <= step && step < count, "trainerStepOfPass: not one of the steps");
            const double rate = trainerRateOfPass(settings, pass);
            practiceRequire(finiteIn(rate, kMinTrainerPercent / 100.0, kMaxTrainerPercent / 100.0),
                            "trainerRateOfPass: not a rate in the trainer's range");
            practiceRequire(rate >= lastRate, "trainerRateOfPass: the speed falls while the passes rise");
            lastRate = rate;
        }
        practiceRequire(trainerRateOfPass(settings, std::numeric_limits<int>::max()) ==
                            static_cast<double>(clean.trainerTo) / 100.0,
                        "trainerRateOfPass: the last pass is not at To");
        const auto final = trainerFinalPass(settings);
        practiceRequire(final.has_value() == clean.trainerStopAtEnd, "trainerFinalPass: only Stop has a final pass");
        if (final)
        {
            practiceRequire(*final >= 1, "trainerFinalPass: before the first pass");
            practiceRequire(trainerRateOfPass(settings, *final) == static_cast<double>(clean.trainerTo) / 100.0,
                            "trainerFinalPass: the final pass is not at To");
        }
    }
}

/**
 * The practice computations of the standalone app (bar ranges, the keys, the count-in, the speed trainer, the trial limit) on
 * the score that was just loaded, on both playback orders, with numbers that the input picks (the same input always does the
 * same work). They run on the message thread, so the time of the whole stage is kept in practiceStageSeconds for the targets.
 */
void runPracticeStage(const LoadedScore& loaded, std::uint32_t selector)
{
    const auto started = std::chrono::steady_clock::now();
    PracticeRng rng{selector};
    practiceSpeedTrainer(rng);
    for (const bool expand : {true, false})
    {
        practiceBarRanges(loaded, loaded.timeline(expand), rng);
        practiceNavigation(loaded, expand, rng);
    }
    practiceStageSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
}

/** What a successful load leads to: the timelines, tempo maps and click schedules, then the layouts, then the practice stage. */
void runDownstream(LoadResult&& result, std::uint32_t selector, ScoreSource source = {})
{
    practiceStageSeconds = 0.0;
    if (!result.ok())
        return;
    const auto loaded = buildLoadedScore(juce::File(), std::move(result), nullptr, true, std::move(source));
    if (loaded == nullptr)
        return;

    const auto& score = loaded->model;
    const auto metrics = FontMetrics::nominal();
    (void) loaded->timeline(true).entries().size();
    (void) loaded->timeline(false).entries().size();
    checkAudioSync(*loaded);

    layoutSettingsMatrix(score, firstTabTrackIndex(score), allTracks(score), metrics, selector);
    runPracticeStage(*loaded, selector);
}

} // namespace

void fuzzGpArchive(const std::uint8_t* data, std::size_t size)
{
    checkPrescanAgreement(GpArchiveReader::readScoreXml(data, size).scoreXml);
    runDownstream(loadScore(data, size), fingerprint(data, size));
}

void fuzzGpifXml(const std::uint8_t* data, std::size_t size)
{
    const std::string xml(reinterpret_cast<const char*>(data), size);
    checkPrescanAgreement(xml);
    runDownstream(GpifParser::parse(xml), fingerprint(data, size));
}

void fuzzPluginState(const std::uint8_t* data, std::size_t size, double* restoreSeconds)
{
    // What the host waits for ends after the state is saved again: the embedded score is loaded and laid out on a worker
    // thread, so it is not part of the time that is reported.
    const auto started = std::chrono::steady_clock::now();
    const auto reportRestoreTime = [&]
    {
        if (restoreSeconds != nullptr)
            *restoreSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    };
    const auto state = parseStateBytes(data, size, "C:\\Users\\fuzz");
    if (!state)
    {
        reportRestoreTime();
        return;
    }

    // The helpers applyRuntimeState() runs on the saved path (text only; the file system is never touched).
    const bool pathIsEmpty = state->filePath.isEmpty();
    const auto checked = pathIsEmpty ? CheckedRestorePath{} : checkRestorePath(state->filePath);
    const bool hasEmbedded = state->embeddedBytes != nullptr && state->embeddedBytes->getSize() > 0;
    (void) persistedRestorePath(state->filePath);
    (void) planRestoreStart(checked.pathClass, pathIsEmpty, hasEmbedded);
    (void) decideAfterFileLoad(LoadError::NotAZip, hasEmbedded);
    (void) statePathNamesFile(state->filePath, juce::File(checked.path));
    (void) decideSaveOffer(ScoreRequestKind::Restore, false, state->embedEnabled, hasEmbedded, juce::String(),
                           state->embeddedSha256);

    const auto view = sanitizedView(state->view);

    // The state must survive being saved again (what getStateInformation() does).
    StateWriteOptions options;
    options.homePath = "C:\\Users\\fuzz";
    const auto again = serializeState(*state, options);
    // The host waits for setStateInformation() and getStateInformation() only; the second parse below is a check of the
    // round trip that the plugin never does, so it is not timed.
    reportRestoreTime();
    if (again)
        (void) parseStateBytes(again->getData(), again->getSize(), options.homePath);

    if (!hasEmbedded)
        return;

    // The embedded copy is loaded and shown with the saved view (ScoreLoadService::showEmbedded).
    ScoreSource source;
    source.origin = ScoreOrigin::Embedded;
    source.bytes = state->embeddedBytes;
    source.sha256 = state->embeddedSha256;
    auto result = loadScore(state->embeddedBytes->getData(), state->embeddedBytes->getSize());
    if (!result.ok())
        return;
    const auto loaded = buildLoadedScore(juce::File(), std::move(result), nullptr, true, std::move(source));
    if (loaded == nullptr)
        return;

    const auto& score = loaded->model;
    const auto metrics = FontMetrics::nominal();
    const int track = resolveTrackIndex(score, view.trackIndex, view.trackName);
    const auto shown = resolveShownTracks(score, view.shownTracks, view.trackIndex, view.trackName);
    (void) viewAfterLoadingFile(view, state->filePath, juce::File(checked.path));
    (void) shownNotation(score, view.notationOverrides, shown);

    const auto views = trackViewsFor(score, shown, view.notationOverrides);
    LayoutSettings settings;
    settings.trackIndex = track;
    settings.zoom = view.zoom;
    settings.mode = view.layoutMode;
    settings.notation = effectiveNotation(score, view.notationOverrides, track);
    settings.tracks = views;
    layoutOnce(score, settings, metrics);

    layoutSettingsMatrix(score, track, allTracks(score), metrics, fingerprint(data, size));
}

} // namespace tss::fuzz
