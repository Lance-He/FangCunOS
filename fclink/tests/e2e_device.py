#!/usr/bin/env python3
"""FCLink 真机端到端测试（只用 Python 标准库）。

对着真实的 FangCunOS 设备，把协议 v1 的接口跑一遍。默认只做只读和可撤销的操作：
  发现 → hello → 认证检查 → 配对（需要人看设备屏幕输入配对码）→ info → 拉一帧画面
  → 远程按中键并测新帧延迟 → 日志 → 安装一个测试 APP 再卸载 → 边界情况（协议 §4）
固件升级只在加了 --ota <bin> 时才跑，而且要在终端和设备上各确认一次。

用法：
  python tests/e2e_device.py                    自动发现（同一局域网里只有一台时直接用）
  python tests/e2e_device.py --host 192.168.1.23
  python tests/e2e_device.py --host 192.168.1.23 --ota path/to/fangcunos.bin
  python tests/e2e_device.py --unpair           跑完取消这次的配对

令牌存在 tests/.e2e_token.json，下次跑不用再配对（加 --repair 强制重新配对）。
退出码：0 全部通过；1 有失败；2 没找到设备 / 不能继续。
"""

import argparse
import hashlib
import http.client
import json
import os
import re
import socket
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
TOKEN_FILE = os.path.join(HERE, ".e2e_token.json")
TEST_APP = "com.fangcun.fclink-e2e"
W_EXPECT, H_EXPECT = 684, 1216

DIR_RE = re.compile(r"[a-z0-9._-]{3,64}")


def dir_ok(d):
    """协议 3.6（2026-12-20）：dir 就是 id，[a-z0-9._-]{3,64}，不能以 . 开头，不能含 .."""
    return bool(DIR_RE.fullmatch(d)) and not d.startswith(".") and ".." not in d


RESULTS = []  # (状态, 名字, 说明)；状态：通过 / 失败 / 跳过 / 注意


def report(state, name, detail=""):
    RESULTS.append((state, name, detail))
    print(f"  {state} {name}" + (f"  —— {detail}" if detail else ""), flush=True)


def check(name, ok, detail=""):
    report("通过" if ok else "失败", name, "" if ok else detail)
    return ok


def die(msg, code=2):
    print(f"\n{msg}", flush=True)
    sys.exit(code)


# ---------------------------------------------------------------- HTTP

class Resp:
    def __init__(self, status, headers, body):
        self.status, self.headers, self.body = status, headers, body
        self.json = None
        if headers.get("content-type", "").startswith("application/json"):
            try:
                self.json = json.loads(body.decode("utf-8"))
            except ValueError:
                pass

    @property
    def error(self):
        return (self.json or {}).get("error")

    def __repr__(self):
        return f"HTTP {self.status} {self.json if self.json is not None else self.body[:80]!r}"


class Device:
    def __init__(self, host, port):
        self.host, self.port = host, port
        self.token = None

    def req(self, method, path, body=None, raw=None, auth=True, timeout=15, token=None, headers=None):
        """GET 遇到 409 busy 时按协议 §4 稍后重试；远程输入遇到 409 busy（输入队列满）重试一次。"""
        delays = (0.3, 0.7, 1.5, None) if method == "GET" else (0.3, None) if path == "input" else (None,)
        for delay in delays:
            r = self._once(method, path, body, raw, auth, timeout, token, headers)
            if r.status == 409 and r.error == "busy" and delay:
                time.sleep(delay)
                continue
            return r

    def _once(self, method, path, body, raw, auth, timeout, token, headers):
        c = http.client.HTTPConnection(self.host, self.port, timeout=timeout)
        h = dict(headers or {})
        data = None
        if body is not None:
            data = json.dumps(body, ensure_ascii=False).encode("utf-8")
            h["Content-Type"] = "application/json; charset=utf-8"
        elif raw is not None:
            data = raw
            h["Content-Type"] = "application/octet-stream"
        tok = token if token is not None else (self.token if auth else None)
        if tok:
            h["Authorization"] = f"Bearer {tok}"
        try:
            c.request(method, "/api/v1/" + path, body=data, headers=h)
            r = c.getresponse()
            b = r.read()
            return Resp(r.status, {k.lower(): v for k, v in r.getheaders()}, b)
        finally:
            c.close()


