#!/usr/bin/env python3
"""FangCunOS red-line scan (docs/03_design/M0_实施规格.md, section 5.4).

    python tools/check_redlines.py [--root <fangcunos dir>] [--firmware <official checkout>]

Runs every check and prints one PASS / FAIL / WARN line per finding. Exit status is
non-zero when anything FAILs. WARN never fails the run.

  1. vendor tree matches VENDOR.lock          (reuses tools/vendor_sync.py verify())
  2. ../firmware HEAD equals the lock commit  (mismatch = WARN); archive is clean
  3. forbidden identifiers (spec 2.3) outside fc_guard / vendor / build dirs
  4. epd_set_vcom only in main/app_main.c, at most one line
  5. fc_guard consistency with the vendored sources, all values parsed from C:
     board default VCOM, FCA9555 direction values, PMU whitelist, --wrap list,
     wrapper signatures vs the official prototypes
  6. sdkconfig.defaults: PSRAM temperature tuning off; no secure boot / flash encryption;
     the M4 rollback-drill switch (CONFIG_FANGCUN_TEST_CRASH_ON_OTA_SLOT) off
  7. partitions_16M.csv is the M4 design table (docs/03_design/M4_FCLink_设计.md section 3):
     the official rows unchanged and first, then exactly otadata / ota_0 / ota_1 / coredump.
     The official table stays the migration source: tools/partitions_16M_old.bin (what
     migrate_partitions.ps1 requires on the device) must hold exactly the official rows.
  8. no vcom_setup.* file (and no main/factory/) anywhere under fangcunos/
  9. layering: only fc_hal / fc_guard see the vendored drivers (all components and apps_builtin/)
 10. app API (M2 spec 10): api_symbols.csv vs fc_api_symbols.c and the headers, no forbidden
     names on the whitelist, elf_loader symbol tables off, apps_builtin/ without fc_hal headers,
     fc_hal public declarations = M1 + fc_hal_display_blit
 11. NVS never erased (no nvs_flash_erase*), no credential (pass / password / secret / psk /
     token) among the arguments of ESP_LOG* / fc_evlog / fc_app_log (M2.2 spec 2, 6; M4 design 6)
 12. fc_link includes no vendor header and depends on no vendor component (M4 design 6)
 13. 0x8000 (partition table) is written only by tools/migrate_partitions.ps1: no other script
     passes 0x8000 (or a variable holding it) to write-flash / erase-region, and no C code
     passes it to a flash write / erase call (M4 design 3, 6)
 14. firmware size: every build*/fangcunos.bin is at most 3 MB, the OTA slot size (M4 design 3)

--root / --firmware exist so the checks can be exercised against a copy of the tree.
Read-only: never writes anywhere. Standard library only; Python 3.10+.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

SCRIPT = Path(__file__).resolve()
DEFAULT_ROOT = SCRIPT.parent.parent  # fangcunos/

# Spec 2.3. This file and components/fc_guard/ are the only places allowed to name them.
FORBIDDEN = [
    "read_pico_pmu_vcom_set",
    "PMU_CMD_VCOM_SET",
    "0x0511",
    "sy7636a_set_vldo",
    "sy7636a_set_discharge",
    "sy7636a_set_poweron_delay",
    "sy7636a_set_vcom_manual",
    "sy7636a_set_vcom",
    "read_pico_toggle_vcomctl",
    "fca9555_set_config",
    "fca9555_set_inversion",
    "__real_",
    # Gate review (2026-12-14): public entry points that reach the same hardware
    # without passing a --wrap interceptor. Until the HAL owns them (M1), no new
    # code may name them at all.
    "read_pico_i2c_bus",            # raw bus handle: PMU / PMIC frames by hand
    "i2c_master_bus_add_device",
    "i2c_master_get_bus_handle",
    "i2c_new_master_bus",
    "fca9555_init",
    "pmu_crc16_ccitt_false",        # needed to forge a PMU frame
    "read_pico_pmu_cmd",            # arbitrary PMU command code
    "read_pico_pmu_action",         # sends commands inside the driver object
    "sy7636a_init",                 # second PMIC handle with arbitrary rail config
    "sy7636a_get_config",           # pointer into the live PMIC config
    "read_pico_sy7636a",
    "read_pico_fca9555",
    "fca9555_set_output",           # could hold VCOM_EN high
    "read_pico_sd_format",          # FangCunOS never formats a card (M1 spec §2)
]

# M1 spec §2: the HAL is the one place that talks to the PMU, so it may name these
# two. Both still pass the gate: read_pico_pmu_cmd is filtered by the whitelist,
# read_pico_pmu_action only sends whitelisted ACTION_* commands.
HAL_SUBTREE = ("components", "fc_hal")
HAL_ALLOWED = {"read_pico_pmu_cmd", "read_pico_pmu_action"}
# Only these subtrees may include vendored driver headers or require vendored components.
VENDOR_USERS = [("components", "vendor"), ("components", "fc_guard"), HAL_SUBTREE]

# Spec 5.2, in table order.
WRAPPED = [
    "read_pico_pmu_vcom_set",
    "sy7636a_set_vldo",
    "sy7636a_set_discharge",
    "sy7636a_set_poweron_delay",
    "sy7636a_set_vcom_manual",
    "read_pico_toggle_vcomctl",
    "fca9555_set_inversion",
    "read_pico_pmu_cmd",
    "read_pico_pmu_vcom_get",
    "epd_set_vcom",
    "sy7636a_set_vcom",
    "fca9555_set_config",
    # M1 spec §4: one-time chip init, and entry points closed by fc_guard_seal().
    "sy7636a_init",
    "fca9555_init",
    "read_pico_i2c_bus",
    "read_pico_sy7636a",
    "read_pico_fca9555",
    "i2c_new_master_bus",
    "i2c_master_bus_add_device",
    "i2c_master_get_bus_handle",
]

# Wrapped symbols whose prototype lives in ESP-IDF, not in components/vendor.
WRAPPED_IDF = {"i2c_new_master_bus", "i2c_master_bus_add_device", "i2c_master_get_bus_handle"}
IDF_I2C_HEADER = "components/esp_driver_i2c/include/driver/i2c_master.h"

# Spec 5.2 PMU whitelist (enum names without the PMU_CMD_ prefix).
PMU_WHITELIST = [
    "PING", "GET_EXTENDED_INFO", "HOST_READY", "TIME_SYNC", "TIME_GET", "ALARM_SET",
    "ALARM_GET", "BATTERY_SAMPLE", "LED_SET", "LED_OVERRIDE_CLEAR", "ACTION_PREPARE",
    "ACTION_COMMIT", "ACTION_CANCEL", "SHUTDOWN_READY", "HOST_SOFT_SLEEP",
    "HOST_REQUEST_OFF", "HOST_REQUEST_RESET", "EVENTS_CLEAR_ALL", "CONFIG_GET",
    "VCOM_GET", "MAINT_GET_INFO",
]
# Spec 5.4 item 5: must never be whitelisted. Entries ending in "*" are prefixes.
PMU_MUST_DENY = [
    "VCOM_SET", "CONFIG_FACTORY_DEFAULT", "BATTERY_SET_PROFILE", "CONFIG_SET_*",
    "CLEAR_DIAGNOSTICS", "RTC_RAW",
]

SCAN_EXT = {
    # spec 5.4 item 3
    ".c", ".h", ".cpp", ".hpp", ".cmake", ".txt", ".py", ".yml", ".csv", ".md",
    # also scanned (stricter than the spec): assembly, linker scripts, other C++ spellings, PowerShell
    ".S", ".s", ".ld", ".cc", ".cxx", ".hh", ".inc", ".ps1",
}
SKIP_DIR_NAMES = {"build", "managed_components", ".git", "__pycache__"}
SKIP_SUBTREES = [("components", "vendor"), ("components", "fc_guard")]
SELF_REL = ("tools", "check_redlines.py")


# ---------------------------------------------------------------------------
# Reporting
# ---------------------------------------------------------------------------

@dataclass
class Report:
    fails: int = 0
    warns: int = 0
    passes: int = 0
    lines: list[str] = field(default_factory=list)

    def _out(self, tag: str, item: int, msg: str) -> None:
        line = f"{tag:<5} [{item}] {msg}"
        self.lines.append(line)
        print(line, flush=True)

    def ok(self, item: int, msg: str) -> None:
        self.passes += 1
        self._out("PASS", item, msg)

    def fail(self, item: int, msg: str) -> None:
        self.fails += 1
        self._out("FAIL", item, msg)

    def warn(self, item: int, msg: str) -> None:
        self.warns += 1
        self._out("WARN", item, msg)


# ---------------------------------------------------------------------------
# Small C helpers
# ---------------------------------------------------------------------------

_C_TOKEN_OR_COMMENT = re.compile(
    r'("(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\')|(/\*.*?\*/|//[^\n]*)',
    re.DOTALL,
)


def strip_c_comments(text: str) -> str:
    """Blank out comments, keeping string literals and line numbers intact."""
    def repl(m: re.Match) -> str:
        if m.group(1) is not None:
            return m.group(1)
        return re.sub(r"[^\n]", " ", m.group(2))
    return _C_TOKEN_OR_COMMENT.sub(repl, text)


def read_text(path: Path) -> str:
    return path.read_bytes().decode("utf-8", errors="replace")


def c_defines(text: str) -> dict[str, str]:
    """Object-like #defines of a C file (comments removed, continuations joined)."""
    text = strip_c_comments(text).replace("\\\r\n", " ").replace("\\\n", " ")
    out: dict[str, str] = {}
    for m in re.finditer(r"^[ \t]*#[ \t]*define[ \t]+([A-Za-z_]\w*)(\(?)(.*)$", text, re.MULTILINE):
        if m.group(2):  # function-like macro
            continue
        out[m.group(1)] = m.group(3).strip()
    return out


