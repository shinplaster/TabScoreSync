// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/ScrollPolicy.h"
#include "core/layout/ViewZoom.h"
#include "core/sync/StandaloneSettings.h"
#include "core/sync/SyncSettings.h"

#include <cstddef>
#include <memory>
#include <optional>

#include <juce_core/juce_core.h>

namespace tss::core
{

/** Root tag and version of the state document. Version 1 covers Phase 0 (empty) and Phase 2. */
inline constexpr const char* kPluginStateTag = "TabScoreSyncState";
inline constexpr int kPluginStateVersion = 1;

/** Limits applied when reading a state. */
inline constexpr std::size_t kMaxStateBytes = 1024 * 1024; // size of the raw text
inline constexpr int kMaxStatePathLength = 4096;           // characters
inline constexpr double kMaxStateDisplayOffsetMs = 2000.0;
inline constexpr int kMaxStateEditorSize = 8192;
inline constexpr int kMaxStateTrackIndex = 65535;
/** A longer track name is dropped, not cut (a cut name would match another track). Characters. */
inline constexpr int kMaxStateTrackNameLength = 1024;

/**
 * How the score is shown (Phase 3c): which track, the zoom and the auto-scroll mode. The window size is stored
 * apart, in PluginState::editorWidth / editorHeight.
 */
struct ViewState
{
    /** Index of the chosen track; negative = no choice yet (the first track with tablature is shown). */
    int trackIndex = -1;
    /** Name of that track: if the numbers of the tracks change, the track is found again by its name. */
    juce::String trackName;
    /** 1.0 = 100%, within [kMinViewZoom, kMaxViewZoom]. */
    double zoom = kDefaultViewZoom;
    AutoScrollMode scrollMode = AutoScrollMode::Page;

    bool operator==(const ViewState& other) const = default;
};

/**
 * The view with its values forced into range: a negative or too large track index becomes -1, a name longer than
 * kMaxStateTrackNameLength characters is dropped, the zoom is clamped (NaN gives 1.0).
 */
ViewState sanitizedView(ViewState view);

/**
 * The view to use after the score `loaded` was loaded while the saved state names `statePath`. A score the user
 * opened (the saved path does not name it) starts on the first track with tablature: the track is reset to "no
 * choice" and the zoom and the scroll mode carry over. The score that a restored state points to (the path names
 * it, in whatever spelling; see statePathNamesFile) keeps the saved track. Touches nothing on the file system.
 */
ViewState viewAfterLoadingFile(const ViewState& view, const juce::String& statePath, const juce::File& loaded);

/** Everything the plugin persists between sessions. */
struct PluginState
{
    /** Absolute path of the score file; empty when no score is loaded. */
    juce::String filePath;
    SyncSettings sync;
    /** Size of the editor window in pixels; 0 = not stored, use the default. */
    int editorWidth = 0;
    int editorHeight = 0;
    ViewState view;
    /** Tempo mode, manual tempo and rate of the standalone transport (Phase 3d); unused by the plugin build. */
    StandaloneSettings standalone;
};

/**
 * Serialises the state:
 *
 *   <TabScoreSyncState version="1">
 *     <File path="..."/>                                   (only when a path is set)
 *     <Sync anchorPpq=".." expandRepeats="1" displayOffsetMs="0" follow="1"/>
 *     <Editor width=".." height=".."/>
 *     <View track="2" trackName="Lead" zoom="1.25" scroll="page|smooth"/>   (track, trackName only when set)
 *     <Transport mode="score|manual" bpm="120" rate="1"/>   (standalone transport; read by the plugin build, too)
 *   </TabScoreSyncState>
 *
 * Never throws; returns nullptr when an allocation fails.
 */
std::unique_ptr<juce::XmlElement> toXml(const PluginState& state) noexcept;

/**
 * Tolerant reader. Returns std::nullopt only when the root tag is not TabScoreSyncState. Unknown
 * elements and attributes are ignored, a missing element or attribute yields the default, a
 * non-finite number yields the default, out-of-range numbers are clamped (anchor +-1e7 quarter
 * notes, display offset +-2000 ms, editor size 0..8192), and a path longer than 4096 characters is
 * dropped (a truncated path would point to the wrong file). The view: a missing or invalid track is "no choice"
 * (-1), the zoom is clamped to 0.5..3.0 (default 1.0), an unknown scroll mode is "page", and a track name longer
 * than 1024 characters is dropped. The transport: an unknown mode is "score", the manual tempo is clamped to
 * 20..400 (default 120) and the rate to 0.1..2.0 (default 1.0). A newer `version` is read as far as it
 * is understood. Never throws.
 */
std::optional<PluginState> fromXml(const juce::XmlElement& xml);

/**
 * Parses a state from raw UTF-8 text of untrusted origin. Rejects (std::nullopt) empty input,
 * input larger than kMaxStateBytes, NUL bytes, anything that does not pass the strict XML pre-scan
 * (DTDs, deep nesting, too many nodes) and anything juce::XmlDocument cannot parse; otherwise
 * behaves like fromXml(). Never throws.
 */
std::optional<PluginState> parsePluginState(const void* data, std::size_t size);

} // namespace tss::core