def expect(name, r, status, error=None):
    ok = r.status == status and r.headers.get("connection", "").lower() == "close"
    if status >= 300 and status != 304:
        ok = ok and r.json is not None and r.json.get("ok") is False and r.json.get("error") == error \
            and bool(r.json.get("message"))
    elif r.headers.get("content-type", "").startswith("application/json"):
        ok = ok and r.json is not None and r.json.get("ok") is True
    check(name, ok, repr(r) + ("" if r.headers.get("connection", "").lower() == "close" else "（没有 Connection: close）"))
    return r


# ---------------------------------------------------------------- 帧解码（独立实现，用来交叉核对 Rust 端）

def decode_frame(data):
    if len(data) < 16 or data[:4] != b"FCF1":
        raise ValueError("帧头不是 FCF1")
    w, h, fid, enc, flags, _ = struct.unpack_from("<HHIBBH", data, 4)
    if enc != 1:
        raise ValueError(f"编码 {enc} 不是 RLE4")
    total, n, i = w * h, 0, 16
    while i < len(data):
        g = data[i]
        i += 1
        if g > 15:
            raise ValueError(f"灰度 {g} 超过 15（偏移 {i - 1}）")
        run, shift, k = 0, 0, 0
        while True:
            if i >= len(data):
                raise ValueError("记录不完整")
            b = data[i]
            i += 1
            k += 1
            if k > 5:
                raise ValueError("LEB128 超过 5 字节")
            run |= (b & 0x7F) << shift
            shift += 7
            if not b & 0x80:
                break
        if run == 0:
            raise ValueError("run 为 0")
        n += run
        if n > total:
            raise ValueError("像素总数超过 w×h")
    if n != total:
        raise ValueError(f"像素总数 {n} ≠ {total}")
    return w, h, fid, flags


def parse_image(data):
    """ESP 镜像头 24 + 段头 8 + esp_app_desc_t（magic、secure_version、reserv1[2]、version[32]、project_name[32]…）"""
    if len(data) < 32 + 176 or data[0] != 0xE9:
        raise ValueError("不是 ESP 应用镜像（magic 不是 0xE9）")
    d = 32
    if struct.unpack_from("<I", data, d)[0] != 0xABCD5432:
        raise ValueError("找不到 esp_app_desc_t")
    cs = lambda b: b.split(b"\0", 1)[0].decode("utf-8", "replace")  # noqa: E731
    return {"version": cs(data[d + 16:d + 48]), "project_name": cs(data[d + 48:d + 80]),
            "date": cs(data[d + 96:d + 112]), "idf": cs(data[d + 112:d + 144]),
            "elf8": data[d + 144:d + 148].hex()}


# ---------------------------------------------------------------- 步骤

def discover(timeout=4.0, bcast="255.255.255.255"):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    s.bind(("0.0.0.0", 0))
    s.settimeout(0.3)
    found = {}
    t0, last = time.time(), 0.0
    while time.time() - t0 < timeout:
        if time.time() - last > 1.0:
            last = time.time()
            for target in {bcast, "255.255.255.255"}:
                try:
                    s.sendto(b"FCLINK?", (target, 7881))
                except OSError:
                    pass
        try:
            data, addr = s.recvfrom(2048)
        except (socket.timeout, ConnectionResetError):
            continue
        try:
            h = json.loads(data.decode("utf-8"))
            found[h["device_id"]] = (addr[0], h)
        except (ValueError, KeyError):
            continue
    s.close()
    return found


def load_tokens():
    try:
        return json.load(open(TOKEN_FILE, encoding="utf-8"))
    except (OSError, ValueError):
        return {}


def save_token(device_id, token):
    t = load_tokens()
    t[device_id] = token
    with open(TOKEN_FILE, "w", encoding="utf-8") as f:
        json.dump(t, f, indent=1)


