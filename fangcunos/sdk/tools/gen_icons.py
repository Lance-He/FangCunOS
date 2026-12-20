#!/usr/bin/env python3
"""Draw the icon.png of the SDK example and test apps (M2.1 spec §3.1, §3.5).

    python sdk/tools/gen_icons.py            write every icon.png
    python sdk/tools/gen_icons.py --check    exit 1 if a committed icon.png differs

Every icon follows the FangCunOS icon rules (sdk/README.md, "图标规范"): 96 x 96,
drawn straight at that size (no scaling), only the grays 0 / 5 / 10 / 15 on a
white background, black lines 4 px wide, the subject inside the middle 80 x 80,
grays only for areas. Pillow draws without anti-aliasing in "L" mode, so no
other gray appears.

    hello        speech bubble with a smile
    sketch       pencil and a stroke
    hang         hourglass (the "does not exit" test)
    crash        cracked square (the "crashes" test)
    bad_symbol   puzzle piece with a corner missing (the "missing interface" test)
"""
from __future__ import annotations

import argparse
import io
import sys
from pathlib import Path

from PIL import Image, ImageDraw

SDK = Path(__file__).resolve().parent.parent
SIZE = 96
BLACK, DARK, LIGHT, WHITE = 0x00, 0x55, 0xAA, 0xFF   # grays 0, 5, 10, 15
LINE = 4


def canvas() -> tuple[Image.Image, ImageDraw.ImageDraw]:
    img = Image.new("L", (SIZE, SIZE), WHITE)
    return img, ImageDraw.Draw(img)


def thick_polyline(d: ImageDraw.ImageDraw, pts: list[tuple[int, int]], width: int = LINE) -> None:
    d.line(pts, fill=BLACK, width=width, joint="curve")
    r = width // 2
    for x, y in (pts[0], pts[-1]):  # round caps
        d.ellipse((x - r, y - r, x + r - 1, y + r - 1), fill=BLACK)


def hello() -> Image.Image:
    img, d = canvas()
    # Bubble with a tail at the lower left.
    d.polygon([(26, 60), (24, 80), (44, 60)], fill=LIGHT)
    d.rounded_rectangle((12, 16, 84, 64), radius=14, fill=LIGHT, outline=BLACK, width=LINE)
    d.polygon([(28, 62), (26, 78), (42, 62)], fill=LIGHT)
    thick_polyline(d, [(28, 64), (24, 80), (42, 64)])
    # Face.
    d.ellipse((32, 28, 40, 36), fill=BLACK)
    d.ellipse((56, 28, 64, 36), fill=BLACK)
    d.arc((34, 30, 62, 54), start=30, end=150, fill=BLACK, width=LINE)
    return img


def sketch() -> Image.Image:
    img, d = canvas()
    # Pencil from lower left to upper right; body light gray, cap dark gray.
    body = [(30, 52), (60, 22), (70, 32), (40, 62)]
    d.polygon(body, fill=LIGHT)
    d.polygon([(60, 22), (66, 16), (76, 26), (70, 32)], fill=DARK)
    d.polygon([(30, 52), (40, 62), (22, 70)], fill=WHITE)
    thick_polyline(d, [(30, 52), (60, 22), (66, 16), (76, 26), (70, 32), (40, 62), (30, 52)])
    thick_polyline(d, [(60, 22), (70, 32)])
    thick_polyline(d, [(30, 52), (22, 70), (40, 62)])
    d.polygon([(22, 70), (24, 64), (28, 68)], fill=BLACK)  # graphite tip
    # The stroke it drew.
    thick_polyline(d, [(16, 82), (32, 80), (48, 76), (64, 80), (80, 76)])
    return img


def hang() -> Image.Image:
    img, d = canvas()
    # Hourglass: two bars, two glass halves, sand in the lower half.
    d.polygon([(28, 20), (68, 20), (48, 48)], fill=WHITE)
    d.polygon([(36, 76), (60, 76), (48, 60)], fill=DARK)          # sand heap
    d.polygon([(38, 30), (58, 30), (48, 42)], fill=DARK)          # sand left above
    thick_polyline(d, [(28, 20), (48, 48), (28, 76)])
    thick_polyline(d, [(68, 20), (48, 48), (68, 76)])
    d.rectangle((20, 12, 76, 19), fill=BLACK)
    d.rectangle((20, 77, 76, 84), fill=BLACK)
    return img