class CExprError(ValueError):
    pass


_TOK = re.compile(
    r"\s*(?:(0[xX][0-9A-Fa-f]+|0[0-7]*|[1-9]\d*)[uUlL]*(?![\w])|([A-Za-z_]\w*)|(<<|>>|[~!&|^+\-*/%()]))"
)
_CASTS = {
    "uint8_t": 0xFF, "uint16_t": 0xFFFF, "uint32_t": 0xFFFFFFFF,
    "unsigned": 0xFFFFFFFF, "int": None, "long": None, "int32_t": None,
}


def eval_c_expr(expr: str, defines: dict[str, str], _depth: int = 0) -> int:
    """Evaluate an integer constant expression: literals, other #defines, casts to
    the fixed-width unsigned types, unary ~ - + !, and | ^ & << >> + - * / %."""
    if _depth > 32:
        raise CExprError("macro recursion too deep")
    toks: list[tuple[str, str]] = []
    pos = 0
    expr = expr.strip()
    while pos < len(expr):
        m = _TOK.match(expr, pos)
        if not m or m.end() == pos:
            raise CExprError(f"cannot tokenise {expr[pos:]!r}")
        pos = m.end()
        if m.group(1) is not None:
            lit = m.group(1)
            toks.append(("num", str(int(lit, 16) if lit[:2].lower() == "0x" else int(lit, 8) if lit.startswith("0") and len(lit) > 1 else int(lit))))
        elif m.group(2) is not None:
            toks.append(("id", m.group(2)))
        else:
            toks.append(("op", m.group(3)))
        if pos < len(expr) and expr[pos:].strip() == "":
            break
    i = 0

    def peek(k: int = 0):
        return toks[i + k] if i + k < len(toks) else (None, None)

    def take():
        nonlocal i
        t = peek()
        if t[0] is None:
            raise CExprError(f"unexpected end of {expr!r}")
        i += 1
        return t

    def binary(next_fn, ops):
        def f():
            v = next_fn()
            while peek()[0] == "op" and peek()[1] in ops:
                op = take()[1]
                r = next_fn()
                if op == "|": v |= r
                elif op == "^": v ^= r
                elif op == "&": v &= r
                elif op == "<<": v <<= r
                elif op == ">>": v >>= r
                elif op == "+": v += r
                elif op == "-": v -= r
                elif op == "*": v *= r
                elif op == "/": v = int(v / r)
                elif op == "%": v %= r
            return v
        return f

    def unary() -> int:
        t = peek()
        if t == ("op", "(") and peek(1)[0] == "id" and peek(1)[1] in _CASTS and peek(2) == ("op", ")"):
            take(); mask = _CASTS[take()[1]]; take()
            v = unary()
            return v & mask if mask is not None else v
        if t[0] == "op" and t[1] in "~-+!":
            op = take()[1]
            v = unary()
            return {"~": ~v, "-": -v, "+": v, "!": int(not v)}[op]
        return primary()

    def primary() -> int:
        kind, val = take()
        if kind == "num":
            return int(val)
        if kind == "id":
            if val not in defines:
                raise CExprError(f"unknown identifier {val!r}")
            return eval_c_expr(defines[val], defines, _depth + 1)
        if (kind, val) == ("op", "("):
            v = expr_or()
            if take() != ("op", ")"):
                raise CExprError(f"missing ')' in {expr!r}")
            return v
        raise CExprError(f"unexpected {val!r} in {expr!r}")

    mul = binary(unary, {"*", "/", "%"})
    add = binary(mul, {"+", "-"})
    shift = binary(add, {"<<", ">>"})
    band = binary(shift, {"&"})
    bxor = binary(band, {"^"})
    expr_or = binary(bxor, {"|"})

    v = expr_or()
    if i != len(toks):
        raise CExprError(f"trailing tokens in {expr!r}")
    return v


def c_enum(text: str, enum_name: str) -> dict[str, int]:
    """name -> value for `enum <enum_name> { ... }` (explicit or implicit values)."""
    text = strip_c_comments(text)
    m = re.search(r"\benum\s+" + re.escape(enum_name) + r"\s*\{(.*?)\}", text, re.DOTALL)
    if not m:
        raise CExprError(f"enum {enum_name} not found")
    defines = c_defines(text)
    values: dict[str, int] = {}
    nxt = 0
    for item in m.group(1).split(","):
        item = item.strip()
        if not item:
            continue
        name, _, val = item.partition("=")
        name = name.strip()
        nxt = eval_c_expr(val, {**defines, **{k: str(v) for k, v in values.items()}}) if val.strip() else nxt
        values[name] = nxt
        nxt += 1
    return values


def function_body(text: str, name: str) -> str | None:
    """Body (between the outer braces) of the first definition of function `name`."""
    for m in re.finditer(r"\b" + re.escape(name) + r"\s*\([^;{]*\)\s*\{", text):
        depth, start = 0, m.end() - 1
        for j in range(start, len(text)):
            if text[j] == "{":
                depth += 1
            elif text[j] == "}":
                depth -= 1
                if depth == 0:
                    return text[start + 1:j]
    return None


def normalize_type(s: str) -> str:
    s = re.sub(r"\b(extern|static|inline)\b", " ", s)
    s = re.sub(r"\s*\*\s*", " * ", s)
    return " ".join(s.split()).replace(" *", "*")


def split_params(params: str) -> list[str]:
    params = " ".join(params.split())
    if params in ("", "void"):
        return ["void"]
    out = []
    for p in params.split(","):
        p = re.sub(r"\[[^\]]*\]$", "*", p.strip())  # T name[N] decays to T*
        toks = re.findall(r"\*|[A-Za-z_]\w*", p)
        words = [t for t in toks if t != "*"]
        if len(words) >= 2 and toks[-1] != "*":
            toks = toks[:-1]  # drop the parameter name
        out.append(normalize_type(" ".join(toks)))
    return out


def find_prototype(sym: str, headers: list[Path]) -> tuple[Path, str, list[str]] | None:
    pat = re.compile(r"(?:^|[;}\n])\s*([A-Za-z_][\w\s\*]*?)\b" + re.escape(sym) + r"\s*\(([^;{)]*)\)\s*;")
    for h in headers:
        text = strip_c_comments(read_text(h))
        m = pat.search(text)
        if m:
            return h, normalize_type(m.group(1)), split_params(m.group(2))
    return None


# ---------------------------------------------------------------------------
# Scanning
# ---------------------------------------------------------------------------

def _ident_re(word: str) -> re.Pattern:
    if word == "__real_":
        return re.compile(re.escape(word))
    if word.lower().startswith("0x"):
        digits = word[2:].lstrip("0") or "0"
        return re.compile(r"(?<![\w])0[xX]0*" + re.escape(digits) + r"[uUlL]*(?![\w])")
    # A leading underscore still counts (e.g. __wrap_<sym>); a trailing word char does not
    # (so sy7636a_set_vcom does not fire inside sy7636a_set_vcom_manual).
    return re.compile(r"(?<![A-Za-z0-9])" + re.escape(word) + r"(?![\w])")


FORBIDDEN_RE = [(w, _ident_re(w)) for w in FORBIDDEN]
EPD_SET_VCOM_RE = _ident_re("epd_set_vcom")


def scan_files(root: Path) -> list[Path]:
    files = []
    for p in sorted(root.rglob("*")):
        if not p.is_file() or p.suffix not in SCAN_EXT:
            continue
        rel = p.relative_to(root).parts
        if any(part in SKIP_DIR_NAMES or part.startswith("build_") for part in rel[:-1]):
            continue
        if any(rel[:len(s)] == s for s in SKIP_SUBTREES):
            continue
        if rel == SELF_REL:
            continue
        files.append(p)
    return files


# ---------------------------------------------------------------------------
# Checks
# ---------------------------------------------------------------------------

