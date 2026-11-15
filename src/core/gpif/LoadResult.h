// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/model/ScoreModel.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tss::core
{

/**
 * Largest score.gpif (uncompressed XML) that is accepted. Real scores are far smaller: the
 * fixtures are below 100 KB and even very large transcriptions stay within a few MB; 32 MiB leaves
 * a wide margin while bounding the memory that a hostile file can claim.
 */
inline constexpr std::int64_t kMaxScoreXmlBytes = 32LL * 1024 * 1024;

/** Largest .gp archive (file or memory block) that is opened at all. */
inline constexpr std::int64_t kMaxArchiveBytes = 256LL * 1024 * 1024;

/** Reasons why a score could not be loaded at all. */
enum class LoadError
{
    None,
    FileNotFound,      // path does not exist or is not a file
    NotAZip,           // not a ZIP container (empty, random bytes, truncated, GP6 .gpx, ...)
    MissingScoreEntry, // ZIP without Content/score.gpif
    TooLarge,          // the archive or the score entry exceeds the size limit
    MalformedXml,      // score.gpif is not well-formed XML (or not valid UTF-8)
    NotGpif,           // XML, but the root element is not GPIF
    TooComplex,        // nesting, element count or model size beyond the safety limits
    EmptyScore,        // GPIF without any usable master bar
    OutOfMemory,       // an allocation failed while loading
    Cancelled,         // the caller cancelled the load through a CancellationToken
    InternalError      // unexpected failure (a bug); the load was abandoned
};

/** Stable identifier of the error, for logs and tests. */
inline const char* toString(LoadError error) noexcept
{
    switch (error)
    {
    case LoadError::None:
        return "None";
    case LoadError::FileNotFound:
        return "FileNotFound";
    case LoadError::NotAZip:
        return "NotAZip";
    case LoadError::MissingScoreEntry:
        return "MissingScoreEntry";
    case LoadError::TooLarge:
        return "TooLarge";
    case LoadError::MalformedXml:
        return "MalformedXml";
    case LoadError::NotGpif:
        return "NotGpif";
    case LoadError::TooComplex:
        return "TooComplex";
    case LoadError::EmptyScore:
        return "EmptyScore";
    case LoadError::OutOfMemory:
        return "OutOfMemory";
    case LoadError::Cancelled:
        return "Cancelled";
    case LoadError::InternalError:
        return "InternalError";
    }
    return "Unknown";
}

/**
 * Outcome of loading a score. The core never throws and never logs: problems that did not prevent
 * loading are collected in `warnings` and the caller decides what to do with them.
 *
 * Invariant: `score` has a value if and only if `error == LoadError::None`.
 */
struct LoadResult
{
    std::optional<ScoreModel> score;
    LoadError error = LoadError::None;
    /** Human-readable English description of `error` (empty on success). */
    std::string message;
    std::vector<std::string> warnings;

    bool ok() const noexcept
    {
        return score.has_value();
    }
};

} // namespace tss::core
