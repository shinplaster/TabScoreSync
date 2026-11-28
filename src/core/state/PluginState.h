// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutSettings.h"
#include "core/layout/ScrollPolicy.h"
#include "core/layout/TrackSelection.h"
#include "core/layout/ViewZoom.h"
#include "core/state/EmbedLimits.h"
#include "core/state/NotationOverrides.h"
#include "core/state/StateLimits.h"
#include "core/sync/AudioTrackSettings.h"
#include "core/sync/MetronomeSettings.h"
#include "core/sync/PracticeSettings.h"
#include "core/sync/StandaloneSettings.h"
#include "core/sync/SyncSettings.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Root tag and version of the state document. Version 1 covers Phase 0 (empty) and Phase 2 to 3d; version 2 (Phase 3e)
 * adds <Embed>, sha256 and "~/" paths. Both are read.
 */
inline constexpr const char* kPluginStateTag = "TabScoreSyncState";
inline constexpr int kPluginStateVersion = 2;

/** Limits applied when reading a state. */
inline constexpr std::size_t kMaxStateBytes = 1024 * 1024; // size of the raw text
inline constexpr int kMaxStatePathLength = 4096;           // characters
inline constexpr double kMaxStateDisplayOffsetMs = 2000.0;
inline constexpr int kMaxStateEditorSize = 8192;
inline constexpr int kMaxStateTrackIndex = 65535;

/** The colour of the score's paper (2026-11-28): the light paper, or the dark score. Saved as <View paper="...">. */
enum class PaperMode
{
    Light,
    Dark
};

/**
 * How the score is shown (Phase 3c): which track, the zoom and the auto-scroll mode; Phase 4a adds the layout mode
 * (page or row) and the pinned header of the row, the polish of 2026-11-28 the paper. The window size is stored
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
    /** Page (wrapped systems, vertical scrolling) or Horizontal (one row, horizontal scrolling). Phase 4a. */
    LayoutMode layoutMode = LayoutMode::Page;
    /** Horizontal only: keep the clef and the tuning names at the left edge while the row is scrolled. Phase 4a. */
    bool pinHeader = kDefaultPinHeader;
    /** Light (the default) or dark paper. Changes only the colours: the layout stays. */
    PaperMode paper = PaperMode::Light;
    /**
     * Notation chosen by the user per track (Phase 4c); only tracks that differ from the default of the file are
     * listed. At most kMaxNotationOverrides entries.
     */
    std::vector<NotationOverride> notationOverrides;
    /**
     * The tracks shown together (Phase 6b), as the user chose them (the order of the score); at most
     * kMaxStateShownTracks. EMPTY = one track, the one named by trackIndex / trackName (the form of every older
     * state). sanitizedView() keeps the two forms in step: a list of one is folded into trackIndex / trackName, and
     * with two or more entries trackIndex / trackName are those of the FIRST entry (so that an older build, which
     * reads only them, opens one of the tracks). Entries that name a track that cannot be drawn (one without a staff)
     * stay in the list: the layout leaves them out.
     */
    std::vector<ShownTrack> shownTracks;

    bool operator==(const ViewState& other) const = default;
};

/**
 * The view with its values forced into range: a negative or too large track index becomes -1, a name longer than
 * kMaxStateTrackNameLength characters is dropped, overrides beyond kMaxNotationOverrides or with an invalid index or a
 * too long name are removed, the zoom is clamped (NaN gives 1.0). The shown tracks: entries with an invalid index or a
 * too long name are removed, a track named twice (number and name) keeps its first entry, the list is cut at
 * kMaxStateShownTracks; then a list of one is folded into trackIndex / trackName and a longer list sets them to its
 * first entry (see ViewState::shownTracks).
 */
ViewState sanitizedView(ViewState view);

