// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

#pragma once

#include <vector>

// Expected playback orders (1-based master bar numbers) of the fixtures in tests/fixtures.
//
// All of these were verified by playing the fixture files in Guitar Pro 8 on 2026-11-15. The Phase 1
// tests only check that they are consistent with the loaded fixtures (every bar exists); the repeat
// expansion of Phase 2 must reproduce the orders.
namespace tss::test::expectations
{

// repeats.gp: bar n is a whole note at fret n on string 3.
inline const std::vector<int> kRepeatsOrder = {1, 2, 3, 2, 3, 4, 5, 4, 6, 7, 8, 7, 8, 7, 8};

// ds_al_coda.gp: Segno on bar 2, "To Coda" on bar 4, "D.S. al Coda" on bar 6, Coda on bar 7.
inline const std::vector<int> kDsAlCodaOrder = {1, 2, 3, 4, 5, 6, 2, 3, 4, 7, 8};

// dc_al_fine.gp: Fine on bar 3, "D.C. al Fine" on bar 5.
inline const std::vector<int> kDcAlFineOrder = {1, 2, 3, 4, 5, 1, 2, 3};

// alternate_endings.gp: repeat start on bar 2; bar 4 is the "1.2." ending and closes the repeat (3x);
// bar 5 is the "3." ending. Also verified in Guitar Pro 8 on 2026-11-15 (brackets shown as "1.2."
// and "3.").
inline const std::vector<int> kAlternateEndingsOrder = {1, 2, 3, 4, 2, 3, 4, 2, 3, 5, 6};

// The orders below were read from the MIDI files that Guitar Pro 8 exported (2026-11-24; the MIDI export plays the
// repeats and jumps, as ds_al_coda.mid confirms).

// anacrusis.gp: a pickup, Fine on bar 5, "D.C. al Fine" on bar 6. The D.C. does not play the pickup again.
inline const std::vector<int> kAnacrusisOrder = {1, 2, 3, 4, 5, 6, 2, 3, 4, 5};

// anacrusis_68.gp: a pickup, a repeat of bars 2-3.
inline const std::vector<int> kAnacrusis68Order = {1, 2, 3, 2, 3, 4};

// conv_repeat_after_jump.gp: repeat of bars 2-3, D.C. on bar 5: the repeat is played again after the jump.
inline const std::vector<int> kConvRepeatAfterJumpOrder = {1, 2, 3, 2, 3, 4, 5, 1, 2, 3, 2, 3, 4, 5};

// conv_ending_after_jump.gp: Segno and repeat start on bar 2, "1." with the repeat end on bar 3, "2." on bar 4, D.S. on
// bar 6: both endings are played again after the jump.
inline const std::vector<int> kConvEndingAfterJumpOrder = {1, 2, 3, 2, 4, 5, 6, 2, 3, 2, 4, 5, 6};

// conv_nested_repeats.gp: repeat starts on bars 1 and 2, repeat ends (2x) on bars 3 and 4: the repeats nest.
inline const std::vector<int> kConvNestedRepeatsOrder = {1, 2, 3, 2, 3, 4, 1, 2, 3, 2, 3, 4, 5};

} // namespace tss::test::expectations
