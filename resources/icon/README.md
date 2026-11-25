# App icon

The TabScoreSync icon: five staff lines with a play triangle cut out of them, the DAW playhead with a guitar
pick as its head, and the letters "TSS". It sits on an indigo gradient squircle. It is our own design, and
the SVG files are the sources. Everything in `png/`, `macos/` and `windows/` is rendered from them by
`export_icons.py`. The build only uses the rendered files, so no SVG renderer is needed to build.

## Which drawing at which size

Small sizes have their own drawings, aligned to the pixel grid. The letters appear only from 48 px up.

| Size | Source | Notes |
|---|---|---|
| 48 px and up | `svg/TabScoreSync.svg` | Master, with "TSS" |
| 20 px, 40 px | `svg/TabScoreSync-notext.svg` | Master without the letters |
| 32 px | `svg/TabScoreSync-32.svg` | Pixel-aligned, five lines, no letters |
| 24 px | `svg/TabScoreSync-24.svg` | Pixel-aligned, five lines, no letters |
| 16 px | `svg/TabScoreSync-16.svg` | Pixel-aligned, three lines (five do not fit), no letters |
| macOS | `svg/TabScoreSync-macOS.svg`, `svg/TabScoreSync-macOS-notext.svg` | The masters shrunk onto the macOS icon grid (824 px body on a 1024 px canvas) |

The colours are a single-hue gradient from `#7B8BFF` (top left) to `#3A36D0` (bottom right), with white
artwork.

## Rendered files and where they are used

| File | Used by |
|---|---|
| `windows/TabScoreSync.ico` (16, 20, 24, 32, 40, 48, 64, 256 px) | Standalone exe and its window and taskbar icon, the VST3 module, the VST3 bundle's `Plugin.ico`, and the installer and uninstaller (`SetupIconFile` in `packaging/windows/TabScoreSync.iss`). `src/plugin/CMakeLists.txt` puts it in place of the icon that JUCE generates |
| `windows/WizardSmallImage-*.bmp` | The small image at the top right of the installer wizard (`WizardSmallImageFile`) |
| `png/TabScoreSync-1024.png`, `png/TabScoreSync-32.png` | `ICON_BIG` / `ICON_SMALL` of `juce_add_plugin` on Windows. JUCE needs them to generate its icon, which is then replaced by the `.ico` |
| `macos/TabScoreSync.iconset/` (16 to 512 pt, @1x and @2x) | macOS: `src/plugin/CMakeLists.txt` runs `iconutil` on it at configure time and puts the `.icns` in place of the one JUCE generates (app, AU and VST3 bundles). Up to 32 pt (@2x included) without the letters, from 128 pt with them. Two of the images also serve as `ICON_BIG` / `ICON_SMALL` |
| `png/TabScoreSync-{1024,512,256,128}.png` | The website, KVR, BOOTH and other store pages |

## Changing the icon

1. Edit the SVG files in `svg/`. Keep the small drawings in step with the master.
2. Render the images again and commit them along with the SVGs:

   ```
   pip install resvg-py pillow
   python resources/icon/export_icons.py
   ```

3. Re-run the CMake configure step. A change to the `.ico` triggers it on the next build.

## Licence and trademark

The icon is our own work, Copyright (C) 2026 Shin-plaster, and the files are under the project licence
(AGPL-3.0-or-later). The name TabScoreSync and the logo and app icon (including the "TSS" lettering on the
icon) identify this product. As an additional term under section 7(e) of the AGPLv3, no rights under
trademark law are granted for them. "TSS" is not used as a separate name or mark of the product. A
modified version of TabScoreSync, or one that is distributed as someone else's product, must use a
different name and must replace this icon with a different one. The same term is stated in the top-level
`README.md` and in `packaging/THIRD_PARTY_NOTICES.txt`, which the installers install.

The letters "TSS" are outlines of the glyphs of Noto Sans Bold, converted to paths in the SVG, so no font
is needed to render it. Noto Sans is under the SIL Open Font License 1.1, which applies to the font
software, not to artwork made with it. The font is already bundled and credited (see
`resources/fonts/README.md`). No other marks, logos or fonts are used.
