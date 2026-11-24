// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <array>
#include <cstdint>

namespace tss::core::smufl
{

/**
 * Constants for the few SMuFL glyphs of the Bravura font that the layout uses.
 *
 * The values are copied from Bravura.json (bravura-1.482, see resources/fonts/README.md); the code points of the
 * glyphs added in Phase 3b (flags, tuplet digits, vibrato strokes, ...) come from the SMuFL glyphnames.json. All sizes
 * are in STAFF SPACES: a glyph drawn at font size S (the em size) has one staff space = S / 4. The
 * bounding box is given relative to the glyph origin (left end of the baseline), y pointing UP as in
 * the SMuFL metadata. The layout converts between this and its y-down coordinates.
 */
struct GlyphBox
{
    float swX; // bounding box, south-west corner
    float swY;
    float neX; // bounding box, north-east corner
    float neY;
    float advance; // advance width

    constexpr float width() const noexcept
    {
        return neX - swX;
    }
    constexpr float height() const noexcept
    {
        return neY - swY;
    }
    /** Vertical centre of the bounding box (y up). */
    constexpr float centreY() const noexcept
    {
        return (swY + neY) * 0.5f;
    }
    /** Horizontal centre of the bounding box. */
    constexpr float centreX() const noexcept
    {
        return (swX + neX) * 0.5f;
    }
};

// ---- Code points (SMuFL / Bravura private use area) ----
inline constexpr std::uint32_t kTab6StringClef = 0xE06D;
inline constexpr std::uint32_t kTab4StringClef = 0xE06E;
inline constexpr std::uint32_t kTimeSig0 = 0xE080; // digits 0..9 are consecutive
inline constexpr std::uint32_t kRepeatDot = 0xE044;
inline constexpr std::uint32_t kRestWhole = 0xE4E3;
inline constexpr std::uint32_t kRestHalf = 0xE4E4;
inline constexpr std::uint32_t kRestQuarter = 0xE4E5;
inline constexpr std::uint32_t kRest8th = 0xE4E6;
inline constexpr std::uint32_t kRest16th = 0xE4E7;
inline constexpr std::uint32_t kRest32nd = 0xE4E8;
inline constexpr std::uint32_t kRest64th = 0xE4E9;
inline constexpr std::uint32_t kRest128th = 0xE4EA;
inline constexpr std::uint32_t kAugmentationDot = 0xE1E7;
inline constexpr std::uint32_t kFlag8thDown = 0xE241; // flags of a stem that points down
inline constexpr std::uint32_t kFlag16thDown = 0xE243;
inline constexpr std::uint32_t kFlag32ndDown = 0xE245;
inline constexpr std::uint32_t kFlag64thDown = 0xE247;
inline constexpr std::uint32_t kFlag128thDown = 0xE249;
inline constexpr std::uint32_t kTuplet0 = 0xE880; // tuplet digits 0..9 are consecutive
inline constexpr std::uint32_t kMetNoteQuarterUp = 0xECA5;
inline constexpr std::uint32_t kMetNoteHalfUp = 0xECA3;
inline constexpr std::uint32_t kMetNote8thUp = 0xECA7;
inline constexpr std::uint32_t kMetAugmentationDot = 0xECB7;
inline constexpr std::uint32_t kGuitarVibratoStroke = 0xEAB2;
inline constexpr std::uint32_t kGuitarWideVibratoStroke = 0xEAB3;
// Standard notation (Phase 4b). Values from Bravura.json bravura-1.482 (glyph boxes, stem anchors) and glyphnames.json.
inline constexpr std::uint32_t kGClef = 0xE050;
inline constexpr std::uint32_t kFClef = 0xE062;
inline constexpr std::uint32_t kCClef = 0xE05C;
inline constexpr std::uint32_t kNoteheadWhole = 0xE0A2;
inline constexpr std::uint32_t kNoteheadHalf = 0xE0A3;
inline constexpr std::uint32_t kNoteheadBlack = 0xE0A4;
inline constexpr std::uint32_t kNoteheadXWhole = 0xE0A7;
inline constexpr std::uint32_t kNoteheadXHalf = 0xE0A8;
inline constexpr std::uint32_t kNoteheadXBlack = 0xE0A9;
inline constexpr std::uint32_t kNoteheadDiamondWhole = 0xE0D8;
inline constexpr std::uint32_t kNoteheadDiamondHalf = 0xE0D9;
inline constexpr std::uint32_t kNoteheadDiamondBlack = 0xE0DB;
inline constexpr std::uint32_t kAccidentalFlat = 0xE260;
inline constexpr std::uint32_t kAccidentalNatural = 0xE261;
inline constexpr std::uint32_t kAccidentalSharp = 0xE262;
inline constexpr std::uint32_t kAccidentalDoubleSharp = 0xE263;
inline constexpr std::uint32_t kAccidentalDoubleFlat = 0xE264;
inline constexpr std::uint32_t kFlag8thUp = 0xE240; // flags of a stem that points up
inline constexpr std::uint32_t kFlag16thUp = 0xE242;
inline constexpr std::uint32_t kFlag32ndUp = 0xE244;
inline constexpr std::uint32_t kFlag64thUp = 0xE246;
inline constexpr std::uint32_t kFlag128thUp = 0xE248;

// Percussion (Phase 6c). Values from Bravura.json bravura-1.482 (glyph boxes, stem anchors) and glyphnames.json.
inline constexpr std::uint32_t kUnpitchedPercussionClef1 = 0xE069;
inline constexpr std::uint32_t kNoteheadNull = 0xE0A5;
inline constexpr std::uint32_t kNoteheadCircleXWhole = 0xE0B1;
inline constexpr std::uint32_t kNoteheadCircleXHalf = 0xE0B2;
inline constexpr std::uint32_t kNoteheadCircleX = 0xE0B3;
inline constexpr std::uint32_t kNoteheadTriangleUpWhole = 0xE0BB;
inline constexpr std::uint32_t kNoteheadTriangleUpHalf = 0xE0BC;
inline constexpr std::uint32_t kNoteheadTriangleUpBlack = 0xE0BE;
inline constexpr std::uint32_t kNoteheadSlashedBlack2 = 0xE0D0;
inline constexpr std::uint32_t kNoteheadDiamondWhite = 0xE0DD;
inline constexpr std::uint32_t kNoteheadCircleSlash = 0xE0F7;
inline constexpr std::uint32_t kNoteheadHeavyX = 0xE0F8;
inline constexpr std::uint32_t kNoteheadHeavyXHat = 0xE0F9;
inline constexpr std::uint32_t kPictEdgeOfCymbal = 0xE729;
inline constexpr std::uint32_t kGuitarGolpe = 0xE842;

// Navigation symbols (Phase 7a). Values from Bravura.json bravura-1.482 and glyphnames.json.
inline constexpr std::uint32_t kSegno = 0xE047;
inline constexpr std::uint32_t kCoda = 0xE048;
// Simile marks (Phase 7a). Values from Bravura.json bravura-1.482 and glyphnames.json.
inline constexpr std::uint32_t kRepeat1Bar = 0xE500;
inline constexpr std::uint32_t kRepeat2Bars = 0xE501;
// Octave lines (Phase 7a).
inline constexpr std::uint32_t kOttavaAlta = 0xE511;          // 8va
inline constexpr std::uint32_t kQuindicesimaAlta = 0xE515;    // 15ma
inline constexpr std::uint32_t kOttavaBassaVb = 0xE51C;       // 8vb
inline constexpr std::uint32_t kQuindicesimaBassaMb = 0xE51D; // 15mb

// ---- Glyph boxes ----
inline constexpr GlyphBox kTab6StringClefBox{-0.012f, -2.992f, 1.632f, 3.056f, 1.636f};
inline constexpr GlyphBox kTab4StringClefBox{-0.012f, -2.032f, 1.088f, 2.016f, 1.084f};
inline constexpr GlyphBox kRepeatDotBox{0.0f, -0.2f, 0.4f, 0.2f, 0.4f};

/** Time signature digits 0..9. */
inline constexpr std::array<GlyphBox, 10> kTimeSigBoxes{{
    {0.08f, -1.0f, 1.8f, 1.004f, 1.88f},      // 0
    {0.08f, -1.0f, 1.256f, 1.004f, 1.336f},   // 1
    {0.08f, -1.028f, 1.704f, 1.016f, 1.784f}, // 2
    {0.08f, -1.004f, 1.604f, 0.996f, 1.684f}, // 3
    {0.08f, -1.0f, 1.8f, 1.004f, 1.88f},      // 4
    {0.08f, -1.004f, 1.532f, 0.984f, 1.612f}, // 5
    {0.08f, -0.996f, 1.656f, 1.004f, 1.736f}, // 6
    {0.08f, -1.0f, 1.684f, 0.996f, 1.764f},   // 7
    {0.08f, -1.036f, 1.664f, 1.036f, 1.744f}, // 8
    {0.08f, -0.996f, 1.656f, 1.004f, 1.736f}, // 9
}};

/** Rest glyphs by length: index 0 = whole, 1 = half, 2 = quarter, 3 = 8th ... 7 = 128th. */
inline constexpr int kRestKindCount = 8;
inline constexpr std::array<std::uint32_t, kRestKindCount> kRestCodepoints{
    kRestWhole, kRestHalf, kRestQuarter, kRest8th, kRest16th, kRest32nd, kRest64th, kRest128th};
inline constexpr std::array<GlyphBox, kRestKindCount> kRestBoxes{{
    {0.0f, -0.54f, 1.128f, 0.036f, 1.132f},  // whole
    {0.0f, -0.008f, 1.128f, 0.568f, 1.132f}, // half
    {0.004f, -1.5f, 1.08f, 1.492f, 1.08f},   // quarter
    {0.0f, -1.004f, 0.988f, 0.696f, 1.0f},   // 8th
    {0.0f, -2.0f, 1.28f, 0.716f, 1.28f},     // 16th
    {0.0f, -2.0f, 1.452f, 1.704f, 1.452f},   // 32nd
    {0.0f, -3.012f, 1.692f, 1.72f, 1.696f},  // 64th
    {0.0f, -3.0f, 1.94f, 2.756f, 1.94f},     // 128th
}};

/**
 * Clefs. The origin of each glyph is on the line the clef is named after (G line, F line, C line): draw the glyph with
 * its baseline on that staff line.
 */
inline constexpr GlyphBox kGClefBox{0.0f, -2.632f, 2.684f, 4.392f, 2.684f};
inline constexpr GlyphBox kFClefBox{-0.02f, -2.54f, 2.736f, 1.048f, 2.736f};
inline constexpr GlyphBox kCClefBox{0.0f, -2.024f, 2.796f, 2.024f, 2.796f};

/** The clef of unpitched percussion (two thick vertical bars). The origin is the middle line of the staff (the glyph is centred on it). */
inline constexpr GlyphBox kUnpitchedPercussionClef1Box{0.0f, -1.0f, 1.528f, 1.0f, 1.528f};
/** Glyphs that the techniques of a drum articulation draw (parsed and measured in Phase 6c, drawn later). */
inline constexpr GlyphBox kPictEdgeOfCymbalBox{0.004f, 0.0f, 4.828f, 2.14f, 4.82f};
inline constexpr GlyphBox kGuitarGolpeBox{0.004f, 0.0f, 1.08f, 1.128f, 1.08f};

/**
 * A notehead and the points where a stem is attached (staff spaces, y up, relative to the glyph origin = the centre of
 * the notehead on its line). A stem that points up is attached at stemUpSE (right edge), one that points down at
 * stemDownNW (left edge). Whole notes have no stem: both anchors are zero.
 */
struct NoteheadMetrics
{
    std::uint32_t codepoint;
    GlyphBox box;
    float stemUpX; // stemUpSE
    float stemUpY;
    float stemDownX; // stemDownNW
    float stemDownY;
};

/** Noteheads by kind: 0 = whole, 1 = half, 2 = black. */
inline constexpr int kNoteheadKindCount = 3;
inline constexpr std::array<NoteheadMetrics, kNoteheadKindCount> kNoteheadNormal{{
    {kNoteheadWhole, {0.0f, -0.5f, 1.688f, 0.5f, 1.688f}, 0.0f, 0.0f, 0.0f, 0.0f},
    {kNoteheadHalf, {0.0f, -0.5f, 1.18f, 0.5f, 1.18f}, 1.18f, 0.168f, 0.0f, -0.168f},
    {kNoteheadBlack, {0.0f, -0.5f, 1.18f, 0.5f, 1.18f}, 1.18f, 0.168f, 0.0f, -0.168f},
}};
/** Dead notes (an X). */
inline constexpr std::array<NoteheadMetrics, kNoteheadKindCount> kNoteheadX{{
    {kNoteheadXWhole, {0.0f, -0.5f, 1.508f, 0.5f, 1.508f}, 0.0f, 0.0f, 0.0f, 0.0f},
    {kNoteheadXHalf, {0.0f, -0.5f, 1.336f, 0.5f, 1.336f}, 1.336f, 0.412f, 0.0f, -0.412f},
    {kNoteheadXBlack, {0.0f, -0.5f, 1.16f, 0.5f, 1.16f}, 1.16f, 0.444f, 0.0f, -0.44f},
}};
/** Harmonics (a diamond). */
inline constexpr std::array<NoteheadMetrics, kNoteheadKindCount> kNoteheadDiamond{{
    {kNoteheadDiamondWhole, {0.001f, -0.564f, 1.666f, 0.564f, 1.664f}, 0.0f, 0.0f, 0.0f, 0.0f},
    {kNoteheadDiamondHalf, {0.0f, -0.564f, 0.98f, 0.564f, 0.98f}, 0.978f, 0.0f, 0.0f, 0.0f},
    {kNoteheadDiamondBlack, {0.0f, -0.564f, 0.98f, 0.564f, 0.98f}, 0.978f, 0.0f, 0.0f, 0.0f},
}};

/**
 * The noteheads of the standard drum kit, indexed by the value of DrumNotehead (Unset first: it is the black notehead, so that a lookup
 * of any value is safe). The stem anchors are those of the SMuFL metadata (stemUpSE, stemDownNW; 0 where a glyph has none). The box
 * of the noteheads whose ink reaches beyond the stem anchors (the slash of noteheadSlashedBlack2, the hat of noteheadHeavyXHat) is
 * given the width of the ADVANCE (the origin is the left edge of the head and the head is as wide as the advance): that is the
 * width the layout spaces and stems by. noteheadNull is not drawn (it has no ink); it is as wide as a black notehead.
 */
inline constexpr int kDrumNoteheadGlyphCount = 19;
inline constexpr std::array<NoteheadMetrics, kDrumNoteheadGlyphCount> kDrumNoteheads{{
    {kNoteheadBlack, {0.0f, -0.5f, 1.18f, 0.5f, 1.18f}, 1.18f, 0.168f, 0.0f, -0.168f},             // Unset (as Black)
    {kNoteheadBlack, {0.0f, -0.5f, 1.18f, 0.5f, 1.18f}, 1.18f, 0.168f, 0.0f, -0.168f},             // Black
    {kNoteheadHalf, {0.0f, -0.5f, 1.18f, 0.5f, 1.18f}, 1.18f, 0.168f, 0.0f, -0.168f},              // Half
    {kNoteheadWhole, {0.0f, -0.5f, 1.688f, 0.5f, 1.688f}, 0.0f, 0.0f, 0.0f, 0.0f},                 // Whole
    {kNoteheadXBlack, {0.0f, -0.5f, 1.16f, 0.5f, 1.16f}, 1.16f, 0.444f, 0.0f, -0.44f},             // XBlack
    {kNoteheadXHalf, {0.0f, -0.5f, 1.336f, 0.5f, 1.336f}, 1.336f, 0.412f, 0.0f, -0.412f},          // XHalf
    {kNoteheadXWhole, {0.0f, -0.5f, 1.508f, 0.5f, 1.508f}, 0.0f, 0.0f, 0.0f, 0.0f},                // XWhole
    {kNoteheadCircleX, {0.0f, -0.5f, 0.996f, 0.5f, 0.996f}, 0.996f, 0.0f, 0.0f, 0.0f},             // CircleX
    {kNoteheadCircleXHalf, {0.0f, -0.5f, 1.0f, 0.5f, 1.0f}, 1.0f, 0.0f, 0.0f, 0.0f},               // CircleXHalf
    {kNoteheadCircleXWhole, {0.0f, -0.5f, 0.996f, 0.5f, 0.996f}, 0.0f, 0.0f, 0.0f, 0.0f},          // CircleXWhole
    {kNoteheadCircleSlash, {0.0f, -0.5f, 1.0f, 0.5f, 1.0f}, 1.0f, 0.0f, 0.004f, 0.0f},             // CircleSlash
    {kNoteheadHeavyX, {0.0f, -0.5f, 1.54f, 0.5f, 1.54f}, 1.54f, 0.44f, 0.0f, -0.436f},             // HeavyX
    {kNoteheadHeavyXHat, {0.0f, -0.5f, 1.54f, 1.04f, 1.54f}, 1.54f, 0.456f, 0.0f, -0.436f},        // HeavyXHat (ink: -0.292 .. 1.828)
    {kNoteheadDiamondWhite, {0.0f, -0.564f, 1.128f, 0.564f, 1.128f}, 1.128f, 0.004f, 0.0f, 0.0f},  // DiamondWhite
    {kNoteheadTriangleUpBlack, {0.0f, -0.5f, 1.172f, 0.5f, 1.172f}, 1.172f, -0.5f, 0.0f, -0.5f},   // TriangleUpBlack
    {kNoteheadTriangleUpHalf, {0.0f, -0.5f, 1.14f, 0.5f, 1.14f}, 1.14f, -0.46f, 0.0f, -0.46f},     // TriangleUpHalf
    {kNoteheadTriangleUpWhole, {0.0f, -0.5f, 1.276f, 0.5f, 1.276f}, 0.0f, 0.0f, 0.0f, 0.0f},       // TriangleUpWhole
    {kNoteheadSlashedBlack2, {0.0f, -0.656f, 1.18f, 0.672f, 1.18f}, 1.18f, 0.164f, 0.0f, -0.172f}, // SlashedBlack2 (ink: -0.316 .. 1.504)
    {kNoteheadNull, {0.0f, -0.5f, 1.18f, 0.5f, 1.18f}, 1.18f, 0.168f, 0.0f, -0.168f},              // Null (not drawn)
}};

/**
 * Accidentals, indexed like notation::AccidentalKind without None: 0 = natural, 1 = sharp, 2 = flat, 3 = double sharp,
 * 4 = double flat. The origin is the left end of the glyph on the line (or space centre) of the note it belongs to.
 */
inline constexpr int kAccidentalGlyphCount = 5;
inline constexpr std::array<std::uint32_t, kAccidentalGlyphCount> kAccidentalCodepoints{
    kAccidentalNatural, kAccidentalSharp, kAccidentalFlat, kAccidentalDoubleSharp, kAccidentalDoubleFlat};
inline constexpr std::array<GlyphBox, kAccidentalGlyphCount> kAccidentalBoxes{{
    {0.0f, -1.34f, 0.672f, 1.364f, 0.672f}, // natural
    {0.0f, -1.392f, 0.996f, 1.4f, 0.996f}, // sharp
    {0.0f, -0.7f, 0.904f, 1.756f, 0.904f}, // flat
    {0.0f, -0.5f, 0.988f, 0.508f, 1.0f},   // double sharp
    {0.0f, -0.7f, 1.644f, 1.748f, 1.652f}, // double flat
}};

/** Augmentation dot. */
inline constexpr GlyphBox kAugmentationDotBox{0.0f, -0.2f, 0.4f, 0.2f, 0.4f};

/**
 * Flags of a stem that points down: index 0 = 8th (one flag) ... 4 = 128th (five flags). The origin of
 * a glyph is the left edge of the stem; the anchor stemDownSW gives the y (up) of the stem end relative to the
 * baseline, so the baseline of a flag whose stem ends at page y is y + anchorY * (staff space).
 */
inline constexpr int kFlagKindCount = 5;
inline constexpr std::array<std::uint32_t, kFlagKindCount> kFlagCodepoints{kFlag8thDown, kFlag16thDown, kFlag32ndDown,
                                                                          kFlag64thDown, kFlag128thDown};
inline constexpr std::array<GlyphBox, kFlagKindCount> kFlagBoxes{{
    {0.0f, -0.056f, 1.224f, 3.232f, 1.224f}, // 8th
    {0.0f, -0.036f, 1.164f, 3.248f, 1.168f}, // 16th
    {0.0f, -0.688f, 1.092f, 3.248f, 1.096f}, // 32nd
    {0.0f, -1.504f, 1.092f, 3.248f, 1.1f},   // 64th
    {0.0f, -2.32f, 1.092f, 3.248f, 1.1f},    // 128th
}};
inline constexpr std::array<float, kFlagKindCount> kFlagStemDownAnchorY{0.132f, 0.128f, -0.448f, -1.244f, -2.076f};

/**
 * Flags of a stem that points up: index 0 = 8th ... 4 = 128th. The anchor stemUpNW gives the y (up) of the stem end
 * relative to the baseline of the glyph (the glyph hangs below the stem end), x = the left edge of the stem.
 */
inline constexpr std::array<std::uint32_t, kFlagKindCount> kFlagUpCodepoints{kFlag8thUp, kFlag16thUp, kFlag32ndUp,
                                                                            kFlag64thUp, kFlag128thUp};
inline constexpr std::array<GlyphBox, kFlagKindCount> kFlagUpBoxes{{
    {0.0f, -3.24f, 1.056f, 0.036f, 1.056f},  // 8th
    {0.0f, -3.252f, 1.116f, 0.008f, 1.116f}, // 16th
    {0.0f, -3.248f, 1.044f, 0.596f, 1.048f}, // 32nd
    {0.0f, -3.248f, 1.044f, 1.388f, 1.048f}, // 64th
    {0.0f, -3.248f, 1.044f, 2.132f, 1.036f}, // 128th
}};
inline constexpr std::array<float, kFlagKindCount> kFlagStemUpAnchorY{-0.04f, -0.088f, 0.376f, 1.172f, 1.9f};

/** Tuplet digits 0..9 (SMuFL tuplet0..tuplet9). */
inline constexpr std::array<GlyphBox, 10> kTupletDigitBoxes{{
    {0.0f, -0.032f, 1.272f, 1.5f, 1.276f},   // 0
    {0.04f, 0.0f, 1.024f, 1.488f, 0.984f},   // 1
    {0.04f, -0.024f, 1.316f, 1.5f, 1.276f},  // 2
    {0.04f, -0.032f, 1.224f, 1.5f, 1.184f},  // 3
    {0.04f, 0.0f, 1.252f, 1.488f, 1.212f},   // 4
    {0.04f, -0.032f, 1.308f, 1.492f, 1.268f}, // 5
    {0.04f, -0.032f, 1.256f, 1.5f, 1.216f},  // 6
    {0.12f, -0.016f, 1.332f, 1.488f, 1.212f}, // 7
    {0.04f, -0.032f, 1.292f, 1.5f, 1.252f},  // 8
    {0.04f, -0.032f, 1.256f, 1.5f, 1.216f},  // 9
}};

/** Quarter note of the metronome mark (note head centred on the baseline, stem up). */
inline constexpr GlyphBox kMetNoteQuarterUpBox{0.0f, -0.564f, 1.328f, 2.752f, 1.328f};
inline constexpr GlyphBox kMetNoteHalfUpBox{0.0f, -0.564f, 1.364f, 2.752f, 1.364f};
inline constexpr GlyphBox kMetNote8thUpBox{0.0f, -0.564f, 2.132f, 2.784f, 2.136f};
inline constexpr GlyphBox kMetAugmentationDotBox{0.0f, -0.2f, 0.4f, 0.2f, 0.4f};
inline constexpr GlyphBox kSegnoBox{0.016f, -0.108f, 2.2f, 3.036f, 2.228f};
inline constexpr GlyphBox kCodaBox{-0.016f, -0.632f, 3.82f, 3.592f, 3.816f};
inline constexpr GlyphBox kRepeat1BarBox{0.0f, -1.0f, 2.128f, 1.116f, 2.132f};
inline constexpr GlyphBox kRepeat2BarsBox{0.0f, -1.0f, 3.048f, 1.116f, 3.044f};
inline constexpr GlyphBox kOttavaAltaBox{0.0f, -0.04f, 3.54f, 1.852f, 3.54f};
inline constexpr GlyphBox kQuindicesimaAltaBox{0.0f, -0.04f, 5.26f, 1.844f, 5.26f};
inline constexpr GlyphBox kOttavaBassaVbBox{0.0f, -0.04f, 3.184f, 1.852f, 3.184f};
inline constexpr GlyphBox kQuindicesimaBassaMbBox{0.0f, -0.04f, 4.928f, 1.844f, 4.924f};

/**
 * Guitar vibrato strokes (the wiggle that repeats at the x advance; Bravura repeatOffset == advance).
 * Baseline at the bottom of the wave.
 */
inline constexpr GlyphBox kGuitarVibratoStrokeBox{-0.056f, 0.0f, 0.668f, 0.476f, 0.608f};
inline constexpr GlyphBox kGuitarWideVibratoStrokeBox{-0.096f, 0.0f, 0.908f, 0.896f, 0.82f};

// ---- Articulations, dynamics, fermatas and bowing (Phase 4d-1) ----
// Values from Bravura.json bravura-1.482 (bounding boxes, advance widths) and glyphnames.json. The "Above" glyphs have their
// baseline at the bottom edge of the ink; the "Below" glyphs have it at the top edge (the ink hangs below the baseline).
inline constexpr std::uint32_t kArticAccentAbove = 0xE4A0;
inline constexpr std::uint32_t kArticAccentBelow = 0xE4A1;
inline constexpr std::uint32_t kArticStaccatoAbove = 0xE4A2;
inline constexpr std::uint32_t kArticStaccatoBelow = 0xE4A3;
inline constexpr std::uint32_t kArticTenutoAbove = 0xE4A4;
inline constexpr std::uint32_t kArticTenutoBelow = 0xE4A5;
inline constexpr std::uint32_t kArticMarcatoAbove = 0xE4AC;
inline constexpr std::uint32_t kArticMarcatoBelow = 0xE4AD;
inline constexpr GlyphBox kArticAccentAboveBox{0.0f, 0.004f, 1.356f, 0.98f, 1.356f};
inline constexpr GlyphBox kArticAccentBelowBox{0.0f, -0.976f, 1.356f, 0.0f, 1.356f};
inline constexpr GlyphBox kArticStaccatoAboveBox{0.0f, 0.0f, 0.336f, 0.336f, 0.336f};
inline constexpr GlyphBox kArticStaccatoBelowBox{0.0f, -0.336f, 0.336f, 0.0f, 0.336f};
inline constexpr GlyphBox kArticTenutoAboveBox{-0.004f, 0.0f, 1.352f, 0.192f, 1.352f};
inline constexpr GlyphBox kArticTenutoBelowBox{-0.004f, -0.192f, 1.352f, 0.0f, 1.352f};
inline constexpr GlyphBox kArticMarcatoAboveBox{-0.004f, -0.004f, 0.94f, 1.012f, 0.944f};
inline constexpr GlyphBox kArticMarcatoBelowBox{-0.004f, -1.016f, 0.94f, 0.0f, 0.944f};

inline constexpr std::uint32_t kFermataAbove = 0xE4C0;      // Guitar Pro "medium"
inline constexpr std::uint32_t kFermataShortAbove = 0xE4C4; // "short"
inline constexpr std::uint32_t kFermataLongAbove = 0xE4C6;  // "long"
inline constexpr GlyphBox kFermataAboveBox{0.012f, -0.012f, 2.42f, 1.316f, 2.42f};
inline constexpr GlyphBox kFermataShortAboveBox{0.0f, 0.0f, 2.416f, 1.364f, 2.412f};
inline constexpr GlyphBox kFermataLongAboveBox{0.0f, -0.004f, 2.412f, 1.332f, 2.42f};

inline constexpr std::uint32_t kStringsDownBow = 0xE610; // the "n" shaped bow sign (Guitar Pro: pick stroke down)
inline constexpr std::uint32_t kStringsUpBow = 0xE612;   // the "V" shaped bow sign (pick stroke up)
inline constexpr GlyphBox kStringsDownBowBox{0.0f, 0.0f, 1.248f, 1.272f, 1.248f};
inline constexpr GlyphBox kStringsUpBowBox{0.004f, 0.004f, 0.996f, 1.98f, 1.0f};

/** The dynamics ppp, pp, p, mp, mf, f, ff, fff (the order of the model's Dynamic enum). Baseline = the baseline of the letters. */
inline constexpr std::array<std::uint32_t, 8> kDynamicCodepoints{0xE52A, 0xE52B, 0xE520, 0xE52C, 0xE52D, 0xE522, 0xE52F, 0xE530};
inline constexpr std::array<GlyphBox, 8> kDynamicBoxes{{
    {-0.368f, -0.568f, 4.292f, 1.096f, 4.288f}, // ppp
    {-0.328f, -0.568f, 2.912f, 1.096f, 2.908f}, // pp
    {-0.356f, -0.568f, 1.464f, 1.096f, 1.46f},  // p
    {-0.08f, -0.568f, 3.3f, 1.096f, 3.304f},    // mp
    {-0.08f, -0.66f, 3.272f, 1.724f, 3.188f},   // mf
    {-0.564f, -0.608f, 1.456f, 1.776f, 1.456f}, // f
    {-0.54f, -0.608f, 2.44f, 1.776f, 2.436f},   // ff
    {-0.62f, -0.608f, 3.32f, 1.776f, 3.324f},   // fff
}};
/** The highest and the lowest ink of any dynamic glyph (staff spaces from the baseline). */
inline constexpr float kDynamicTop = 1.776f;
inline constexpr float kDynamicBottom = -0.66f;

// ---- Ornaments, trills, wah and fades (Phase 4d-2). Values from Bravura.json bravura-1.482 and glyphnames.json. ----
inline constexpr std::uint32_t kOrnamentTrill = 0xE566; // "tr"
inline constexpr std::uint32_t kOrnamentTurn = 0xE567;
inline constexpr std::uint32_t kOrnamentTurnInverted = 0xE568;
inline constexpr std::uint32_t kOrnamentShortTrill = 0xE56C; // the mordent without a line (GPIF UpperMordent)
inline constexpr std::uint32_t kOrnamentMordent = 0xE56D;    // the mordent with a line (GPIF LowerMordent)
inline constexpr GlyphBox kOrnamentTrillBox{0.0f, -0.04f, 2.084f, 1.56f, 2.084f};
inline constexpr GlyphBox kOrnamentTurnBox{0.0f, 0.0f, 1.84f, 0.872f, 1.84f};
inline constexpr GlyphBox kOrnamentTurnInvertedBox{-0.012f, 0.0f, 1.828f, 0.872f, 1.828f};
inline constexpr GlyphBox kOrnamentShortTrillBox{0.0f, 0.0f, 2.9f, 0.98f, 2.92f};
inline constexpr GlyphBox kOrnamentMordentBox{0.004f, -0.292f, 2.916f, 1.276f, 2.916f};
/** One segment of the wavy line after a "tr"; repeated along the trill. */
inline constexpr std::uint32_t kWiggleTrill = 0xEAA4;
inline constexpr GlyphBox kWiggleTrillBox{-0.144f, 0.392f, 1.08f, 0.836f, 0.948f};
/** Guitar Pro's wah: an open circle ("o") and a plus ("+"), here the brass mutes of SMuFL. */
inline constexpr std::uint32_t kBrassMuteClosed = 0xE5E5; // "+"
inline constexpr std::uint32_t kBrassMuteOpen = 0xE5E7;   // "o"
inline constexpr GlyphBox kBrassMuteClosedBox{0.0f, 0.0f, 1.088f, 1.088f, 1.088f};
inline constexpr GlyphBox kBrassMuteOpenBox{0.0f, 0.0f, 1.216f, 1.216f, 1.22f};
/** The fades of a guitar part: "<", ">" and "<>". */
inline constexpr std::uint32_t kGuitarFadeIn = 0xE843;
inline constexpr std::uint32_t kGuitarFadeOut = 0xE844;
inline constexpr std::uint32_t kGuitarVolumeSwell = 0xE845;
inline constexpr GlyphBox kGuitarFadeInBox{0.0f, 0.0f, 1.448f, 1.46f, 1.448f};
inline constexpr GlyphBox kGuitarFadeOutBox{0.0f, 0.0f, 1.448f, 1.46f, 1.448f};
inline constexpr GlyphBox kGuitarVolumeSwellBox{0.0f, 0.0f, 2.896f, 1.46f, 2.896f};

// ---- Engraving defaults (staff spaces) ----
inline constexpr float kStaffLineThickness = 0.08f;
inline constexpr float kThinBarlineThickness = 0.16f;
inline constexpr float kThickBarlineThickness = 0.5f;
inline constexpr float kThinThickBarlineSeparation = 0.4f;
inline constexpr float kBarlineSeparation = 0.4f;
inline constexpr float kRepeatBarlineDotSeparation = 0.16f;
inline constexpr float kStemThickness = 0.12f;
inline constexpr float kLegerLineThickness = 0.16f;
/** A ledger line extends this far beyond both sides of the notehead. */
inline constexpr float kLegerLineExtension = 0.4f;
inline constexpr float kBeamThickness = 0.5f;
inline constexpr float kBeamSpacing = 0.25f;
inline constexpr float kTupletBracketThickness = 0.16f;
inline constexpr float kSlurMidpointThickness = 0.22f;
inline constexpr float kArrowShaftThickness = 0.16f;

} // namespace tss::core::smufl
