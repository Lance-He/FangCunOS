#!/usr/bin/env python3
"""Package a FangCunOS app for the TF card (docs/03_design/M2_实施规格.md §7).

    python sdk/tools/fc_pack.py --app examples/hello --elf examples/hello/build/hello.app.elf --out <dir>

Reads <app>/app.json (id, name, version, optional stack_kb, heap_kb, author,
description) and <app>/icon.png, and writes

    <out>/<id>/manifest.json   manifest 1; api and target filled in; elf_size, elf_crc32;
                               "icon": {"file": "icon.g4", "size": 96, "crc32": ...}
    <out>/<id>/app.elf         the ELF, byte for byte
    <out>/<id>/icon.g4         96 x 96, 2 pixels per byte (even x in the low nibble),
                               every pixel one of the grays 0 / 5 / 10 / 15

The icon is required and must be exactly 96 x 96 (M2.1 spec §3, sdk/README.md
"图标规范"); it is never scaled. Transparent pixels become white; each pixel goes
to the nearest of the four grays, with a warning when more than 5% of the pixels
were more than one gray level away from all four (the image was not drawn for
four grays). --allow-missing-icon packs without one (tests of the default icon
only): no icon.g4, no "icon" in the manifest.

Copy <out>/<id>/ to /FangCun/apps/<id>/ on the card. The icon needs Pillow.
Standard library otherwise; Python 3.10+.
"""
from __future__ import annotations

import argparse
import binascii
import json
import re
import shutil
import sys
from pathlib import Path

SDK = Path(__file__).resolve().parent.parent
# The FangCunOS tree, or include/ in the SDK release (sdk/tools/gen_sdk.py)
FC_API_H = (SDK / "include" / "fc_api.h") if (SDK / "include" / "fc_api.h").is_file() \
    else SDK.parent / "components" / "fc_api" / "include" / "fc_api.h"

ICON_SIZE = 96
ICON_BYTES = ICON_SIZE * ICON_SIZE // 2
ICON_LEVELS = (0, 5, 10, 15)
ICON_OFF_WARN = 0.05   # share of pixels more than 1 level away from the four grays
ICON_RULES = ("FangCunOS apps need icon.png: exactly 96 x 96 px, grays 0/5/10/15 on white, black lines "
              "at least 4 px, subject inside the middle 80 x 80 (sdk/README.md, 图标规范)")
ID_RE = re.compile(r"^[a-z0-9._-]{3,64}$")


def api_version() -> str:
    text = FC_API_H.read_text(encoding="utf-8")
    major = re.search(r"#define\s+FC_API_VERSION_MAJOR\s+(\d+)", text)
    minor = re.search(r"#define\s+FC_API_VERSION_MINOR\s+(\d+)", text)
    if not major or not minor:
        raise ValueError(f"{FC_API_H}: FC_API_VERSION_MAJOR / MINOR not found")
    return f"{major.group(1)}.{minor.group(1)}"


def quantize_level(level16: int) -> tuple[int, int]:
    """(nearest of 0/5/10/15, distance in 16-level steps) for a 0..15 gray."""
    best = min(ICON_LEVELS, key=lambda v: (abs(v - level16), v))
    return best, abs(best - level16)


