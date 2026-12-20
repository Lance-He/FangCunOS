#!/usr/bin/env python3
"""Build and run FangCunOS host-side unit tests.

Every components/<name>/test_host/host_test.json (and apps_builtin/<name>/...) describes one test program:

    {
      "name": "fc_core",
      "sources": ["../src/fc_mq.c", "fc_mq_test.c", "host_main.c"],
      "include_dirs": ["../include", "../src"],
      "defines": ["FC_HOST=1"],
      "libs": ["pthread"]
    }

Paths are relative to the test_host directory. components/fc_test/include is always
on the include path. Sources must not include ESP-IDF or FreeRTOS headers.

Compiler: $FANGCUN_HOST_CC, else gcc on PATH, else the WinLibs install this project
was developed with. Exit code 0 only if every program built, ran, exited 0 and
printed "TESTS run=N failed=0" with N > 0.

Usage: run_host_tests.py [--root FANGCUN_DIR] [--only NAME] [--keep] [--list]
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

FALLBACK_CC = [r"D:\Tools\winlibs-gcc16.2-msvcrt\mingw64\bin\gcc.exe"]
CFLAGS = ["-std=gnu17", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-pthread"]
RUN_TIMEOUT_S = 120


def find_cc() -> str | None:
    env = os.environ.get("FANGCUN_HOST_CC")
    if env:
        return env if (shutil.which(env) or Path(env).is_file()) else None
    for name in ("gcc", "cc", "clang"):
        found = shutil.which(name)
        if found:
            return found
    for path in FALLBACK_CC:
        if Path(path).is_file():
            return path
    return None


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    ap.add_argument("--only", help="run only the test program with this name")
    ap.add_argument("--keep", action="store_true", help="keep the build directory")
    ap.add_argument("--list", action="store_true", help="list test programs and exit")
    args = ap.parse_args()

    root = Path(args.root).resolve()
    configs = sorted((root / "components").glob("*/test_host/host_test.json"))
    configs += sorted((root / "apps_builtin").glob("*/test_host/host_test.json"))
    if args.list:
        for cfg in configs:
            print(json.loads(cfg.read_text(encoding="utf-8"))["name"], cfg.relative_to(root).as_posix())
        return 0
    if not configs:
        print("FAIL  no components/*/test_host/host_test.json found")
        return 1

    cc = find_cc()
    if cc is None:
        print("FAIL  no host C compiler (set FANGCUN_HOST_CC)")
        return 1
    print(f"host tests  root={root}  cc={cc}")

    # The compiler's own DLLs (winpthread etc.) must be findable when the test runs.
    env = dict(os.environ)
    env["PATH"] = str(Path(cc).resolve().parent) + os.pathsep + env.get("PATH", "")

    build = Path(tempfile.mkdtemp(prefix="fangcun_host_"))
    failed = 0
    ran = 0
    try:
        for cfg_path in configs:
            cfg = json.loads(cfg_path.read_text(encoding="utf-8"))
            name = cfg["name"]
            if args.only and args.only != name:
                continue
            ran += 1
            base = cfg_path.parent
            sources = [str((base / s).resolve()) for s in cfg["sources"]]
            missing = [s for s in sources if not Path(s).is_file()]
            if missing:
                print(f"FAIL  {name}: missing sources {missing}")
                failed += 1
                continue
            incs = [str((root / "components" / "fc_test" / "include").resolve())]
            incs += [str((base / d).resolve()) for d in cfg.get("include_dirs", [])]
            exe = build / (name + (".exe" if os.name == "nt" else ""))
            cmd = [cc, *CFLAGS, *cfg.get("cflags", [])]
            cmd += [f"-D{d}" for d in cfg.get("defines", [])]
            cmd += [f"-I{d}" for d in incs]
            cmd += sources + ["-o", str(exe)]
            cmd += [f"-l{lib}" for lib in cfg.get("libs", [])]
            cp = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if cp.returncode != 0:
                print(f"FAIL  {name}: build failed\n{cp.stdout}{cp.stderr}")
                failed += 1
                continue
            try:
                rp = subprocess.run([str(exe)], capture_output=True, text=True, env=env,
                                    timeout=RUN_TIMEOUT_S, errors="replace")
            except subprocess.TimeoutExpired as e:
                out = e.stdout.decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
                print(out, end="")
                print(f"FAIL  {name}: timed out after {RUN_TIMEOUT_S} s")
                failed += 1
                continue
            print(rp.stdout, end="")
            if rp.stderr:
                print(rp.stderr, end="")
            m = re.search(r"^TESTS run=(\d+) failed=(\d+)\s*$", rp.stdout, re.MULTILINE)
            if rp.returncode != 0 or not m or int(m.group(1)) == 0 or int(m.group(2)) != 0:
                print(f"FAIL  {name}: exit code {rp.returncode}, summary {m.group(0).strip() if m else 'missing'}")
                failed += 1
            else:
                print(f"PASS  {name}: {m.group(1)} cases")
    finally:
        if args.keep:
            print(f"build dir kept: {build}")
        else:
            shutil.rmtree(build, ignore_errors=True)

    if ran == 0:
        print("FAIL  no test program matched")
        return 1
    print(f"host tests: {ran - failed} of {ran} programs passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