def step_hello(dev):
    print("\n[1] hello")
    r = expect("GET /hello（不带令牌）", dev.req("GET", "hello", auth=False), 200)
    h = r.json or {}
    keys = ["proto", "os", "os_version", "build", "device_id", "name", "model", "port", "paired"]
    check("字段齐全", all(k in h for k in keys), [k for k in keys if k not in h])
    if h.get("proto", 0) > 1:
        die(f"设备的协议版本是 {h['proto']}，比本脚本新，请更新 FCLink。")
    check("device_id 是 12 位小写十六进制", bool(re.fullmatch(r"[0-9a-f]{12}", h.get("device_id", ""))), h.get("device_id"))
    check("name = Pico- + MAC 后 4 位", h.get("name", "").upper() == ("PICO-" + h.get("device_id", "")[-4:]).upper(),
          h.get("name"))
    check("build 是 8 位十六进制", bool(re.fullmatch(r"[0-9a-f]{8}", h.get("build", ""))), h.get("build"))
    check("没带令牌时 paired=false", h.get("paired") is False, h.get("paired"))
    return h


def step_auth(dev):
    print("\n[2] 认证")
    expect("info 不带令牌 → 401", dev.req("GET", "info", auth=False), 401, "unauthorized")
    expect("info 错误令牌 → 401", dev.req("GET", "info", token="0" * 32), 401, "unauthorized")
    expect("未知 pair_id 确认 → 410（§4）",
           dev.req("POST", "pair/confirm", {"pair_id": "0123456789abcdef", "code": "000000"}, auth=False), 410, "expired")
    expect("未知路径不带令牌 → 404", dev.req("GET", "no_such_thing", auth=False), 404, "not_found")


def step_pair(dev, hello, repair):
    print("\n[3] 配对")
    did = hello["device_id"]
    tok = load_tokens().get(did)
    if tok and not repair:
        r = dev.req("GET", "hello", token=tok)
        if r.json and r.json.get("paired"):
            dev.token = tok
            report("跳过", "已有有效令牌，不再配对（加 --repair 可重新配对）")
            return True
        print("  保存的令牌已失效，重新配对。")
    while True:
        r = dev.req("POST", "pair/request", {"host": "fclink-e2e"}, auth=False)
        if r.status == 409 and r.error in ("locked", "busy"):
            what = "设备锁屏中，请在设备上按键解锁" if r.error == "locked" else "设备不在桌面（正在运行 APP 或另一个操作没完），请回到桌面"
            input(f"  {what}，然后按回车重试……")
            continue
        if r.status == 429:
            print("  配对请求太频繁（每分钟最多 5 次），等 60 秒……")
            time.sleep(60)
            continue
        expect("POST /pair/request", r, 200)
        if r.status != 200:
            return False
        pid = r.json["pair_id"]
        check("pair_id 16 位十六进制、expires_in > 0",
              bool(re.fullmatch(r"[0-9a-fA-F]{16}", pid)) and r.json.get("expires_in", 0) > 0, r.json)
        break
    expect("配对进行中再发起 → 409 busy", dev.req("POST", "pair/request", {"host": "fclink-e2e"}, auth=False), 409, "busy")
    for attempt in range(3):
        code = input("  请输入设备屏幕上的 6 位配对码：").strip()
        r = dev.req("POST", "pair/confirm", {"pair_id": pid, "code": code}, auth=False)
        if r.status == 200:
            tok = r.json.get("token", "")
            check("拿到令牌（32 位小写十六进制）", bool(re.fullmatch(r"[0-9a-f]{32}", tok)), tok[:4] + "…")
            dev.token = tok
            save_token(hello["device_id"], tok)
            expect("用过的 pair_id 再确认 → 410", dev.req("POST", "pair/confirm", {"pair_id": pid, "code": code},
                                                      auth=False), 410, "expired")
            r = dev.req("GET", "hello")
            check("带令牌时 hello.paired=true", (r.json or {}).get("paired") is True, r)
            return True
        if r.status == 403:
            check("配对码错误 → 403 declined", r.error == "declined", r)
            print("  配对码不对，再输一次（连错 3 次这次配对作废）。")
            continue
        expect("配对确认", r, 200)
        return False
    report("失败", "配对码连错 3 次")
    return False


INFO_KEYS = ["os_version", "build", "api", "idf", "partition", "ota_slots", "uptime_s", "reset_reason", "rolled_back",
             "mem", "battery", "card", "net", "time", "screen", "settings"]