def icon_g4(png: Path) -> tuple[bytes, float]:
    """icon.g4 bytes and the share of pixels that were far from the four grays."""
    try:
        from PIL import Image
    except ImportError as e:  # pragma: no cover
        raise ValueError("icon.png needs Pillow (pip install pillow)") from e
    img = Image.open(png)
    if img.size != (ICON_SIZE, ICON_SIZE):
        raise ValueError(f"{png}: {img.size[0]} x {img.size[1]} px, must be exactly 96 x 96 "
                         f"(icons are not scaled). {ICON_RULES}")
    img = img.convert("RGBA")
    # Transparent pixels become white paper.
    bg = Image.new("RGBA", img.size, (255, 255, 255, 255))
    img = Image.alpha_composite(bg, img).convert("L")
    px = img.load()
    out = bytearray(ICON_BYTES)
    far = 0
    for y in range(ICON_SIZE):
        for x in range(ICON_SIZE):
            g16 = (px[x, y] * 15 + 127) // 255  # 0 black .. 15 white
            g, dist = quantize_level(g16)
            if dist > 1:
                far += 1
            i = y * (ICON_SIZE // 2) + x // 2
            out[i] |= g if x % 2 == 0 else g << 4
    return bytes(out), far / (ICON_SIZE * ICON_SIZE)


def check_app_json(meta: dict) -> None:
    if not isinstance(meta.get("id"), str) or not ID_RE.match(meta["id"]):
        raise ValueError("app.json: id must be 3-64 characters of a-z 0-9 . _ -")
    name = meta.get("name")
    ok_name = isinstance(name, str) or (isinstance(name, dict) and name and
                                        all(k in ("zh", "en") and isinstance(v, str) for k, v in name.items()))
    if not ok_name:
        raise ValueError('app.json: name must be a string or {"zh": "...", "en": "..."}')
    if not isinstance(meta.get("version"), str) or not 0 < len(meta["version"]) <= 23:
        raise ValueError("app.json: version must be a string of at most 23 characters")
    for key, lo, hi in (("stack_kb", 4, 32), ("heap_kb", 16, 3072)):
        if key in meta and (not isinstance(meta[key], int) or not lo <= meta[key] <= hi):
            raise ValueError(f"app.json: {key} must be an integer in {lo}..{hi}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--app", type=Path, required=True, help="app directory with app.json (and icon.png)")
    ap.add_argument("--elf", type=Path, required=True, help="the built <name>.app.elf")
    ap.add_argument("--out", type=Path, required=True, help="output directory; <id>/ is created inside")
    ap.add_argument("--allow-missing-icon", action="store_true",
                    help="tests only: pack without icon.png (the desktop then draws its default icon)")
    args = ap.parse_args()
    try:
        meta = json.loads((args.app / "app.json").read_text(encoding="utf-8"))
        check_app_json(meta)
        elf = args.elf.read_bytes()
        if elf[:4] != b"\x7fELF":
            raise ValueError(f"{args.elf}: not an ELF file")
        if len(elf) > 2 * 1024 * 1024:
            raise ValueError(f"{args.elf}: larger than 2 MB, FangCunOS will not load it")
        manifest = {
            "manifest": 1,
            "id": meta["id"],
            "name": meta["name"],
            "version": meta["version"],
            "target": "read_pico",
            "api": api_version(),
            "entry": "app.elf",
            "elf_size": len(elf),
            "elf_crc32": f"{binascii.crc32(elf) & 0xFFFFFFFF:08X}",
            "stack_kb": meta.get("stack_kb", 8),
            "heap_kb": meta.get("heap_kb", 512),
        }
        for key in ("author", "description"):
            if key in meta:
                manifest[key] = meta[key]
        icon_png = args.app / "icon.png"
        icon = None
        if icon_png.is_file():
            icon, far = icon_g4(icon_png)
            if far > ICON_OFF_WARN:
                print(f"WARN  {icon_png}: {far:.0%} of the pixels are not near 0/5/10/15; "
                      "the icon was not drawn for four grays and will look different on the device")
            manifest["icon"] = {"file": "icon.g4", "size": ICON_SIZE,
                                "crc32": f"{binascii.crc32(icon) & 0xFFFFFFFF:08X}"}
        elif args.allow_missing_icon:
            print(f"WARN  {icon_png} missing: packed without an icon (--allow-missing-icon); "
                  "the desktop shows the default icon")
        else:
            raise ValueError(f"{icon_png} missing. {ICON_RULES}. "
                             "--allow-missing-icon exists for tests only")
    except (OSError, ValueError, json.JSONDecodeError) as e:
        print(f"FAIL  {e}")
        return 1

    dest = args.out / meta["id"]
    if dest.exists():
        shutil.rmtree(dest)
    dest.mkdir(parents=True)
    (dest / "manifest.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n",
                                        encoding="utf-8", newline="\n")
    (dest / "app.elf").write_bytes(elf)
    if icon is not None:
        (dest / "icon.g4").write_bytes(icon)
    print(f"packed {meta['id']} {meta['version']}: app.elf {len(elf)} B crc32 {manifest['elf_crc32']}"
          f"{', icon.g4' if icon is not None else ''} -> {dest}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
