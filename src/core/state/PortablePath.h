// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/state/RestorePathPolicy.h"

#include <string>
#include <string_view>

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Home-relative form of a score path for the saved state, so that a project does not carry the user name and
 * opens on another computer: "C:\Users\bob\Music\song.gp" becomes "~/Music/song.gp" (separators are always '/').
 * Pure string functions (no file system access); `style` selects the rules so that both are testable everywhere.
 */

/**
 * `absolute` -> "~/relative" when it lies inside `homePath` (a real segment boundary: "C:\Users\bobby" is not inside
 * "C:\Users\bob"; Windows compares ASCII letters case-insensitively and accepts either separator), the remainder is
 * acceptable (isAcceptableRelativePath) and the home is usable. Everything else is returned unchanged. Never throws.
 */
std::string toPortablePath(std::string_view absolute, std::string_view homePath, PathStyle style) noexcept;

/**
 * "~/relative" -> `homePath` + the platform separator + relative. A path that does not start with "~/" is returned
 * unchanged. A "~/..." path whose remainder is not acceptable (isAcceptableRelativePath: empty, ".", ".." or empty
 * segments, device names, bad characters, not ".gp") or an empty home is also returned unchanged; being relative,
 * it is then Rejected by checkRestorePath, with the same message as any invalid saved path. The result of an
 * expansion still has to go through checkRestorePath (a UNC home gives a Network path). Never throws.
 */
std::string expandPortablePath(std::string_view stored, std::string_view homePath, PathStyle style) noexcept;

/** The same for juce::String and the rules of the current platform. */
juce::String toPortablePath(const juce::String& absolute, const juce::String& homePath) noexcept;
juce::String expandPortablePath(const juce::String& stored, const juce::String& homePath) noexcept;

} // namespace tss::core
