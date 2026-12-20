#!/usr/bin/env python3
"""List the undefined symbols of a FangCunOS app ELF and check them against the whitelist.

    python sdk/tools/fc_check_syms.py build/hello.app.elf [--csv components/fc_api/api_symbols.csv]

Every undefined (imported) symbol must be on the list in api_symbols.csv; the
FangCunOS loader resolves nothing else. Prints each import as "ok" or "MISSING",
exits 1 when anything is missing (the device would refuse the app with
"缺少接口 <name>"). Weak undefined symbols are listed but not required.

Pure Python ELF32 reader (little endian), standard library only; Python 3.10+.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

SDK = Path(__file__).resolve().parent.parent
# The FangCunOS tree, or the copy at the top of the SDK release (sdk/tools/gen_sdk.py)
DEFAULT_CSV = (SDK / "api_symbols.csv") if (SDK / "api_symbols.csv").is_file() \
    else SDK.parent / "components" / "fc_api" / "api_symbols.csv"

SHT_SYMTAB = 2
SHT_DYNSYM = 11
SHN_UNDEF = 0
STB_WEAK = 2


def whitelist(csv: Path) -> set[str]:
    names = set()
    for raw in csv.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = [p.strip() for p in line.split(",")]
        if len(parts) >= 2 and parts[0] == "+":
            names.add(parts[1])
    return names


def undefined_symbols(path: Path) -> dict[str, bool]:
    """name -> weak, for every undefined symbol in .dynsym and .symtab."""
    data = path.read_bytes()
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError(f"{path}: not a 32-bit little-endian ELF file")
    (e_shoff,) = struct.unpack_from("<I", data, 0x20)
    e_shentsize, e_shnum = struct.unpack_from("<HH", data, 0x2E)
    sections = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        name, typ, flags, addr, offset, size, link, info, align, entsize = struct.unpack_from("<10I", data, off)
        sections.append((typ, offset, size, link, entsize))
    found: dict[str, bool] = {}
    for typ, offset, size, link, entsize in sections:
        if typ not in (SHT_SYMTAB, SHT_DYNSYM) or entsize == 0:
            continue
        str_off = sections[link][1]
        for k in range(1, size // entsize):  # entry 0 is the null symbol
            st_name, st_value, st_size, st_info, st_other, st_shndx = struct.unpack_from(
                "<IIIBBH", data, offset + k * entsize)
            if st_shndx != SHN_UNDEF or st_name == 0:
                continue
            end = data.index(b"\0", str_off + st_name)
            name = data[str_off + st_name:end].decode("ascii", "replace")
            weak = (st_info >> 4) == STB_WEAK
            found[name] = found.get(name, True) and weak
    return found


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("elf", type=Path)
    ap.add_argument("--csv", type=Path, default=DEFAULT_CSV)
    ap.add_argument("--quiet", action="store_true", help="print only problems and the summary")
    args = ap.parse_args()
    try:
        allowed = whitelist(args.csv)
        imports = undefined_symbols(args.elf)
    except (OSError, ValueError) as e:
        print(f"FAIL  {e}")
        return 2
    missing = []
    for name in sorted(imports):
        weak = imports[name]
        if name in allowed:
            if not args.quiet:
                print(f"ok       {name}")
        elif weak:
            print(f"weak     {name} (not on the list; resolves to NULL)")
        else:
            missing.append(name)
            print(f"MISSING  {name}")
    print(f"{args.elf.name}: {len(imports)} imports, {len(missing)} not on the list"
          + (f": {', '.join(missing)}" if missing else ""))
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
