// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/LayoutResult.h"

namespace tss::core
{

/**
 * Where a primitive can put ink, generously: a box that surely contains everything the renderer draws for it
 * (text is estimated as size x characters, a glyph as three em). The renderer skips the primitives whose box lies
 * outside of the image it draws, and the layout of a horizontal row hands a primitive to every segment whose x range
 * the box reaches, so both must use the same function: whatever can show in a segment is in it.
 */
RectF primitiveInkBounds(const Primitive& primitive) noexcept;

} // namespace tss::core