def check1_vendor(r: Report, root: Path) -> dict | None:
    sys.path.insert(0, str(SCRIPT.parent))
    sys.dont_write_bytecode = True  # read-only: no tools/__pycache__
    try:
        import vendor_sync  # noqa: E402  (tools/vendor_sync.py)
    except Exception as e:  # pragma: no cover
        r.fail(1, f"无法导入 tools/vendor_sync.py: {e}")
        return None
    finally:
        sys.path.pop(0)
    vendor_sync.ROOT = root
    vendor_sync.VENDOR = root / "components" / "vendor"
    vendor_sync.LOCK = vendor_sync.VENDOR / "VENDOR.lock"
    problems = vendor_sync.verify()
    for p in problems:
        r.fail(1, f"vendor: {p}")
    lock = None
    if vendor_sync.LOCK.is_file():
        import json
        lock = json.loads(vendor_sync.LOCK.read_text(encoding="utf-8"))
    if not problems:
        n = len(lock.get("files", {})) if lock else 0
        r.ok(1, f"components/vendor 与 VENDOR.lock 一致（{n} 个文件）")
    return lock


def _git(repo: Path, *args: str) -> str:
    out = subprocess.run(
        ["git", "--no-optional-locks", "-C", str(repo), *args],
        check=True, capture_output=True, text=True, encoding="utf-8", errors="replace",
    )
    return out.stdout.strip()


def check2_firmware(r: Report, firmware: Path, lock: dict | None) -> None:
    if not firmware.is_dir():
        r.warn(2, f"留档仓库 {firmware} 不存在，跳过")
        return
    try:
        head = _git(firmware, "rev-parse", "HEAD")
        dirty = _git(firmware, "status", "--porcelain")
    except (subprocess.CalledProcessError, FileNotFoundError) as e:
        r.warn(2, f"无法在 {firmware} 运行 git：{e}")
        return
    want = (lock or {}).get("commit")
    if not want:
        r.warn(2, "VENDOR.lock 不可用，无法比对 commit")
    elif head == want:
        r.ok(2, f"留档 HEAD 与 VENDOR.lock 一致（{head[:12]}）")
    else:
        r.warn(2, f"留档 HEAD {head[:12]} 与 VENDOR.lock commit {want[:12]} 不同（需要时重新 sync）")
    if dirty:
        r.fail(2, "留档仓库有本地改动（违反规则 2.1）：" + "; ".join(dirty.splitlines()[:5]))
    else:
        r.ok(2, "留档仓库无本地改动")


def check3_identifiers(r: Report, root: Path, files: list[Path]) -> None:
    hits = 0
    for p in files:
        rel = p.relative_to(root).as_posix()
        in_hal = p.relative_to(root).parts[:2] == HAL_SUBTREE
        for ln, line in enumerate(read_text(p).splitlines(), 1):
            for word, rx in FORBIDDEN_RE:
                if in_hal and word in HAL_ALLOWED:
                    continue
                if rx.search(line):
                    hits += 1
                    msg = f"{rel}:{ln}: 出现禁用标识符 {word}"
                    if p.suffix == ".md":
                        r.warn(3, msg + "（文档，仅告警）")
                    else:
                        r.fail(3, msg)
    if hits == 0:
        r.ok(3, f"规则 2.3 标识符扫描：{len(files)} 个文件，未发现")


def check4_epd_set_vcom(r: Report, root: Path, files: list[Path]) -> None:
    # M0: main/app_main.c. From M1 on the load lives in the HAL board module.
    hal_board = root / "components" / "fc_hal" / "fc_hal_board.c"
    app_main = hal_board if (root / "components" / "fc_hal").is_dir() else root / "main" / "app_main.c"
    where = app_main.relative_to(root).as_posix()
    bad = 0
    in_app: list[tuple[int, str]] = []
    for p in files:
        rel = p.relative_to(root).as_posix()
        for ln, line in enumerate(read_text(p).splitlines(), 1):
            if not EPD_SET_VCOM_RE.search(line):
                continue
            if p == app_main:
                in_app.append((ln, line))
            elif p.suffix == ".md":
                r.warn(4, f"{rel}:{ln}: 文档提到 epd_set_vcom（仅告警）")
            else:
                bad += 1
                r.fail(4, f"{rel}:{ln}: epd_set_vcom 只允许出现在 {where}")
    if len(in_app) > 1:
        bad += 1
        r.fail(4, "%s 有 %d 行出现 epd_set_vcom（上限 1）：行 %s"
               % (where, len(in_app), ", ".join(str(ln) for ln, _ in in_app)))
    if bad == 0:
        r.ok(4, f"epd_set_vcom 没有出现在 {where} 以外，且不超过 1 行")
    if not app_main.is_file():
        r.warn(4, f"{where} 不存在（对方可能还没写完），跳过开机装入流程的检查")
        return
    if not in_app:
        r.warn(4, f"{where} 里没有 epd_set_vcom：开机必须装入出厂 VCOM")
        return
    if len(in_app) == 1:
        ln, line = in_app[0]
        m = re.search(r"epd_set_vcom\s*\(\s*(?:\(\s*\w+\s*\)\s*)?([A-Za-z_]\w*)\s*\)", line)
        text = strip_c_comments(read_text(app_main))
        if m and re.search(r"read_pico_pmu_vcom_get\s*\(\s*&\s*" + re.escape(m.group(1)) + r"\s*\)", text):
            r.ok(4, f"{where}:{ln}: epd_set_vcom 的参数 {m.group(1)} 来自 read_pico_pmu_vcom_get()")
        else:
            r.warn(4, f"{where}:{ln}: 无法自动确认 epd_set_vcom 的参数来自 read_pico_pmu_vcom_get()，需人工审查")