/**
 * The view to use after the score `loaded` was loaded while the saved state names `statePath`. A score the user opened
 * (the saved path does not name it) starts on the first track with tablature: the track is reset to "no choice" and the
 * zoom and the scroll mode carry over. The score that a restored state points to (the path names it, in whatever
 * spelling; see statePathNamesFile) keeps the saved track. The shown tracks and the notation choices belong to the
 * tracks of that file and are cleared as well. Touches nothing on the file system.
 */
ViewState viewAfterLoadingFile(const ViewState& view, const juce::String& statePath, const juce::File& loaded);

/**
 * The practice settings after the score `loaded` was loaded while the saved state names `statePath`: the bar range
 * belongs to the score it was chosen on, so another file drops it (the whole song repeats instead); the same file
 * (in whatever spelling, see statePathNamesFile) keeps it. The switches and the panel carry over.
 */
PracticeSettings practiceAfterLoadingFile(const PracticeSettings& practice, const juce::String& statePath,
                                          const juce::File& loaded);

/** Everything the plugin persists between sessions. */
struct PluginState
{
    /** Absolute path of the score file; empty when no score is loaded. (Saved as "~/..." inside the home folder.) */
    juce::String filePath;
    SyncSettings sync;
    /** Size of the editor window in pixels; 0 = not stored, use the default. */
    int editorWidth = 0;
    int editorHeight = 0;
    ViewState view;
    /** Tempo mode, manual tempo and rate of the standalone transport (Phase 3d); unused by the plugin build. */
    StandaloneSettings standalone;
    /** The metronome of the standalone app (Phase 6d); unused by the plugin build, which never plays a click. */
    MetronomeSettings metronome;
    /** The practice settings of the standalone app (repeat); unused by the plugin build, which follows the DAW. */
    PracticeSettings practice;
    /** The audio track of the standalone app (embedded audio); unused by the plugin build, which plays no audio. */
    AudioTrackSettings audioTrack;

    /** Whether the plugin build writes the score file into the saved state (Phase 3e). Per instance; default on. */
    bool embedEnabled = true;
    /**
     * The raw .gp bytes carried by the state (at most kMaxEmbeddedFileBytes), or null. Read from the trailer of a
     * saved state, or taken from the file that was loaded; written only when embedEnabled and the caller allows it.
     * Immutable and shared, so copying a PluginState is cheap.
     */
    std::shared_ptr<const juce::MemoryBlock> embeddedBytes;
    /** SHA-256 of embeddedBytes (64 lowercase hex); empty exactly when embeddedBytes is null. */
    juce::String embeddedSha256;
};

/** What a saved <Embed> element says about the trailer that follows the XML text. */
struct EmbedDeclaration
{
    juce::String sha256; // empty when absent or not a valid digest
    std::uint64_t size = 0;
};

/** How a state is written. */
struct StateWriteOptions
{
    /** The user's home folder; a score path inside it is saved as "~/...". Empty = save paths as they are. */
    juce::String homePath;
    /** False in the standalone app: the score is never embedded (the path only). */
    bool allowEmbedding = true;
};

/** True when serializeState() appends the embedded score for this state: allowed, enabled, present, 1..64 MiB and with a valid digest. */
bool willWriteEmbeddedScore(const PluginState& state, const StateWriteOptions& options) noexcept;

