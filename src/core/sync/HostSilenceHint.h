// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <cstdint>

namespace tss::core
{

/**
 * Decides when the "the host is not processing this track" hint is shown. Some hosts never call the plugin's
 * processBlock for a track that has nothing to process (for example an audio track without a clip and with input
 * monitoring off), so the transport never reaches the editor and the cursor cannot follow.
 *
 * The hint is shown when no block has ever been delivered and the editor has been open for kShowAfterNs. It goes
 * away as soon as a block arrives and then never comes back for this editor: a host may legitimately stop calling
 * processBlock while the transport is stopped, which must not look like this problem.
 *
 * There is no clock inside: the caller passes "now" in nanoseconds of one monotonic clock. Message thread only
 * (not thread-safe).
 */
class HostSilenceHint
{
public:
    static constexpr std::int64_t kShowAfterNs = 2'000'000'000;

    /** `openedAtNs` is the time the editor was opened (same clock as the later `nowNs`). */
    explicit HostSilenceHint(std::int64_t openedAtNs) noexcept
        : openedAt(openedAtNs)
    {
    }

    /** `blockSeen`: a block has been delivered by the host (any time so far). Returns whether to show the hint. */
    bool update(bool blockSeen, std::int64_t nowNs) noexcept;

private:
    std::int64_t openedAt;
    bool everSeen = false;
};

} // namespace tss::core