def check5_consistency(r: Report, root: Path) -> None:
    guard = root / "components" / "fc_guard"
    vendor = root / "components" / "vendor"
    paths = {
        "guard_h": guard / "include" / "fc_guard.h",
        "guard_c": guard / "fc_guard.c",
        "guard_cmake": guard / "CMakeLists.txt",
        "init_c": vendor / "read_pico" / "read_pico_init.c",
        "board_c": vendor / "read_pico" / "read_pico_board.c",
        "proto_h": vendor / "read_pico_pmu" / "include" / "read_pico_pmu_protocol.h",
    }
    missing = [k for k, p in paths.items() if not p.is_file()]
    for k in missing:
        r.fail(5, f"缺少文件 {paths[k].relative_to(root).as_posix()}")
    if missing:
        return
    guard_h_def = c_defines(read_text(paths["guard_h"]))
    guard_c_text = read_text(paths["guard_c"])
    guard_c_def = {**guard_h_def, **c_defines(guard_c_text)}
    guard_c_nc = strip_c_comments(guard_c_text)

    # 5a. board default VCOM
    try:
        want = eval_c_expr(c_defines(read_text(paths["init_c"]))["READ_PICO_VCOM_MV"], {})
        have = eval_c_expr(guard_h_def["FC_GUARD_BOARD_DEFAULT_VCOM_MV"], guard_h_def)
        if want == have:
            r.ok(5, f"FC_GUARD_BOARD_DEFAULT_VCOM_MV = READ_PICO_VCOM_MV = {have}")
        else:
            r.fail(5, f"FC_GUARD_BOARD_DEFAULT_VCOM_MV={have}，但 read_pico_init.c 的 READ_PICO_VCOM_MV={want}")
    except (KeyError, CExprError) as e:
        r.fail(5, f"无法解析板级默认 VCOM：{e}")

    # 5b. FCA9555 direction values
    try:
        bdef = c_defines(read_text(paths["board_c"]))
        board_vals = {
            "PORT0": (0, eval_c_expr(bdef["IOE_CONFIG_PORT0"], bdef)),
            "PORT0_HOST_OFF": (0, eval_c_expr(bdef["IOE_CONFIG_PORT0_HOST_OFF"], bdef)),
            "PORT1": (1, eval_c_expr(bdef["IOE_CONFIG_PORT1"], bdef)),
            "PORT1_SLEEP": (1, eval_c_expr(bdef["IOE_CONFIG_PORT1_SLEEP"], bdef)),
        }
        expected = set(board_vals.values())
        for name, (_, v) in board_vals.items():
            if not 0 <= v <= 0xFF:
                raise CExprError(f"IOE_CONFIG_{name} 计算结果 {v} 不在 0..255")
        # Named constants in fc_guard.c, when present, must match one to one.
        for name, (_, v) in board_vals.items():
            gname = f"FC_GUARD_IOE_CFG_{name}"
            if gname in guard_c_def:
                gv = eval_c_expr(guard_c_def[gname], guard_c_def)
                if gv != v:
                    r.fail(5, f"fc_guard.c {gname}=0x{gv:02X}，但 read_pico_board.c IOE_CONFIG_{name}=0x{v:02X}")
        # The policy itself: (port, value) pairs accepted by fc_guard_ioe_config_allowed().
        body = function_body(guard_c_nc, "fc_guard_ioe_config_allowed")
        if body is None:
            raise CExprError("fc_guard.c 中找不到 fc_guard_ioe_config_allowed()")
        policy: set[tuple[int, int]] = set()
        for m in re.finditer(r"if\s*\(\s*port\s*==\s*([^)]+?)\s*\)\s*\{(.*?)\}", body, re.DOTALL):
            port = eval_c_expr(m.group(1), guard_c_def)
            for vm in re.finditer(r"value\s*==\s*([^|&;)]+)", m.group(2)):
                policy.add((port, eval_c_expr(vm.group(1), guard_c_def) & 0xFF))
        if not policy:
            raise CExprError("fc_guard_ioe_config_allowed() 的结构无法解析")
        fmt = lambda s: "{" + ", ".join(f"({p},0x{v:02X})" for p, v in sorted(s)) + "}"
        if policy == expected:
            r.ok(5, f"IOE 方向白名单 {fmt(policy)} 等于 read_pico_board.c 计算值")
        else:
            r.fail(5, f"IOE 方向白名单 {fmt(policy)} ≠ read_pico_board.c 计算值 {fmt(expected)}")
    except (KeyError, CExprError) as e:
        r.fail(5, f"无法比对 IOE 配置值：{e}")

    # 5c. PMU whitelist
    try:
        enum = c_enum(read_text(paths["proto_h"]), "pmu_command")
        by_value: dict[int, list[str]] = {}
        for n, v in enum.items():
            by_value.setdefault(v, []).append(n)
        m = re.search(r"k_pmu_allowed\s*\[\s*\]\s*=\s*\{(.*?)\}", guard_c_nc, re.DOTALL)
        if not m:
            raise CExprError("fc_guard.c 中找不到 k_pmu_allowed[]")
        entries = [e.strip() for e in m.group(1).split(",") if e.strip()]
        allowed: dict[int, str] = {}
        ok = True
        for e in entries:
            if e in enum:
                allowed[enum[e]] = e
            else:
                try:
                    v = eval_c_expr(e, guard_c_def)
                except CExprError:
                    r.fail(5, f"PMU 白名单项 {e} 在 read_pico_pmu_protocol.h 的 enum pmu_command 中不存在")
                    ok = False
                    continue
                allowed[v] = "/".join(by_value.get(v, [f"0x{v:04X}"]))
                if v not in by_value:
                    r.fail(5, f"PMU 白名单项 {e}（0x{v:04X}）不是 protocol.h 中定义的命令")
                    ok = False
        for pat in PMU_MUST_DENY:
            names = [n for n in enum if (n[len("PMU_CMD_"):].startswith(pat[:-1]) if pat.endswith("*")
                                          else n == "PMU_CMD_" + pat)]
            if not names:
                r.fail(5, f"protocol.h 中找不到 PMU_CMD_{pat}，无法确认它不在白名单里")
                ok = False
            for n in names:
                if enum[n] in allowed:
                    r.fail(5, f"PMU 白名单包含禁止的命令 {n}（0x{enum[n]:04X}）")
                    ok = False
        spec = {"PMU_CMD_" + n for n in PMU_WHITELIST}
        unknown_spec = sorted(n for n in spec if n not in enum)
        if unknown_spec:
            r.fail(5, "规格 5.2 的白名单命令在 protocol.h 中不存在：" + ", ".join(unknown_spec))
            ok = False
        have = set(allowed.values())
        if have != spec:
            extra, lack = sorted(have - spec), sorted(spec - have)
            r.fail(5, f"PMU 白名单与规格 5.2 不一致：多出 {extra or '无'}，缺少 {lack or '无'}")
            ok = False
        if ok:
            r.ok(5, f"PMU 白名单 {len(allowed)} 项都在 protocol.h 中，等于规格 5.2，且不含禁止命令")
    except CExprError as e:
        r.fail(5, f"无法比对 PMU 白名单：{e}")

    # 5d. --wrap list, wrapper definitions, self-test table, signatures
    cm = re.sub(r"#[^\n]*", "", read_text(paths["guard_cmake"]))
    m = re.search(r"set\s*\(\s*FC_GUARD_WRAPPED\s+([^)]*)\)", cm)
    if not m:
        r.fail(5, "fc_guard/CMakeLists.txt 中找不到 set(FC_GUARD_WRAPPED ...)")
    else:
        listed = m.group(1).split()
        dup = sorted({s for s in listed if listed.count(s) > 1})
        if dup:
            r.fail(5, f"--wrap 列表有重复：{dup}")
        if set(listed) == set(WRAPPED) and not dup:
            if re.search(r"foreach\s*\(\s*(\w+)\s+\$\{FC_GUARD_WRAPPED\}\s*\).*?-Wl,--wrap=\$\{\1\}", cm, re.DOTALL):
                r.ok(5, f"--wrap 列表恰好是规格（M0 §5.2 + M1 §4）的 {len(WRAPPED)} 个符号，且逐个传给链接器")
            else:
                r.fail(5, "CMakeLists.txt 没有对 FC_GUARD_WRAPPED 逐个添加 -Wl,--wrap=")
        else:
            r.fail(5, f"--wrap 列表与规格 5.2 不一致：多出 {sorted(set(listed) - set(WRAPPED)) or '无'}，"
                      f"缺少 {sorted(set(WRAPPED) - set(listed)) or '无'}")
    try:
        count = eval_c_expr(guard_h_def["FC_GUARD_WRAPPED_COUNT"], guard_h_def)
        if count != len(WRAPPED):
            r.fail(5, f"FC_GUARD_WRAPPED_COUNT={count}，规格 5.2 是 {len(WRAPPED)}")
    except (KeyError, CExprError) as e:
        r.fail(5, f"无法解析 FC_GUARD_WRAPPED_COUNT：{e}")
    selftest = set(re.findall(r"WRAP_CHECK\(\s*(\w+)\s*\)", guard_c_nc)) - {"sym"}
    if selftest != set(WRAPPED):
        r.fail(5, f"fc_guard_selftest() 的地址检查表与规格不一致：缺少 {sorted(set(WRAPPED) - selftest) or '无'}，"
                  f"多出 {sorted(selftest - set(WRAPPED)) or '无'}")
    else:
        r.ok(5, f"fc_guard_selftest() 覆盖全部 {len(WRAPPED)} 个被拦截符号")

    wrappers = {m.group(2): (normalize_type(m.group(1)), split_params(m.group(3)))
                for m in re.finditer(r"(?:^|\n)\s*([A-Za-z_][\w\s\*]*?)\b__wrap_(\w+)\s*\(([^;{)]*)\)\s*\{", guard_c_nc)}
    headers = sorted(vendor.rglob("*.h"))
    idf_root = os.environ.get("FANGCUN_IDF_PATH") or os.environ.get("IDF_PATH") or r"D:\ESP32-Tool\esp-idf-v6.1"
    idf_i2c = Path(idf_root) / IDF_I2C_HEADER
    have_idf = idf_i2c.is_file()
    if have_idf:
        headers.append(idf_i2c)
    else:
        r.warn(5, f"找不到 ESP-IDF 头文件 {idf_i2c}，{len(WRAPPED_IDF)} 个 IDF 函数的包裹签名未比对"
                  "（设置 FANGCUN_IDF_PATH 后重跑）")
    sig_ok = True
    for sym in WRAPPED:
        if sym not in wrappers:
            r.fail(5, f"fc_guard.c 没有定义 __wrap_{sym}")
            sig_ok = False
            continue
        proto = find_prototype(sym, headers)
        if proto is None and sym in WRAPPED_IDF and not have_idf:
            continue
        if proto is None:
            r.fail(5, f"vendor 头文件中找不到 {sym} 的原型")
            sig_ok = False
            continue
        hdr, ret, params = proto
        wret, wparams = wrappers[sym]
        if (ret, params) != (wret, wparams):
            r.fail(5, f"__wrap_{sym} 签名 {wret}({', '.join(wparams)}) ≠ "
                      f"{hdr.name} 的 {ret}({', '.join(params)})")
            sig_ok = False
    if sig_ok:
        r.ok(5, f"{len(WRAPPED)} 个 __wrap_ 函数的签名与官方头文件原型一致")


def _sdkconfig_values(path: Path) -> dict[str, str]:
    vals: dict[str, str] = {}
    for line in read_text(path).splitlines():
        line = line.strip()
        m = re.match(r"^(CONFIG_\w+)=(.*)$", line)
        if m:
            vals[m.group(1)] = m.group(2).strip()  # later lines win, as in Kconfig
        else:
            m = re.match(r"^#\s*(CONFIG_\w+) is not set$", line)
            if m:
                vals[m.group(1)] = "n"
    return vals


