// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

namespace tss::core
{

/** A longer track name is dropped, not cut (a cut name would match another track). Characters. */
inline constexpr int kMaxStateTrackNameLength = 1024;

/**
 * At most this many shown tracks are read or kept in a saved view (Phase 6b). More than the number of tracks one layout
 * draws (kMaxShownTracks), so that raising that limit later needs no change of the format.
 */
inline constexpr int kMaxStateShownTracks = 64;

} // namespace tss::core
