#!/usr/bin/env python3
"""FangCunOS / FCLink 全自动测试（2026-12-20 改名后建立）。

用法（在仓库根目录 E:\\Project\\pico 下，用 py -3.10）：
  py -3.10 tools/test_all.py                    离线全部：红线、留档、残留名、版本号、字体、
                                                固件主机测试、SDK 测试、FCLink 测试和前端构建、构建产物
  py -3.10 tools/test_all.py --build            先构建固件和 FCLink 安装包，再跑离线全部
  py -3.10 tools/test_all.py --device           再加真机项目（设备要醒着、开着“电脑连接”、和电脑同一 Wi-Fi）
  py -3.10 tools/test_all.py --device --host 192.168.1.23 --port COM6
  py -3.10 tools/test_all.py --only fclink      只跑名字里含 fclink 的项目

本脚本从不烧录、不擦除、不格式化、不写 PMU；烧录由 fangcunos/tools/flash_app.ps1 单独做，且要先得到用户确认。
真机项目做协议端到端（fclink/tests/e2e_device.py，可撤销的操作）和只读查询；加 --apps 再跑应用全流程（tools/device_apps_test.py）。

报告写到 .rename_work/test_report.txt（也打印到终端）。退出码：0 全部通过；1 有失败；2 不能开始。
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FC = ROOT / "fangcunos"
LINK = ROOT / "fclink"
BASELINE = ROOT / ".rename_work" / "baseline"
REPORT = ROOT / ".rename_work" / "test_report.txt"
PY = sys.executable
GNU_TOOLCHAIN = "1.88.0-x86_64-pc-windows-gnu"
MAX_IMAGE = 3 * 1024 * 1024

RESULTS: list[tuple[str, str, str]] = []   # (状态, 名字, 说明)
LOG: list[str] = []


try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass


def out(line: str = "") -> None:
    print(line, flush=True)
    LOG.append(line)


def record(state: str, name: str, detail: str = "") -> bool:
    RESULTS.append((state, name, detail))
    out(f"  [{state}] {name}" + (f"  —— {detail}" if detail else ""))
    return state != "失败"


def check(name: str, ok: bool, detail: str = "") -> bool:
    return record("通过" if ok else "失败", name, "" if ok else detail)


def run(cmd, cwd: Path, timeout: int = 1800, env: dict | None = None, shell: bool = False) -> tuple[int, str]:
    try:
        p = subprocess.run(cmd, cwd=str(cwd), capture_output=True, timeout=timeout, env=env, shell=shell,
                           stdin=subprocess.DEVNULL)
    except subprocess.TimeoutExpired:
        return 124, f"超时（{timeout} 秒）"
    except FileNotFoundError as e:
        return 127, str(e)
    text = (p.stdout + p.stderr).decode("utf-8", "replace")
    return p.returncode, text


def tail(text: str, n: int = 12) -> str:
    return " | ".join(line.strip() for line in text.strip().splitlines()[-n:])


def native_env() -> dict:
    """去掉 Git 自带的 /usr/bin（它的 link 会盖住链接器），固定 gnu 工具链。"""
    env = dict(os.environ)
    parts = [p for p in env.get("PATH", "").split(os.pathsep)
             if not re.search(r"[\\/]Git[\\/](usr[\\/]bin|bin|mingw64[\\/]bin)$", p, re.I)]
    env["PATH"] = os.pathsep.join(parts)
    env["RUSTUP_TOOLCHAIN"] = GNU_TOOLCHAIN
    env["PYTHONIOENCODING"] = "utf-8"
    return env


def powershell(script: Path, args: list[str], cwd: Path, timeout: int) -> tuple[int, str]:
    return run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(script), *args], cwd, timeout)


def text_of(p: Path) -> str:
    return p.read_text(encoding="utf-8", errors="replace")


# ------------------------------------------------------------------ 1 红线与留档

def t_redlines() -> None:
    out("\n[1] 红线与留档")
    code, txt = run([PY, "tools/check_redlines.py"], FC, 600)
    m = re.search(r"结果：(\d+) PASS，(\d+) WARN，(\d+) FAIL", txt)
    passes = int(m.group(1)) if m else -1
    fails = int(m.group(3)) if m else -1
    base = re.search(r"结果：(\d+) PASS", text_of(BASELINE / "redlines.txt")) if (BASELINE / "redlines.txt").exists() else None
    base_pass = int(base.group(1)) if base else 24
    check(f"红线扫描 0 FAIL（{passes} PASS，基线 {base_pass}）", code == 0 and fails == 0 and passes >= base_pass - 1,
          tail("\n".join(l for l in txt.splitlines() if not l.startswith("PASS")), 8))
    # 数字型检查项与基线一致（名字换了，括号里的数字不能变）
    if base and m:
        want = {k: v for k, v in re.findall(r"PASS  \[(\d+)\][^\n]*?(\d+) 个", text_of(BASELINE / "redlines.txt"))}
        have = {k: v for k, v in re.findall(r"PASS  \[(\d+)\][^\n]*?(\d+) 个", txt)}
        diff = {k: (want[k], have.get(k)) for k in want if have.get(k) != want[k] and k not in ("3", "13")}
        check("红线扫描的计数项与改名前一致（vendor 文件数、拦截符号数、白名单数等）", not diff, str(diff))
    for name in ("firmware", "dot_open_platform"):
        d = ROOT / name
        if (d / ".git").exists():
            c, s = run(["git", "status", "--porcelain"], d, 120)
            check(f"{name}/ 留档仓库没有任何改动", c == 0 and s.strip() == "", tail(s, 5))
        else:
            record("跳过", f"{name}/ 留档检查", "没有 .git")
    # 改名前的提交到工作树：只允许“picoos/ -> fangcunos/”的纯改名（numstat 为 0 0，二进制为 - -）
    c, s = run(["git", "diff", "--numstat", "-M", "9faa040", "--", "picoos/components/vendor", "fangcunos/components/vendor"], ROOT, 120)
    rows = [r.split("\t") for r in s.strip().splitlines() if r.strip()]
    changed = [r[2] for r in rows if len(r) == 3 and (r[0], r[1]) not in (("0", "0"), ("-", "-"))]
    check(f"vendor/ 自改名前以来内容零改动（{len(rows)} 个文件只随工程改名）", c == 0 and len(rows) > 100 and not changed,
          "、".join(changed[:6]) or tail(s, 3))


# ------------------------------------------------------------------ 2 残留名

NAME_RE = re.compile(r"picoos|picolink|PLF1|\bplk[-_]", re.I)
CODE_ID_RE = re.compile(r"\bpos_[a-z0-9]|\bPOS_[A-Z0-9]|\bPos[A-Z][a-z]")   # 区分大小写：不误伤 position、POSIX
# 允许出现旧名字的地方：迁移代码（它必须认识旧名字）、留档、历史和改名说明
ALLOW_PATH = re.compile(
    r"^(firmware/|dot_open_platform/|docs/02_official_mirror/|fangcunos/components/vendor/|fangcunos/managed_components/"
    r"|\.rename_work/|\.gitignore$|fangcunos/tools/flash_history\.csv$|tools/test_all\.py$"
    r"|fangcunos/components/fc_services/(logic/)?fc_migrate[a-z_]*\.[ch]$|fangcunos/components/fc_services/test_host/fc_migrate[a-z_]*\.c$)")
ALLOW_LINE = re.compile(r"迁移|旧|原名|改名|以前|老的|还没|legacy|migrat|old|former|renamed|still called|not yet|before 0\.6|picoos_(cfg|net|apps|link)"
                        r"|com\.picoos\.picolink|picoos-sdk|/sdcard/PicoOS|PicoOS\s*[≤<]|PicoLink\s*[≤<]"
                        # 有意保留：拒绝还在跑 PicoOS 的设备，旧探测串必须不命中
                        r"|PicoOS \d|PicoOS \{|\"PicoOS\"|still runs PicoOS|still_on_picoos|PICOLINK\?", re.I)


def t_residual() -> None:
    out("\n[2] 软件层残留的旧名字")
    c, s = run(["git", "-c", "core.quotepath=false", "ls-files", "-co", "--exclude-standard", "-z"], ROOT, 120)
    files = [f for f in s.split("\0") if f]
    hard, soft = [], []
    for rel in files:
        if ALLOW_PATH.search(rel) or "/build" in rel or "/node_modules/" in rel or "/target/" in rel:
            continue
        p = ROOT / rel
        try:
            data = p.read_bytes()
        except OSError:
            continue
        if b"\0" in data[:4096]:
            continue
        for i, line in enumerate(data.decode("utf-8", "replace").splitlines(), 1):
            if not (NAME_RE.search(line) or CODE_ID_RE.search(line)):
                continue
            is_doc = rel.endswith(".md")
            if CODE_ID_RE.search(line) and not is_doc:
                hard.append(f"{rel}:{i}: {line.strip()[:100]}")
            elif not (is_doc or ALLOW_LINE.search(line)):
                hard.append(f"{rel}:{i}: {line.strip()[:100]}")
            else:
                soft.append(f"{rel}:{i}")
    check(f"代码、脚本、配置里没有残留的旧名字（{len(files)} 个文件）", not hard, f"{len(hard)} 处，例如 " + " ‖ ".join(hard[:6]))
    if soft:
        record("注意", f"文档和迁移说明里有 {len(soft)} 处旧名字（属于改名说明或历史记录）", "、".join(soft[:5]) + (" …" if len(soft) > 5 else ""))
    # 文件名
    bad_names = [f for f in files if not ALLOW_PATH.search(f) and re.search(r"(^|/)(pos_|picoos|picolink|PicoPixel)", f, re.I)]
    check("文件名和目录名里没有旧名字", not bad_names, "、".join(bad_names[:8]))
    check("旧目录 picoos/、picolink/ 已不存在", not (ROOT / "picoos").exists() and not (ROOT / "picolink").exists())


# ------------------------------------------------------------------ 3 版本号与名字

def t_versions() -> None:
    out("\n[3] 版本号和对外名字")
    cm = text_of(FC / "CMakeLists.txt")
    ver = (re.search(r'set\(PROJECT_VER\s+"([^"]+)"\)', cm) or [None, "?"])[1]
    check("固件工程名是 fangcunos", re.search(r"project\(fangcunos\)", cm) is not None)
    hist = FC / "tools" / "flash_history.csv"
    last = "0.0.0"
    if hist.exists():
        rows = [r.split(",") for r in text_of(hist).splitlines()[1:] if r.strip()]
        if rows:
            last = max((r[2] for r in rows), key=lambda v: tuple(int(x) for x in re.findall(r"\d+", v)))
    vt = lambda v: tuple(int(x) for x in re.findall(r"\d+", v))
    if vt(ver) == vt(last):
        record("注意", f"FangCunOS {ver} 已经烧录过；下次改动要先升版本号")
    else:
        check(f"FangCunOS 版本 {ver} 大于上一次烧录的 {last}", vt(ver) > vt(last))
    check(f"FangCunOS 版本 {ver} 不低于改名版 0.6.0", vt(ver) >= (0, 6, 0), ver)
    conf = json.loads(text_of(LINK / "src-tauri" / "tauri.conf.json"))
    cargo = re.search(r'^version\s*=\s*"([^"]+)"', text_of(LINK / "src-tauri" / "Cargo.toml"), re.M)
    pkg = json.loads(text_of(LINK / "package.json"))
    lock = json.loads(text_of(LINK / "package-lock.json"))
    vs = {"tauri.conf.json": conf.get("version"), "Cargo.toml": cargo.group(1) if cargo else None,
          "package.json": pkg.get("version"), "package-lock.json": lock.get("version")}
    lv = next(iter(vs.values()))
    check(f"FCLink 版本四处一致且不低于改名版 0.4.0：{vs}", len(set(vs.values())) == 1 and lv and vt(lv) >= (0, 4, 0), str(vs))
    # 2026-12-21: the desktop app is called 方寸 (0.4.1 on); FCLink names the link protocol.
    check("电脑端产品名、窗口标题是“方寸”，程序 fclink.exe，标识不变",
          conf.get("productName") == "方寸" and conf.get("mainBinaryName") == "fclink"
          and conf.get("identifier") == "com.fangcun.fclink"
          and all(w.get("title") == "方寸" for w in conf.get("app", {}).get("windows", [])),
          f"{conf.get('productName')} / {conf.get('identifier')}")
    check("npm 包名和 crate 名", pkg.get("name") == "fclink" and re.search(r'^name\s*=\s*"fclink"', text_of(LINK / "src-tauri" / "Cargo.toml"), re.M) is not None)
    h = text_of(FC / "components" / "fc_api" / "include" / "fc_api.h")
    major = re.search(r"#define\s+FC_API_VERSION_MAJOR\s+(\d+)", h)
    minor = re.search(r"#define\s+FC_API_VERSION_MINOR\s+(\d+)", h)
    api = f"{major.group(1)}.{minor.group(1)}" if major and minor else "?"
    csv = text_of(FC / "components" / "fc_api" / "api_symbols.csv")
    sym = text_of(FC / "components" / "fc_api" / "fc_api_symbols.c")
    check(f"应用接口版本 1.0，且头文件、白名单、符号表一致（{api}）",
          api == "1.0" and "# api_version,1.0" in csv and "App API 1.0" in sym)
    names = re.findall(r"^\+,([A-Za-z_0-9]+)", csv, re.M)
    fc_names = [n for n in names if n.startswith("fc_")]
    check(f"白名单里的系统接口都是 fc_ 开头（{len(fc_names)} 个）", fc_names and not [n for n in names if n.startswith("pos_")])
    ota = text_of(FC / "components" / "fc_services" / "logic" / "fc_link_logic.h") + text_of(FC / "components" / "fc_services" / "logic" / "fc_link_logic.c")
    check("设备端 Wi-Fi 升级只认工程名 fangcunos", re.search(r'FC_OTA_PROJECT_NAME\s+"fangcunos"', ota) is not None)
    img = text_of(LINK / "src-tauri" / "core" / "src" / "proto" / "image.rs")
    check("FCLink 只认工程名 fangcunos", 'EXPECTED_PROJECT: &str = "fangcunos"' in img)
    disc = text_of(LINK / "src-tauri" / "core" / "src" / "proto" / "discovery.rs")
    frame = text_of(LINK / "src-tauri" / "core" / "src" / "proto" / "frame.rs")
    link_c = text_of(FC / "components" / "fc_link" / "fc_link.c") + text_of(FC / "components" / "fc_link" / "fc_link_http.c")
    check("协议名字两端一致：FCLINK? / FCF1 / application/x-fclink-frame",
          'b"FCLINK?"' in disc and '"FCLINK?"' in link_c and 'b"FCF1"' in frame and "application/x-fclink-frame" in link_c)
    card = text_of(FC / "tools" / "prepare_card.ps1")
    check("TF 卡默认卷标 FANGCUN", "$Label = 'FANGCUN'" in card)
    nvs = "".join(text_of(p) for p in (FC / "components").rglob("*.[ch]") if "vendor" not in p.parts and "test_host" not in p.parts)
    spaces = sorted(set(re.findall(r'"(fangcun_[a-z]+)"', nvs)))
    check(f"NVS 命名空间：{spaces}", {"fangcun_cfg", "fangcun_net", "fangcun_apps", "fangcun_link"} <= set(spaces)
          and all(len(s) <= 15 for s in spaces))


# ------------------------------------------------------------------ 4 字体

def t_fonts() -> None:
    out("\n[4] 字体")
    try:
        from fontTools.ttLib import TTFont
    except ImportError:
        record("跳过", "字体检查", "没有 fonttools（用 py -3.10 运行）")
        return
    for name in ("fangcun_ui_regular.ttf", "fangcun_ui_bold.ttf"):
        t = TTFont(str(FC / "assets" / "fonts" / name))
        cm = t.getBestCmap()
        fam = t["name"].getDebugName(1)
        check(f"{name}：有“方”“寸”，字体族名 FangCunOS UI", ord("方") in cm and ord("寸") in cm and fam == "FangCunOS UI", f"族名 {fam}")
    for name in ("FCPixel.woff", "FCPixelMono.woff"):
        p = LINK / "src" / "assets" / "fonts" / name
        if not p.exists():
            check(f"FCLink 字体 {name} 存在", False)
            continue
        cm = TTFont(str(p)).getBestCmap()
        check(f"FCLink 字体 {name}：有“方”“寸”", ord("方") in cm and ord("寸") in cm)


# ------------------------------------------------------------------ 5 固件主机测试

def t_host() -> None:
    out("\n[5] 固件主机测试")
    code, txt = run([PY, "tools/run_host_tests.py"], FC, 1800)
    have = {k: int(v) for k, v in re.findall(r"^PASS\s+(\S+): (\d+) cases", txt, re.M)}
    base = {}
    if (BASELINE / "host_tests.txt").exists():
        base = {k.replace("pos_", "fc_"): int(v) for k, v in re.findall(r"^PASS\s+(\S+): (\d+) cases", text_of(BASELINE / "host_tests.txt"), re.M)}
    m = re.search(r"host tests: (\d+) of (\d+) programs passed", txt)
    check(f"主机测试全部通过（{m.group(0) if m else '没有汇总行'}）", code == 0 and m is not None and m.group(1) == m.group(2),
          tail("\n".join(l for l in txt.splitlines() if "FAIL" in l or "error" in l), 8))
    fewer = {k: (base[k], have.get(k)) for k in base if (have.get(k) or 0) < base[k]}
    check(f"每个测试程序的用例数不少于改名前（{sum(have.values())} 个，基线 {sum(base.values())} 个）", not fewer, str(fewer))
    extra = sorted(set(have) - set(base))
    if extra:
        record("注意", f"新增的测试程序：{extra}")


# ------------------------------------------------------------------ 6 SDK

def t_sdk() -> None:
    out("\n[6] 应用 SDK")
    tests = sorted((FC / "sdk" / "tools").glob("test_*.py"))
    if not tests:
        check("SDK 有测试", False)
    for t in tests:
        code, txt = run([PY, str(t)], FC / "sdk" / "tools", 600)
        m = re.search(r"Ran (\d+) tests?", txt)
        check(f"{t.name}（{m.group(1) if m else '?'} 个用例）", code == 0 and ("OK" in txt or not m), tail(txt, 6))
    dist = sorted((FC / "sdk" / "dist").glob("fangcun-sdk-*")) if (FC / "sdk" / "dist").exists() else []
    old = sorted((FC / "sdk" / "dist").glob("picoos-sdk-*")) if (FC / "sdk" / "dist").exists() else []
    check(f"SDK 发布包已按 1.0 重新生成（{[d.name for d in dist]}）",
          any(d.name.startswith("fangcun-sdk-1.0") for d in dist) and not old, f"旧包 {[d.name for d in old]}")
    for ex in ("hello", "sketch"):
        aj = FC / "sdk" / "examples" / ex / "app.json"
        if aj.exists():
            j = json.loads(text_of(aj))
            check(f"示例 {ex} 的 id 是 com.fangcun.{ex}", j.get("id") == f"com.fangcun.{ex}", j.get("id"))


# ------------------------------------------------------------------ 7 FCLink

def t_fclink() -> None:
    out("\n[7] FCLink")
    env = native_env()
    code, txt = run(["cargo", "test"], LINK / "src-tauri", 3600, env)
    passed = sum(int(x) for x in re.findall(r"test result: ok\. (\d+) passed", txt))
    failed = sum(int(x) for x in re.findall(r"(\d+) failed", txt))
    base = sum(int(x) for x in re.findall(r"test result: ok\. (\d+) passed", text_of(BASELINE / "cargo_test.txt"))) \
        if (BASELINE / "cargo_test.txt").exists() else 55
    check(f"cargo test：{passed} 通过（基线 {base}）", code == 0 and failed == 0 and passed >= base, tail(txt, 10))
    code, txt = run("npm.cmd test", LINK, 600, env, shell=True)
    m = re.search(r"(?:ℹ|#) pass (\d+)", txt)
    f = re.search(r"(?:ℹ|#) fail (\d+)", txt)
    check(f"npm test：{m.group(1) if m else '?'} 通过", code == 0 and f is not None and f.group(1) == "0", tail(txt, 8))
    code, txt = run("npm.cmd run build", LINK, 900, env, shell=True)
    check("前端构建（tsc --noEmit + vite build）", code == 0, tail(txt, 8))
    dist = LINK / "dist" / "index.html"
    if dist.exists():
        check("构建出的页面标题是“方寸”", "<title>方寸" in text_of(dist), "")


# ------------------------------------------------------------------ 8 构建产物

def parse_app_desc(data: bytes) -> dict:
    if len(data) < 256 or data[0] != 0xE9:
        raise ValueError("不是 ESP 镜像")
    d = 24 + 8
    magic = struct.unpack_from("<I", data, d)[0]
    if magic != 0xABCD5432:
        raise ValueError("找不到 esp_app_desc_t")
    cstr = lambda b: b.split(b"\0", 1)[0].decode("utf-8", "replace")
    return {"version": cstr(data[d + 16:d + 48]), "project": cstr(data[d + 48:d + 80])}


def t_artifacts() -> None:
    out("\n[8] 构建产物")
    binp = FC / "build" / "fangcunos.bin"
    if not binp.exists():
        check("固件 fangcunos/build/fangcunos.bin 存在", False, "先构建（--build）")
    else:
        data = binp.read_bytes()
        try:
            desc = parse_app_desc(data)
        except ValueError as e:
            desc = {"version": "?", "project": str(e)}
        ver = re.search(r'set\(PROJECT_VER\s+"([^"]+)"\)', text_of(FC / "CMakeLists.txt")).group(1)
        check(f"固件镜像：工程名 {desc['project']}，版本 {desc['version']}，{len(data)} 字节（上限 {MAX_IMAGE}）",
              desc["project"] == "fangcunos" and desc["version"] == ver and len(data) <= MAX_IMAGE)
        srcs = [p for p in (FC / "components").rglob("*.[ch]") if "test_host" not in p.parts] + list((FC / "apps_builtin").rglob("*.[ch]"))
        newest = max(p.stat().st_mtime for p in srcs)
        check("固件镜像比所有固件源码新（不是旧构建）", binp.stat().st_mtime >= newest - 1,
              f"最新的源码比镜像晚 {int(newest - binp.stat().st_mtime)} 秒")
    exe = LINK / "src-tauri" / "target" / "release" / "fclink.exe"
    check(f"FCLink 程序 {exe.relative_to(ROOT).as_posix()} 存在", exe.exists(), "先构建（--build）")
    conf = json.loads(text_of(LINK / "src-tauri" / "tauri.conf.json"))
    stem = f"{conf.get('productName')}_{conf.get('version')}"
    nsis = LINK / "src-tauri" / "target" / "release" / "bundle" / "nsis"
    bundles = list(nsis.glob(f"{stem}*.exe")) if nsis.exists() else []
    if bundles:
        check(f"安装包 {bundles[0].name}", True)
    else:
        record("注意", f"没有找到 {stem} 安装包", "tauri:build:gnu 会生成")


def t_build() -> None:
    out("\n[0] 构建")
    t0 = time.time()
    code, txt = powershell(FC / "tools" / "idf.ps1", ["build"], FC, 3600)
    check(f"固件构建（{int(time.time() - t0)} 秒）", code == 0, tail(txt, 10))
    t0 = time.time()
    code, txt = run("npm.cmd run tauri:build:gnu", LINK, 5400, native_env(), shell=True)
    check(f"FCLink 安装包构建（{int(time.time() - t0)} 秒）", code == 0, tail(txt, 10))


# ------------------------------------------------------------------ 9 真机

def _broadcast_targets() -> list:
    """Windows 多网卡时 255.255.255.255 可能走错网卡；再对每块网卡的 /24 子网各广播一次。"""
    out_ = ["255.255.255.255"]
    try:
        ips = {a[4][0] for a in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET)}
    except OSError:
        ips = set()
    for ip in sorted(ips):
        if not ip.startswith(("127.", "169.254.")):
            out_.append(ip.rsplit(".", 1)[0] + ".255")
    return out_


def discover(probe: bytes, seconds: float = 4.0) -> dict:
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    s.bind(("0.0.0.0", 0))
    s.settimeout(0.3)
    found, t0, last = {}, time.time(), 0.0
    while time.time() - t0 < seconds:
        if time.time() - last > 1.0:
            last = time.time()
            for dst in _broadcast_targets():
                try:
                    s.sendto(probe, (dst, 7881))
                except OSError:
                    pass
        try:
            data, addr = s.recvfrom(2048)
            h = json.loads(data.decode("utf-8"))
            found[h.get("device_id", addr[0])] = (addr[0], h)
        except (socket.timeout, ConnectionResetError, ValueError):
            continue
    s.close()
    return found


def t_device(host: str | None, port: str | None, apps: bool = False) -> None:
    out("\n[9] 真机")
    sys.path.insert(0, str(LINK / "tests"))
    import e2e_device as e2e   # noqa: E402  只借用它的 HTTP 客户端

    src_ver = re.search(r'set\(PROJECT_VER\s+"([^"]+)"\)', text_of(FC / "CMakeLists.txt")).group(1)
    # 设备上应当是最近一次烧录的版本（flash_history.csv 最后一行），不一定等于源码版本
    rows = [r.split(",") for r in text_of(FC / "tools" / "flash_history.csv").splitlines()[1:] if r.strip()]
    ver = rows[-1][2] if rows else src_ver
    if ver != src_ver:
        record("注意", f"源码已是 {src_ver}，设备上应是最近烧录的 {ver}（新版本还没烧）")
    found = discover(b"FCLINK?")
    old = discover(b"PICOLINK?", 3.0)
    check("旧探测串 PICOLINK? 没有设备回应（新固件只认 FCLINK?）", not old, str({k: v[1].get("os") for k, v in old.items()}))
    if host is None:
        if len(found) != 1:
            check("UDP 发现：局域网里恰好找到一台 FangCunOS 设备", False,
                  f"找到 {len(found)} 台；请唤醒设备、打开“电脑连接”，或用 --host 指定")
            return
        (did, (host, hello)), = found.items()
    else:
        hello = e2e.Device(host, 7880).req("GET", "hello", auth=False, timeout=5).json or {}
        did = hello.get("device_id")
    check(f"hello：os={hello.get('os')} os_version={hello.get('os_version')} name={hello.get('name')}",
          hello.get("os") == "FangCunOS" and hello.get("os_version") == ver and str(hello.get("name", "")).startswith("Pico-"))

    dev = e2e.Device(host, int(hello.get("port", 7880)))
    tok = e2e.load_tokens().get(did)
    if not tok:
        record("跳过", "配对迁移检查", "fclink/tests/.e2e_token.json 里没有这台设备的令牌")
    else:
        dev.token = tok
        r = dev.req("GET", "info")
        check("改名前保存的配对令牌仍然有效（证明 NVS 配对表从 picoos_link 迁移到了 fangcun_link）", r.status == 200, repr(r))
        if r.status == 200:
            info = r.json or {}
            check(f"info：os_version={info.get('os_version')} api={info.get('api')}", info.get("os_version") == ver and info.get("api") == "1.0")
            settings = info.get("settings") or {}
            check(f"设置项读得出来（{len(settings)} 项，证明 fangcun_cfg 可用）", len(settings) > 0, str(settings))
            net = info.get("net") or {}
            check(f"设备连着 Wi-Fi（{net.get('ssid')}），证明已保存的网络迁移成功", bool(net.get("ip")), str(net))
            r = dev.req("GET", "apps")
            if r.status == 200:
                apps = (r.json or {}).get("apps", [])
                olds = [a for a in apps if a.get("id", "").startswith("com.picoos.")]
                bad = [a["id"] for a in olds if a.get("runnable") or a.get("reason") != "应用过旧"]
                check(f"旧应用（{len(olds)} 个）都被判为“应用过旧”、不能启动", not bad, "、".join(bad))
                news = [a for a in apps if a.get("id", "").startswith("com.fangcun.")]
                if news:
                    record("通过" if all(a.get("runnable") for a in news if not a.get("disabled")) else "失败",
                           f"新应用（{len(news)} 个）都能启动：" + "、".join(a["id"] for a in news))
            else:
                record("注意", f"GET /apps → {r.status}", "可能没插卡")

    # 协议端到端（可撤销操作；需要人输入配对码时会因为没有输入而失败）
    code, txt = run([PY, str(LINK / "tests" / "e2e_device.py"), "--host", f"{host}:{dev.port}"], LINK, 900)
    m = re.search(r"结果：(\d+) 通过，(\d+) 失败", txt)
    check(f"FCLink 协议端到端 e2e_device.py（{m.group(0) if m else '无汇总'}）", code == 0, tail(txt, 12))

    if apps:
        # 应用全流程：安装、启动停止、缺接口、未响应保护、崩溃停用、卸载（设备会重启 3 次）
        code, txt = run([PY, str(ROOT / "tools" / "device_apps_test.py"), "--host", host], ROOT, 1200)
        m = re.search(r"结果：(\d+) 通过，(\d+) 失败", txt)
        check(f"应用全流程 device_apps_test.py（{m.group(0) if m else '无汇总'}）", code == 0, tail(txt, 12))

    if port:
        log = ROOT / ".rename_work" / "boot_log.txt"
        code, txt = run([PY, str(FC / "tools" / "serial_log.py"), "--port", port, "--seconds", "40", "--out", str(log),
                         "--reset", "--until", "desktop"], FC, 120)
        if log.exists():
            s = text_of(log)
            check("串口日志：开机到桌面", "desktop" in s.lower(), tail(s, 5))
            check("串口日志：没有闸门拒绝和崩溃", not re.search(r"guard.*den|abort\(\)|Guru Meditation|panic", s, re.I),
                  tail("\n".join(l for l in s.splitlines() if re.search(r"den|abort|panic|Guru", l, re.I)), 5))
            check("串口日志：不含 Wi-Fi 密码或令牌", tok is None or tok not in s)
        else:
            record("失败", f"串口 {port} 抓日志", tail(txt, 5))


# ------------------------------------------------------------------ 主程序

STEPS = [("redlines", t_redlines), ("residual", t_residual), ("versions", t_versions), ("fonts", t_fonts),
         ("host", t_host), ("sdk", t_sdk), ("fclink", t_fclink), ("artifacts", t_artifacts)]


def main() -> int:
    ap = argparse.ArgumentParser(description="FangCunOS / FCLink 全自动测试")
    ap.add_argument("--build", action="store_true", help="先构建固件和 FCLink")
    ap.add_argument("--device", action="store_true", help="加真机项目")
    ap.add_argument("--host", help="设备 IP（不写就广播发现）")
    ap.add_argument("--port", help="串口（例如 COM6）；给了才抓开机日志，会让设备重启一次")
    ap.add_argument("--apps", action="store_true", help="真机项目里加应用全流程（会装测试应用、让设备重启 3 次）")
    ap.add_argument("--only", help="只跑名字里含这段文字的项目")
    a = ap.parse_args()
    if not (FC.is_dir() and LINK.is_dir()):
        print("找不到 fangcunos/ 或 fclink/，请在仓库根目录运行")
        return 2
    t0 = time.time()
    out(f"FangCunOS / FCLink 全自动测试  {time.strftime('%Y-%m-%d %H:%M:%S')}  root={ROOT}")
    if a.build and (not a.only or "build" in a.only):
        t_build()
    for name, fn in STEPS:
        if a.only and a.only not in name:
            continue
        try:
            fn()
        except Exception as e:   # 一个项目出错不影响其他项目
            record("失败", f"{name} 执行出错", f"{type(e).__name__}: {e}")
    if a.device and (not a.only or "device" in a.only):
        try:
            t_device(a.host, a.port, a.apps)
        except Exception as e:
            record("失败", "真机项目执行出错", f"{type(e).__name__}: {e}")
    n = {s: sum(1 for r in RESULTS if r[0] == s) for s in ("通过", "失败", "跳过", "注意")}
    out(f"\n结果：{n['通过']} 通过，{n['失败']} 失败，{n['跳过']} 跳过，{n['注意']} 注意  （{int(time.time() - t0)} 秒）")
    for s, name, d in RESULTS:
        if s != "通过":
            out(f"  [{s}] {name}" + (f"  —— {d}" if d else ""))
    REPORT.parent.mkdir(exist_ok=True)
    REPORT.write_text("\n".join(LOG) + "\n", encoding="utf-8")
    return 1 if n["失败"] else 0


if __name__ == "__main__":
    sys.exit(main())