SECURE_KEYS = [
    "CONFIG_SECURE_BOOT", "CONFIG_SECURE_BOOT_V1_ENABLED", "CONFIG_SECURE_BOOT_V2_ENABLED",
    "CONFIG_SECURE_FLASH_ENC_ENABLED",
]
TEMP_KEY = "CONFIG_SPIRAM_TIMING_TUNING_POINT_VIA_TEMPERATURE_SENSOR"


CRASH_TEST_KEY = "CONFIG_FANGCUN_TEST_CRASH_ON_OTA_SLOT"


def check6_sdkconfig(r: Report, root: Path) -> None:
    defaults = root / "sdkconfig.defaults"
    if not defaults.is_file():
        r.fail(6, "sdkconfig.defaults 不存在")
        return
    vals = _sdkconfig_values(defaults)
    if vals.get(TEMP_KEY) == "n" and f"{TEMP_KEY}=n" in read_text(defaults).splitlines():
        r.ok(6, f"sdkconfig.defaults 含 {TEMP_KEY}=n")
    else:
        r.fail(6, f"sdkconfig.defaults 必须保留 {TEMP_KEY}=n（当前：{vals.get(TEMP_KEY, '未设置')}）")
    # sdkconfig.ci (same secure-boot rule) and a generated sdkconfig, which overrides the defaults.
    targets = [("sdkconfig.defaults", vals)]
    for extra in ("sdkconfig.ci", "sdkconfig"):
        if (root / extra).is_file():
            targets.append((extra, _sdkconfig_values(root / extra)))
    bad = False
    for name, v in targets:
        for k in SECURE_KEYS:
            if v.get(k) == "y":
                r.fail(6, f"{name}: {k}=y（规则 2.6 禁止安全启动与 Flash 加密）")
                bad = True
    if not bad:
        r.ok(6, "未开启安全启动与 Flash 加密（检查了 " + "、".join(n for n, _ in targets) + "）")
    if (root / "sdkconfig").is_file():
        gen = targets[-1][1]
        if gen.get(TEMP_KEY) == "y":
            r.fail(6, f"生成的 sdkconfig 里 {TEMP_KEY}=y：删掉 sdkconfig 后用 sdkconfig.defaults 重新生成")
    # M4: the rollback-drill switch lives only in main/sdkconfig.crash_test (its own build dir).
    crash_on = [n for n, v in targets if v.get(CRASH_TEST_KEY) == "y"]
    if crash_on:
        r.fail(6, f"{'、'.join(crash_on)}: {CRASH_TEST_KEY}=y：退回演练开关只能出现在 main/sdkconfig.crash_test")
    else:
        r.ok(6, f"{CRASH_TEST_KEY} 没有在正常配置里打开")


# M4 design section 3: the four rows appended after the official ones, in this order.
M4_PARTITION_ROWS = [
    ("otadata", "data", "ota", 0x910000, 0x2000),
    ("ota_0", "app", "ota_0", 0x920000, 0x300000),
    ("ota_1", "app", "ota_1", 0xC20000, 0x300000),
    ("coredump", "data", "coredump", 0xF20000, 0x10000),
]


def _csv_rows(text: str) -> list[str]:
    """Data rows of a partition CSV, comments and blank lines dropped, whitespace kept."""
    rows = []
    for line in text.splitlines():
        if line.strip() and not line.lstrip().startswith("#"):
            rows.append(line.rstrip())
    return rows


_PT_TYPES = {"app": 0x00, "data": 0x01}
_PT_SUBTYPES = {
    "factory": 0x00, "ota_0": 0x10, "ota_1": 0x11, "test": 0x20,
    "ota": 0x00, "phy": 0x01, "nvs": 0x02, "coredump": 0x03, "nvs_keys": 0x04,
    "efuse": 0x05, "undefined": 0x06, "esphttpd": 0x80, "fat": 0x81, "spiffs": 0x82,
    "littlefs": 0x83,
}


def _csv_entries(rows: list[str]) -> list[tuple]:
    """(name, type, subtype, offset, size) the way gen_esp32part.py resolves them:
    a blank offset follows the previous partition, apps aligned to 64 KB, data to 4 KB."""
    out = []
    nxt = 0x9000
    for row in rows:
        f = [x.strip() for x in row.split(",")]
        t = _PT_TYPES[f[1]]
        st = _PT_SUBTYPES[f[2]]
        align = 0x10000 if t == 0 else 0x1000
        off = int(f[3], 0) if f[3] else (nxt + align - 1) // align * align
        size = int(f[4], 0)
        out.append((f[0], t, st, off, size))
        nxt = off + size
    return out


def _bin_entries(data: bytes) -> list[tuple] | None:
    out = []
    for i in range(0, len(data) - 31, 32):
        e = data[i:i + 32]
        if e[:2] == b"\xaa\x50":
            name = e[12:28].split(b"\0", 1)[0].decode("ascii", "replace")
            out.append((name, e[2], e[3], int.from_bytes(e[4:8], "little"), int.from_bytes(e[8:12], "little")))
        elif e[:2] == b"\xeb\xeb":
            continue
        elif e == b"\xff" * 32:
            break
        else:
            return None
    return out


def check7_partitions(r: Report, root: Path, firmware: Path) -> None:
    mine = root / "partitions_16M.csv"
    theirs = firmware / "partitions_16M.csv"
    if not mine.is_file():
        r.fail(7, "partitions_16M.csv 不存在")
        return
    if not theirs.is_file():
        r.warn(7, f"留档 {theirs} 不存在，跳过分区表比对")
        return
    my_rows = _csv_rows(read_text(mine))
    official = _csv_rows(read_text(theirs))
    if my_rows[:len(official)] != official:
        r.fail(7, "partitions_16M.csv 的前几行与留档不一致：原有分区必须逐字保留在最前面")
        return
    extra = my_rows[len(official):]
    got = []
    for row in extra:
        f = [x.strip() for x in row.split(",")]
        try:
            got.append((f[0], f[1], f[2], int(f[3], 0), int(f[4], 0)))
        except (IndexError, ValueError):
            got.append(tuple(f))
    if got != M4_PARTITION_ROWS:
        r.fail(7, f"partitions_16M.csv 新增的行是 {got}，M4 设计第 3 节只允许 {M4_PARTITION_ROWS}")
        return
    r.ok(7, f"partitions_16M.csv 与 M4 设计第 3 节一致：留档的 {len(official)} 行原样在前，只新增 otadata / ota_0 / ota_1 / coredump")
    old_bin = root / "tools" / "partitions_16M_old.bin"
    if not old_bin.is_file():
        r.fail(7, "tools/partitions_16M_old.bin 不存在：迁移脚本靠它认出旧表，必须保留")
        return
    try:
        want = _csv_entries(official)
    except (KeyError, ValueError, IndexError):
        r.fail(7, "留档 partitions_16M.csv 解析失败")
        return
    got_bin = _bin_entries(old_bin.read_bytes())
    if got_bin != want:
        r.fail(7, f"tools/partitions_16M_old.bin 的分区 {got_bin} 与留档 {want} 不一致：迁移来源必须是留档旧表")
        return
    r.ok(7, f"迁移来源 tools/partitions_16M_old.bin 与留档旧表一致（{len(want)} 项）")


def check8_factory(r: Report, root: Path) -> None:
    found = False
    for p in sorted(root.rglob("vcom_setup.*")):
        found = True
        r.fail(8, f"{p.relative_to(root).as_posix()}: 不得存在 vcom_setup.*（出厂标定页，规则 2.5）")
    if (root / "main" / "factory").exists():
        found = True
        r.fail(8, "main/factory/ 存在：规则 2.5 禁止移植官方出厂页与自检")
    if not found:
        r.ok(8, "没有 vcom_setup.* 文件，也没有 main/factory/")


def check9_layering(r: Report, root: Path, files: list[Path]) -> None:
    """M1 spec §2: only fc_hal and fc_guard may see the vendored drivers."""
    vendor = root / "components" / "vendor"
    if not vendor.is_dir():
        r.warn(9, "components/vendor 不存在，跳过分层检查")
        return
    headers = {h.name for h in vendor.rglob("*.h")}
    comps = {d.name for d in vendor.iterdir() if d.is_dir()}
    inc_re = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]')
    bad = 0
    for p in files:
        rel = p.relative_to(root)
        if any(rel.parts[:len(s)] == s for s in VENDOR_USERS):
            continue
        if p.suffix in (".c", ".h", ".cpp", ".hpp"):
            for ln, line in enumerate(read_text(p).splitlines(), 1):
                m = inc_re.match(line)
                if m and m.group(1).split("/")[-1] in headers:
                    bad += 1
                    r.fail(9, f"{rel.as_posix()}:{ln}: 包含了官方驱动头文件 {m.group(1)}（只有 fc_hal、fc_guard 可以）")
    for cm in sorted(root.rglob("CMakeLists.txt")):
        rel = cm.relative_to(root)
        if any(part in SKIP_DIR_NAMES or part.startswith("build_") for part in rel.parts[:-1]):
            continue
        if any(rel.parts[:len(s)] == s for s in VENDOR_USERS) or len(rel.parts) == 1:
            continue
        text = re.sub(r"#.*", "", read_text(cm))
        for name in sorted(comps):
            if re.search(r"(?<![\w-])" + re.escape(name) + r"(?![\w-])", text):
                bad += 1
                r.fail(9, f"{rel.as_posix()}: 依赖了官方驱动组件 {name}（只有 fc_hal、fc_guard 可以）")
    if bad == 0:
        r.ok(9, "分层：fc_hal、fc_guard 之外没有文件包含官方驱动头文件或依赖官方驱动组件")

