// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include "core/layout/FontMetrics.h"
#include "core/layout/LabelCharset.h"
#include "core/layout/LayoutResult.h"
#include "core/model/ScoreModel.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace tss::core
{

/** How a fret number is decorated. */
namespace FretStyle
{
inline constexpr std::uint8_t kTieDestination = 1; // "(7)"
inline constexpr std::uint8_t kDead = 2;           // "x"
inline constexpr std::uint8_t kNaturalHarmonic = 4; // "<12>"
inline constexpr std::uint8_t kGhost = 8;           // "(7)" (the same parentheses as a tie destination; one pair for both)
} // namespace FretStyle

/**
 * The text drawn for a fret: the number clamped to 0..999, or "x" for a dead note, inside angle
 * brackets for a natural harmonic ("<12>") and inside parentheses for the destination of a tie or a ghost note ("(7)";
 * outermost, so a tied natural harmonic is "(<12>)"; a ghost note that is also a tie destination gets one pair only).
 */
std::string fretText(int fret, std::uint8_t style);

/**
 * True when the fret numbers of a beat of this BASE note value (before dots and before the tuplet ratio) are
 * drawn in a circle: a half note or longer (half, whole, double whole), dotted or not. A half note of a
 * triplet is still a half note, so the tuplet does not change the answer. Zero and negative values (a beat
 * with no note value) are not circled.
 */
bool isFretCircled(const Rational& noteValue) noexcept;

/**
 * The amount of a bend as shown above the arrow, from a number of quarter tones (4 = a whole tone):
 * 1 "1/4", 2 "1/2", 3 "3/4", 4 "full", 5 "1 1/4", 6 "1 1/2", 8 "2", 12 "3" ... written with the vulgar fraction
 * characters (U+00BC, U+00BD, U+00BE). Values are rounded to whole quarter tones; 0 or less gives "".
 */
std::string bendLabel(double quarterTones);

/** The largest bend of a note in quarter tones (0 for no bend), rounded, capped at 255. */
int bendQuarterTonesOf(const NoteEffects& effects) noexcept;

/** Label of an alternate ending from its pass mask: "1.", "1-2", "2-3", "1-3, 5", "1, 3" ... "" for 0 (one number keeps its dot). */
std::string endingLabel(std::uint32_t passMask);

/**
 * The text of a jump instruction as Guitar Pro 8 writes it at the end of its bar: "Da Capo", "D.C. al Coda", "Dal Segno",
 * "D.S. al Fine", "Dal Segno Segno", "D.S.S. al Double Coda", "Da Coda" (To Coda), "Da Double Coda" ... (all fourteen compared
 * with Guitar Pro 8's directions.gp).
 */
const char* jumpLabel(DirectionJump jump) noexcept;

/** The text of the target Fine ("fine", lower case, as Guitar Pro 8 writes it). Only Fine is a text; the other targets are glyphs. */
inline constexpr const char* kFineLabel = "fine";

/**
 * The text role of a technique label: "sl." and "let ring" are written in italics (as Guitar Pro 8 does, like "rasg."), every
 * other label ("P.M.", "H", "P", "A.H.", the bend amounts ...) in the plain face. The italic face is the regular face sheared about
 * the baseline, so the advance widths (and so every width the layout measures with textWidth) are the same for both roles.
 */
TextRole techniqueRoleFor(std::string_view label) noexcept;

/** Label above the staff for the harmonic type; "" for none and for natural harmonics (they are "<12>"). */
const char* harmonicLabel(HarmonicType type) noexcept;

/**
 * Makes score text fit for drawing on one line: control characters become spaces, invisible formatting
 * characters (including U+034F, U+3164 and U+FFA0) are shown as visible escapes (makeDisplaySafe), at most two
 * combining marks stay in a row, every run of characters that are not allowed
 * (isAllowedLabelCodePoint) is replaced by one "?", leading and trailing blanks are removed.
 */
std::string sanitizeLabel(std::string_view utf8);

/**
 * Shortens `utf8` to at most `maxWidth` when drawn at font size `size` (a width in the units of `size`):
 * the end is replaced by "...". Text that fits is returned as is. Nothing fits in less than the width of
 * "..." and an empty string is returned then. Never cuts inside a UTF-8 sequence.
 */
std::string fitText(std::string_view utf8, double maxWidth, double size, const FontMetrics& metrics);

} // namespace tss::core