def step_info(dev):
    print("\n[4] info")
    r = expect("GET /info", dev.req("GET", "info"), 200)
    info = r.json or {}
    missing = [k for k in INFO_KEYS if k not in info]
    check("字段齐全（取不到的应为 null，不省略）", not missing, missing)
    t = info.get("time") or {}
    if t.get("valid"):
        ok = isinstance(t.get("local_unix"), int)
        shown = time.strftime("%Y-%m-%d %H:%M:%S", time.gmtime(t["local_unix"])) if ok else "?"
        check(f"time.valid=true 时 local_unix 是整数（按 UTC 格式化 = 设备时间 {shown}，请和设备屏幕对一下）", ok, t)
    else:
        check("time.valid=false 时 local_unix 是 null", "local_unix" in t and t["local_unix"] is None, t)
    sc = info.get("screen") or {}
    check(f"screen = {W_EXPECT}×{H_EXPECT}", sc.get("w") == W_EXPECT and sc.get("h") == H_EXPECT, sc)
    bat = info.get("battery") or {}
    print(f"  设备：FangCunOS {info.get('os_version')} build {info.get('build')} · 分区 {info.get('partition')} · "
          f"电量 {bat.get('percent')}%{'（充电）' if bat.get('charging') else ''} · IP {(info.get('net') or {}).get('ip')} · "
          f"APP {sc.get('app')} · 锁屏 {sc.get('locked')}")
    return info


def get_frame(dev, after=0, wait=0):
    t0 = time.time()
    r = dev.req("GET", f"screen?after={after}&wait={wait}", timeout=wait / 1000 + 10)
    return r, time.time() - t0


def step_screen(dev):
    print("\n[5] 画面")
    r, dt = get_frame(dev)
    ok = check("GET /screen?after=0 → 200 application/x-fclink-frame",
               r.status == 200 and r.headers.get("content-type") == "application/x-fclink-frame", r)
    fid = 0
    if ok:
        try:
            w, h, fid, flags = decode_frame(r.body)
            check(f"FCF1/RLE4 解码：{w}×{h}，帧号 {fid}，标志 {flags:#04x}，{len(r.body)} 字节，用时 {dt:.2f} 秒",
                  (w, h) == (W_EXPECT, H_EXPECT) and fid > 0)
        except ValueError as e:
            check("FCF1/RLE4 解码", False, str(e))
    r2, dt = get_frame(dev, after=4294967295, wait=15000)
    check("after 大于当前帧号 → 立刻回当前帧（§4）", r2.status == 200 and dt < 3, f"{r2.status}，用时 {dt:.1f} 秒")
    expect("wait 超过 15000 → 400", dev.req("GET", "screen?wait=15001"), 400, "bad_request")
    return fid


def step_input(dev, fid):
    print("\n[6] 远程输入")
    info = dev.req("GET", "info").json or {}
    if (info.get("screen") or {}).get("locked"):
        expect("锁屏时输入 → 409 locked", dev.req("POST", "input", {"kind": "key", "key": "middle", "long": False}),
               409, "locked")
        input("  设备锁屏中：请在设备上按键解锁，然后按回车……")
    expect("点击越界 → 400（不会产生操作）", dev.req("POST", "input", {"kind": "tap", "x": W_EXPECT, "y": 0}), 400, "bad_request")
    expect("未知按键 → 400", dev.req("POST", "input", {"kind": "key", "key": "up", "long": False}), 400, "bad_request")
    r, _ = get_frame(dev)
    if r.status == 200:
        fid = decode_frame(r.body)[2]
    r = dev.req("POST", "input", {"kind": "key", "key": "middle", "long": False})
    t0 = time.time()
    if not expect("按中键", r, 200):
        return
    r, _ = get_frame(dev, after=fid, wait=15000)
    dt = time.time() - t0
    if r.status == 200:
        check(f"按键后新帧 {dt:.2f} 秒内到达（要求 ≤ 2 秒）", dt <= 2.0, f"{dt:.2f} 秒")
    else:
        report("注意", "按中键后 15 秒内没有新帧", "这一页按中键可能不刷屏；请看设备屏幕确认")
    app = (dev.req("GET", "info").json or {}).get("screen", {}).get("app")
    print(f"  按键后：当前 APP = {app}")


