// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/CancellationToken.h"
#include "core/gpif/LoadResult.h"
#include "core/gpif/ParseDiagnostics.h"
#include "core/gpif/XmlPrescan.h"

#include <cstddef>
#include <string>

namespace tss::core
{

/**
 * Converts the text of a GPIF document (Content/score.gpif) into a ScoreModel.
 *
 * Processing is two-pass: first the id-keyed tables (rhythms, notes, beats, voices, bars, tracks)
 * are read and every reference between them is resolved once (unresolvable ids are dropped with a
 * warning), then the master bars are walked and the tree-shaped model is built. Guitar Pro
 * deduplicates content, so one id may be referenced from many places; values are copied and
 * uniqueness is never assumed.
 *
 * The parser is tolerant: unknown elements and properties are ignored (aggregated into one
 * warning per name), unresolvable references are skipped with a warning, and implausible numbers
 * are clamped or the offending item is dropped. Only structural problems (not XML, not GPIF,
 * beyond the safety limits, no master bars) produce an error. Never throws.
 *
 * Because shared content is copied on every reference, a small hostile file can ask for an
 * enormous model. All work is therefore bounded by the budgets below; exceeding one fails the load
 * with LoadError::TooComplex.
 */
class GpifParser
{
public:
    /** Structural limits of the XML text (checked by a pre-scan before it is parsed, see XmlLimits). */
    static constexpr int kMaxNestingDepth = XmlLimits().maxDepth;
    static constexpr std::size_t kMaxXmlNodes = XmlLimits().maxNodes;
    static constexpr std::size_t kMaxDistinctXmlNames = XmlLimits().maxDistinctNames;
    static constexpr int kMaxAttributesPerElement = XmlLimits().maxAttributesPerElement;
    static constexpr std::size_t kMaxXmlNameLength = XmlLimits().maxNameLength;
    static constexpr std::size_t kMaxAttributeValueBytes = XmlLimits().maxAttributeValueBytes;
    static constexpr std::size_t kMaxReferencesPerAttributeValue = XmlLimits().maxReferencesPerAttributeValue;

    /** Plausibility limits of the content. */
    static constexpr int kMaxMasterBars = 10'000;
    static constexpr int kMaxTracks = 256;
    static constexpr int kMaxStavesPerTrack = 8;
    static constexpr int kMaxStrings = 16;
    static constexpr int kMaxVoicesPerBar = 16;
    static constexpr int kMaxBeatsPerVoice = 4096;
    static constexpr int kMaxNotesPerBeat = 64;
    static constexpr int kMaxFermatasPerBar = 16;
    /** Sync points of the audio track (MasterTrack/Automations, Type "SyncPoint"); the rest are skipped with a warning. */
    static constexpr std::size_t kMaxSyncPoints = 10'000;
    /** BackingTrack/AssetId is cut to this many bytes. */
    static constexpr std::size_t kMaxAssetIdBytes = 64;
    /** Longest Asset/EmbeddedFilePath that is kept (longer ones are dropped with a warning). */
    static constexpr std::size_t kMaxEmbeddedPathBytes = 256;
    /** Text taken from the file is cut to these many bytes (on a UTF-8 boundary). */
    static constexpr std::size_t kMaxFreeTextBytes = 256;  // beat text
    static constexpr std::size_t kMaxNameBytes = 256;      // track names, section text
    static constexpr std::size_t kMaxMetadataBytes = 1024; // title, artist, ...

    /** Resolved references stored in the id tables (pass 1). */
    static constexpr std::size_t kMaxTableRefs = 4'000'000;
    /** Approximate bytes of the built model, including empty voice slots and bend points. */
    static constexpr std::size_t kMaxModelBytes = 128u * 1024u * 1024u;
    /** Units of work of pass 2: every staff bar, voice slot, beat reference and note reference. */
    static constexpr std::size_t kMaxWorkUnits = 8'000'000;

    /**
     * Hard upper bound for the size of LoadResult::warnings, including the aggregated lines that
     * are appended at the end.
     */
    static constexpr std::size_t kMaxWarnings = ParseDiagnostics::kMaxWarnings;

    /**
     * Parses UTF-8 GPIF text. `cancel` (may be null) is polled between the stages of the parse and
     * every few table entries or work units; a cancelled parse returns LoadError::Cancelled. The
     * XML text scan and the XML document parse themselves are not interruptible (they are bounded
     * by kMaxScoreXmlBytes).
     */
    static LoadResult parse(const std::string& gpifXml, const CancellationToken* cancel = nullptr);
};

} // namespace tss::core
