#!/usr/bin/env python3
"""Collect what an app developer needs into one SDK release (M5 spec §7).

    python sdk/tools/gen_sdk.py            write sdk/dist/fangcun-sdk-<api>/ and sdk/dist/fangcun-sdk-<api>.zip
    python sdk/tools/gen_sdk.py --check    exit 1 if the release on disk differs from the sources

<api> is the app interface version from fc_api.h (FC_API_VERSION_MAJOR.MINOR). Contents:

    include/        fc_api.h, fc_ui.h (the contract headers, unchanged)
    cmake/          fc_app.cmake, sdkconfig.app.defaults, and elf_loader.cmake with its
                    Apache-2.0 license (copied from espressif/elf_loader in managed_components)
    tools/          fc_pack.py, fc_check_syms.py, fc_install.py, gen_icons.py
    fc_app_stub/    the link-only component apps list in PRIV_REQUIRES
    examples/       every example app (sources, app.json, icon.png; no build/)
    README.md       sdk/README.md
    api_symbols.csv the symbol whitelist of this interface version
    VERSION         "api <api>" and the FangCunOS version the release was made from

The tools and CMake files work in both layouts: inside the FangCunOS tree and in the
release (they look for include/, api_symbols.csv and cmake/elf_loader.cmake next to
themselves first). The zip has fixed timestamps, so the same sources give the same
bytes. Standard library only; Python 3.10+.
"""
from __future__ import annotations

import argparse
import filecmp
import io
import re
import shutil
import sys
import tempfile
import zipfile
from pathlib import Path

SDK = Path(__file__).resolve().parent.parent
FANGCUNOS = SDK.parent
DIST = SDK / "dist"
FC_API_H = FANGCUNOS / "components" / "fc_api" / "include" / "fc_api.h"
FC_UI_H = FANGCUNOS / "components" / "fc_ui" / "include" / "fc_ui.h"
API_CSV = FANGCUNOS / "components" / "fc_api" / "api_symbols.csv"
ELF_LOADER = FANGCUNOS / "managed_components" / "espressif__elf_loader"
TOOLS = ["fc_pack.py", "fc_check_syms.py", "fc_install.py", "gen_icons.py"]
SKIP_DIRS = {"build", "__pycache__", ".cache", "managed_components"}
SKIP_FILES = {"sdkconfig", "sdkconfig.old", "dependencies.lock"}
ZIP_TIME = (2026, 1, 1, 0, 0, 0)


def api_version() -> str:
    text = FC_API_H.read_text(encoding="utf-8")
    major = re.search(r"#define\s+FC_API_VERSION_MAJOR\s+(\d+)", text)
    minor = re.search(r"#define\s+FC_API_VERSION_MINOR\s+(\d+)", text)
    if not major or not minor:
        raise SystemExit(f"{FC_API_H}: FC_API_VERSION_MAJOR / MINOR not found")
    return f"{major.group(1)}.{minor.group(1)}"


def fangcun_version() -> str:
    m = re.search(r'set\(\s*PROJECT_VER\s+"([^"]+)"', (FANGCUNOS / "CMakeLists.txt").read_text(encoding="utf-8"))
    return m.group(1) if m else "?"


def csv_version() -> str:
    m = re.search(r"^#\s*api_version,(\S+)", API_CSV.read_text(encoding="utf-8"), re.M)
    return m.group(1) if m else "?"


def copy_tree(src: Path, dest: Path) -> None:
    for p in sorted(src.rglob("*")):
        rel = p.relative_to(src)
        if any(part in SKIP_DIRS for part in rel.parts) or p.name in SKIP_FILES or p.suffix == ".pyc":
            continue
        if p.is_file():
            (dest / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(p, dest / rel)


def build(out: Path) -> None:
    """Write the release directory `out` (must not exist)."""
    api = api_version()
    if csv_version() != api:
        raise SystemExit(f"api_symbols.csv says {csv_version()}, fc_api.h says {api}: regenerate the symbol table first")
    if not (ELF_LOADER / "elf_loader.cmake").is_file():
        raise SystemExit(f"{ELF_LOADER} is missing: build FangCunOS once so the component manager fetches it")
    out.mkdir(parents=True)
    (out / "include").mkdir()
    shutil.copyfile(FC_API_H, out / "include" / "fc_api.h")
    shutil.copyfile(FC_UI_H, out / "include" / "fc_ui.h")
    copy_tree(SDK / "cmake", out / "cmake")
    shutil.copyfile(ELF_LOADER / "elf_loader.cmake", out / "cmake" / "elf_loader.cmake")
    shutil.copyfile(ELF_LOADER / "license.txt", out / "cmake" / "elf_loader.LICENSE.txt")
    (out / "tools").mkdir()
    for t in TOOLS:
        shutil.copyfile(SDK / "tools" / t, out / "tools" / t)
    copy_tree(SDK / "fc_app_stub", out / "fc_app_stub")
    copy_tree(SDK / "examples", out / "examples")
    shutil.copyfile(SDK / "README.md", out / "README.md")
    shutil.copyfile(API_CSV, out / "api_symbols.csv")
    (out / "VERSION").write_text(f"api {api}\nfangcunos {fangcun_version()}\n", encoding="utf-8", newline="\n")


def zip_bytes(root: Path) -> bytes:
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for p in sorted(root.rglob("*")):
            if p.is_file():
                info = zipfile.ZipInfo(f"{root.name}/{p.relative_to(root).as_posix()}", ZIP_TIME)
                info.compress_type = zipfile.ZIP_DEFLATED
                info.external_attr = 0o644 << 16
                z.writestr(info, p.read_bytes())
    return buf.getvalue()


def files_of(root: Path) -> set[str]:
    return {p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file()}


def diff(a: Path, b: Path) -> list[str]:
    fa, fb = files_of(a), files_of(b)
    out = [f"missing  {f}" for f in sorted(fa - fb)] + [f"extra    {f}" for f in sorted(fb - fa)]
    out += [f"changed  {f}" for f in sorted(fa & fb) if not filecmp.cmp(a / f, b / f, shallow=False)]
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="compare the release on disk with the sources; exit 1 if stale")
    args = ap.parse_args()
    name = f"fangcun-sdk-{api_version()}"
    dest, dest_zip = DIST / name, DIST / f"{name}.zip"
    with tempfile.TemporaryDirectory(prefix="gen_sdk_") as tmp:
        fresh = Path(tmp) / name
        build(fresh)
        data = zip_bytes(fresh)
        if args.check:
            problems = diff(fresh, dest) if dest.is_dir() else [f"missing  {dest}"]
            if not dest_zip.is_file():
                problems.append(f"missing  {dest_zip.name}")
            elif dest_zip.read_bytes() != data:
                problems.append(f"changed  {dest_zip.name}")
            for p in problems:
                print(p)
            print(f"{'STALE' if problems else 'ok   '} {dest.relative_to(SDK).as_posix()}"
                  + (" (run python sdk/tools/gen_sdk.py)" if problems else ""))
            return 1 if problems else 0
        if dest.exists():
            shutil.rmtree(dest)
        DIST.mkdir(exist_ok=True)
        shutil.copytree(fresh, dest)
        dest_zip.write_bytes(data)
    n = len(files_of(dest))
    print(f"wrote {dest.relative_to(SDK).as_posix()}/ ({n} files) and {dest_zip.name} ({len(data)} B)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
