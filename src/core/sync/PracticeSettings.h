// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

namespace tss::core
{

/**
 * The practice settings of the standalone app (persisted in the <Practice> element of the plugin state; the plugin
 * build reads and writes them but never uses them). The first version has the repeat switch only; the range, the
 * count-in and the speed trainer join later.
 */
struct PracticeSettings
{
    /** Repeat playback: at the end of the repeat range (the whole song for now) the play head goes on at its start. */
    bool repeat = false;

    bool operator==(const PracticeSettings& other) const noexcept = default;
};

} // namespace tss::core