/**
 * Serialises the state:
 *
 *   <TabScoreSyncState version="2">
 *     <File path="~/Music/song.gp"/>   (only when a path is set; no digest of the file is ever written: a state that
 *                                          names a file must not reveal anything about what is at that path)
 *     <Embed enabled="1" sha256=".." size=".."/>      (always; sha256 and size only when the trailer is written)
 *     <Sync anchorPpq=".." expandRepeats="1" displayOffsetMs="0" follow="1"/>
 *     <Editor width=".." height=".."/>
 *     <View track="2" trackName="Lead" zoom="1.25" scroll="page|smooth" layout=".." pinHeader=".." paper="light|dark">
 *       <Notation track="2" trackName="Lead" mode="tab|standard|both"/>   (0..256 times, Phase 4c)
 *       <Shown track="2" trackName="Lead"/>   (only with 2 or more tracks shown: 2..64 times, the first one is the
 *                                              track and trackName of <View>; Phase 6b)
 *     </View>                                                             (track, trackName only when set)
 *     <Transport mode="score|manual" bpm="120" rate="1"/>   (standalone transport; read by the plugin build, too)
 *     <Metronome enabled="0" volume="0.7"/>   (standalone metronome, Phase 6d; read by the plugin build, too)
 *     <Practice panel="0" repeat="0" range="whole|bars" fromBar="5" toBar="10"
 *               countIn="0" countInBars="1" countInEveryPass="0" trainer="0" trainerFrom="60" trainerTo="100"
 *               trainerStep="5" trainerEvery="1" trainerEnd="keep|stop"/>
 *                                 (standalone practice settings; read by the plugin build, too, which ignores them;
 *                                  fromBar and toBar, printed bar numbers, only with a bar range)
 *     <AudioTrack enabled="1" volume="0.8"/>   (standalone audio track; read by the plugin build, too, which ignores it)
 *   </TabScoreSyncState>
 *
 * The trailer itself is added by serializeState() (core/state/PluginStateBytes.h). Never throws; returns nullptr
 * when an allocation fails.
 */
std::unique_ptr<juce::XmlElement> toXml(const PluginState& state, const StateWriteOptions& options = {}) noexcept;

/**
 * Tolerant reader. Returns std::nullopt only when the root tag is not TabScoreSyncState. Unknown
 * elements and attributes are ignored, a missing element or attribute yields the default, a
 * non-finite number yields the default, out-of-range numbers are clamped (anchor +-1e7 quarter
 * notes, display offset +-2000 ms, editor size 0..8192), and a path longer than 4096 characters is
 * dropped (a truncated path would point to the wrong file). The view: a missing or invalid track is "no choice"
 * (-1), the zoom is clamped to 0.5..3.0 (default 1.0), an unknown scroll mode is "page", and a track name longer
 * than 1024 characters is dropped. <Shown> entries (up to 64) are read like the track of <View> and sanitized (see
 * sanitizedView). The transport: an unknown mode is "score", the manual tempo is clamped to
 * 20..400 (default 120) and the rate to 0.1..2.0 (default 1.0). The metronome: off and volume 0.7 when the element or
 * an attribute is missing, the volume clamped to 0..1. The practice settings: the switches off when the element or an
 * attribute is missing or not a boolean, an unknown range is the whole song; the bar range is read only when both
 * numbers are there, clamped to 0..kMaxPracticeBarNumber and put in order (sanitizedPractice); "bars" without it is the
 * whole song. The count-in bars are clamped to 1..8 (default 1). The trainer: From / To 10..200 (put in order), step
 * 1..10, every 1..99, an unknown end is "keep". A newer `version` is read as far as it is understood (version 1
 * and 2 are both read). A path "~/..." is expanded with `homePath` (see core/state/PortablePath.h; an unusable one
 * stays as it is and is rejected later). A SHA-256 attribute that is not exactly 64 hex characters counts as absent.
 * The <Embed> element sets embedEnabled (default true); what it says about the trailer goes to `declaration` (may be
 * null); embeddedBytes is never set here. Never throws.
 */
std::optional<PluginState> fromXml(const juce::XmlElement& xml, const juce::String& homePath = {},
                                   EmbedDeclaration* declaration = nullptr);

/**
 * Parses a state from raw UTF-8 text of untrusted origin. Rejects (std::nullopt) empty input,
 * input larger than kMaxStateBytes, NUL bytes, anything that does not pass the strict XML pre-scan
 * (DTDs, deep nesting, too many nodes) and anything juce::XmlDocument cannot parse; otherwise
 * behaves like fromXml(). Never throws.
 */
std::optional<PluginState> parsePluginState(const void* data, std::size_t size, const juce::String& homePath = {},
                                            EmbedDeclaration* declaration = nullptr);

} // namespace tss::core
