# App icon

The TabScoreSync app icon, "Sync Pick": a white guitar pick with four grooves cut across its left half (five white
lines, a staff), split by the DAW playhead in cyan, with the right half of the pick pointing forward like a play
button. It sits on a dark indigo squircle. It has no lettering. It is our own design (the brand of the site redesign,
2026-11), and the SVG files are the sources. Everything in `png/`, `macos/` and `windows/` is rendered from them by
`export_icons.py`. The build only uses the rendered files, so no SVG renderer is needed to build.

## Which drawing at which size

Below 48 px each size has a drawing of its own, with the grooves and the playhead on that size's pixel grid, so that
they stay sharp. The 16 and 24 px drawings are the brand's own small drawings, moved onto the pixel grid; the 20, 32
and 40 px drawings follow them.

| Size | Source | Notes |
|---|---|---|
| 48 px and up | `svg/TabScoreSync.svg` | Master: gradient pick, rim light, margin of 48 units around the squircle |
| 40 px | `svg/TabScoreSync-40.svg` | Pixel-aligned, four grooves, full bleed |
| 32 px | `svg/TabScoreSync-32.svg` | Pixel-aligned, four grooves, full bleed |
| 24 px | `svg/TabScoreSync-24.svg` | The brand's 24 px drawing, pixel-aligned, four grooves |
| 20 px | `svg/TabScoreSync-20.svg` | Pixel-aligned, four grooves |
| 16 px | `svg/TabScoreSync-16.svg` | The brand's 16 px drawing, pixel-aligned, three grooves (four do not fit) |
| macOS | `svg/TabScoreSync.svg`, `svg/TabScoreSync-32.svg` | Scaled by `export_icons.py` onto the macOS icon grid (an 824 px body on a 1024 px canvas): the 32 px drawing up to 32 pt, the master from 128 pt |

On macOS every size, the small ones included, uses Apple's grid (the body at 824/1024 of the canvas), so the 16 and
32 pt images are not on the pixel grid; macOS shows the @2x images on Retina displays.

In the small drawings the pick sits half a pixel higher than in the master, so that the grooves are centred on it.

The colours: the squircle is a gradient from `#2B2A7A` (top left) through `#181942` to `#0D0E21` (bottom right) with
an indigo glow (`#6366F1`) in the middle; the playhead runs from `#67E8F9` (top) through `#38BDF8` to `#818CF8`.

The logos of the site (`site/assets/brand/tabscoresync-logo-*.svg`: the icon next to the "TabScoreSync" wordmark)
contain the master drawing. Keep them in step with `svg/TabScoreSync.svg`. The site's favicon is
`svg/TabScoreSync-24.svg` (copied by `site/build.py`).

## Rendered files and where they are used

| File | Used by |
|---|---|
| `windows/TabScoreSync.ico` (16, 20, 24, 32, 40, 48, 64, 256 px) | Standalone exe and its window and taskbar icon, the VST3 module, the VST3 bundle's `Plugin.ico`, and the installer and uninstaller (`SetupIconFile` in `packaging/windows/TabScoreSync.iss`). `src/plugin/CMakeLists.txt` puts it in place of the icon that JUCE generates |
| `windows/WizardSmallImage-*.bmp` | The small image at the top right of the installer wizard (`WizardSmallImageFile`) |
| `png/TabScoreSync-1024.png`, `png/TabScoreSync-32.png` | `ICON_BIG` / `ICON_SMALL` of `juce_add_plugin` on Windows. JUCE needs them to generate its icon, which is then replaced by the `.ico` |
| `macos/TabScoreSync.iconset/` (16 to 512 pt, @1x and @2x) | macOS: `src/plugin/CMakeLists.txt` runs `iconutil` on it at configure time and puts the `.icns` in place of the one JUCE generates (app, AU and VST3 bundles). Two of the images also serve as `ICON_BIG` / `ICON_SMALL` |
| `png/TabScoreSync-128.png` | The About box of both builds (embedded through `resources/CMakeLists.txt`, drawn at 48 × 48 px beside the title) |
| `png/TabScoreSync-{1024,512,256,128}.png` | The website, KVR, BOOTH and other store pages |

## Changing the icon

1. Edit the SVG files in `svg/`. Keep the small drawings in step with the master, and the logos in
   `site/assets/brand/` too.
2. Render the images again and commit them along with the SVGs:

   ```
   pip install resvg-py pillow
   python resources/icon/export_icons.py
   ```

3. Re-run the CMake configure step. A change to the `.ico` triggers it on the next build.

## Licence and trademark

The icon and the logo are our own work, Copyright (C) 2026 Shin-plaster, and the files are under the project licence
(AGPL-3.0-or-later). The name TabScoreSync and the TabScoreSync logo and app icon (including any lettering) identify
this product. As an additional term under section 7(e) of the AGPLv3, no rights under trademark law are granted for
them. A modified version of TabScoreSync, or one that is distributed as someone else's product, must use a different
name and must replace the logo and this icon with different ones. The same term is stated in the top-level
`README.md` and in `packaging/THIRD_PARTY_NOTICES.txt`, which the installers install.

The icon uses no fonts. The wordmark of the logos in `site/assets/brand/` is made of outlines derived from the glyphs
of Space Grotesk Bold, converted to paths, so no font is needed to show it. Space Grotesk is under the SIL Open Font
License 1.1, which applies to the font software, not to artwork made with it. No other marks, logos or fonts are used.
