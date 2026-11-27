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
#include "core/score/LoadedScore.h"
#include "core/state/EmbedPolicy.h"
#include "core/state/NotationOverrides.h"
#include "core/state/PluginState.h"
#include "core/state/PluginStateBytes.h"
#include "core/state/RestoreDecision.h"
#include "core/state/RestorePathPolicy.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstring>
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
            if (audio.has_value() != (expand && map.audioAligned()) || (!expand && map.audioAligned()))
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

/** What a successful load leads to: the timelines, tempo maps and click schedules, then the layouts. */
void runDownstream(LoadResult&& result, std::uint32_t selector, ScoreSource source = {})
{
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