def crash() -> Image.Image:
    img, d = canvas()
    # Two halves of a square pulled apart along a zigzag crack.
    left = [(14, 18), (46, 18), (40, 34), (50, 48), (40, 62), (44, 80), (14, 80)]
    right = [(52, 16), (82, 16), (82, 78), (50, 78), (46, 62), (56, 48), (46, 34)]
    d.polygon(left, fill=LIGHT)
    d.polygon(right, fill=LIGHT)
    thick_polyline(d, left + [left[0]])
    thick_polyline(d, right + [right[0]])
    return img


def bad_symbol() -> Image.Image:
    img, d = canvas()
    # Puzzle piece: square body, knobs right and bottom, the top-left corner missing.
    x0, y0, x1, y1 = 14, 14, 70, 70
    cut = 22
    piece = [(x0 + cut, y0), (x1, y0), (x1, y1), (x0, y1), (x0, y0 + cut), (x0 + cut, y0 + cut)]
    d.polygon(piece, fill=LIGHT)
    d.ellipse((x1 - 8, 32, x1 + 14, 54), fill=LIGHT)   # right knob
    d.ellipse((32, y1 - 8, 54, y1 + 14), fill=LIGHT)   # bottom knob
    thick_polyline(d, piece + [piece[0]])
    d.arc((x1 - 8, 32, x1 + 14, 54), start=-80, end=80, fill=BLACK, width=LINE)
    d.arc((32, y1 - 8, 54, y1 + 14), start=10, end=170, fill=BLACK, width=LINE)
    d.line((x1, 36, x1, 50), fill=LIGHT, width=LINE)    # open the edge under each knob
    d.line((36, y1, 50, y1), fill=LIGHT, width=LINE)
    # Where the missing corner was: black dots (grays are for areas only).
    for i in range(0, cut, 8):
        d.rectangle((x0 + i - 2, y0 - 2, x0 + i + 1, y0 + 1), fill=BLACK)
        d.rectangle((x0 - 2, y0 + i - 2, x0 + 1, y0 + i + 1), fill=BLACK)
    return img


ICONS = {
    "examples/hello": hello,
    "examples/sketch": sketch,
    "tests/hang": hang,
    "tests/crash": crash,
    "tests/bad_symbol": bad_symbol,
}


def check_rules(name: str, img: Image.Image) -> list[str]:
    """The machine-checkable parts of §3.1."""
    problems = []
    if img.size != (SIZE, SIZE):
        problems.append(f"{name}: size {img.size}, want 96 x 96")
    px = img.load()
    black = 0
    for y in range(SIZE):
        for x in range(SIZE):
            v = px[x, y]
            if v not in (BLACK, DARK, LIGHT, WHITE):
                problems.append(f"{name}: gray {v} at ({x},{y}) is not one of 0/5/10/15")
                return problems
            if v == BLACK:
                black += 1
            if v != WHITE and not (8 <= x < 88 and 8 <= y < 88):
                problems.append(f"{name}: ({x},{y}) is outside the 80 x 80 safe area")
                return problems
    if black * 2 > SIZE * SIZE:
        problems.append(f"{name}: black covers {black * 100 // (SIZE * SIZE)}% (at most half)")
    return problems


def png_bytes(img: Image.Image) -> bytes:
    buf = io.BytesIO()
    img.save(buf, format="PNG", optimize=True)
    return buf.getvalue()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="only compare with the committed icon.png files")
    args = ap.parse_args()
    rc = 0
    for rel, draw in ICONS.items():
        img = draw()
        problems = check_rules(rel, img)
        for p in problems:
            print(f"FAIL  {p}")
        if problems:
            rc = 1
            continue
        path = SDK / rel / "icon.png"
        data = png_bytes(img)
        if args.check:
            same = path.is_file() and Image.open(path).convert("L").tobytes() == img.tobytes()
            print(f"{'ok   ' if same else 'STALE'} {path.relative_to(SDK).as_posix()}")
            rc |= 0 if same else 1
        else:
            path.write_bytes(data)
            print(f"wrote {path.relative_to(SDK).as_posix()} ({len(data)} B)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