def step_logs(dev):
    print("\n[7] 日志")
    r = expect("GET /logs?after=0", dev.req("GET", "logs?after=0"), 200)
    js = r.json or {}
    lines = js.get("lines", [])
    check(f"有日志行（{len(lines)} 行，最多 200）", 0 < len(lines) <= 200, len(lines))
    check("每行字段 seq/ms/level/tag/text，level ∈ EWIDV?",
          all({"seq", "ms", "level", "tag", "text"} <= set(l) and l["level"] in "EWIDV?" for l in lines))
    seqs = [l["seq"] for l in lines]
    check("seq 递增", seqs == sorted(seqs) and len(set(seqs)) == len(seqs))
    nxt = js.get("next", 0)
    r = dev.req("GET", f"logs?after={nxt}&wait=8000", timeout=20)
    nl = (r.json or {}).get("lines", [])
    if nl:
        check("长轮询拿到新行，seq > after", nl[0]["seq"] > nxt, nl[0])
    else:
        report("注意", "8 秒内没有新日志", "设备可能很安静；接口本身返回正常")
    r = dev.req("GET", "logs?after=4294967295")
    js = r.json or {}
    check("after 大于最新序号 → 按 0 处理（§4）", r.status == 200 and js.get("lines") and js["next"] < 4294967295, r)
    expect("wait 为负 → 400", dev.req("GET", "logs?wait=-1"), 400, "bad_request")
    r = dev.req("GET", "logs/events")
    if r.status == 200:
        check(f"事件日志 text/plain（{len(r.body)} 字节）", r.headers.get("content-type", "").startswith("text/plain"))
    elif r.status in (404, 503):
        report("注意", f"事件日志 {r.status} {r.error}", "卡上没有 events.log 或没插卡")
    else:
        expect("事件日志", r, 200)


