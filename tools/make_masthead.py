#!/usr/bin/env python3
"""Render the README masthead in the project's "Split Frame" system.

The aesthetic is the title sequence of the 1968 film The Thomas Crown Affair:
flat color fields, hard edges, a hairline grid, and heavy condensed type that
is allowed to run off the edge of its panel. No gradients, no shadows, no
rounded corners.

Usage:
    python3 tools/make_masthead.py [output.png]

The display face is looked up in this order, so the asset can be regenerated on
a machine without the preferred font (the result differs slightly):
    tools/fonts/Anton-Regular.ttf
    /System/Library/Fonts/Supplemental/Impact.ttf
    /System/Library/Fonts/Supplemental/Arial Narrow Bold.ttf
"""
from pathlib import Path
import sys

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "docs" / "masthead.png"

WIDTH, HEIGHT = 2400, 600

INK = (10, 10, 11)
CREAM = (237, 229, 213)
BONE = (201, 191, 169)
OCHRE = (210, 154, 43)
OXBLOOD = (122, 31, 27)
SLATE = (34, 38, 43)

DISPLAY_CANDIDATES = [
    ROOT / "tools" / "fonts" / "Anton-Regular.ttf",
    Path("/System/Library/Fonts/Supplemental/Impact.ttf"),
    Path("/System/Library/Fonts/Supplemental/Arial Narrow Bold.ttf"),
]
MONO_CANDIDATES = [
    Path("/System/Library/Fonts/Menlo.ttc"),
    Path("/System/Library/Fonts/Monaco.dfont"),
    Path("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"),
]


def load(candidates, size):
    for path in candidates:
        if path.exists():
            return ImageFont.truetype(str(path), size)
    raise SystemExit(f"No usable font found among: {', '.join(str(p) for p in candidates)}")


def main():
    display = load(DISPLAY_CANDIDATES, 236)
    numeral = load(DISPLAY_CANDIDATES, 760)
    mono = load(MONO_CANDIDATES, 30)
    mono_small = load(MONO_CANDIDATES, 24)

    image = Image.new("RGB", (WIDTH, HEIGHT), INK)
    draw = ImageDraw.Draw(image)

    # The split frame: three flat panels on the right, cut by hairlines.
    panels = [(1560, 1790, OCHRE), (1790, 1980, OXBLOOD), (1980, WIDTH, SLATE)]
    for left, right, color in panels:
        draw.rectangle([left, 0, right, HEIGHT], fill=color)

    # A numeral cropped by its panel — the app recognizes drawn digits.
    draw.text((2215, 700), "3", font=numeral, fill=CREAM, anchor="ms")

    # Hairlines.
    for left, _, _ in panels:
        draw.rectangle([left - 2, 0, left + 1, HEIGHT], fill=CREAM)
    draw.rectangle([0, 0, WIDTH, 3], fill=CREAM)
    draw.rectangle([0, HEIGHT - 4, WIDTH, HEIGHT], fill=CREAM)
    draw.rectangle([0, 0, 3, HEIGHT], fill=CREAM)

    # Wordmark.
    draw.text((96, 330), "NDK-PERF-BASE", font=display, fill=CREAM, anchor="ls")

    # Ochre rule and caption.
    draw.rectangle([96, 384, 1528, 392], fill=OCHRE)
    draw.text(
        (96, 452),
        "A NATIVE ANDROID APP TEMPLATE THAT RECOGNIZES THE DIGIT YOU DRAW",
        font=mono,
        fill=BONE,
        anchor="ls",
    )
    draw.text(
        (96, 504),
        "C++20  ·  VULKAN 1.3  ·  NEON  ·  SME2  ·  ADPF  ·  16 KB ELF",
        font=mono_small,
        fill=BONE,
        anchor="ls",
    )

    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    image.save(OUTPUT, optimize=True)
    print(f"{OUTPUT}: {OUTPUT.stat().st_size:,} bytes, {WIDTH}x{HEIGHT}")


if __name__ == "__main__":
    main()
