// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Makes untrusted text (a path from a saved state) safe to show in a prompt: every control
 * character, invisible formatting character and bidirectional control is replaced by a visible
 * escape "<U+XXXX>", so that the text cannot reorder, hide or fake what the user reads (for
 * example "x.gp" followed by U+202E and a reversed fake name).
 *
 * Replaced: C0 and C1 controls (U+0000-U+001F, U+007F-U+009F), U+00AD, U+061C, U+180E,
 * U+200B-U+200F, U+2028-U+202E, U+2060-U+206F, U+FEFF, U+FFF9-U+FFFB, the non-characters
 * U+FFFE and U+FFFF, and the tag block U+E0000-U+E007F. Everything else is kept as is.
 */
juce::String makeDisplaySafe(const juce::String& text);

} // namespace tss::core