# ---------------------------------------------------------------------------
# Item 10 (M2 spec §10): app API whitelist, elf_loader symbol tables, layering
# for apps, fc_hal public declarations frozen at M1 + fc_hal_display_blit.
# ---------------------------------------------------------------------------

# Spec 6.6: prefixes that must never be on the whitelist. "x" / "v" mean the
# FreeRTOS naming (xTaskCreate, vTaskDelay: lower-case letter then upper case),
# otherwise vsnprintf, which 6.6 itself requires, would be refused.
API_FORBIDDEN_PREFIXES = [
    "esp_", "i2c_", "gpio_", "spi_", "spi_flash", "nvs_", "rtc_", "read_pico", "epd_",
    "sy7636a", "fca9555", "cst836u", "sc7a20h", "fc_hal", "fc_guard", "ulp", "efuse",
]
API_FORBIDDEN_RTOS = re.compile(r"^[xv][A-Z]")
# Spec 6.6 "fopen open write 等文件函数": the file and directory calls of newlib / POSIX.
API_FORBIDDEN_NAMES = {
    "fopen", "freopen", "fdopen", "fclose", "fread", "fwrite", "fseek", "ftell", "fflush",
    "fgets", "fputs", "fgetc", "fputc", "fprintf", "fscanf", "rewind", "feof", "ferror",
    "open", "close", "read", "write", "lseek", "fsync", "ftruncate", "truncate",
    "remove", "rename", "unlink", "link", "mkdir", "rmdir", "opendir", "readdir",
    "closedir", "stat", "fstat", "lstat", "chdir", "access", "utime", "tmpfile",
    "_open_r", "_close_r", "_read_r", "_write_r", "_lseek_r", "_unlink_r", "_rename_r",
    "_stat_r", "_fstat_r", "_mkdir_r",
}

# Public functions of components/fc_hal/include at the end of M1 (normalized:
# comments dropped, single spaces, no spaces around ( ) , *). Taken from the M1
# headers; M2 may only add fc_hal_display_blit.
FC_HAL_M1_DECLS = [
    ("fc_hal_board.h", "uint32_t fc_hal_board_guard_denied(void)"),
    ("fc_hal_board.h", "const FcHalBoardInfo*fc_hal_board_info(void)"),
    ("fc_hal_board.h", "esp_err_t fc_hal_board_init(void)"),
    ("fc_hal_board.h", "esp_err_t fc_hal_board_ioe_state(FcHalIoeState*out)"),
    ("fc_hal_board.h", "void fc_hal_board_lock(void)"),
    ("fc_hal_board.h", "esp_err_t fc_hal_board_sleep_prepare(bool host_off)"),
    ("fc_hal_board.h", "esp_err_t fc_hal_board_sleep_resume(void)"),
    ("fc_hal_board.h", "void fc_hal_board_unlock(void)"),
    ("fc_hal_buzzer.h", "esp_err_t fc_hal_buzzer_stop(void)"),
    ("fc_hal_buzzer.h", "esp_err_t fc_hal_buzzer_tone(uint32_t frequency_hz,uint32_t duration_ms)"),
    ("fc_hal_display.h", "esp_err_t fc_hal_display_clear(void)"),
    ("fc_hal_display.h", "void fc_hal_display_draw_pixel(int x,int y,uint8_t gray)"),
    ("fc_hal_display.h", "void fc_hal_display_draw_rect(FcHalRect rect,uint8_t gray)"),
    ("fc_hal_display.h", "void fc_hal_display_fill(uint8_t gray)"),
    ("fc_hal_display.h", "void fc_hal_display_fill_rect(FcHalRect rect,uint8_t gray)"),
    ("fc_hal_display.h", "void fc_hal_display_get_stats(FcHalDisplayStats*out)"),
    ("fc_hal_display.h", "int fc_hal_display_height(void)"),
    ("fc_hal_display.h", "esp_err_t fc_hal_display_present(const FcHalRect*area,FcHalRefreshMode mode)"),
    ("fc_hal_display.h", "esp_err_t fc_hal_display_present_from_white(void)"),
    ("fc_hal_display.h", "esp_err_t fc_hal_display_rails_off(void)"),
    ("fc_hal_display.h", "int fc_hal_display_width(void)"),
    ("fc_hal_imu.h", "esp_err_t fc_hal_imu_power(bool on)"),
    ("fc_hal_imu.h", "esp_err_t fc_hal_imu_read(FcHalAccel*out)"),
    ("fc_hal_imu.h", "bool fc_hal_imu_ready(void)"),
    ("fc_hal_led.h", "esp_err_t fc_hal_led_release(void)"),
    ("fc_hal_led.h", "esp_err_t fc_hal_led_set(FcHalLedColor color)"),
    ("fc_hal_power.h", "void fc_hal_power_drain_events(void)"),
    ("fc_hal_power.h", "bool fc_hal_power_next_event(FcHalPowerEvent*out)"),
    ("fc_hal_power.h", "bool fc_hal_power_ready(void)"),
    ("fc_hal_power.h", "esp_err_t fc_hal_power_restart(void)"),
    ("fc_hal_power.h", "esp_err_t fc_hal_power_sleep(FcHalSleepMode mode,bool pickup_wake,FcHalWake*wake)"),
    ("fc_hal_power.h", "esp_err_t fc_hal_power_status(FcHalPowerStatus*out)"),
    ("fc_hal_power.h", "bool fc_hal_power_wait_key_release(uint32_t timeout_ms)"),
    ("fc_hal_rtc.h", "esp_err_t fc_hal_rtc_alarm_set(uint32_t seconds)"),
    ("fc_hal_rtc.h", "esp_err_t fc_hal_rtc_get(uint32_t*unix_sec,bool*synced)"),
    ("fc_hal_rtc.h", "esp_err_t fc_hal_rtc_set(uint32_t unix_sec)"),
    ("fc_hal_storage.h", "esp_err_t fc_hal_storage_info(FcHalCardInfo*out)"),
    ("fc_hal_storage.h", "esp_err_t fc_hal_storage_mount(void)"),
    ("fc_hal_storage.h", "esp_err_t fc_hal_storage_unmount(void)"),
    ("fc_hal_touch.h", "FcHalKey fc_hal_touch_key_at(int x,int y)"),
    ("fc_hal_touch.h", "esp_err_t fc_hal_touch_read(FcHalTouch*out)"),
    ("fc_hal_touch.h", "bool fc_hal_touch_ready(void)"),
    ("fc_hal_touch.h", "esp_err_t fc_hal_touch_sleep(void)"),
    ("fc_hal_touch.h", "bool fc_hal_touch_wait_irq(uint32_t timeout_ms)"),
    ("fc_hal_touch.h", "esp_err_t fc_hal_touch_wake(void)"),
]
# M2: display blit. M3 spec §4.1: timed light sleep for auto power-off.
# 0.6.3: breadcrumbs kept in RTC memory across abnormal resets (fc_hal_diag.h; no flash write).
# 0.6.4: official display_set_bulk_io(): 127-line scan prefill during PC connection (no waveform
#        or pixel-clock change).
# 0.6.5: display settings choose among official vendor tables / modes for page refreshes and the
#        official GC16 interval (APP_GC16_EVERY); no table, phase or frame timing is changed.
FC_HAL_M2_ADDED = {"fc_hal_display_blit", "fc_hal_power_sleep_timed", "fc_hal_crumb", "fc_hal_crumbs_previous",
                   "fc_hal_display_set_bulk_io", "fc_hal_display_set_page_style", "fc_hal_display_set_gc16_every"}

_PROTO_RE = re.compile(r"(?:^|[;}\n])\s*((?:[A-Za-z_]\w*[\s*]+)+?(fc_hal_\w+)\s*\(([^;{}]*)\))\s*;")


def fc_hal_public_decls(include_dir: Path) -> dict[str, tuple[str, str]]:
    """name -> (header, normalized declaration) for every fc_hal_* prototype."""
    out: dict[str, tuple[str, str]] = {}
    for h in sorted(include_dir.glob("*.h")):
        text = strip_c_comments(read_text(h))
        text = re.sub(r"^\s*#.*$", "", text, flags=re.M)
        for m in _PROTO_RE.finditer(text):
            s = re.sub(r"\s+", " ", m.group(1)).strip()
            s = re.sub(r"\s*([(),*])\s*", r"\1", s)
            out[m.group(2)] = (h.name, s)
    return out


