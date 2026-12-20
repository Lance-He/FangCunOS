#!/usr/bin/env python3
"""Pack, install and launch a FangCunOS app over Wi-Fi in one command (M5 spec §7).

    python sdk/tools/fc_install.py --app sdk/examples/hello [--host 192.168.1.23[:7880]] [--no-launch]

Steps:
  1. find the built ELF (<app>/build/*.app.elf, or --elf) and check its imports
     against api_symbols.csv (fc_check_syms.py);
  2. pack it with fc_pack.py into a temporary directory (manifest.json, app.elf, icon.g4);
  3. find the device: --host, or the LAN discovery broadcast (UDP 7881); with more
     than one device, pick one with --device-id;
  4. pair on first use: the device shows a 6-digit code, type it here. The token is
     kept in %APPDATA%\\fangcun-sdk\\token.json (~/.config/fangcun-sdk/ elsewhere) and
     never printed;
  5. if the device is running this app, stop it; upload every file (PUT stage), commit;
  6. launch it (POST launch), unless --no-launch.

Protocol: docs/03_design/M4_FCLink_协议.md (§3.6 apps, §3.6.1 launch / stop from
FangCunOS 0.5.0). On older firmware the app is installed but cannot be started or
stopped remotely; the tool says so and leaves it to the user.

Standard library only (the icon packing in fc_pack.py needs Pillow); Python 3.10+.
Exit codes: 0 done, 1 failed, 2 no device found.
"""
from __future__ import annotations

import argparse
import http.client
import json
import os
import re
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
SDK = TOOLS.parent

DEFAULT_PORT = 7880
DISCOVERY_PORT = 7881
ID_RE = re.compile(r"^[a-z0-9._-]{3,64}$")
CODE_RE = re.compile(r"^\d{6}$")


class InstallError(Exception):
    """Something the user has to fix; the message says what."""


class NoDevice(InstallError):
    """No device answered (exit code 2)."""


# ---------------------------------------------------------------- token store


def _config_base(name: str) -> Path:
    if os.name == "nt" and os.environ.get("APPDATA"):
        return Path(os.environ["APPDATA"]) / name
    return Path.home() / ".config" / name


def token_file() -> Path:
    """%APPDATA%\\fangcun-sdk\\token.json on Windows, ~/.config/fangcun-sdk/token.json elsewhere.
    FANGCUN_SDK_HOME overrides the directory (tests)."""
    override = os.environ.get("FANGCUN_SDK_HOME")
    base = Path(override) if override else _config_base("fangcun-sdk")
    return base / "token.json"


def legacy_token_file() -> Path:
    """Where the SDK kept its tokens while the system was still called PicoOS (before 0.6.0).
    FANGCUN_SDK_LEGACY_HOME overrides the directory (tests)."""
    override = os.environ.get("FANGCUN_SDK_LEGACY_HOME")
    base = Path(override) if override else _config_base("picoos-sdk")
    return base / "token.json"


def migrate_legacy_tokens() -> bool:
    """One-time carry-over after the rename: when there is no token file yet and the old one
    exists, copy it. The old file is left in place. Returns True if a file was copied."""
    new, old = token_file(), legacy_token_file()
    if new.exists() or not old.is_file():
        return False
    try:
        data = old.read_bytes()
        if not isinstance(json.loads(data.decode("utf-8")), dict):
            return False
        new.parent.mkdir(parents=True, exist_ok=True)
        tmp = new.with_suffix(".tmp")
        tmp.write_bytes(data)
        os.replace(tmp, new)
        if os.name != "nt":
            os.chmod(new, 0o600)
        return True
    except (OSError, ValueError):
        return False


def load_tokens() -> dict:
    migrate_legacy_tokens()
    try:
        data = json.loads(token_file().read_text(encoding="utf-8"))
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


def save_token(device_id: str, token: str, host: str, port: int, name: str) -> None:
    data = load_tokens()
    data[device_id] = {"token": token, "host": host, "port": port, "name": name}
    path = token_file()
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(data, indent=1), encoding="utf-8")
    os.replace(tmp, path)
    if os.name != "nt":
        os.chmod(path, 0o600)


def forget_token(device_id: str) -> None:
    data = load_tokens()
    if data.pop(device_id, None) is not None:
        token_file().write_text(json.dumps(data, indent=1), encoding="utf-8")