def step_apps(dev, info):
    print("\n[8] APP")
    r = dev.req("GET", "apps")
    if r.status == 503:
        expect("没有卡 → 503 no_card", r, 503, "no_card")
        report("跳过", "APP 安装和卸载", "设备没有卡")
        return
    expect("GET /apps", r, 200)
    apps = (r.json or {}).get("apps", [])
    print(f"  卡上 {len(apps)} 个 APP：" + "、".join(f"{a['name']}({a['dir']})" for a in apps))
    check("每个 APP 的 dir 和 id 相同（§3.6）", all(a.get("dir") == a.get("id") for a in apps),
          [(a.get("dir"), a.get("id")) for a in apps if a.get("dir") != a.get("id")])
    bad_dir = [a["dir"] for a in apps if not dir_ok(a.get("dir", ""))]
    check("卡上 APP 的目录名都符合协议规则", not bad_dir, "、".join(bad_dir))
    with_icon = [a for a in apps if a.get("has_icon") and a["dir"] not in bad_dir]
    if with_icon:
        r = dev.req("GET", f"apps/{with_icon[0]['dir']}/icon")
        check(f"图标 {with_icon[0]['dir']}：4608 字节 octet-stream",
              r.status == 200 and len(r.body) == 4608 and r.headers.get("content-type") == "application/octet-stream", r)
    if any(a["dir"] == TEST_APP for a in apps):
        report("跳过", f"安装测试 APP：卡上已经有 {TEST_APP}，为了不覆盖，不动它")
        return
    for bad in ["Com.fangcunos.x", ".hidden", "com..x", "ab"]:
        expect(f"目录名 {bad} → 400", dev.req("PUT", f"apps/{bad}/stage/x", raw=b"1"), 400, "bad_request")
    expect("什么都没暂存就提交 → 404", dev.req("POST", f"apps/{TEST_APP}/commit"), 404, "not_found")
    expect("路径段 .. → 400", dev.req("PUT", f"apps/{TEST_APP}/stage/../x", raw=b"1"), 400, "bad_request")
    expect("路径 5 层 → 400", dev.req("PUT", f"apps/{TEST_APP}/stage/a/b/c/d/e", raw=b"1"), 400, "bad_request")
    # 超过 4 MB：发请求头和前 64 KB。设备可能回 413，也可能直接关连接（§4：都算 413）
    st = big_upload_probe(dev, f"apps/{TEST_APP}/stage/big.bin", 4 * 1024 * 1024 + 1)
    check("单文件超过 4 MB → 413 或连接被重置（§4）", st in (413, "reset"), st)
    dev.req("DELETE", f"apps/{TEST_APP}/stage")

    # manifest 不合法（id 和目录名不一致）→ 422；万一设备装上了，下面清掉
    bad = {"manifest": 1, "id": "com.fangcun.fclink-other", "name": {"zh": "错的", "en": "Bad"}, "version": "1.0.0",
           "target": "read_pico", "api": "0.3", "entry": "app.elf"}
    expect("暂存 id 不一致的 manifest", dev.req("PUT", f"apps/{TEST_APP}/stage/manifest.json",
                                           raw=json.dumps(bad).encode()), 200)
    r = expect("manifest 不合法 → 422", dev.req("POST", f"apps/{TEST_APP}/commit", timeout=60), 422, "invalid")
    if r.status == 200:
        dev.req("DELETE", f"apps/{TEST_APP}", timeout=30)
    dev.req("DELETE", f"apps/{TEST_APP}/stage")

    # 合法但这版固件跑不了（要求 API 99.0，也没有程序文件）→ 200 + runnable=false，不会被误启动
    manifest = {"manifest": 1, "id": TEST_APP, "name": {"zh": "联机测试", "en": "FCLink test"}, "version": "1.0.0",
                "target": "read_pico", "api": "99.0", "entry": "app.elf",
                "description": "FCLink 端到端测试临时安装，要求的 API 比固件高，不能运行，测试结束会删除"}
    files = {"manifest.json": json.dumps(manifest, ensure_ascii=False).encode("utf-8"),
             "res/readme.txt": "FCLink e2e\n".encode()}
    for p, data in files.items():
        r = expect(f"暂存 {p}（{len(data)} 字节）", dev.req("PUT", f"apps/{TEST_APP}/stage/{p}", raw=data), 200)
        check(f"  bytes = {len(data)}", (r.json or {}).get("bytes") == len(data), r)
    r = expect("提交合法但跑不了的 APP → 200", dev.req("POST", f"apps/{TEST_APP}/commit", timeout=60), 200)
    if r.status != 200:
        dev.req("DELETE", f"apps/{TEST_APP}/stage")
        return
    js = r.json or {}
    check("runnable=false 且 reason 不为空", js.get("runnable") is False and bool(js.get("reason")), js)
    print(f"  设备给的原因：{js.get('reason')}")
    apps = (dev.req("GET", "apps").json or {}).get("apps", [])
    me = [a for a in apps if a["dir"] == TEST_APP]
    check("测试 APP 出现在列表里，runnable=false", bool(me) and me[0]["name"] == "联机测试" and me[0]["runnable"] is False, me)
    expect("卸载测试 APP", dev.req("DELETE", f"apps/{TEST_APP}", timeout=30), 200)
    expect("再卸载一次 → 404", dev.req("DELETE", f"apps/{TEST_APP}"), 404, "not_found")
    apps = (dev.req("GET", "apps").json or {}).get("apps", [])
    check("列表里已经没有测试 APP", not any(a["dir"] == TEST_APP for a in apps))


def big_upload_probe(dev, path, length):
    c = http.client.HTTPConnection(dev.host, dev.port, timeout=10)
    try:
        c.putrequest("PUT", "/api/v1/" + path)
        c.putheader("Authorization", f"Bearer {dev.token}")
        c.putheader("Content-Type", "application/octet-stream")
        c.putheader("Content-Length", str(length))
        # Send the headers with a first 64 KB of body: ESP-IDF's httpd hands a
        # request with a body to the handler only after body bytes arrive, so a
        # header-only probe just meets its 5 s receive timeout (408).
        c.endheaders(b"\0" * 65536)
        return c.getresponse().status
    except (ConnectionResetError, ConnectionAbortedError, BrokenPipeError, http.client.RemoteDisconnected):
        return "reset"
    except socket.timeout:
        return "设备 10 秒没回应（在等请求体）"
    finally:
        c.close()


