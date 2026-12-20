#!/usr/bin/env python3
"""把 Fusion Pixel Font 12px 简体版子集化，打进 PicoLink。

用法（需要 fonttools；本机是 py -3.10 里的 fonttools 4.56）：
  py -3.10 -I tools/subset_font.py <fusion-pixel-12px-proportional-zh_hans.ttf> <fusion-pixel-12px-monospaced-zh_hans.ttf>

字体来源：https://github.com/TakWolf/fusion-pixel-font  2026.11.10 版，SIL OFL 1.1。
许可证文件在 public/licenses/fonts/，随应用一起分发。

保留的字符：
  1. ASCII 可打印字符和常用中文标点、界面用到的符号；
  2. PicoLink 自己的源码（界面 + Rust 后端的提示文字）里出现的所有字符；
  3. picoos 源码里出现的中文（设备返回的错误说明、APP 名字等，只读）；
  4. GB2312 一级汉字（3755 个常用字），让设备上的 APP 名字、原因说明大多能用像素字显示。
其他字符回退到系统字体。

输出 woff（zlib 压缩；本机没有 brotli，所以不是 woff2）到 src/assets/fonts/。
"""

import os
import sys
from pathlib import Path

from fontTools import subset
from fontTools.ttLib import TTFont

ROOT = Path(__file__).resolve().parent.parent  # picolink/
OUT = ROOT / "src" / "assets" / "fonts"

EXTRA = "·×✓…—–“”‘’（）【】《》「」，。、：；！？￥％＋－＝←→↑↓●◌○◀▶▲▼■□★☆√"


def source_chars():
    chars = set()
    roots = [
        (ROOT / "src", {".ts", ".tsx", ".css", ".html"}),
        (ROOT / "src-tauri" / "src", {".rs"}),
        (ROOT / "src-tauri" / "core" / "src", {".rs"}),
        (ROOT.parent / "picoos", {".c", ".h", ".json", ".cpp"}),
    ]
    for base, exts in roots:
        if not base.exists():
            continue
        for dirpath, dirnames, filenames in os.walk(base):
            dirnames[:] = [d for d in dirnames if d not in ("build", "node_modules", "target", "managed_components", ".git")]
            for fn in filenames:
                if Path(fn).suffix not in exts:
                    continue
                try:
                    text = (Path(dirpath) / fn).read_text(encoding="utf-8")
                except (UnicodeDecodeError, OSError):
                    continue
                for c in text:
                    if ord(c) >= 0x80:
                        chars.add(c)
    return chars


def gb2312_level1():
    out = set()
    for hi in range(0xB0, 0xD8):
        for lo in range(0xA1, 0xFF):
            try:
                out.add(bytes([hi, lo]).decode("gb2312"))
            except UnicodeDecodeError:
                pass
    return out


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(2)
    prop, mono = sys.argv[1], sys.argv[2]
    chars = {chr(c) for c in range(0x20, 0x7F)} | set(EXTRA) | source_chars() | gb2312_level1()
    chars = {c for c in chars if c.isprintable()}
    OUT.mkdir(parents=True, exist_ok=True)
    for src, name in ((prop, "PicoPixel.woff"), (mono, "PicoPixelMono.woff")):
        cmap = TTFont(src).getBestCmap()
        keep = sorted(c for c in chars if ord(c) in cmap)
        missing = sorted(c for c in chars if ord(c) not in cmap)
        opts = subset.Options()
        opts.flavor = "woff"
        opts.layout_features = ["kern", "liga", "calt", "ccmp", "locl", "mark", "mkmk", "vert"]
        opts.name_IDs = ["*"]  # 保留版权和许可证信息
        opts.name_languages = ["*"]
        opts.notdef_outline = True
        opts.hinting = False
        f = TTFont(src)
        s = subset.Subsetter(opts)
        s.populate(text="".join(keep))
        s.subset(f)
        dst = OUT / name
        f.flavor = "woff"
        f.save(dst)
        print(f"{name}: {len(keep)} 个字符，{dst.stat().st_size} 字节（字体里没有的 {len(missing)} 个：{''.join(missing[:40])}）")


if __name__ == "__main__":
    main()