# ---------------------------------------------------------------- HTTP


class Resp:
    def __init__(self, status: int, body: bytes):
        self.status = status
        self.body = body
        try:
            self.json = json.loads(body.decode("utf-8")) if body else None
        except ValueError:
            self.json = None

    @property
    def ok(self) -> bool:
        return 200 <= self.status < 300 and isinstance(self.json, dict) and self.json.get("ok") is True

    @property
    def error(self) -> str:
        return (self.json or {}).get("error", "") if isinstance(self.json, dict) else ""

    @property
    def message(self) -> str:
        m = (self.json or {}).get("message", "") if isinstance(self.json, dict) else ""
        return m or self.error or f"HTTP {self.status}"


class Device:
    def __init__(self, host: str, port: int, token: str | None = None):
        self.host, self.port, self.token = host, port, token

    def req(self, method: str, path: str, body=None, raw: bytes | None = None, auth: bool = True,
            timeout: float = 15) -> Resp:
        """GET retries 409 busy as the protocol asks (§4); other methods have side effects and do not."""
        delays = (0.3, 0.7, 1.5) if method == "GET" else ()
        for attempt in range(len(delays) + 1):
            r = self._once(method, path, body, raw, auth, timeout)
            if r.status == 409 and r.error == "busy" and attempt < len(delays):
                time.sleep(delays[attempt])
                continue
            return r
        return r  # pragma: no cover

    def _once(self, method, path, body, raw, auth, timeout) -> Resp:
        headers = {}
        data = None
        if body is not None:
            data = json.dumps(body, ensure_ascii=False).encode("utf-8")
            headers["Content-Type"] = "application/json; charset=utf-8"
        elif raw is not None:
            data = raw
            headers["Content-Type"] = "application/octet-stream"
        if auth and self.token:
            headers["Authorization"] = f"Bearer {self.token}"
        c = http.client.HTTPConnection(self.host, self.port, timeout=timeout)
        try:
            c.request(method, "/api/v1/" + path, body=data, headers=headers)
            r = c.getresponse()
            return Resp(r.status, r.read())
        except (ConnectionResetError, BrokenPipeError) as e:
            if raw is not None:
                # protocol §4: the device may drop the connection when an upload is too big
                return Resp(413, json.dumps({"ok": False, "error": "too_large",
                                             "message": "上传时连接被设备关闭（文件超过 4 MB？）"}).encode())
            raise InstallError(f"连接被设备关闭：{e}") from e
        except (socket.timeout, TimeoutError) as e:
            raise InstallError(f"设备 {self.host}:{self.port} 没有响应（超时）") from e
        except OSError as e:
            raise InstallError(f"连不上设备 {self.host}:{self.port}：{e}。"
                               "请确认设备打开了“设置 → 电脑连接”，并和电脑在同一个局域网") from e
        finally:
            c.close()


# ---------------------------------------------------------------- discovery


