// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

namespace tss::core
{

/** User-adjustable synchronisation settings; persisted in the plugin state. */
struct SyncSettings
{
    /** DAW position (quarter notes) at which bar 1 of the score starts (after a pickup: the first full bar, see printedBarNumber). */
    double anchorDawPpq = 0.0;
    /** Follow repeats, alternate endings and jumps (false: every bar once, in score order). */
    bool expandRepeats = true;
    /**
     * Display offset in milliseconds (FR-SYNC-6): added to the cursor position while playing, positive = ahead. Set in
     * the plugin toolbar (a whole number, +-2000).
     */
    double displayOffsetMs = 0.0;
    /** When false the view stops following the transport (FR-SYNC-8). */
    bool followEnabled = true;

    bool operator==(const SyncSettings& other) const noexcept = default;
};

} // namespace tss::core
