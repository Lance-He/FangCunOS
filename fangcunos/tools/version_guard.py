"""版本号约束（docs/03_design/版本号规则.md）：每次烧录的固件版本号必须比上一次烧录的大。

  python tools/version_guard.py check  <fangcunos.bin> [--device-version 0.4.0]
  python tools/version_guard.py record <fangcunos.bin> --method usb|ota

check：读镜像里的版本号（esp_app_desc.version，来自 CMakeLists.txt 的 PROJECT_VER），
和烧录记录 tools/flash_history.csv 的最后一条比较；给了 --device-version 就再和设备上的比较。
版本号不是“大.小.修”三段数字，或者不比上一次大，就以退出码 1 结束。
和上一次烧录的是同一个文件（SHA-256 相同）时放行：那是重烧同一个版本，不是新版本。
record：烧录成功后追加一条记录。只用标准库，不连设备，不写闪存。
"""
import argparse
import csv
import datetime
import hashlib
import os
import re
import struct
import sys

HISTORY = os.path.join(os.path.dirname(os.path.abspath(__file__)), "flash_history.csv")
FIELDS = ["time", "method", "version", "build", "sha256"]


def read_image(path):
    data = open(path, "rb").read()
    if len(data) < 32 + 176 or data[0] != 0xE9 or struct.unpack_from("<I", data, 32)[0] != 0xABCD5432:
        sys.exit(f"VERSION: 停止 - {path} 不是带 esp_app_desc 的 ESP 应用镜像")
    version = data[48:80].split(b"\0", 1)[0].decode("utf-8", "replace")
    return version, data[176:180].hex(), hashlib.sha256(data).hexdigest()


def parse(version):
    m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", version)
    return tuple(int(x) for x in m.groups()) if m else None


def last_record():
    if not os.path.exists(HISTORY):
        return None
    rows = list(csv.DictReader(open(HISTORY, encoding="utf-8", newline="")))
    return rows[-1] if rows else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["check", "record"])
    ap.add_argument("image")
    ap.add_argument("--device-version")
    ap.add_argument("--method", choices=["usb", "ota"])
    a = ap.parse_args()
    version, build, sha = read_image(a.image)
    last = last_record()

    if a.cmd == "record":
        if not a.method:
            sys.exit("VERSION: record 需要 --method usb 或 ota")
        new = not os.path.exists(HISTORY)
        with open(HISTORY, "a", encoding="utf-8", newline="") as f:
            w = csv.DictWriter(f, FIELDS)
            if new:
                w.writeheader()
            w.writerow({"time": datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"), "method": a.method,
                        "version": version, "build": build, "sha256": sha})
        print(f"VERSION: 已记录 {version}（build {build}，{a.method}）")
        return

    cur = parse(version)
    if cur is None:
        sys.exit(f"VERSION: 停止 - 版本号 {version!r} 不是“大.小.修”三段数字，请改 CMakeLists.txt 的 PROJECT_VER")
    if last and last["sha256"] == sha:
        print(f"VERSION: 通过 - 和上一次烧录的是同一个文件（{version}，build {build}）")
        return
    olds = [("上一次烧录的", last["version"])] if last else []
    if a.device_version:
        olds.append(("设备上的", a.device_version))
    for what, old in olds:
        o = parse(old)
        if o is not None and cur <= o:
            sys.exit(f"VERSION: 停止 - 镜像版本 {version} 没有比{what} {old} 大。"
                     f"每次烧录都要升版本号：改 CMakeLists.txt 的 PROJECT_VER 后重新编译")
    print(f"VERSION: 通过 - {version}（build {build}）" + (f"，上一次烧录 {last['version']}" if last else "，没有烧录记录"))


if __name__ == "__main__":
    main()