def step_ota_readonly(dev):
    print("\n[9] OTA（只读检查）")
    expect("未知 ota_id apply → 404（§4）", dev.req("POST", "ota/0123456789abcdef/apply"), 404, "not_found")
    expect("ota/begin 缺字段 → 400", dev.req("POST", "ota/begin", {"size": 1}), 400, "bad_request")
    expect("未知路径带令牌 → 404", dev.req("GET", "ota/no/such/path"), 404, "not_found")


def step_ota(dev, path, hello):
    print("\n[10] 固件升级（--ota）")
    data = open(path, "rb").read()
    try:
        img = parse_image(data)
    except ValueError as e:
        die(f"镜像不能用：{e}", 1)
    sha = hashlib.sha256(data).hexdigest()
    print(f"  文件 {path}\n  version={img['version']!r} project_name={img['project_name']!r} 大小 {len(data)} 字节\n"
          f"  SHA-256 {sha}\n  升级后 os_version 应为 {img['version']!r}（现在 {hello['os_version']!r}），"
          f"build 应变化（现在 {hello['build']}，新镜像的 ELF 前 8 位 {img['elf8']}）")
    if img["project_name"] != "fangcunos":
        die("project_name 不是 fangcunos，设备会拒绝。停止。", 1)
    if len(data) > 3 * 1024 * 1024:
        die("镜像超过 3 MB。停止。", 1)
    # 项目规定（docs/03_design/版本号规则.md）：每次烧录的版本号都要比上一次的大
    guard = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "fangcunos", "tools", "version_guard.py")
    if subprocess.run([sys.executable, guard, "check", path, "--device-version", hello["os_version"]]).returncode != 0:
        die("版本号没有升。停止。", 1)
    if input("  确定要升级这台设备吗？输入 yes 继续：").strip().lower() != "yes":
        report("跳过", "固件升级", "终端里没有确认")
        return
    print("  已发送升级请求，请在设备上按“升级”（60 秒内）……")
    t0 = time.time()
    r = dev.req("POST", "ota/begin", {"size": len(data), "sha256": sha, "version": img["version"] or img["elf8"]},
                timeout=80)
    if r.status != 200:
        check("ota/begin", False, f"{r}（用时 {time.time() - t0:.0f} 秒）")
        return
    oid = r.json["ota_id"]
    check(f"设备上确认，拿到 ota_id（等了 {time.time() - t0:.0f} 秒）", bool(re.fullmatch(r"[0-9a-fA-F]{16}", oid)), oid)
    expect("还没上传就 apply → 409", dev.req("POST", f"ota/{oid}/apply"), 409, "busy")
    c = http.client.HTTPConnection(dev.host, dev.port, timeout=120)
    t0 = time.time()
    try:
        c.putrequest("PUT", f"/api/v1/ota/{oid}")
        c.putheader("Authorization", f"Bearer {dev.token}")
        c.putheader("Content-Type", "application/octet-stream")
        c.putheader("Content-Length", str(len(data)))
        c.endheaders()
        for o in range(0, len(data), 32768):
            c.send(data[o:o + 32768])
            print(f"\r  上传 {min(o + 32768, len(data)) * 100 // len(data):3d}%", end="", flush=True)
        print()
        resp = c.getresponse()
        r = Resp(resp.status, {k.lower(): v for k, v in resp.getheaders()}, resp.read())
    finally:
        c.close()
    dt = time.time() - t0
    if not check(f"上传并通过设备校验（{dt:.1f} 秒，{len(data) / 1024 / max(dt, 0.01):.0f} KB/s）", r.status == 200, r):
        return
    expect("apply", dev.req("POST", f"ota/{oid}/apply"), 200)
    print("  设备正在重启，等它回来……")
    t0, down, back = time.time(), False, None
    while time.time() - t0 < 150:
        try:
            r = dev.req("GET", "hello", timeout=3)
            if r.status == 200 and (down or r.json.get("build") != hello["build"]):
                back = r.json
                break
        except OSError:
            down = True
        time.sleep(1.5)
    if not check(f"设备重新上线（{time.time() - t0:.0f} 秒）", back is not None):
        return
    # 协议（2026-12-20）：build 变了，并且 os_version 等于镜像里的 version
    check("build 变了", back["build"] != hello["build"], f"还是 {back['build']}：可能升级失败或已退回原来的固件")
    if check(f"os_version 等于镜像里的 {img['version']!r}", back["os_version"] == img["version"], back["os_version"]):
        subprocess.run([sys.executable, guard, "record", path, "--method", "ota"])
    if back["build"] != img["elf8"]:
        report("注意", f"build {back['build']} 不等于镜像 ELF SHA-256 前 8 位 {img['elf8']}")
    check("令牌在重启后仍有效", back.get("paired") is True, back)
    print(f"  升级结果：{hello['os_version']} ({hello['build']}) → {back['os_version']} ({back['build']})")


