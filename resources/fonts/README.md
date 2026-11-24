# Bundled fonts

All fonts are licensed under the SIL Open Font License 1.1 (OFL-1.1), which is compatible with the
AGPLv3 licence of this project. The licence texts sit next to the fonts. The fonts are embedded into
the plugin with `juce_add_binary_data` (see `resources/CMakeLists.txt`) and are linked only to the
plugin target, never to `ScoreSyncCore`.

| File | Used for | Source | Version | SHA-256 | Size |
|---|---|---|---|---|---|
| `Bravura.otf` | Music symbols (SMuFL): TAB clef, time signature digits, rests, repeat dots, flags, augmentation dots, tuplet digits, the quarter note of tempo marks, guitar vibrato strokes | https://github.com/steinbergmedia/bravura/releases/download/bravura-1.482/Bravura.otf | Bravura 1.482 (tag `bravura-1.482`) | `cdf0f893ee1fdb64b7f6713d71ee0dcfc349c0ac01429a8e451b01a9e79f5f3b` | 889,228 B |
| `Bravura-OFL.txt` | Licence of Bravura | https://github.com/steinbergmedia/bravura/releases/download/bravura-1.482/OFL.txt | bravura-1.482 | `c24929be7028026a65ee8894da1e3c36d2a4ccce0548d9ba8ba64509f46319ee` | 4,420 B |
| `NotoSans-Regular.ttf` | Fret numbers, bar numbers and other short labels | https://raw.githubusercontent.com/notofonts/notofonts.github.io/412a7edb2c8c535d1066157e5b17e661fd5591fe/fonts/NotoSans/unhinted/ttf/NotoSans-Regular.ttf | notofonts.github.io tag `noto-monthly-release-2026.11.01` (commit `412a7edb2c8c535d1066157e5b17e661fd5591fe`), static unhinted TTF | `f3961a9cde016d41a4879aecda1474d3a36d6bf54fa0e4643de029cc2248b0e8` | 431,364 B |
| `NotoSans-Bold.ttf` | Tuning names, the letter in the section box | same repository and commit, `fonts/NotoSans/unhinted/ttf/NotoSans-Bold.ttf` | same | `87cb2d84472a7d66da659ee47b6cdb9552326e8c128245231f191b6ac72529d9` | 432,376 B |
| `NotoSerif-Italic.ttf` | The texts of the jump instructions ("D.S. al Coda", "fine", ...; Phase 7a), a serif italic as printed music uses | same repository and commit, `fonts/NotoSerif/unhinted/ttf/NotoSerif-Italic.ttf` | same | `c4b3c971741ecdb40f5a443bce754e8fe91efe761b6ea10c92be7c3597cdadc4` | 513,428 B |
| `NotoSans-OFL.txt` | Licence of Noto Sans and Noto Serif (the same licence file of the Noto project) | same repository and commit, `fonts/LICENSE` | same | `f2095b08bed08b23a6fe26112fcd679a2bee3f002eef077eb05d215ed1051bd8` | 4,374 B |

Copyright notices: Bravura is copyright (c) Steinberg Media Technologies GmbH (Reserved Font Name
"Bravura"); Noto Sans is copyright 2022 The Noto Project Authors. Both statements are inside the
licence files.

## Bravura metadata

The SMuFL metadata `Bravura.json` of the same release is **not committed** (1.2 MB). The few values the
layout needs (bounding boxes and advance widths of the glyphs in use, and the engraving defaults) are
copied into `src/core/layout/SmuflMetrics.h` as constants.

- Source: https://github.com/steinbergmedia/bravura/releases/download/bravura-1.482/Bravura.json
- SHA-256: `489fb4d734fc0b72a3cc601b50ebdf0bf8c57802ab9893e52ce030b86bf2ce11`

When Bravura is updated, download the new `Bravura.json` of the release, compare the values listed in
`SmuflMetrics.h` (all in staff spaces) and update the constants, the hashes and the version above.
