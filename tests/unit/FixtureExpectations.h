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

} // namespace tss::test::expectations
