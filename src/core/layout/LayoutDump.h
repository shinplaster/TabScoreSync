// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutResult.h"

#include <string>

namespace tss::core
{

/**
 * Deterministic text description of a layout (numbers with 2 decimals, no negative zero) for snapshot
 * tests and debugging. May throw std::bad_alloc for a huge layout; it is not part of the plugin's
 * runtime path.
 */
std::string dumpLayout(const LayoutResult& layout);

} // namespace tss::core
