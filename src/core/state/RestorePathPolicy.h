// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <string_view>

#include <juce_core/juce_core.h>

namespace tss::core
{

/** What the plugin may do with a score path that comes out of a restored (untrusted) state. */
enum class RestorePathClass
{
    /** A plain absolute path on a local-looking volume: loaded automatically on restore. */
    Local,
    /** A UNC / network path: never touched until the user asks for it (NTLM leak, long stalls). */
    Network,
    /** Not usable: dropped from the state and never opened. */
    Rejected
};

/** The path syntax rules to apply; a parameter so that both rule sets are testable on every OS. */
enum class PathStyle
{
    Windows,
    Posix
};

/** The rules of the platform this binary is built for. */
PathStyle nativePathStyle() noexcept;

/**
 * Classifies the UTF-8 text of a path read from a saved state WITHOUT touching the file system
 * (no stat, no open, no canonicalisation: any of these on a UNC path can leak credentials or block
 * for many seconds). Pure and allocation-free; never throws.
 *
 * Windows style:
 *  - Local:    "X:\..." or "X:/..." (ASCII drive letter, separator right after the colon).
 *  - Network:  starts with two separators ("\\server\share", "//server/share", mixed forms) and a
 *              non-empty host component.
 *  - Rejected: everything else, in particular device and namespace paths ("\\?\...", "\\.\...",
 *              "//?/...", "//./..."), drive-relative "C:foo", root-relative "\foo", relative paths,
 *              a ':' anywhere but at index 1 (alternate data streams), and the characters
 *              < > " | ? *.
 * POSIX style:
 *  - Local:    starts with exactly one '/'.
 *  - Network:  starts with "//" (not "//?/" or "//./", which are Rejected).
 *  - Rejected: everything else (relative paths included).
 *
 *
 * POSIX style additionally:
 *  - the automount trees "/net/..." and "/Network/..." (case-insensitive) are Network; "/Volumes"
 *    holds ordinary disks and stays Local.
 *
 * For both styles the path is Rejected when it is empty, contains a NUL or another control
 * character (below 0x20 or 0x7F), or does not end in ".gp" (ASCII case-insensitive) after a
 * non-empty file name. It is also Rejected when any segment after the root is empty (consecutive
 * separators), "." or "..": juce::File rewrites such paths lexically, so
 * "C:\..\\\server\share\x.gp" would turn into the UNC path "\\server\share\x.gp". On Windows a
 * segment made only of dots and spaces ("...", ". ") and every legacy device name (CON, PRN, AUX,
 * NUL, COM0-9, LPT0-9 including the superscript digits, CONIN$, CONOUT$; case-insensitive, the part
 * before the first dot with trailing spaces ignored) in ANY segment are Rejected too, as is any
 * Windows segment that ends in '.' or ' ' (Win32 strips those, so "C:\x.\y.gp" would open
 * "C:\x\y.gp"). POSIX style is unaffected.
 *
 * Known limits: a Windows drive letter may be a mapped network drive and a Local directory may
 * contain a symlink or junction that points to a network location; neither can be told from the
 * text alone, so such paths count as Local. On POSIX only "/net" and "/Network" are detected as
 * network locations; existing SMB/AFP mounts under "/Volumes", autofs mounts such as "/home",
 * "/run/user/<uid>/gvfs" and "/afs" count as Local too (to be revisited in Phase 5, the macOS port).
 */
RestorePathClass classifyRestorePath(std::string_view utf8Path, PathStyle style) noexcept;

/**
 * Whether `relative` is acceptable as the part of a score path that follows a root (used for "~/..." paths that are
 * joined with the home folder): non-empty, no control characters, on Windows none of < > " | ? * and no ':', no
 * empty, "." or ".." segment, no reserved device name or trailing '.' / ' ' (Windows), and a file name that ends in
 * ".gp" (ASCII case-insensitive). The same segment rules as classifyRestorePath() applies after the root. Pure;
 * never throws.
 */
bool isAcceptableRelativePath(std::string_view relative, PathStyle style) noexcept;

/** Same for a juce::String, using the rules of the current platform. */
RestorePathClass classifyRestorePath(const juce::String& path) noexcept;

/** Result of the double check below. */
struct CheckedRestorePath
{
    RestorePathClass pathClass = RestorePathClass::Rejected;
    /**
     * Network or Local: the exact path to display and to open (what juce::File makes of the raw
     * text, which the check has proven to be the raw text with the separators of the platform).
     * Empty when Rejected.
     */
    juce::String path;
};

/**
 * The only way to turn a path from a restored state (or anything derived from it) into a path
 * that may be handed to the file system: the raw text AND what juce::File(raw).getFullPathName()
 * makes of it must classify identically and the two must differ at most in the separator style.
 * Anything else is Rejected. Callers must use CheckedRestorePath::path (never the raw text) for
 * every later stat, open, display and consent prompt. Does not touch the file system.
 */
CheckedRestorePath checkRestorePath(const juce::String& rawPath) noexcept;

/**
 * The comparison part of checkRestorePath(), with the normalised text passed in (a seam for tests:
 * a normaliser that disagrees with the classifier must lead to Rejected).
 */
CheckedRestorePath checkNormalisedRestorePath(const juce::String& rawPath, const juce::String& normalisedPath,
                                              PathStyle style) noexcept;

/**
 * The path text that a restored state keeps and writes back: what checkRestorePath() makes of it (the normalised path;
 * on Windows '/' becomes '\') for a Local or Network path, and an empty string for a Rejected or empty one. It
 * depends on the text alone, never on what is at the path, so a project cannot learn from the saved state whether a
 * guessed file exists or loads (rule A, see core/state/EmbedPolicy.h). The plugin applies it as soon as a state is
 * restored, before and whatever the outcome of the load. Idempotent. Does not touch the file system. Never throws.
 */
juce::String persistedRestorePath(const juce::String& statePath) noexcept;

/**
 * Whether the path of a saved state names `file`: the path passes checkRestorePath() (Local or Network) and
 * juce::File of the checked path equals `file` (so a different spelling of the same path, such as slashes or,
 * on Windows, the case of the letters, still names it). False for an empty or a rejected path. Touches nothing
 * on the file system. Never throws.
 */
bool statePathNamesFile(const juce::String& statePath, const juce::File& file) noexcept;

} // namespace tss::core
