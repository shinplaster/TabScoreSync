// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/gpif/LoadResult.h"
#include "core/state/RestorePathPolicy.h"

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Which score a restored state brings back (Phase 3e). The file at the saved path wins; the copy embedded in the state
 * is the fallback. Pure decisions, so that every case is testable; the plugin does the loading.
 *
 * Stage 1, on the message thread, before anything is loaded (nothing touches the file system):
 *
 *   path               embedded copy   start
 *   -----------------  --------------  ----------------------------------------------
 *   Local              no              LoadFile             (today's behaviour)
 *   Local              yes             LoadFileOrEmbedded   (one background job: file first, then the copy)
 *   Network            no              Clear                (the "Load from network" button; unchanged)
 *   Network            yes             ShowEmbedded         (the path is never touched; the button still appears)
 *   Rejected or empty  no              Clear                (Rejected also reports the invalid path)
 *   Rejected or empty  yes             ShowEmbedded
 */
enum class RestoreStart
{
    Clear,
    LoadFile,
    LoadFileOrEmbedded,
    ShowEmbedded
};

RestoreStart planRestoreStart(RestorePathClass pathClass, bool pathIsEmpty, bool hasEmbeddedCopy) noexcept;

/** What the user is told about the choice below. */
enum class RestoreNotice
{
    None,
    /** The file is missing; the embedded copy is shown. */
    FileNotFound,
    /** The file exists but could not be loaded; the embedded copy is shown. */
    FileUnreadable
};

enum class RestoreChoice
{
    UseFile,
    UseEmbedded,
    /** Neither: show the file's error (as before Phase 3e). */
    ReportFileError
};

struct RestoreDecision
{
    RestoreChoice choice = RestoreChoice::ReportFileError;
    RestoreNotice notice = RestoreNotice::None;

    bool operator==(const RestoreDecision& other) const = default;
};

/**
 * Stage 2, in the background job, after the file at the saved path was tried (`fileError`, LoadError::None when it
 * loaded):
 *
 *   file result                          embedded copy   choice            notice
 *   -----------------------------------  --------------  ----------------  --------------
 *   loaded                               -               UseFile           None
 *   FileNotFound                         yes             UseEmbedded       FileNotFound
 *   any other error except Cancelled     yes             UseEmbedded       FileUnreadable
 *   an error                             no              ReportFileError   None
 *   Cancelled                            (any)           ReportFileError   None
 *
 * `embeddedAvailable`: the copy exists and may be used as the fallback. Whether the loaded file differs from the copy is
 * not decided here: see core/state/EmbedPolicy.h (decideSaveOffer), which the plugin asks whenever it needs to know.
 */
RestoreDecision decideAfterFileLoad(LoadError fileError, bool embeddedAvailable) noexcept;

} // namespace tss::core
