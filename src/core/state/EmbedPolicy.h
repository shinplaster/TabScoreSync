// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <juce_core/juce_core.h>

namespace tss::core
{

/**
 * Why a score was requested. It decides whether the score's bytes may become the copy that the project embeds.
 *
 * Security rule: a file that was loaded because a saved state named its path is NEVER copied into the embedded payload
 * by itself. A hostile project can name a guessed path such as "~/Documents/secret.gp"; if the victim's file were
 * embedded automatically, saving and sending the project back would leak it. Only an explicit user action copies bytes
 * into the payload: opening a file, switching "Embed score in project" on, or pressing "Save this version in the project".
 */
enum class ScoreRequestKind
{
    /** The user opened a file (Open button, drag and drop, file chooser). */
    UserOpen,
    /** A restored state named the path. */
    Restore,
    /** The user pressed "Load from network" for a restored network path (consent to load is not consent to embed). */
    NetworkConsent
};

/** True when a freshly loaded file's bytes become the embedded payload at once: only for a file the user opened. */
bool shouldAdoptLoadedFile(ScoreRequestKind kind) noexcept;

/** True when switching embedding on adopts the bytes of the loaded score: a file with bytes is loaded (any request kind). */
bool shouldAdoptOnEmbedToggledOn(bool scoreIsFromFile, bool hasFileBytes) noexcept;

/** What the user is offered for a loaded score. */
enum class SaveOffer
{
    /** Nothing: the project already has this version, or nothing can be saved. */
    None,
    /** The file differs from the copy saved in the project ("The score file <name> has changed since the project was saved.") + button. */
    FileChanged,
    /** The project has no copy ("<name> is not saved in the project yet.") + button. */
    NotSavedYet
};

/**
 * Whether to offer "Save this version in the project". Only for a restored file (a user open is adopted already), in the
 * plugin build with embedding on, with bytes (a file over 64 MiB has none). Compares the SHA-256 of the loaded file with
 * that of the state's embedded copy (empty = no copy).
 *
 *   request       from file  embed on  bytes  copy in state        offer
 *   ------------  ---------  --------  -----  -------------------  ------------
 *   UserOpen      -          -         -      -                    None
 *   Restore       yes        yes       yes    same digest          None
 *   Restore       yes        yes       yes    different digest     FileChanged
 *   Restore       yes        yes       yes    none                 NotSavedYet
 *   NetworkConsent  (as Restore)
 *   any           no (saved copy shown) or embed off or no bytes    None
 */
SaveOffer decideSaveOffer(ScoreRequestKind kind, bool scoreIsFromFile, bool embedEnabled, bool hasFileBytes,
                          const juce::String& fileSha256, const juce::String& embeddedSha256) noexcept;

} // namespace tss::core
