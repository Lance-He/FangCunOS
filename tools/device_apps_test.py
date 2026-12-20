#!/usr/bin/env python3
"""真机应用全流程测试（FangCunOS 0.6 / FCLink 协议 v1）。

    py -3.10 tools/device_apps_test.py --host 192.168.31.39 [--keep-test-apps]

做什么（只走 FCLink 协议，和 FCLink / SDK 用的是同一套接口）：
  1. 用 SDK 的 fc_install.py 把 5 个应用装上去（hello、sketch、缺接口、崩溃、不退出）；
     令牌放在一个临时 APPDATA 里，不碰真实的 %APPDATA%。
  2. 列表：5 个都是 runnable、未停用、出错次数 0，有图标。
  3. hello：远程启动 → running / screen.app / 画面标志位 → 远程停止。
  4. sketch：启动 → 远程点按画线 → 画面帧变化 → 停止。
  5. 缺接口：启动回 422，原因里有 esp_restart，什么都没在运行。
  6. 不退出：启动 → 远程停止回 409 busy（不重启）→ 按中键 → 3 秒后系统重启
     → 开机后 crashes=1，事件日志有 app hung → 重新启用归零。
  7. 崩溃：连续两次启动都崩溃重启 → 第二次后被停用 → 启动回 422
     → 重新启用后 disabled=false、crashes=0。
  8. 卸载三个测试应用（带 ?data=1），列表里没有了（--keep-test-apps 时跳过）。

设备要醒着、没锁屏（开着 FCLink 的“电脑连接”模式时不会自动锁屏）。
需要 fclink/tests/.e2e_token.json 里有这台设备的令牌。会让设备重启 3 次（这是被测的功能）。
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass

ROOT = Path(__file__).resolve().parent.parent
FC = ROOT / "fangcunos"
SDK = FC / "sdk"
sys.path.insert(0, str(ROOT / "fclink" / "tests"))
import e2e_device as e2e  # noqa: E402

APPS = {
    "com.fangcun.hello": SDK / "examples" / "hello",
    "com.fangcun.sketch": SDK / "examples" / "sketch",
    "com.fangcun.test.badsym": SDK / "tests" / "bad_symbol",
    "com.fangcun.test.crash": SDK / "tests" / "crash",
    "com.fangcun.test.hang": SDK / "tests" / "hang",
}
TEST_APPS = ["com.fangcun.test.badsym", "com.fangcun.test.crash", "com.fangcun.test.hang"]

results: list[tuple[str, str, str]] = []


def rec(status: str, name: str, detail: str = "") -> bool:
    results.append((status, name, detail))
    print(f"  [{status}] {name}" + (f"  —— {detail}" if detail else ""), flush=True)
    return status == "通过"


def check(name: str, ok: bool, detail: str = "") -> bool:
    return rec("通过" if ok else "失败", name, "" if ok else detail)


class Dev:
    def __init__(self, host: str):
        self.d = e2e.Device(host, 7880)
        hello = self.d.req("GET", "hello", auth=False, timeout=5).json
        self.did = hello["device_id"]
        self.d.token = e2e.load_tokens()[self.did]

    def req(self, method, path, body=None, timeout=20):
        return self.d.req(method, path, body, timeout=timeout)

    def apps(self) -> dict:
        r = self.req("GET", "apps")
        return r.json if r.status == 200 else {}

    def app(self, app_id: str) -> dict:
        return next((a for a in self.apps().get("apps", []) if a["id"] == app_id), {})

    def info(self) -> dict:
        r = self.req("GET", "info")
        return r.json if r.status == 200 else {}

    def frame(self) -> tuple[int, int]:
        """(frame_id, flags)"""
        r = self.req("GET", "screen?after=0&wait=0")
        b = r.body if hasattr(r, "body") else r.raw
        return int.from_bytes(b[8:12], "little"), b[13]

    def boot_time(self) -> float:
        """设备这次开机的时刻（电脑时钟），重启后会变大。"""
        return time.time() - self.info().get("uptime_s", 0)

    def wait_reboot(self, boot_before: float, limit: float = 120) -> dict | None:
        """等设备重启回来（开机时刻比 boot_before 晚 5 秒以上），返回新的 info。"""
        t0 = time.time()
        while time.time() - t0 < limit:
            try:
                i = self.info()
                if i and time.time() - i.get("uptime_s", 1e9) > boot_before + 5:
                    return i
            except OSError:
                pass
            time.sleep(2)
        return None

    def events(self) -> str:
        r = self.req("GET", "logs/events", timeout=30)
        b = r.body if hasattr(r, "body") else r.raw
        return b.decode("utf-8", "replace")


def stage_direct(d: Dev, app_id: str, src: Path) -> None:
    """绕过 SDK 的符号检查，直接按协议上传（用 fc_pack.py 打包），用来测设备端的拒绝加载。"""
    out = Path(tempfile.mkdtemp(prefix="fc_pack_"))
    try:
        elf = sorted((src / "build").glob("*.app.elf"), key=lambda p: p.stat().st_mtime)[-1]
        p = subprocess.run([sys.executable, str(SDK / "tools" / "fc_pack.py"), "--app", str(src), "--elf", str(elf),
                            "--out", str(out)], capture_output=True, text=True, encoding="utf-8", errors="replace")
        pkg = next((q for q in out.rglob("manifest.json")), None)
        if not check(f"fc_pack.py 打包 {app_id}", p.returncode == 0 and pkg is not None, (p.stdout + p.stderr)[-200:]):
            return
        ok = True
        for f in sorted(pkg.parent.rglob("*")):
            if f.is_file():
                rel = f.relative_to(pkg.parent).as_posix()
                r = d.d.req("PUT", f"apps/{app_id}/stage/{rel}", raw=f.read_bytes(), timeout=60)
                ok &= r.status == 200
        r = d.req("POST", f"apps/{app_id}/commit", timeout=60)
        check(f"直接按协议上传并提交 {app_id}", ok and r.status == 200, repr(r))
    finally:
        shutil.rmtree(out, ignore_errors=True)


def install_all(host: str) -> None:
    print("\n[1] 用 SDK 的 fc_install.py 安装 5 个应用")
    tmp = Path(tempfile.mkdtemp(prefix="fc_appdata_"))
    try:
        # 临时 APPDATA：用 FCLink 测试令牌造一份 SDK 令牌文件，不碰真实的 %APPDATA%
        (tmp / "fangcun-sdk").mkdir()
        d = Dev(host)
        (tmp / "fangcun-sdk" / "token.json").write_text(json.dumps(
            {d.did: {"token": d.d.token, "host": host, "port": 7880, "name": "Pico"}}), encoding="utf-8")
        env = dict(os.environ, APPDATA=str(tmp), PYTHONIOENCODING="utf-8")
        for app_id, src in APPS.items():
            p = subprocess.run([sys.executable, str(SDK / "tools" / "fc_install.py"), "--app", str(src),
                                "--host", host, "--no-launch"], env=env, stdin=subprocess.DEVNULL,
                               capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=180)
            tail = (p.stdout + p.stderr).strip().splitlines()[-1:] or [""]
            if app_id == "com.fangcun.test.badsym":
                check("fc_install.py 拒绝安装缺接口的应用（报 MISSING esp_restart）",
                      p.returncode != 0 and "esp_restart" in p.stdout + p.stderr, f"退出码 {p.returncode}：{tail[0]}")
                stage_direct(d, app_id, src)
                continue
            check(f"安装 {app_id}", p.returncode == 0 and f"已安装 {app_id}" in p.stdout, f"退出码 {p.returncode}：{tail[0]}")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def t_list(d: Dev) -> None:
    print("\n[2] 应用列表")
    a = d.apps()
    by = {x["id"]: x for x in a.get("apps", [])}
    for app_id in APPS:
        x = by.get(app_id)
        if not check(f"{app_id} 在列表里", x is not None, "没有"):
            continue
        check(f"{app_id}：runnable、未停用、出错 0 次、有图标",
              x.get("runnable") and not x.get("disabled") and x.get("crashes") == 0 and x.get("has_icon"),
              json.dumps({k: x.get(k) for k in ("runnable", "reason", "disabled", "crashes", "has_icon")}, ensure_ascii=False))
    r = d.req("GET", "apps/com.fangcun.hello/icon")
    b = r.body if hasattr(r, "body") else r.raw
    check("图标接口回 4608 字节", r.status == 200 and len(b) == 4608, f"{r.status} {len(b)}")


def stop_any(d: Dev) -> None:
    if d.apps().get("running"):
        d.req("POST", "apps/stop")
        time.sleep(1)


def t_hello(d: Dev) -> None:
    print("\n[3] hello：远程启动、停止")
    stop_any(d)
    r = d.req("POST", "apps/com.fangcun.hello/launch")
    check("启动回 200", r.status == 200, repr(r))
    time.sleep(1.5)
    check("apps.running 是 hello", d.apps().get("running") == "com.fangcun.hello", str(d.apps().get("running")))
    check("info.screen.app 是 hello", (d.info().get("screen") or {}).get("app") == "com.fangcun.hello")
    _, flags = d.frame()
    check("画面帧标志位 bit1（有应用在运行）", bool(flags & 2), f"flags={flags}")
    r = d.req("POST", "apps/com.fangcun.hello/launch")
    check("已在运行时再启动同一个：回 200 或 409", r.status in (200, 409), repr(r))
    r = d.req("POST", "apps/stop")
    check("停止回 200 且 stopped=true", r.status == 200 and (r.json or {}).get("stopped") is True, repr(r))
    time.sleep(1)
    check("停止后 running 为空", d.apps().get("running") is None, str(d.apps().get("running")))
    r = d.req("POST", "apps/stop")
    check("没有应用时停止：stopped=false", r.status == 200 and (r.json or {}).get("stopped") is False, repr(r))


def t_sketch(d: Dev) -> None:
    print("\n[4] sketch：启动、远程点按、停止")
    r = d.req("POST", "apps/com.fangcun.sketch/launch")
    check("启动回 200", r.status == 200, repr(r))
    time.sleep(2)
    f0, _ = d.frame()
    for x, y in [(200, 400), (220, 420), (240, 440), (260, 460), (300, 500)]:
        d.req("POST", "input", {"kind": "tap", "x": x, "y": y})
        time.sleep(0.15)
    time.sleep(2)
    f1, flags = d.frame()
    check(f"点按后画面帧号变了（{f0} → {f1}）", f1 > f0, f"{f0} → {f1}")
    r = d.req("POST", "input", {"kind": "tap", "x": 9999, "y": 1})
    check("越界点按回 400", r.status == 400, repr(r))
    r = d.req("POST", "apps/stop")
    check("停止回 200", r.status == 200 and (r.json or {}).get("stopped") is True, repr(r))
    time.sleep(1)


def t_badsym(d: Dev) -> None:
    print("\n[5] 缺接口：加载失败")
    r = d.req("POST", "apps/com.fangcun.test.badsym/launch")
    msg = (r.json or {}).get("message", "") if r.json else ""
    check("启动回 422，原因里有 esp_restart", r.status == 422 and "esp_restart" in msg, f"{r.status} {msg}")
    time.sleep(1)
    check("之后没有应用在运行", d.apps().get("running") is None, str(d.apps().get("running")))
    check("缺接口不算崩溃：crashes 仍为 0、未停用",
          d.app("com.fangcun.test.badsym").get("crashes") == 0 and not d.app("com.fangcun.test.badsym").get("disabled"),
          str(d.app("com.fangcun.test.badsym")))


def t_hang(d: Dev) -> None:
    print("\n[6] 不退出：未响应保护")
    r = d.req("POST", "apps/com.fangcun.test.hang/launch")
    check("启动回 200", r.status == 200, repr(r))
    time.sleep(2)
    t0 = time.time()
    r = d.req("POST", "apps/stop", timeout=30)
    check(f"远程停止回 409 busy（{time.time() - t0:.1f} 秒，不重启）", r.status == 409, repr(r))
    time.sleep(2)
    i = d.info()
    check("远程停止失败后设备没重启、应用还在运行", i.get("uptime_s", 0) > 10 and d.apps().get("running") == "com.fangcun.test.hang",
          f"uptime={i.get('uptime_s')} running={d.apps().get('running')}")
    up = d.boot_time()
    r = d.req("POST", "input", {"kind": "key", "key": "middle", "long": False})
    check("按中键（请求退出）", r.status == 200, repr(r))
    ni = d.wait_reboot(up)
    if not check("设备重启回来", ni is not None, "120 秒内没回来"):
        return
    check(f"重启原因是软件复位（{ni.get('reset_reason')}）", ni.get("reset_reason") == "sw", str(ni.get("reset_reason")))
    time.sleep(3)
    a = d.app("com.fangcun.test.hang")
    check("出错次数 1、还没停用", a.get("crashes") == 1 and not a.get("disabled"), str(a))
    check("事件日志有 app hung com.fangcun.test.hang", "app hung com.fangcun.test.hang" in d.events())
    r = d.req("POST", "apps/com.fangcun.test.hang/enable")
    a = d.app("com.fangcun.test.hang")
    check("重新启用后出错次数归零", r.status == 200 and a.get("crashes") == 0, f"{r.status} {a}")


def crash_once(d: Dev, n: int) -> dict | None:
    up = d.boot_time()
    r = d.req("POST", "apps/com.fangcun.test.crash/launch")
    check(f"第 {n} 次启动崩溃应用回 200", r.status == 200, repr(r))
    ni = d.wait_reboot(up)
    if check(f"第 {n} 次崩溃后设备重启回来", ni is not None, "120 秒内没回来"):
        check(f"重启原因是 panic（{ni.get('reset_reason')}）", ni.get("reset_reason") == "panic", str(ni.get("reset_reason")))
        time.sleep(3)
    return ni


def t_crash(d: Dev) -> None:
    print("\n[7] 崩溃：连续两次后停用")
    if crash_once(d, 1) is None:
        return
    a = d.app("com.fangcun.test.crash")
    check("第一次后 crashes=1、未停用", a.get("crashes") == 1 and not a.get("disabled"), str(a))
    if crash_once(d, 2) is None:
        return
    a = d.app("com.fangcun.test.crash")
    check("第二次后被停用（disabled=true，crashes=2）", a.get("disabled") is True and a.get("crashes") == 2, str(a))
    r = d.req("POST", "apps/com.fangcun.test.crash/launch")
    check("停用后启动回 422", r.status == 422, repr(r))
    ev = d.events()
    check("事件日志有 app crashed 和 app disabled",
          "app crashed com.fangcun.test.crash" in ev and "app disabled com.fangcun.test.crash" in ev)
    r = d.req("POST", "apps/com.fangcun.test.crash/enable")
    a = d.app("com.fangcun.test.crash")
    check("重新启用后 disabled=false、crashes=0", r.status == 200 and not a.get("disabled") and a.get("crashes") == 0,
          f"{r.status} {a}")
    check("事件日志有 app enabled", "app enabled com.fangcun.test.crash" in d.events())


def t_uninstall(d: Dev) -> None:
    print("\n[8] 卸载测试应用")
    for app_id in TEST_APPS:
        r = d.req("DELETE", f"apps/{app_id}?data=1")
        check(f"卸载 {app_id}", r.status == 200, repr(r))
    ids = {x["id"] for x in d.apps().get("apps", [])}
    check("列表里已经没有测试应用", not ids & set(TEST_APPS), str(ids & set(TEST_APPS)))
    r = d.req("DELETE", "apps/com.fangcun.test.crash")
    check("再卸载一次回 404", r.status == 404, repr(r))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", required=True)
    ap.add_argument("--keep-test-apps", action="store_true")
    ap.add_argument("--only", help="逗号分隔：install,list,hello,sketch,badsym,hang,crash,uninstall")
    a = ap.parse_args()
    steps = (a.only or "install,list,hello,sketch,badsym,hang,crash,uninstall").split(",")
    t0 = time.time()
    if "install" in steps:
        install_all(a.host)
    d = Dev(a.host)
    i = d.info()
    if (i.get("screen") or {}).get("locked"):
        rec("失败", "设备锁屏中，远程启动会被拒绝；请先解锁")
        return 1
    for name, fn in [("list", t_list), ("hello", t_hello), ("sketch", t_sketch), ("badsym", t_badsym),
                     ("hang", t_hang), ("crash", t_crash), ("uninstall", t_uninstall)]:
        if name in steps and not (name == "uninstall" and a.keep_test_apps):
            try:
                fn(d)
            except Exception as ex:  # 一步出错不影响后面
                rec("失败", f"{name} 步骤异常", f"{type(ex).__name__}: {ex}")
    n_ok = sum(1 for s, _, _ in results if s == "通过")
    n_bad = sum(1 for s, _, _ in results if s == "失败")
    print(f"\n结果：{n_ok} 通过，{n_bad} 失败  （{time.time() - t0:.0f} 秒）")
    for s, n, dt in results:
        if s == "失败":
            print(f"  [失败] {n}" + (f"  —— {dt}" if dt else ""))
    return 0 if n_bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
