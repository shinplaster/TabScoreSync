// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#include "core/sync/HostSilenceHint.h"

namespace tss::core
{

bool HostSilenceHint::update(bool blockSeen, std::int64_t nowNs) noexcept
{
    if (blockSeen)
        everSeen = true;
    if (everSeen)
        return false;
    // Subtraction in unsigned-safe order: a clock that went backwards simply keeps the hint hidden.
    return nowNs >= openedAt && nowNs - openedAt >= kShowAfterNs;
}

} // namespace tss::core
