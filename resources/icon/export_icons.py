# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster
"""Render the committed icon images from the SVG sources in svg/.

    python resources/icon/export_icons.py

Needs Python 3.9+ with resvg-py and Pillow (pip install resvg-py pillow). The outputs are committed, so
the build never runs this script: run it after changing an SVG and commit the results. See README.md.
"""
import io
import struct
from pathlib import Path

import resvg_py
from PIL import Image

HERE = Path(__file__).resolve().parent
SVG = HERE / "svg"

# Which source is used at which pixel size: below 48 px a drawing of its own for each size, aligned to that pixel grid
# (16 and 24 px are the brand's small drawings, 20, 32 and 40 px follow them); the master from 48 px up. The icon has
# no lettering at any size.
ICO_SOURCES = {
    16: "TabScoreSync-16.svg",
    20: "TabScoreSync-20.svg",
    24: "TabScoreSync-24.svg",
    32: "TabScoreSync-32.svg",
    40: "TabScoreSync-40.svg",
    48: "TabScoreSync.svg",
    64: "TabScoreSync.svg",
    256: "TabScoreSync.svg",
}
WEB_SIZES = (1024, 512, 256, 128)
# Inno Setup's small wizard image area at 100/125/150/200 % DPI (it picks the closest file).
WIZARD_SIZES = (58, 77, 97, 124)
# The entries of a macOS .iconset: (size in points, scale).
MACOS_ICONSET = [(p, s) for p in (16, 32, 128, 256, 512) for s in (1, 2)]
# The macOS icon grid: the body of the icon is 824 px of the 1024 px canvas, centred (Apple's template). The sources
# are drawn for Windows, so each one is scaled onto the macOS grid when it is rendered. The span of the body in the
# source: the master's spans 48..976, the small drawings fill the whole canvas.
MACOS_BODY = 824
MACOS_BODY_SPAN = {"TabScoreSync.svg": (48, 976), "TabScoreSync-32.svg": (0, 1024)}


def render(svg_name: str, size: int) -> Image.Image:
    png = resvg_py.svg_to_bytes(svg_path=str(SVG / svg_name), width=size, height=size)
    return Image.open(io.BytesIO(bytes(png))).convert("RGBA")


def render_macos(svg_name: str, size: int) -> Image.Image:
    """Render a source with its body scaled onto the macOS icon grid (MACOS_BODY)."""
    text = (SVG / svg_name).read_text(encoding="utf-8")
    start = text.index(">", text.index("<svg")) + 1
    end = text.rindex("</svg>")
    lo, hi = MACOS_BODY_SPAN[svg_name]
    scale = MACOS_BODY / (hi - lo)
    offset = (1024 - MACOS_BODY) / 2 - lo * scale
    wrapped = (
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024" width="1024" height="1024">'
        f'<g transform="translate({offset:.4f} {offset:.4f}) scale({scale:.6f})">{text[start:end]}</g></svg>'
    )
    png = resvg_py.svg_to_bytes(svg_string=wrapped, width=size, height=size)
    return Image.open(io.BytesIO(bytes(png))).convert("RGBA")


def save_png(img: Image.Image, path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path, optimize=True)
    print(path.relative_to(HERE))


def bmp_entry(img: Image.Image) -> bytes:
    """32-bit BGRA DIB with an AND mask, the classic ICO entry format for sizes below 256."""
    w, h = img.size
    px = img.load()
    mask_stride = ((w + 31) // 32) * 4
    xor = bytearray()
    and_mask = bytearray()
    for y in range(h - 1, -1, -1):  # bottom-up
        row_mask = bytearray(mask_stride)
        for x in range(w):
            r, g, b, a = px[x, y]
            xor += bytes((b, g, r, a))
            if a == 0:
                row_mask[x // 8] |= 0x80 >> (x % 8)
        and_mask += row_mask
    header = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, len(xor) + len(and_mask), 0, 0, 0, 0)
    return header + bytes(xor) + bytes(and_mask)


def write_ico(images: dict, path: Path) -> None:
    entries = []
    for size in sorted(images):
        img = images[size]
        if size >= 256:
            buf = io.BytesIO()
            img.save(buf, format="PNG", optimize=True)
            entries.append((size, buf.getvalue()))
        else:
            entries.append((size, bmp_entry(img)))
    out = bytearray(struct.pack("<HHH", 0, 1, len(entries)))
    offset = 6 + 16 * len(entries)
    for size, data in entries:
        dim = 0 if size >= 256 else size
        out += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    for _, data in entries:
        out += data
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bytes(out))
    print(path.relative_to(HERE))


def main() -> None:
    # Website / store images and the JUCE inputs (ICON_BIG / ICON_SMALL).
    for size in WEB_SIZES:
        save_png(render("TabScoreSync.svg", size), HERE / "png" / f"TabScoreSync-{size}.png")
    save_png(render("TabScoreSync-32.svg", 32), HERE / "png" / "TabScoreSync-32.png")
    # macOS: the iconset that iconutil turns into the .icns at configure time (src/plugin/CMakeLists.txt).
    # Up to 32 pt (also at @2x) the pixel-aligned 32 px drawing, with its bolder grooves; from 128 pt the master.
    for points, scale in MACOS_ICONSET:
        px = points * scale
        source = "TabScoreSync-32.svg" if points <= 32 else "TabScoreSync.svg"
        suffix = "" if scale == 1 else "@2x"
        save_png(render_macos(source, px), HERE / "macos" / "TabScoreSync.iconset" / f"icon_{points}x{points}{suffix}.png")

    # Windows: the application icon (standalone exe, VST3 bundle folder, installer and uninstaller).
    write_ico({size: render(name, size) for size, name in ICO_SOURCES.items()},
              HERE / "windows" / "TabScoreSync.ico")

    # Windows installer: the small wizard image, flattened onto the white header of the modern style.
    for size in WIZARD_SIZES:
        img = render("TabScoreSync.svg", size)
        flat = Image.new("RGB", img.size, (255, 255, 255))
        flat.paste(img, mask=img)
        path = HERE / "windows" / f"WizardSmallImage-{size}.bmp"
        flat.save(path)
        print(path.relative_to(HERE))


if __name__ == "__main__":
    main()