def _load_api_generator(root: Path):
    import importlib.util
    path = root / "tools" / "gen_api_symbols.py"
    spec = importlib.util.spec_from_file_location("fc_gen_api_symbols", path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = mod
    spec.loader.exec_module(mod)
    return mod


def _header_functions(path: Path) -> set[str]:
    text = strip_c_comments(read_text(path))
    text = re.sub(r"^\s*#.*$", "", text, flags=re.M)
    text = re.sub(r"typedef[^;]*;", "", text)  # function-pointer typedefs are not API functions
    names = set()
    for m in re.finditer(r"(?:^|[;}\n])\s*(?:[A-Za-z_]\w*[\s*]+)+?([A-Za-z_]\w*)\s*\([^;{}]*\)\s*;", text):
        names.add(m.group(1))
    return names


def check10_app_api(r: Report, root: Path, files: list[Path]) -> None:
    bad = 0
    api_dir = root / "components" / "fc_api"
    csv_path = api_dir / "api_symbols.csv"
    gen_path = root / "tools" / "gen_api_symbols.py"
    if not csv_path.is_file() or not gen_path.is_file():
        r.fail(10, "components/fc_api/api_symbols.csv 或 tools/gen_api_symbols.py 不存在")
        return
    gen = _load_api_generator(root)
    try:
        version, entries = gen.parse_csv(csv_path)
    except Exception as e:  # noqa: BLE001 - report any parse problem as a FAIL
        r.fail(10, f"api_symbols.csv 解析失败：{e}")
        return
    # 10.1 csv <-> generated table; header functions present; no system-only functions
    sym_c = api_dir / "fc_api_symbols.c"
    if not sym_c.is_file() or read_text(sym_c) != gen.generate(version, entries):
        bad += 1
        r.fail(10, "fc_api_symbols.c 与 api_symbols.csv 不一致（运行 python tools/gen_api_symbols.py 重新生成）")
    names = {n for n, _ in entries}
    needed = set()
    for h in (api_dir / "include" / "fc_api.h", root / "components" / "fc_ui" / "include" / "fc_ui.h"):
        if not h.is_file():
            bad += 1
            r.fail(10, f"{h.relative_to(root).as_posix()} 不存在")
            continue
        needed |= _header_functions(h)
    for n in sorted(needed - names):
        bad += 1
        r.fail(10, f"fc_api.h / fc_ui.h 声明的 {n} 不在 api_symbols.csv 里")
    sys_h = root / "components" / "fc_ui" / "include" / "fc_ui_sys.h"
    if sys_h.is_file():
        for n in sorted(_header_functions(sys_h) & names):
            bad += 1
            r.fail(10, f"api_symbols.csv 含有系统接口 {n}（fc_ui_sys.h，应用不能用）")
    # 10.2 forbidden prefixes and names, both the app-visible name and the target
    for n, target in entries:
        for s in {n, target}:
            why = None
            if any(s.startswith(p) for p in API_FORBIDDEN_PREFIXES):
                why = "禁止的前缀"
            elif API_FORBIDDEN_RTOS.match(s):
                why = "FreeRTOS 接口"
            elif s in API_FORBIDDEN_NAMES:
                why = "文件函数"
            if why:
                bad += 1
                r.fail(10, f"api_symbols.csv: {n}" + (f" -> {target}" if target != n else "") + f" 是{why}（6.6 节）")
    # 10.3 elf_loader's own symbol tables off
    vals = _sdkconfig_values(root / "sdkconfig.defaults")
    for key in ("CONFIG_ELF_LOADER_LIBC_SYMBOLS", "CONFIG_ELF_LOADER_ESPIDF_SYMBOLS"):
        if vals.get(key, "n") not in ("n", ""):
            bad += 1
            r.fail(10, f"sdkconfig.defaults: {key} 必须关闭（符号只走白名单）")
        elif key not in vals:
            bad += 1
            r.fail(10, f"sdkconfig.defaults: 没有写明 # {key} is not set（默认是打开的）")
    # 10.4 apps_builtin must not include fc_hal headers (vendor headers: item 9)
    hal_inc = root / "components" / "fc_hal" / "include"
    hal_headers = {h.name for h in hal_inc.glob("*.h")} if hal_inc.is_dir() else set()
    inc_re = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]')
    for p in files:
        rel = p.relative_to(root)
        if rel.parts[:1] != ("apps_builtin",):
            continue
        if p.suffix in (".c", ".h", ".cpp", ".hpp"):
            for ln, line in enumerate(read_text(p).splitlines(), 1):
                m = inc_re.match(line)
                if m and m.group(1).split("/")[-1] in hal_headers:
                    bad += 1
                    r.fail(10, f"{rel.as_posix()}:{ln}: 内置应用包含了 {m.group(1)}（只能用 fc_services / fc_ui）")
        if p.name == "CMakeLists.txt":
            text = re.sub(r"#.*", "", read_text(p))
            if re.search(r"(?<![\w-])fc_hal(?![\w-])", text) or re.search(r"(?<![\w-])fc_guard(?![\w-])", text):
                bad += 1
                r.fail(10, f"{rel.as_posix()}: 内置应用依赖了 fc_hal / fc_guard")
    # 10.5 fc_hal public declarations: M1 ones unchanged, only blit added
    if hal_inc.is_dir():
        now = fc_hal_public_decls(hal_inc)
        base = {}
        for header, decl in FC_HAL_M1_DECLS:
            m = re.search(r"(fc_hal_\w+)\(", decl)
            base[m.group(1)] = (header, decl)
        for n, (header, decl) in sorted(base.items()):
            if n not in now:
                bad += 1
                r.fail(10, f"fc_hal: M1 的 {n} 声明不见了（{header}）")
            elif now[n] != (header, decl):
                bad += 1
                r.fail(10, f"fc_hal: {n} 的声明变了：{now[n][1]}（M1：{decl}）")
        for n in sorted(set(now) - set(base) - FC_HAL_M2_ADDED):
            bad += 1
            r.fail(10, f"fc_hal: 新增了 {n}（只允许新增 {sorted(FC_HAL_M2_ADDED)}）")
    if bad == 0:
        r.ok(10, f"应用接口：白名单 {len(entries)} 个符号与生成表一致、无禁止名字；elf_loader 自带符号表已关；"
                 f"内置应用不碰 fc_hal；fc_hal 只新增 {'、'.join(sorted(FC_HAL_M2_ADDED))}")



# ---------------------------------------------------------------------------
# Item 11 (M2.2 spec §2, §6): NVS is never erased; credentials never reach a log.
# ---------------------------------------------------------------------------

NVS_ERASE_RE = re.compile(r"\bnvs_flash_erase(?:_partition(?:_ptr)?)?\b")
LOG_CALL_RE = re.compile(r"\b(ESP_LOG[A-Z]?|ESP_EARLY_LOG[A-Z]|ESP_DRAM_LOG[A-Z]|ESP_LOG_LEVEL|fc_evlog|fc_app_log)\s*\(")
_STRING_OR_CHAR = re.compile(r'"(?:\\.|[^"\\])*"' + r"|'(?:\\.|[^'\\])*'")
# An identifier that names a credential: pass / password / passwd / passphrase /
# secret / psk as a whole word part ("m1_passed", "bypass" are not).
# token / tokens likewise (M4 design 6): "tokenize" is not one, "s_token_hash" is.
SECRET_IDENT_RE = re.compile(r"(?i)(?:^|_)(pass|password|passwd|passphrase|secret|psk|tokens?)(?:_|$)|password|passphrase")


def _call_args(text: str, open_paren: int) -> str | None:
    depth = 0
    i = open_paren
    while i < len(text):
        c = text[i]
        if c == '"' or c == "'":
            m = _STRING_OR_CHAR.match(text, i)
            i = m.end() if m else i + 1
            continue
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return text[open_paren + 1:i]
        i += 1
    return None


def check11_nvs_and_secrets(r: Report, root: Path, files: list[Path]) -> None:
    bad = 0
    for p in files:
        if p.suffix not in (".c", ".h", ".cpp", ".hpp", ".cc", ".cxx", ".S", ".s", ".inc"):
            continue
        rel = p.relative_to(root).as_posix()
        text = strip_c_comments(read_text(p))
        for m in NVS_ERASE_RE.finditer(text):
            bad += 1
            ln = text.count("\n", 0, m.start()) + 1
            r.fail(11, f"{rel}:{ln}: {m.group(0)}：NVS 绝不擦除（M2.2 规格第 2 节）")
        for m in LOG_CALL_RE.finditer(text):
            args = _call_args(text, m.end() - 1)
            if args is None:
                continue
            bare = _STRING_OR_CHAR.sub('""', args)
            for ident in re.findall(r"[A-Za-z_]\w*", bare):
                if SECRET_IDENT_RE.search(ident):
                    bad += 1
                    ln = text.count("\n", 0, m.start()) + 1
                    r.fail(11, f"{rel}:{ln}: {m.group(1)} 的参数里有 {ident}：密码和令牌不进日志（M2.2 规格第 2 节，M4 设计第 6 节）")
    if bad == 0:
        r.ok(11, "没有擦除 NVS 的调用；ESP_LOG / fc_evlog 的参数里没有密码或令牌类变量")


