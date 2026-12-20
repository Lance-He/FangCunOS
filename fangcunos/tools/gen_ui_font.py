#!/usr/bin/env python3
"""Generate the FangCunOS UI fonts (M2 spec §5.3).

    assets/fonts/fangcun_ui_regular.ttf   wght 450: ASCII, GB2312 level-1 hanzi (3755),
                                         common CJK punctuation, "… · × ← → ▲ ▼",
                                         every UI string character found in the sources
    assets/fonts/fangcun_ui_bold.ttf      wght 700: ASCII, every UI string character

Source: firmware/sdcard/fonts/ChillDuanSansVF.ttf (SIL OFL 1.1, read-only archive).
The output is a Modified Version under the OFL, so it is renamed "FangCunOS UI" (the
source's Reserved Font Names are 'Duan' and 'Source'); copyright (name ID 0) and
license (13, 14) records are kept verbatim. assets/fonts/OFL.txt is copied from the
source folder and assets/fonts/SOURCE.md records how the files were made.

UI characters are scanned from string literals in .c / .h files under apps_builtin/,
components/fc_services/, components/fc_api/ and main/. Re-run this script whenever
UI strings change; the firmware build itself never runs Python.

If a font exceeds its size limit the script stops with an error; it never drops
characters on its own.

Usage: gen_ui_font.py [--src PATH] [--check]
    --check   regenerate into a temp dir and report whether the committed files
              differ (exit 1 if they do), without touching assets/.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import re
import shutil
import sys
import tempfile
from pathlib import Path

FANGCUNOS = Path(__file__).resolve().parents[1]
PROJECT = FANGCUNOS.parent
DEFAULT_SRC = PROJECT / "firmware" / "sdcard" / "fonts" / "ChillDuanSansVF.ttf"
OUT_DIR = FANGCUNOS / "assets" / "fonts"
SCAN_DIRS = ["apps_builtin", "components/fc_services", "components/fc_api", "main"]

REGULAR_WGHT = 450
BOLD_WGHT = 700
REGULAR_MAX = int(1.8 * 1024 * 1024)
BOLD_MAX = int(0.3 * 1024 * 1024)

FAMILY = "FangCunOS UI"
PS_FAMILY = "FangCunOSUI"
VERSION = "1.0"

CJK_PUNCT = "，。、；：？！“”‘’（）《》〈〉【】「」『』〔〕—…～·￥％＋－＝／：．"
EXTRA_SYMBOLS = "… · × ← → ▲ ▼"

STRING_RE = re.compile(r'"(?:\\.|[^"\\\n])*"')
COMMENT_RE = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)


def ascii_printable() -> str:
    return "".join(chr(i) for i in range(0x20, 0x7F))


def gb2312_level1() -> str:
    """The 3755 level-1 hanzi: rows 16..55 (0xB0..0xD7), row 55 has 89 code points."""
    out = []
    for hi in range(0xB0, 0xD8):
        last = 0xF9 if hi == 0xD7 else 0xFE
        for lo in range(0xA1, last + 1):
            out.append(bytes((hi, lo)).decode("gb2312"))
    assert len(out) == 3755, len(out)
    return "".join(out)


def unescape(literal: str) -> str:
    body = literal[1:-1]
    # Only the escapes that can hide printable text matter; \x / octal escapes in UI
    # strings would not be UTF-8 hanzi anyway.
    return (body.replace("\\\\", "\0").replace("\\n", "\n").replace("\\t", "\t")
            .replace('\\"', '"').replace("\\'", "'").replace("\0", "\\"))


def scan_sources(root: Path) -> tuple[str, list[Path]]:
    texts: list[str] = []
    files: list[Path] = []
    for rel in SCAN_DIRS:
        d = root / rel
        if not d.is_dir():
            continue
        for path in sorted(list(d.rglob("*.c")) + list(d.rglob("*.h"))):
            files.append(path)
            data = path.read_text(encoding="utf-8", errors="replace")
            # Drop comments first so quotes inside comments do not start "strings".
            data = COMMENT_RE.sub(lambda m: " " if m.group(0).startswith("/*") else "", data)
            for match in STRING_RE.finditer(data):
                texts.append(unescape(match.group(0)))
    return "".join(texts), files


def chars_of(*parts: str) -> str:
    seen = set()
    for part in parts:
        for ch in part:
            if ord(ch) < 0x20 or ch == "\x7f" or ch == "�":
                continue
            seen.add(ch)
    return "".join(sorted(seen, key=ord))


def rename(font, style: str) -> None:
    """Own family name for the Modified Version; keep copyright and license."""
    name = font["name"]
    keep = {0, 5, 7, 8, 9, 10, 11, 12, 13, 14}
    name.names = [r for r in name.names if r.nameID in keep and r.platformID == 3]
    full = f"{FAMILY} {style}"
    ps = f"{PS_FAMILY}-{style}"
    values = {
        1: FAMILY,
        2: style,
        3: f"{VERSION};FangCunOS;{ps}",
        4: full,
        5: f"Version {VERSION}; FangCunOS UI (modified from source version 1.300)",
        6: ps,
        16: FAMILY,
        17: style,
    }
    for name_id, value in values.items():
        name.setName(value, name_id, 3, 1, 0x409)
    # Windows-only records are enough for stb_truetype; drop the empty Mac cmap/name.
    font["OS/2"].usWeightClass = BOLD_WGHT if style == "Bold" else REGULAR_WGHT
    fs = font["OS/2"].fsSelection & ~0b1100001  # clear ITALIC, BOLD, REGULAR
    font["OS/2"].fsSelection = fs | (0b100000 if style == "Bold" else 0b1000000)
    mac = font["head"].macStyle & ~1
    font["head"].macStyle = mac | (1 if style == "Bold" else 0)
    for record in name.names:
        text = record.toUnicode()
        if record.nameID not in (0, 9, 13, 14) and ("Duan" in text or "Source" in text):
            raise SystemExit(f"name ID {record.nameID} still carries a reserved font name: {text!r}")


def build(src: Path, wght: int, text: str, style: str, dest: Path) -> int:
    from fontTools.subset import Options, Subsetter
    from fontTools.ttLib import TTFont
    from fontTools.varLib.instancer import instantiateVariableFont

    vf = TTFont(src)
    font = instantiateVariableFont(vf, {"wght": wght}, inplace=False, updateFontNames=False)
    vf.close()
    options = Options()
    options.layout_features = []          # stb_truetype ignores GSUB/GPOS
    options.notdef_outline = True
    options.recommended_glyphs = True
    options.hinting = False
    options.name_IDs = ["*"]
    options.name_legacy = True
    options.name_languages = ["*"]
    options.glyph_names = False
    options.ignore_missing_glyphs = True
    options.drop_tables += ["GSUB", "GPOS", "GDEF", "STAT", "DSIG"]
    subsetter = Subsetter(options=options)
    subsetter.populate(text=text)
    subsetter.subset(font)
    rename(font, style)
    font.recalcTimestamp = False          # reproducible output (keeps the source's head.modified)
    buf = io.BytesIO()
    font.save(buf)
    font.close()
    data = buf.getvalue()
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(data)
    return len(data)


def missing_in(src: Path, text: str) -> str:
    from fontTools.ttLib import TTFont
    f = TTFont(src, lazy=True)
    cmap = f.getBestCmap()
    f.close()
    return "".join(ch for ch in text if ord(ch) not in cmap and ch != " ")


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fp:
        for chunk in iter(lambda: fp.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def write_source_md(out_dir: Path, src: Path, ui_chars: str, regular: str, bold: str,
                    sizes: dict[str, int], files: list[Path]) -> None:
    import fontTools
    try:
        src_rel = src.resolve().relative_to(PROJECT).as_posix()
    except ValueError:
        src_rel = src.as_posix()
    non_ascii_ui = "".join(ch for ch in ui_chars if ord(ch) > 0x7E)
    lines = [
        "# FangCunOS UI 字体来源",
        "",
        "由 `fangcunos/tools/gen_ui_font.py` 生成，不要手工编辑本目录下的 ttf。",
        "",
        "| 项 | 内容 |",
        "| :--- | :--- |",
        f"| 源文件 | `{src_rel}`（ChillDuanSans VF 1.300，SIL OFL 1.1，许可原文见本目录 `OFL.txt`） |",
        f"| 源文件 SHA-256 | `{sha256(src)}` |",
        f"| fontTools | {fontTools.version} |",
        f"| 生成命令 | `python tools/gen_ui_font.py`（在 `fangcunos/` 下） |",
        f"| 改名 | 族名 `{FAMILY}`（OFL 修改版不得使用保留字体名 'Duan'、'Source'）；name 表 0、13、14 号版权与许可记录原样保留 |",
        "",
        "| 文件 | 字重 | 字符数 | 大小 | SHA-256 |",
        "| :--- | :--- | :--- | :--- | :--- |",
        f"| `fangcun_ui_regular.ttf` | wght {REGULAR_WGHT} | {len(regular)} | {sizes['regular']} B（上限 {REGULAR_MAX}） | `{sha256(out_dir / 'fangcun_ui_regular.ttf')}` |",
        f"| `fangcun_ui_bold.ttf` | wght {BOLD_WGHT} | {len(bold)} | {sizes['bold']} B（上限 {BOLD_MAX}） | `{sha256(out_dir / 'fangcun_ui_bold.ttf')}` |",
        "",
        "步骤：`fontTools.varLib.instancer` 固定 wght → `fontTools.subset`（去掉 hinting、GSUB/GPOS/GDEF/STAT）→ 改名。",
        "",
        "常规体字符集：ASCII 可打印字符、GB2312 一级汉字 3755 个、常用中文标点、`… · × ← → ▲ ▼`、界面用字。",
        "粗体字符集：ASCII 可打印字符、界面用字。粗体缺的字由 `fc_ui` 从常规体合成加粗。",
        "",
        f"界面用字扫描目录：{'、'.join('`' + d + '/`' for d in SCAN_DIRS)}（`.c` / `.h` 字符串字面量，共 {len(files)} 个文件）。",
        "",
        f"本次扫描到的非 ASCII 界面用字（{len(non_ascii_ui)} 个）：",
        "",
        "```",
        non_ascii_ui or "(无)",
        "```",
        "",
    ]
    (out_dir / "SOURCE.md").write_text("\n".join(lines), encoding="utf-8", newline="\n")


def generate(src: Path, out_dir: Path) -> int:
    ui_text, files = scan_sources(FANGCUNOS)
    ui_chars = chars_of(ui_text)
    regular = chars_of(ascii_printable(), gb2312_level1(), CJK_PUNCT, EXTRA_SYMBOLS, ui_chars)
    bold = chars_of(ascii_printable(), ui_chars)
    print(f"scanned {len(files)} source files, {len(ui_chars)} distinct UI characters")
    missing = missing_in(src, regular)
    if missing:
        print(f"note: source font lacks {len(missing)} requested characters: {missing!r}")

    sizes = {}
    for style, wght, text, limit, fname in (
        ("Regular", REGULAR_WGHT, regular, REGULAR_MAX, "fangcun_ui_regular.ttf"),
        ("Bold", BOLD_WGHT, bold, BOLD_MAX, "fangcun_ui_bold.ttf"),
    ):
        dest = out_dir / fname
        size = build(src, wght, text, style, dest)
        print(f"wrote {dest.name}: {len(text)} chars, {size} bytes (limit {limit})")
        if size > limit:
            dest.unlink()
            print(f"FAIL  {fname} is {size} bytes, over the {limit} byte limit; "
                  "reduce the character set by hand (nothing was dropped automatically)", file=sys.stderr)
            return 1
        sizes[style.lower()] = size

    shutil.copyfile(src.parent / "OFL.txt", out_dir / "OFL.txt")
    write_source_md(out_dir, src, ui_chars, regular, bold, sizes, files)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--src", type=Path, default=DEFAULT_SRC)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    if not args.src.is_file() or not (args.src.parent / "OFL.txt").is_file():
        print(f"missing source font or its OFL.txt: {args.src}", file=sys.stderr)
        return 1
    if not args.check:
        return generate(args.src, OUT_DIR)
    with tempfile.TemporaryDirectory(prefix="fangcun_font_") as tmp:
        rc = generate(args.src, Path(tmp))
        if rc:
            return rc
        stale = [n for n in ("fangcun_ui_regular.ttf", "fangcun_ui_bold.ttf", "OFL.txt")
                 if not (OUT_DIR / n).is_file()
                 or (OUT_DIR / n).read_bytes() != (Path(tmp) / n).read_bytes()]
        if stale:
            print(f"STALE {', '.join(stale)}: run tools/gen_ui_font.py")
            return 1
        print("fonts up to date")
        return 0


if __name__ == "__main__":
    sys.exit(main())
