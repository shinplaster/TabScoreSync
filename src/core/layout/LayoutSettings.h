// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

namespace tss::core
{

/**
 * Inputs of the layout besides the score.
 *
 * UNITS. A layout unit is one logical pixel at zoom 1.0. The engine scales every distance by `zoom`,
 * so the output is already in logical pixels at the requested zoom: a system laid out at zoom 2 is
 * twice as wide and as high as one laid out at zoom 1 (and `availableWidth` is a width in the output
 * units, so a window of w pixels at 200% leaves w / 2 layout units of room).
 */
struct LayoutSettings
{
    /** Index into ScoreModel::tracks. */
    int trackIndex = 0;
    /** 1.0 = 100%. Forced into [kMinZoom, kMaxZoom]. */
    double zoom = 1.0;
    /** Width available for the page, in output units (see above). */
    double availableWidth = 900.0;
    /** Distance between two adjacent tab lines at zoom 1.0, in layout units. */
    double staffSpacing = kDefaultStaffSpacing;

    static constexpr double kDefaultStaffSpacing = 11.0;
    static constexpr double kMinStaffSpacing = 4.0;
    static constexpr double kMaxStaffSpacing = 40.0;
    static constexpr double kMinZoom = 0.25;
    static constexpr double kMaxZoom = 8.0;
    /** Narrowest and widest page the engine accepts (output units). */
    static constexpr double kMinWidth = 120.0;
    static constexpr double kMaxWidth = 100000.0;

    bool operator==(const LayoutSettings& other) const noexcept = default;
};

} // namespace tss::core