# ---------------------------------------------------------------------------
# Items 12-14 (M4 design sections 3 and 6)
# ---------------------------------------------------------------------------

def check12_fc_link_vendor(r: Report, root: Path) -> None:
    comp = root / "components" / "fc_link"
    vendor = root / "components" / "vendor"
    if not comp.is_dir():
        r.warn(12, "components/fc_link 不存在，跳过")
        return
    if not vendor.is_dir():
        r.warn(12, "components/vendor 不存在，跳过")
        return
    headers = {h.name for h in vendor.rglob("*.h")}
    comps = {d.name for d in vendor.iterdir() if d.is_dir()}
    inc_re = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]')
    bad = 0
    for p in sorted(comp.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(root).as_posix()
        if p.suffix in (".c", ".h", ".cpp", ".hpp", ".inc"):
            for ln, line in enumerate(read_text(p).splitlines(), 1):
                m = inc_re.match(line)
                if m and m.group(1).split("/")[-1] in headers:
                    bad += 1
                    r.fail(12, f"{rel}:{ln}: fc_link 包含了官方驱动头文件 {m.group(1)}")
        elif p.name == "CMakeLists.txt":
            text = re.sub(r"#.*", "", read_text(p))
            for name in sorted(comps):
                if re.search(r"(?<![\w-])" + re.escape(name) + r"(?![\w-])", text):
                    bad += 1
                    r.fail(12, f"{rel}: fc_link 依赖了官方驱动组件 {name}")
    if bad == 0:
        r.ok(12, "fc_link 没有包含官方驱动头文件，也没有依赖官方驱动组件")


SCRIPT_EXT = {".ps1", ".psm1", ".py", ".sh", ".bat", ".cmd"}
# The one script allowed to write the partition table, and this checker (which names it).
TABLE_WRITERS = {("tools", "migrate_partitions.ps1"), SELF_REL}
_HEX_8000 = r"0[xX]0*8000(?![0-9A-Fa-f])"
_WRITE_CMD_RE = re.compile(r"(?i)\b(write[-_]flash|erase[-_]region|erase[-_]flash|write[-_]mem)\b")
_SCRIPT_VAR_RE = re.compile(r"""(?i)\$?([A-Za-z_]\w*)\s*=\s*['"]?""" + _HEX_8000)
_C_FLASH_WRITE_RE = re.compile(
    r"\b(esp_flash_write(?:_encrypted)?|esp_flash_erase_region|spi_flash_write(?:_encrypted)?|"
    r"spi_flash_erase_range|spi_flash_erase_sector|esp_rom_spiflash_write(?:_encrypted)?|"
    r"esp_rom_spiflash_erase_area|esp_rom_spiflash_erase_sector|bootloader_flash_write|"
    r"bootloader_flash_erase_range|bootloader_flash_erase_sector)\s*\(")
_C_TABLE_ADDR_RE = re.compile(_HEX_8000 + r"|\b(?:CONFIG_PARTITION_TABLE_OFFSET|ESP_PARTITION_TABLE_OFFSET)\b|\b8\s*\*\s*4096\b")


def _script_code(p: Path) -> list[str]:
    """Script lines with comments dropped (# for PowerShell / Python / sh, REM / :: for batch)."""
    lines = []
    for line in read_text(p).splitlines():
        if p.suffix in (".bat", ".cmd"):
            if re.match(r"(?i)\s*(rem\b|::)", line):
                line = ""
        else:
            line = re.sub(r"(^|\s)#.*", "", line)
        lines.append(line)
    return lines


def check13_table_writes(r: Report, root: Path, files: list[Path]) -> None:
    bad = 0
    scripts = []
    for p in sorted(root.rglob("*")):
        if not p.is_file() or p.suffix.lower() not in SCRIPT_EXT:
            continue
        rel = p.relative_to(root).parts
        if any(part in SKIP_DIR_NAMES or part.startswith("build_") for part in rel[:-1]):
            continue
        if any(rel[:len(s)] == s for s in SKIP_SUBTREES):
            continue
        scripts.append(p)
    for p in scripts:
        rel = p.relative_to(root)
        if tuple(rel.parts) in TABLE_WRITERS:
            continue
        lines = _script_code(p)
        held = {m.group(1).lower() for line in lines for m in _SCRIPT_VAR_RE.finditer(line)}
        for ln, line in enumerate(lines, 1):
            if not _WRITE_CMD_RE.search(line):
                continue
            hit = re.search(_HEX_8000, line)
            if not hit:
                for name in held:
                    if re.search(r"(?i)\$" + re.escape(name) + r"\b", line) or \
                       re.search(r"(?i)(?<![\w$])" + re.escape(name) + r"(?!\w)", line):
                        hit = True
                        break
            if hit:
                bad += 1
                r.fail(13, f"{rel.as_posix()}:{ln}: 写入命令带了 0x8000（分区表只能由 tools/migrate_partitions.ps1 写）")
    for p in files:
        if p.suffix not in (".c", ".h", ".cpp", ".hpp", ".cc", ".cxx", ".inc"):
            continue
        rel = p.relative_to(root).as_posix()
        text = strip_c_comments(read_text(p))
        for m in _C_FLASH_WRITE_RE.finditer(text):
            args = _call_args(text, m.end() - 1)
            if args and _C_TABLE_ADDR_RE.search(_STRING_OR_CHAR.sub('""', args)):
                bad += 1
                ln = text.count("\n", 0, m.start()) + 1
                r.fail(13, f"{rel}:{ln}: {m.group(1)} 的地址是分区表 0x8000：代码不许写分区表")
    if not (root / "tools" / "migrate_partitions.ps1").is_file():
        r.warn(13, "tools/migrate_partitions.ps1 不存在")
    if bad == 0:
        r.ok(13, f"除 tools/migrate_partitions.ps1 外，{len(scripts)} 个脚本和 C 代码里都没有写 0x8000")


OTA_IMAGE_MAX = 0x300000


def check14_image_size(r: Report, root: Path) -> None:
    images = sorted(p for p in root.glob("build*/fangcunos.bin") if p.is_file())
    if not images:
        r.warn(14, "没有找到 build*/fangcunos.bin，跳过固件大小检查（先构建）")
        return
    bad = 0
    for p in images:
        size = p.stat().st_size
        rel = p.relative_to(root).as_posix()
        if size > OTA_IMAGE_MAX:
            bad += 1
            r.fail(14, f"{rel}: {size} 字节，超过 OTA 槽位的 3 MB（{OTA_IMAGE_MAX} 字节）")
    if bad == 0:
        sizes = "，".join(f"{p.relative_to(root).as_posix()} {p.stat().st_size}" for p in images)
        r.ok(14, f"固件不超过 3 MB（{sizes} 字节）")


def main() -> int:
    try:
        sys.stdout.reconfigure(errors="replace")
    except AttributeError:  # pragma: no cover
        pass
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=str(DEFAULT_ROOT), help="fangcunos 目录（默认：本脚本的上一级）")
    ap.add_argument("--firmware", default=None, help="官方固件留档（默认：<root>/../firmware）")
    args = ap.parse_args()
    root = Path(args.root).resolve()
    firmware = Path(args.firmware).resolve() if args.firmware else root.parent / "firmware"
    if not root.is_dir():
        print(f"FAIL  root {root} 不存在")
        return 2

    print(f"FangCunOS 红线扫描  root={root}  firmware={firmware}")
    r = Report()
    files = scan_files(root)
    lock = check1_vendor(r, root)
    check2_firmware(r, firmware, lock)
    check3_identifiers(r, root, files)
    check4_epd_set_vcom(r, root, files)
    check5_consistency(r, root)
    check6_sdkconfig(r, root)
    check7_partitions(r, root, firmware)
    check8_factory(r, root)
    check9_layering(r, root, files)
    check10_app_api(r, root, files)
    check11_nvs_and_secrets(r, root, files)
    check12_fc_link_vendor(r, root)
    check13_table_writes(r, root, files)
    check14_image_size(r, root)
    print(f"结果：{r.passes} PASS，{r.warns} WARN，{r.fails} FAIL")
    return 1 if r.fails else 0


if __name__ == "__main__":
    sys.exit(main())
