// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/state/PluginState.h"

#include "core/gpif/Utf8Text.h"
#include "core/gpif/XmlPrescan.h"
#include "core/hash/Sha256.h"
#include "core/state/PortablePath.h"
#include "core/state/RestorePathPolicy.h"
#include "core/sync/SyncAnchor.h"
#include "core/text/ParseInteger.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <limits>
#include <string_view>

namespace tss::core
{

namespace
{

// Decimal places used when writing doubles. JUCE's own formatting and parsing are locale
// independent, unlike printf/strtod; 12 places are far finer than any value stored here needs.
constexpr int kDoublePlaces = 12;

// Longest integer attribute that is parsed at all (sign plus 18 digits is already beyond any limit).
constexpr std::size_t kMaxIntegerChars = 32;

juce::String formatDouble(double value)
{
    return juce::String(value, kDoublePlaces);
}

/** Reads a double attribute; missing, unparsable or non-finite values give the default. */
double readDouble(const juce::XmlElement& element, const char* name, double fallback, double minValue, double maxValue,
                  bool requireNumber = false)
{
    if (!element.hasAttribute(name))
        return fallback;
    const juce::String text = element.getStringAttribute(name).trim();
    // getDoubleValue gives 0 for text that is not a number, which would clamp to the lower limit. A value that
    // must be a number (the zoom) falls back to the default instead.
    if (requireNumber && (!text.containsAnyOf("0123456789") || !text.containsOnly("0123456789.+-eE")))
        return fallback;
    const double value = text.getDoubleValue();
    if (!std::isfinite(value))
        return fallback;
    return std::clamp(value, minValue, maxValue);
}

int readInt(const juce::XmlElement& element, const char* name, int fallback, int minValue, int maxValue)
{
    if (!element.hasAttribute(name))
        return fallback;
    const juce::String text = element.getStringAttribute(name).trim();
    if (text.isEmpty())
        return fallback;
    // juce::String::getLargeIntValue overflows (undefined behaviour) on 19+ digit input, so use the
    // saturating parser; text that is not a number gives the default.
    const auto value = parseDecimalInteger(text.toStdString(), kMaxIntegerChars);
    if (!value)
        return fallback;
    return static_cast<int>(std::clamp<juce::int64>(*value, minValue, maxValue));
}

/** Reads a non-negative integer attribute (saturating); missing, malformed or negative values give 0. */
juce::int64 readInt64(const juce::XmlElement& element, const char* name)
{
    if (!element.hasAttribute(name))
        return 0;
    const auto value = parseDecimalInteger(element.getStringAttribute(name).trim().toStdString(), kMaxIntegerChars);
    return value && *value > 0 ? *value : 0;
}

bool readBool(const juce::XmlElement& element, const char* name, bool fallback)
{
    if (!element.hasAttribute(name))
        return fallback;
    const juce::String text = element.getStringAttribute(name).trim();
    if (text == "1" || text.equalsIgnoreCase("true"))
        return true;
    if (text == "0" || text.equalsIgnoreCase("false"))
        return false;
    return fallback;
}

} // namespace

ViewState sanitizedView(ViewState view)
{
    if (view.trackIndex < 0 || view.trackIndex > kMaxStateTrackIndex)
        view.trackIndex = -1;
    if (view.trackName.length() > kMaxStateTrackNameLength)
        view.trackName = juce::String(); // dropped, not cut: a cut name could match another track
    view.zoom = clampViewZoom(view.zoom);
    std::erase_if(view.notationOverrides,
                  [](const NotationOverride& entry)
                  {
                      return entry.trackIndex < 0 || entry.trackIndex > kMaxStateTrackIndex ||
                             entry.trackName.length() > kMaxStateTrackNameLength;
                  });
    // The same track twice (a hand-edited state): the first entry wins.
    std::vector<NotationOverride> unique;
    unique.reserve(view.notationOverrides.size());
    for (auto& entry : view.notationOverrides)
    {
        const bool seen = std::any_of(unique.begin(), unique.end(),
                                      [&](const NotationOverride& kept)
                                      { return kept.trackIndex == entry.trackIndex && kept.trackName == entry.trackName; });
        if (!seen)
            unique.push_back(std::move(entry));
    }
    view.notationOverrides = std::move(unique);
    if (view.notationOverrides.size() > kMaxNotationOverrides)
        view.notationOverrides.resize(kMaxNotationOverrides);

    // The shown tracks (Phase 6b): out-of-range and too long entries go, the first of a
    // repeated entry wins, then the cut.
    std::erase_if(view.shownTracks,
                  [](const ShownTrack& entry)
                  {
                      return entry.trackIndex < 0 || entry.trackIndex > kMaxStateTrackIndex ||
                             entry.trackName.length() > kMaxStateTrackNameLength;
                  });
    std::vector<ShownTrack> uniqueShown;
    uniqueShown.reserve(view.shownTracks.size());
    for (auto& entry : view.shownTracks)
    {
        if (std::find(uniqueShown.begin(), uniqueShown.end(), entry) == uniqueShown.end())
            uniqueShown.push_back(std::move(entry));
    }
    view.shownTracks = std::move(uniqueShown);
    if (view.shownTracks.size() > static_cast<std::size_t>(kMaxStateShownTracks))
        view.shownTracks.resize(static_cast<std::size_t>(kMaxStateShownTracks));
    // The two forms of one choice stay in step: trackIndex / trackName are the first
    // shown track; one track needs no list.
    if (!view.shownTracks.empty())
    {
        view.trackIndex = view.shownTracks.front().trackIndex;
        view.trackName = view.shownTracks.front().trackName;
        if (view.shownTracks.size() == 1)
            view.shownTracks.clear();
    }
    return view;
}

ViewState viewAfterLoadingFile(const ViewState& view, const juce::String& statePath, const juce::File& loaded)
{
    if (statePathNamesFile(statePath, loaded))
        return view;
    ViewState next = view;
    next.trackIndex = -1;
    next.trackName = juce::String();
    next.notationOverrides.clear(); // they belong to the tracks of another file
    next.shownTracks.clear();       // and so do the tracks that were shown together
    return next;
}

PracticeSettings practiceAfterLoadingFile(const PracticeSettings& practice, const juce::String& statePath,
                                          const juce::File& loaded)
{
    if (statePathNamesFile(statePath, loaded))
        return practice;
    PracticeSettings next = practice;
    next.hasBars = false;
    return sanitizedPractice(next);
}

bool willWriteEmbeddedScore(const PluginState& state, const StateWriteOptions& options) noexcept
{
    if (!options.allowEmbedding || !state.embedEnabled || state.embeddedBytes == nullptr)
        return false;
    const auto size = state.embeddedBytes->getSize();
    return size > 0 && size <= kMaxEmbeddedFileBytes && isValidSha256Hex(state.embeddedSha256);
}

std::unique_ptr<juce::XmlElement> toXml(const PluginState& state, const StateWriteOptions& options) noexcept
{
    try
    {
        auto root = std::make_unique<juce::XmlElement>(kPluginStateTag);
        root->setAttribute("version", kPluginStateVersion);

        if (state.filePath.isNotEmpty())
        {
            // No digest of the file is written (a hostile project could use it to probe for files).
            root->createNewChildElement("File")->setAttribute("path", toPortablePath(state.filePath, options.homePath));
        }

        auto* embed = root->createNewChildElement("Embed");
        embed->setAttribute("enabled", state.embedEnabled ? 1 : 0);
        if (willWriteEmbeddedScore(state, options))
        {
            embed->setAttribute("sha256", normalizedSha256Hex(state.embeddedSha256));
            embed->setAttribute("size", juce::String(static_cast<juce::int64>(state.embeddedBytes->getSize())));
        }

        auto* sync = root->createNewChildElement("Sync");
        sync->setAttribute("anchorPpq", formatDouble(state.sync.anchorDawPpq));
        sync->setAttribute("expandRepeats", state.sync.expandRepeats ? 1 : 0);
        sync->setAttribute("displayOffsetMs", formatDouble(state.sync.displayOffsetMs));
        sync->setAttribute("follow", state.sync.followEnabled ? 1 : 0);

        auto* editor = root->createNewChildElement("Editor");
        editor->setAttribute("width", state.editorWidth);
        editor->setAttribute("height", state.editorHeight);

        const ViewState view = sanitizedView(state.view);
        auto* viewElement = root->createNewChildElement("View");
        if (view.trackIndex >= 0)
            viewElement->setAttribute("track", view.trackIndex);
        if (view.trackName.isNotEmpty())
            viewElement->setAttribute("trackName", view.trackName);
        viewElement->setAttribute("zoom", formatDouble(view.zoom));
        viewElement->setAttribute("scroll", view.scrollMode == AutoScrollMode::Smooth ? "smooth" : "page");
        viewElement->setAttribute("layout", view.layoutMode == LayoutMode::Horizontal ? "horizontal" : "page");
        viewElement->setAttribute("pinHeader", view.pinHeader ? 1 : 0);
        viewElement->setAttribute("paper", view.paper == PaperMode::Dark ? "dark" : "light");
        // Only with two or more tracks: the state of one track keeps its form (and its bytes) of the older builds.
        for (const auto& entry : view.shownTracks)
        {
            auto* shown = viewElement->createNewChildElement("Shown");
            shown->setAttribute("track", entry.trackIndex);
            if (entry.trackName.isNotEmpty())
                shown->setAttribute("trackName", entry.trackName);
        }
        for (const auto& entry : view.notationOverrides)
        {
            auto* notation = viewElement->createNewChildElement("Notation");
            notation->setAttribute("track", entry.trackIndex);
            if (entry.trackName.isNotEmpty())
                notation->setAttribute("trackName", entry.trackName);
            notation->setAttribute("mode", entry.mode == NotationMode::Tab        ? "tab"
                                           : entry.mode == NotationMode::Standard ? "standard"
                                                                                  : "both");
        }

        const StandaloneSettings standalone = sanitizedStandalone(state.standalone);
        auto* transportElement = root->createNewChildElement("Transport");
        transportElement->setAttribute("mode", standalone.tempoMode == TempoMode::Manual ? "manual" : "score");
        transportElement->setAttribute("bpm", formatDouble(standalone.manualBpm));
        transportElement->setAttribute("rate", formatDouble(standalone.rate));

        const MetronomeSettings metronome = sanitizedMetronome(state.metronome);
        auto* metronomeElement = root->createNewChildElement("Metronome");
        metronomeElement->setAttribute("enabled", metronome.enabled ? 1 : 0);
        metronomeElement->setAttribute("volume", formatDouble(metronome.volume));

        const PracticeSettings practice = sanitizedPractice(state.practice);
        auto* practiceElement = root->createNewChildElement("Practice");
        practiceElement->setAttribute("panel", practice.panelShown ? 1 : 0);
        practiceElement->setAttribute("repeat", practice.repeat ? 1 : 0);
        practiceElement->setAttribute("range", practice.rangeMode == RepeatRangeMode::Bars ? "bars" : "whole");
        if (practice.hasBars)
        {
            practiceElement->setAttribute("fromBar", practice.fromBar);
            practiceElement->setAttribute("toBar", practice.toBar);
        }
        practiceElement->setAttribute("countIn", practice.countIn ? 1 : 0);
        practiceElement->setAttribute("countInBars", practice.countInBars);
        practiceElement->setAttribute("countInEveryPass", practice.countInEveryPass ? 1 : 0);
        practiceElement->setAttribute("trainer", practice.trainer ? 1 : 0);
        practiceElement->setAttribute("trainerFrom", practice.trainerFrom);
        practiceElement->setAttribute("trainerTo", practice.trainerTo);
        practiceElement->setAttribute("trainerStep", practice.trainerStep);
        practiceElement->setAttribute("trainerEvery", practice.trainerEvery);
        practiceElement->setAttribute("trainerEnd", practice.trainerStopAtEnd ? "stop" : "keep");

        const AudioTrackSettings audioTrack = sanitizedAudioTrack(state.audioTrack);
        auto* audioElement = root->createNewChildElement("AudioTrack");
        audioElement->setAttribute("enabled", audioTrack.enabled ? 1 : 0);
        audioElement->setAttribute("volume", formatDouble(audioTrack.volume));
        return root;
    }
    catch (...)
    {
        return nullptr;
    }
}

std::optional<PluginState> fromXml(const juce::XmlElement& xml, const juce::String& homePath, EmbedDeclaration* declaration)
{
    try
    {
        if (!xml.hasTagName(kPluginStateTag))
            return std::nullopt;

        PluginState state;

        if (const auto* file = xml.getChildByName("File"))
        {
            const juce::String stored = file->getStringAttribute("path");
            if (stored.length() <= kMaxStatePathLength)
            {
                // "~/..." is expanded with the home folder of this computer; the result is as long as any path.
                const juce::String path = expandPortablePath(stored, homePath);
                if (path.length() <= kMaxStatePathLength)
                    state.filePath = path;
            }
            // A "sha256" attribute (written by nothing now) is ignored.
        }

        if (const auto* embed = xml.getChildByName("Embed"))
        {
            state.embedEnabled = readBool(*embed, "enabled", true);
            if (declaration != nullptr)
            {
                declaration->sha256 = normalizedSha256Hex(embed->getStringAttribute("sha256").trim());
                declaration->size = static_cast<std::uint64_t>(readInt64(*embed, "size"));
            }
        }

        if (const auto* sync = xml.getChildByName("Sync"))
        {
            const SyncSettings defaults;
            state.sync.anchorDawPpq =
                readDouble(*sync, "anchorPpq", defaults.anchorDawPpq, -kMaxAnchorPpq, kMaxAnchorPpq);
            state.sync.expandRepeats = readBool(*sync, "expandRepeats", defaults.expandRepeats);
            state.sync.displayOffsetMs = readDouble(*sync, "displayOffsetMs", defaults.displayOffsetMs,
                                                    -kMaxStateDisplayOffsetMs, kMaxStateDisplayOffsetMs);
            state.sync.followEnabled = readBool(*sync, "follow", defaults.followEnabled);
        }

        if (const auto* editor = xml.getChildByName("Editor"))
        {
            state.editorWidth = readInt(*editor, "width", 0, 0, kMaxStateEditorSize);
            state.editorHeight = readInt(*editor, "height", 0, 0, kMaxStateEditorSize);
        }

        if (const auto* view = xml.getChildByName("View"))
        {
            ViewState parsed;
            parsed.trackIndex = readInt(*view, "track", -1, -1, std::numeric_limits<int>::max());
            parsed.trackName = view->getStringAttribute("trackName");
            parsed.zoom = readDouble(*view, "zoom", kDefaultViewZoom, kMinViewZoom, kMaxViewZoom, true);
            parsed.scrollMode =
                view->getStringAttribute("scroll").trim() == "smooth" ? AutoScrollMode::Smooth : AutoScrollMode::Page;
            parsed.layoutMode = view->getStringAttribute("layout").trim() == "horizontal" ? LayoutMode::Horizontal
                                                                                          : LayoutMode::Page;
            parsed.pinHeader = readBool(*view, "pinHeader", parsed.pinHeader);
            // Read tolerantly: anything but "dark" (a missing attribute, an older or a newer value) is the light paper.
            parsed.paper = view->getStringAttribute("paper").trim() == "dark" ? PaperMode::Dark : PaperMode::Light;
            for (const auto* notation : view->getChildWithTagNameIterator("Notation"))
            {
                if (parsed.notationOverrides.size() >= kMaxNotationOverrides)
                    break;
                const juce::String mode = notation->getStringAttribute("mode").trim();
                NotationOverride entry;
                if (mode == "tab")
                    entry.mode = NotationMode::Tab;
                else if (mode == "standard")
                    entry.mode = NotationMode::Standard;
                else if (mode == "both")
                    entry.mode = NotationMode::Both;
                else
                    continue; // unknown mode: ignored
                entry.trackIndex = readInt(*notation, "track", -1, -1, std::numeric_limits<int>::max());
                entry.trackName = notation->getStringAttribute("trackName");
                if (entry.trackIndex < 0 || entry.trackIndex > kMaxStateTrackIndex ||
                    entry.trackName.length() > kMaxStateTrackNameLength)
                    continue;
                parsed.notationOverrides.push_back(std::move(entry));
            }
            for (const auto* shown : view->getChildWithTagNameIterator("Shown"))
            {
                if (parsed.shownTracks.size() >= static_cast<std::size_t>(kMaxStateShownTracks))
                    break;
                ShownTrack entry;
                entry.trackIndex = readInt(*shown, "track", -1, -1, std::numeric_limits<int>::max());
                entry.trackName = shown->getStringAttribute("trackName");
                if (entry.trackIndex < 0 || entry.trackIndex > kMaxStateTrackIndex ||
                    entry.trackName.length() > kMaxStateTrackNameLength)
                    continue; // an invalid entry: only that one is dropped
                parsed.shownTracks.push_back(std::move(entry));
            }
            state.view = sanitizedView(std::move(parsed));
        }

        if (const auto* transport = xml.getChildByName("Transport"))
        {
            StandaloneSettings parsed;
            parsed.tempoMode =
                transport->getStringAttribute("mode").trim() == "manual" ? TempoMode::Manual : TempoMode::Score;
            parsed.manualBpm =
                readDouble(*transport, "bpm", kDefaultManualBpm, kMinManualBpm, kMaxManualBpm, true);
            parsed.rate = readDouble(*transport, "rate", 1.0, kMinPlaybackRate, kMaxPlaybackRate, true);
            state.standalone = sanitizedStandalone(parsed);
        }

        if (const auto* metronome = xml.getChildByName("Metronome"))
        {
            MetronomeSettings parsed;
            parsed.enabled = readBool(*metronome, "enabled", parsed.enabled);
            parsed.volume = readDouble(*metronome, "volume", kDefaultMetronomeVolume, 0.0, 1.0, true);
            state.metronome = sanitizedMetronome(parsed);
        }

        if (const auto* practice = xml.getChildByName("Practice"))
        {
            PracticeSettings parsed;
            parsed.repeat = readBool(*practice, "repeat", false);
            parsed.panelShown = readBool(*practice, "panel", false);
            parsed.rangeMode = practice->getStringAttribute("range").trim() == "bars" ? RepeatRangeMode::Bars
                                                                                      : RepeatRangeMode::WholeSong;
            parsed.hasBars = practice->hasAttribute("fromBar") && practice->hasAttribute("toBar");
            parsed.fromBar = readInt(*practice, "fromBar", 1, 0, kMaxPracticeBarNumber);
            parsed.toBar = readInt(*practice, "toBar", 1, 0, kMaxPracticeBarNumber);
            parsed.countIn = readBool(*practice, "countIn", false);
            parsed.countInBars =
                readInt(*practice, "countInBars", kDefaultCountInBars, kMinCountInBars, kMaxCountInBars);
            parsed.countInEveryPass = readBool(*practice, "countInEveryPass", false);
            parsed.trainer = readBool(*practice, "trainer", false);
            parsed.trainerFrom = readInt(*practice, "trainerFrom", 60, kMinTrainerPercent, kMaxTrainerPercent);
            parsed.trainerTo = readInt(*practice, "trainerTo", 100, kMinTrainerPercent, kMaxTrainerPercent);
            parsed.trainerStep = readInt(*practice, "trainerStep", 5, kMinTrainerStep, kMaxTrainerStep);
            parsed.trainerEvery = readInt(*practice, "trainerEvery", 1, kMinTrainerEvery, kMaxTrainerEvery);
            parsed.trainerStopAtEnd = practice->getStringAttribute("trainerEnd").trim() == "stop";
            state.practice = sanitizedPractice(parsed);
        }

        if (const auto* audio = xml.getChildByName("AudioTrack"))
        {
            AudioTrackSettings parsed;
            parsed.enabled = readBool(*audio, "enabled", parsed.enabled);
            parsed.volume = readDouble(*audio, "volume", kDefaultAudioTrackVolume, 0.0, 1.0, true);
            state.audioTrack = sanitizedAudioTrack(parsed);
        }

        return state;
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

std::optional<PluginState> parsePluginState(const void* data, std::size_t size, const juce::String& homePath,
                                            EmbedDeclaration* declaration)
{
    try
    {
        if (data == nullptr || size == 0 || size > kMaxStateBytes)
            return std::nullopt;
        if (std::memchr(data, 0, size) != nullptr)
            return std::nullopt;

        // The bytes must be strictly valid UTF-8 before any XML code sees them. juce::String::fromUTF8
        // does not validate: a stray lead byte in front of a closing quote makes
        // CharPointer_UTF8::operator++ step over the quote (or the terminating NUL), so the prescan
        // (which works on bytes) and juce::XmlDocument (which works on characters) would disagree
        // about the structure, defeating the limits below and risking a read past the end.
        const std::string_view text(static_cast<const char*>(data), size);
        if (!isValidUtf8(text))
            return std::nullopt;

        // A state has about 5 elements; these limits are generous but keep XmlDocument (which
        // recurses and allocates per node) away from hostile input.
        XmlLimits limits;
        limits.maxDepth = 8;
        // Room for the per-track notation choices of Phase 4c (an element and up to 3 attributes each) and the shown
        // tracks of Phase 6b (an element and 2 attributes each).
        limits.maxNodes = 256 + 4 * kMaxNotationOverrides + 3 * static_cast<std::size_t>(kMaxStateShownTracks);
        limits.maxDistinctNames = 64;
        limits.maxAttributesPerElement = 16;
        limits.maxNameLength = 64;
        // The only long value is the path: at most 4096 characters, so at most 16 KiB of UTF-8 or
        // 24 KiB when every character is written as an entity ("&quot;" is the longest). The
        // reference limit keeps juce::XmlDocument's quadratic attribute parsing at about 0.1 s
        // for a 1 MiB state; this runs on the message thread.
        limits.maxAttributeValueBytes = 32 * 1024;
        limits.maxReferencesPerAttributeValue = static_cast<std::size_t>(kMaxStatePathLength);
        if (!prescanXml(text, limits).ok())
            return std::nullopt;

        const auto xml =
            juce::XmlDocument::parse(juce::String::fromUTF8(static_cast<const char*>(data), static_cast<int>(size)));
        if (xml == nullptr)
            return std::nullopt;
        return fromXml(*xml, homePath, declaration);
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

} // namespace tss::core
