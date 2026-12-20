#!/usr/bin/env python3
"""Vendor the official Read Pico drivers into fangcunos/components/vendor, byte for byte.

    python tools/vendor_sync.py sync   [--source ../firmware]
    python tools/vendor_sync.py verify

sync    Copies the listed components from <source>/components and writes VENDOR.lock
        (upstream URL, commit, SHA-256 and size of every file). Refuses to run when the
        source checkout has local changes. Never writes into <source>.
verify  Recomputes every hash and compares with VENDOR.lock. Extra, missing or changed
        files all fail.

Standard library only; Python 3.10+.
"""

from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

COMPONENTS = [
    "read_pico",
    "read_pico_pmu",
    "epdiy",
    "e0470_epaper_waveform",
    "continuous_du",
    "cst836u",
    "sc7a20h",
    "fca9555",
    "sy7636a",
    "pwm_audio",
]

SKIP_DIRS = {"build", ".git", "__pycache__"}

ROOT = Path(__file__).resolve().parent.parent  # fangcunos/
VENDOR = ROOT / "components" / "vendor"
LOCK = VENDOR / "VENDOR.lock"


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()


def git(source: Path, *args: str) -> str:
    out = subprocess.run(
        ["git", "-C", str(source), *args],
        check=True, capture_output=True, text=True, encoding="utf-8",
    )
    return out.stdout.strip()


def walk_files(base: Path) -> list[Path]:
    """All files under base, skipping build artefacts, sorted by POSIX relative path."""
    files = []
    for p in base.rglob("*"):
        if not p.is_file():
            continue
        if any(part in SKIP_DIRS for part in p.relative_to(base).parts[:-1]):
            continue
        files.append(p)
    return sorted(files, key=lambda p: p.relative_to(base).as_posix())


def vendor_files() -> dict[str, dict]:
    """Hash every vendored file (VENDOR.lock itself excluded)."""
    result: dict[str, dict] = {}
    if not VENDOR.is_dir():
        return result
    for p in walk_files(VENDOR):
        rel = p.relative_to(VENDOR).as_posix()
        if rel == LOCK.name:
            continue
        result[rel] = {"sha256": sha256(p), "size": p.stat().st_size}
    return result


def cmd_sync(source: Path) -> int:
    source = source.resolve()
    src_components = source / "components"
    if not src_components.is_dir():
        print(f"ERROR: {src_components} not found", file=sys.stderr)
        return 2
    try:
        dirty = git(source, "status", "--porcelain")
        commit = git(source, "rev-parse", "HEAD")
        upstream = git(source, "remote", "get-url", "origin")
    except (subprocess.CalledProcessError, FileNotFoundError) as e:
        print(f"ERROR: {source} is not a usable git checkout: {e}", file=sys.stderr)
        return 2
    if dirty:
        print("ERROR: source checkout has local changes; refusing to vendor from it:", file=sys.stderr)
        print(dirty, file=sys.stderr)
        return 2

    for name in COMPONENTS:
        if not (src_components / name).is_dir():
            print(f"ERROR: component {name} missing in {src_components}", file=sys.stderr)
            return 2

    VENDOR.mkdir(parents=True, exist_ok=True)
    for name in COMPONENTS:
        dst = VENDOR / name
        if dst.exists():
            shutil.rmtree(dst)
        src = src_components / name
        for p in walk_files(src):
            target = dst / p.relative_to(src)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(p, target)  # bytes only; no newline translation

    # The copy must equal the source, file for file.
    for name in COMPONENTS:
        src, dst = src_components / name, VENDOR / name
        src_set = {p.relative_to(src).as_posix() for p in walk_files(src)}
        dst_set = {p.relative_to(dst).as_posix() for p in walk_files(dst)}
        if src_set != dst_set:
            print(f"ERROR: file set mismatch after copying {name}", file=sys.stderr)
            return 2
        for rel in src_set:
            if sha256(src / rel) != sha256(dst / rel):
                print(f"ERROR: content mismatch after copying {name}/{rel}", file=sys.stderr)
                return 2

    files = vendor_files()
    lock = {
        "upstream": upstream,
        "commit": commit,
        "synced_at": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "components": COMPONENTS,
        "files": dict(sorted(files.items())),
    }
    LOCK.write_text(json.dumps(lock, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    print(f"synced {len(COMPONENTS)} components, {len(files)} files, from {upstream} @ {commit[:12]}")
    return 0


def verify() -> list[str]:
    """Return a list of problems; empty means the vendored tree matches VENDOR.lock."""
    if not LOCK.is_file():
        return [f"{LOCK} missing (run: python tools/vendor_sync.py sync)"]
    lock = json.loads(LOCK.read_text(encoding="utf-8"))
    locked: dict[str, dict] = lock.get("files", {})
    actual = vendor_files()
    problems = []
    for rel in sorted(set(locked) - set(actual)):
        problems.append(f"missing: {rel}")
    for rel in sorted(set(actual) - set(locked)):
        problems.append(f"extra (not in lock): {rel}")
    for rel in sorted(set(locked) & set(actual)):
        if locked[rel]["sha256"] != actual[rel]["sha256"]:
            problems.append(f"modified: {rel}")
    if sorted(lock.get("components", [])) != sorted(COMPONENTS):
        problems.append("component list in lock differs from tools/vendor_sync.py")
    for name in COMPONENTS:
        if not (VENDOR / name).is_dir():
            problems.append(f"component directory missing: {name}")
    return problems


def cmd_verify() -> int:
    problems = verify()
    if problems:
        for p in problems:
            print(f"FAIL  {p}")
        print(f"vendor verify: {len(problems)} problem(s)")
        return 1
    lock = json.loads(LOCK.read_text(encoding="utf-8"))
    print(f"vendor verify: OK ({len(lock['files'])} files @ {lock['commit'][:12]})")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("sync")
    s.add_argument("--source", default=str(ROOT.parent / "firmware"))
    sub.add_parser("verify")
    args = ap.parse_args()
    if args.cmd == "sync":
        return cmd_sync(Path(args.source))
    return cmd_verify()


if __name__ == "__main__":
    sys.exit(main())