def discover(timeout: float = 4.0, port: int = DISCOVERY_PORT) -> dict[str, tuple[str, dict]]:
    """device_id -> (ip, hello) for every FangCunOS device answering on the LAN."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    s.bind(("0.0.0.0", 0))
    s.settimeout(0.3)
    found: dict[str, tuple[str, dict]] = {}
    t0, last = time.time(), 0.0
    try:
        while time.time() - t0 < timeout:
            if time.time() - last > 1.0:
                last = time.time()
                try:
                    s.sendto(b"FCLINK?", ("255.255.255.255", port))
                except OSError:
                    pass
            try:
                data, addr = s.recvfrom(2048)
            except (socket.timeout, ConnectionResetError):
                continue
            try:
                h = json.loads(data.decode("utf-8"))
                if isinstance(h, dict) and re.fullmatch(r"[0-9a-f]{12}", str(h.get("device_id", ""))):
                    found[h["device_id"]] = (addr[0], h)
            except ValueError:
                continue
    finally:
        s.close()
    return found


def parse_host(text: str) -> tuple[str, int]:
    host, _, port = text.strip().partition(":")
    if not host:
        raise InstallError("--host 是空的")
    try:
        return host, int(port) if port else DEFAULT_PORT
    except ValueError:
        raise InstallError(f"--host 的端口不对：{text}") from None


def pick_device(host: str | None, device_id: str | None, log) -> tuple[str, int]:
    if host:
        return parse_host(host)
    log("正在局域网里找设备（UDP 7881 广播，约 4 秒）…")
    found = discover()
    if device_id:
        found = {k: v for k, v in found.items() if k == device_id}
    if not found:
        # Fall back to the address we paired with last time.
        saved = load_tokens()
        cand = {k: v for k, v in saved.items() if isinstance(v, dict) and (not device_id or k == device_id)}
        if len(cand) == 1:
            (did, e), = cand.items()
            log(f"广播没有回应，试上次的地址 {e.get('host')}:{e.get('port', DEFAULT_PORT)}（{e.get('name', did)}）")
            return str(e.get("host")), int(e.get("port", DEFAULT_PORT))
        raise NoDevice("未找到设备。请确认设备打开了“设置 → 电脑连接”、和电脑在同一个 Wi-Fi；"
                       "广播被路由器挡住时用 --host <设备上显示的 IP>")
    if len(found) > 1:
        lines = "\n".join(f"  {did}  {ip}  {h.get('name', '')}  FangCunOS {h.get('os_version', '?')}"
                          for did, (ip, h) in sorted(found.items()))
        raise InstallError(f"局域网里有 {len(found)} 台设备，请用 --device-id 或 --host 选一台：\n{lines}")
    (did, (ip, h)), = found.items()
    log(f"找到 {h.get('name', did)}（{ip}，FangCunOS {h.get('os_version', '?')}）")
    return ip, int(h.get("port", DEFAULT_PORT))


# ---------------------------------------------------------------- pairing


def pair_host_name() -> str:
    """The name the device shows while pairing: printable ASCII, 1..32 characters (protocol §4)."""
    raw = f"SDK {socket.gethostname()}"
    name = "".join(ch if 0x20 <= ord(ch) < 0x7F else "?" for ch in raw)
    return name[:32] or "FangCunOS SDK"


def ensure_paired(dev: Device, hello: dict, ask, log, repair: bool = False) -> None:
    did = hello["device_id"]
    entry = load_tokens().get(did)
    tok = entry.get("token") if isinstance(entry, dict) else None
    if tok and not repair:
        dev.token = tok
        r = dev.req("GET", "hello")
        if r.ok and r.json.get("paired") is True:
            return
        log("保存的令牌已失效（设备上取消了配对？），重新配对。")
        forget_token(did)
        dev.token = None
    while True:
        r = dev.req("POST", "pair/request", {"host": pair_host_name()}, auth=False)
        if r.status == 409 and r.error in ("locked", "busy"):
            what = "设备锁屏中，请在设备上解锁" if r.error == "locked" else "设备不在桌面（正在运行 APP 或另一个操作没完），请回到桌面"
            ask(f"{what}，然后按回车重试……")
            continue
        if r.status == 429:
            raise InstallError("配对请求太频繁（每分钟最多 5 次），请一分钟后再试")
        if not r.ok:
            raise InstallError(f"发起配对失败：{r.message}")
        pair_id = r.json.get("pair_id", "")
        break
    log(f"设备屏幕上出现了 6 位配对码（这台电脑显示为“{pair_host_name()}”）。")
    for _ in range(3):
        code = ask("请输入配对码：").strip()
        if not CODE_RE.match(code):
            log("配对码是 6 位数字。")
            continue
        r = dev.req("POST", "pair/confirm", {"pair_id": pair_id, "code": code}, auth=False)
        if r.ok and isinstance(r.json.get("token"), str) and r.json["token"]:
            dev.token = r.json["token"]
            save_token(did, dev.token, dev.host, dev.port, hello.get("name", did))
            log(f"配对成功，令牌存在 {token_file()}")
            return
        if r.status == 403:
            log("配对码不对，再输一次（连错 3 次这次配对作废）。")
            continue
        raise InstallError(f"配对失败：{r.message}")
    raise InstallError("配对码连错 3 次，这次配对作废；请重新运行")


# ---------------------------------------------------------------- build output


def find_elf(app: Path, elf: Path | None) -> Path:
    if elf is not None:
        if not elf.is_file():
            raise InstallError(f"找不到 {elf}")
        return elf
    elfs = sorted((app / "build").glob("*.app.elf"), key=lambda p: p.stat().st_mtime, reverse=True)
    if not elfs:
        raise InstallError(f"{app / 'build'} 里没有 *.app.elf。先编译：idf.py -C {app} build"
                           f"（FangCunOS 源码树里也可以用 tools\\build_apps.ps1 -Only {app.name}）")
    newest_src = max((p.stat().st_mtime for p in (app / "main").rglob("*") if p.is_file()), default=0)
    if newest_src > elfs[0].stat().st_mtime:
        print(f"注意  {elfs[0].name} 比 main/ 里的源文件旧，可能没重新编译")
    return elfs[0]


def pack(app: Path, elf: Path, out: Path, log) -> tuple[str, Path]:
    meta = json.loads((app / "app.json").read_text(encoding="utf-8"))
    app_id = meta.get("id", "")
    if not ID_RE.match(app_id):
        raise InstallError("app.json 的 id 不合规则（小写字母、数字、. _ -，3–64 个字符）")
    check = subprocess.run([sys.executable, str(TOOLS / "fc_check_syms.py"), str(elf)],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
    if check.returncode != 0:
        missing = [ln.strip() for ln in check.stdout.splitlines() if "MISSING" in ln]
        raise InstallError("app.elf 用了系统不提供的接口，设备会拒绝加载：\n  " +
                           "\n  ".join(missing or [check.stdout.strip() or check.stderr.strip()]))
    r = subprocess.run([sys.executable, str(TOOLS / "fc_pack.py"), "--app", str(app), "--elf", str(elf),
                        "--out", str(out)], capture_output=True, text=True, encoding="utf-8", errors="replace")
    for line in (r.stdout + r.stderr).splitlines():
        if line.startswith("WARN"):
            log(line)
    if r.returncode != 0:
        raise InstallError("打包失败：" + (r.stdout.strip() or r.stderr.strip()))
    return app_id, out / app_id


def package_files(pkg: Path) -> list[tuple[str, bytes]]:
    files = []
    for p in sorted(pkg.rglob("*")):
        if p.is_file():
            files.append((p.relative_to(pkg).as_posix(), p.read_bytes()))
    if not any(name == "manifest.json" for name, _ in files):
        raise InstallError("打包结果里没有 manifest.json")
    return files


# ---------------------------------------------------------------- install


def install(dev: Device, app_id: str, files: list[tuple[str, bytes]], launch: bool, log) -> bool:
    """Upload, commit and (optionally) launch. Returns True if the app ended up running (or launch was not asked)."""
    r = dev.req("GET", "apps")
    if r.status == 503:
        raise InstallError("设备没有插卡，或卡没挂载")
    if not r.ok:
        raise InstallError(f"读应用列表失败：{r.message}")
    # "running" has been in the list since protocol v1; remote stop / launch need firmware 0.5.0
    # (still called PicoOS then; every FangCunOS has them),
    # where old firmware answers 404 not_found for the unknown path.
    if r.json.get("running") == app_id:
        log(f"设备正在运行 {app_id}，先停止")
        s = dev.req("POST", "apps/stop", timeout=20)
        if s.status == 404:
            raise InstallError(f"设备正在运行 {app_id}，这版固件不能远程停止（PicoOS 0.5.0 起才能），请先在设备上退出它再装")
        if not s.ok:
            raise InstallError(f"停止失败：{explain(s)}")

    total = sum(len(d) for _, d in files)
    log(f"上传 {len(files)} 个文件，共 {total} 字节")
    for path, data in files:
        s = dev.req("PUT", f"apps/{app_id}/stage/{path}", raw=data, timeout=120)
        if not s.ok:
            dev.req("DELETE", f"apps/{app_id}/stage")
            if s.status == 409 and s.error == "busy":
                raise InstallError("另一台电脑正在往这个 APP 目录传文件，请等它完成（或 10 分钟后暂存自动清掉）")
            raise InstallError(f"上传 {path} 失败：{explain(s)}")
    c = dev.req("POST", f"apps/{app_id}/commit", timeout=60)
    if c.status == 422:
        raise InstallError(f"设备检查 manifest.json 没通过：{c.message}")
    if not c.ok:
        raise InstallError(f"提交失败：{explain(c)}")
    if c.json.get("runnable") is False:
        log(f"已安装，但这版固件不能运行它：{c.json.get('reason') or '设备没有说明原因'}")
        return False
    log(f"已安装 {app_id}")

    if not launch:
        return True
    s = dev.req("POST", f"apps/{app_id}/launch", timeout=20)
    if s.ok:
        log(f"已在设备上启动 {app_id}")
        return True
    if s.status == 404:
        # the app was committed a moment ago, so 404 means the firmware has no launch endpoint
        log("设备固件太旧（远程启动要 PicoOS 0.5.0 起），请在设备的桌面上打开它")
        return True
    raise InstallError(f"启动失败：{explain(s)}")


def check_os(hello: dict) -> None:
    """Apps built with this SDK use API 1.0 (fc_* names, FangCunOS 0.6.0 and later). A device that
    still runs PicoOS (<= 0.5.0, the name before 2026-12-20) cannot load them, and cannot take the
    FangCunOS image over Wi-Fi either: it has to be flashed by USB once."""
    os_name = hello.get("os")
    if os_name == "PicoOS":
        raise InstallError(f"设备上还是 PicoOS {hello.get('os_version', '?')}，它运行不了这个 SDK 编出的应用（接口 1.0）。"
                           "请先用 USB 把设备升级到 FangCunOS（源码树里的 tools\\flash_app.ps1），再装应用")
    if os_name is not None and os_name != "FangCunOS":
        raise InstallError(f"设备系统是 {os_name!r}，不是 FangCunOS")


def explain(r: Resp) -> str:
    known = {
        ("locked", 409): "设备锁屏中，请在设备上解锁后重试",
        ("busy", 409): "设备正忙（正在运行的 APP 3 秒内没退出，或有别的操作）",
        ("unauthorized", 401): "令牌失效，请加 --repair 重新配对",
        ("no_card", 503): "设备没有插卡，或卡没挂载",
        ("too_large", 413): "文件太大（单个文件上限 4 MB）",
    }
    text = known.get((r.error, r.status))
    if text and r.message and r.message not in (r.error, f"HTTP {r.status}"):
        return f"{text}（设备说明：{r.message}）"
    return text or r.message


# ---------------------------------------------------------------- main


def run(argv: list[str] | None = None, ask=input, log=print) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--app", type=Path, required=True, help="app directory with app.json, icon.png and build/")
    ap.add_argument("--elf", type=Path, help="the built <name>.app.elf (default: newest <app>/build/*.app.elf)")
    ap.add_argument("--host", help="device address ip[:port]; default: find it by LAN broadcast")
    ap.add_argument("--device-id", help="pick this device (12 hex digits) when several answer")
    ap.add_argument("--no-launch", action="store_true", help="install only, do not start the app")
    ap.add_argument("--repair", action="store_true", help="ignore the saved token and pair again")
    a = ap.parse_args(argv)
    try:
        app = a.app.resolve()
        if not (app / "app.json").is_file():
            raise InstallError(f"{app} 里没有 app.json")
        elf = find_elf(app, a.elf)
        with tempfile.TemporaryDirectory(prefix="fc_install_") as tmp:
            app_id, pkg = pack(app, elf, Path(tmp), log)
            files = package_files(pkg)
            host, port = pick_device(a.host, a.device_id, log)
            dev = Device(host, port)
            h = dev.req("GET", "hello", auth=False, timeout=5)
            if not h.ok or "device_id" not in h.json:
                raise InstallError(f"{host}:{port} 不是 FangCunOS 设备，或没有回应 hello：{h.message}")
            check_os(h.json)
            if int(h.json.get("proto", 1)) > 1:
                raise InstallError(f"设备的协议版本 {h.json['proto']} 比这个工具新，请更新 SDK")
            ensure_paired(dev, h.json, ask, log, a.repair)
            ok = install(dev, app_id, files, not a.no_launch, log)
        return 0 if ok else 1
    except NoDevice as e:
        log(f"失败  {e}")
        return 2
    except InstallError as e:
        log(f"失败  {e}")
        return 1
    except KeyboardInterrupt:
        log("已取消")
        return 1


if __name__ == "__main__":
    sys.exit(run())