def main():
    ap = argparse.ArgumentParser(description="FCLink 真机端到端测试")
    ap.add_argument("--host", help="设备地址 ip 或 ip:port；不写就自动发现")
    ap.add_argument("--device-id", help="局域网里有多台时，选哪一台")
    ap.add_argument("--broadcast", default="255.255.255.255", help="发现用的广播地址，例如 192.168.1.255")
    ap.add_argument("--repair", action="store_true", help="忽略保存的令牌，重新配对")
    ap.add_argument("--ota", metavar="BIN", help="同时测试固件升级（需要在终端和设备上确认）")
    ap.add_argument("--unpair", action="store_true", help="跑完后取消这次的配对")
    a = ap.parse_args()

    print("[0] 找设备")
    if a.host:
        host, _, port = a.host.partition(":")
        port = int(port or 7880)
        try:
            Device(host, port).req("GET", "hello", auth=False, timeout=4)
        except OSError as e:
            die(f"未找到设备：{host}:{port} 连不上（{e}）。\n请确认设备上 设置 → 电脑连接 已打开，并且和电脑在同一个 Wi-Fi。")
    else:
        found = discover(bcast=a.broadcast)
        if a.device_id:
            found = {k: v for k, v in found.items() if k == a.device_id}
        if not found:
            die("未找到设备：局域网广播 4 秒没有回复。\n请确认设备上 设置 → 电脑连接 已打开、和电脑在同一个 Wi-Fi，"
                "或用 --host 指定 IP（在设备的“电脑连接”页面能看到）。")
        if len(found) > 1:
            for did, (ip, h) in found.items():
                print(f"  {h.get('name')}  {ip}:{h.get('port')}  device_id={did}  FangCunOS {h.get('os_version')}")
            die("局域网里有多台设备，请用 --device-id 或 --host 选一台。")
        (did, (host, h)), = found.items()
        port = h.get("port", 7880)
        check(f"UDP 发现：{h.get('name')} {host}:{port}", "ok" not in h and h.get("proto") == 1, h)
    dev = Device(host, port)

    hello = step_hello(dev)
    step_auth(dev)
    if not step_pair(dev, hello, a.repair):
        summary()
    hello = dev.req("GET", "hello").json
    info = step_info(dev)
    fid = step_screen(dev)
    step_input(dev, fid)
    step_logs(dev)
    step_apps(dev, info)
    step_ota_readonly(dev)
    if a.ota:
        step_ota(dev, a.ota, hello)
    else:
        report("跳过", "固件升级", "加 --ota <fangcunos.bin> 才会跑")
    if a.unpair:
        print("\n[11] 取消配对")
        expect("DELETE /pair", dev.req("DELETE", "pair"), 200)
        expect("取消后令牌失效 → 401", dev.req("GET", "info"), 401, "unauthorized")
        t = load_tokens()
        t.pop(hello["device_id"], None)
        json.dump(t, open(TOKEN_FILE, "w", encoding="utf-8"))
    summary()


def summary():
    n = {s: sum(1 for x in RESULTS if x[0] == s) for s in ("通过", "失败", "跳过", "注意")}
    print(f"\n结果：{n['通过']} 通过，{n['失败']} 失败，{n['跳过']} 跳过，{n['注意']} 需要人看")
    for s, name, d in RESULTS:
        if s != "通过":
            print(f"  [{s}] {name}" + (f"：{d}" if d else ""))
    sys.exit(1 if n["失败"] else 0)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        die("已中断。", 1)
    except (ConnectionRefusedError, socket.timeout, TimeoutError, OSError) as e:
        print(f"\n与设备的连接出错：{e}")
        summary()
