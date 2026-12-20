#!/usr/bin/env python3
"""界面截图和异形窗口检查（开发用，只用标准库，只在 Windows 上跑）。

启动打包好的 picolink.exe（打开 WebView2 调试端口），对着真实的界面：
  1. 截图到 docs/screenshots/：整窗截图带透明背景（窗口区域以外的像素 alpha = 0），
     包括未连接、设置、暂停扫描、手动添加失败、对话框、连接失败、2× 界面、配对页（可选，见 --pair-page）；
  2. 数颜色检查像素是否发糊：墨水屏风格只有 5 个灰阶 + 机身白，截图里如果出现大量中间色，说明字体或边框被插值了；
  3. 检查窗口区域和画出来的形状对齐：窗口区域最外一圈像素必须全是墨黑描边（1× 和 2× 各查一次）；
  4. 点击穿透：在 PicoLink 后面放一个记录点击的窗口，点异形窗口的透明处，应该是后面的窗口收到；
  5. 用 Win32 鼠标事件检查：拖机身和页眉移动窗口、双击页眉不最大化、置顶、最小化、关闭。

不连设备做配对，不发配对请求。局域网里的真机只会收到发现广播和 hello。

  python tools/ui_shots.py                 截图 + 窗口检查（会移动鼠标）
  python tools/ui_shots.py --pair-page     另外截配对页：临时把令牌文件挪开再放回（会先备份并校验）
"""

import argparse
import base64
import ctypes
import ctypes.wintypes as wt
import hashlib
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import time
import urllib.request
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "src-tauri", "target", "release", "picolink.exe")
OUT = os.path.join(ROOT, "docs", "screenshots")
PORT = 9333
PALETTE = {(0xEE, 0xEB, 0xE3), (0xE2, 0xDE, 0xD4), (0x1B, 0x1B, 0x1B), (0x5C, 0x5A, 0x55), (0xA9, 0xA5, 0x9C), (0xF7, 0xF6, 0xF2)}  # 5 个灰阶 + 机身白
INK = b"\x1b\x1b\x1b"
DESIGN = (906, 688)  # 窗口的设计像素大小，和 src/device/pico_shape.ts 的 WINDOW 一致
RESULTS = []


def check(name, ok, detail=""):
    RESULTS.append((ok, name, detail))
    print(("  通过 " if ok else "  失败 ") + name + ("" if ok or not detail else f"  —— {detail}"), flush=True)
    return ok


# ---------------------------------------------------------------- CDP

class WS:
    """最小 WebSocket 客户端（文本帧，客户端掩码）"""

    def __init__(self, url):
        hostport, path = url[5:].split("/", 1)
        host, port = hostport.split(":")
        self.s = socket.create_connection((host, int(port)), 10)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall((f"GET /{path} HTTP/1.1\r\nHost: {hostport}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                        f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
        resp = b""
        while b"\r\n\r\n" not in resp:
            resp += self.s.recv(4096)
        self.buf = resp.split(b"\r\n\r\n", 1)[1]
        self.id = 0

    def _exact(self, n):
        while len(self.buf) < n:
            c = self.s.recv(1 << 20)
            if not c:
                raise ConnectionError("ws closed")
            self.buf += c
        out, self.buf = self.buf[:n], self.buf[n:]
        return out

    def send(self, text):
        data = text.encode()
        hdr = bytearray([0x81])
        n = len(data)
        hdr += bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack(">H", n) if n < 65536 else bytes([0x80 | 127]) + struct.pack(">Q", n)
        mask = os.urandom(4)
        self.s.sendall(bytes(hdr) + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

    def recv(self):
        msg = b""
        while True:
            b0, b1 = self._exact(2)
            n = b1 & 0x7F
            if n == 126:
                n = struct.unpack(">H", self._exact(2))[0]
            elif n == 127:
                n = struct.unpack(">Q", self._exact(8))[0]
            p = self._exact(n)
            if b0 & 0x0F == 9:
                continue
            msg += p
            if b0 & 0x80:
                return msg.decode("utf-8", "replace")

    def call(self, method, **params):
        self.id += 1
        my = self.id
        self.send(json.dumps({"id": my, "method": method, "params": params}))
        while True:
            m = json.loads(self.recv())
            if m.get("id") == my:
                if "error" in m:
                    raise RuntimeError(m["error"])
                return m.get("result", {})


class UI:
    def __init__(self, ws):
        self.ws = ws

    def js(self, expr, wait=False):
        r = self.ws.call("Runtime.evaluate", expression=expr, returnByValue=True, awaitPromise=wait)
        if "exceptionDetails" in r:
            raise RuntimeError(r["exceptionDetails"])
        return r["result"].get("value")

    def text(self):
        return self.js("document.body.innerText") or ""

    def wait(self, cond_js, timeout=15):
        t0 = time.time()
        while time.time() - t0 < timeout:
            if self.js(cond_js):
                return True
            time.sleep(0.2)
        return False

    def wait_text(self, s, timeout=15):
        return self.wait(f"document.body.innerText.includes({json.dumps(s)})", timeout)

    def click(self, label, scope="document"):
        return self.js(f"""(() => {{
          const bs = [...{scope}.querySelectorAll('button')].filter(b => b.innerText.trim() === {json.dumps(label)} && !b.disabled);
          if (!bs.length) return false; bs[0].click(); return true; }})()""")

    def click_in_card(self, card_text, label):
        return self.js(f"""(() => {{
          const c = [...document.querySelectorAll('.device-card')].find(c => c.innerText.includes({json.dumps(card_text)}));
          if (!c) return false;
          const b = [...c.querySelectorAll('button')].find(b => b.innerText.trim() === {json.dumps(label)} && !b.disabled);
          if (!b) return false; b.click(); return true; }})()""")

    def fill(self, selector, value):
        self.js(f"""(() => {{ const el = document.querySelector({json.dumps(selector)});
          const set = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set;
          set.call(el, {json.dumps(value)}); el.dispatchEvent(new Event('input', {{bubbles: true}})); }})()""")
        time.sleep(0.3)

    def rect(self, selector):
        """元素在视口里的位置（CSS 像素，已含 zoom）"""
        return self.js(f"""(() => {{ const r = document.querySelector({json.dumps(selector)}).getBoundingClientRect();
          return [r.left, r.top, r.width, r.height]; }})()""")

    hwnd = None

    def shot(self, name, clip=None, scale=1):
        """截屏幕上的真实像素：clip 是 CSS 像素的区域（不写就是整个窗口客户区）"""
        user32.SetForegroundWindow(self.hwnd)
        time.sleep(0.4)
        ox, oy, cw, ch = client_rect(self.hwnd)
        if clip:
            d = self.js("window.devicePixelRatio")
            data = grab(ox + round(clip[0] * d), oy + round(clip[1] * d), round(clip[2] * d), round(clip[3] * d))
        else:
            data = grab(ox, oy, cw, ch)
        with open(os.path.join(OUT, name), "wb") as f:
            f.write(data)
        print(f"    截图 docs/screenshots/{name}")
        return data


# ---------------------------------------------------------------- PNG → 颜色统计

def png_pixels(data):
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, idat, w = 8, b"", 0
    while pos < len(data):
        n = struct.unpack(">I", data[pos:pos + 4])[0]
        typ = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + n]
        if typ == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
            assert depth == 8 and ctype in (2, 6), (depth, ctype)
            bpp = 3 if ctype == 2 else 4
        elif typ == b"IDAT":
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    stride = w * bpp
    prev = bytearray(stride)
    out = []
    i = 0
    for _ in range(h):
        f = raw[i]
        line = bytearray(raw[i + 1:i + 1 + stride])
        i += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if f == 1:
                line[x] = (line[x] + a) & 0xFF
            elif f == 2:
                line[x] = (line[x] + b) & 0xFF
            elif f == 3:
                line[x] = (line[x] + ((a + b) >> 1)) & 0xFF
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 0xFF
        out.append(bytes(line))
        prev = line
    return w, h, bpp, out


def palette_ratio(data):
    """截图里属于 5 个灰阶的像素比例，和颜色总数"""
    w, h, bpp, rows = png_pixels(data)
    counts = {}
    for row in rows:
        for x in range(0, len(row), bpp):
            k = row[x:x + 3]
            counts[k] = counts.get(k, 0) + 1
    total = w * h
    inpal = sum(v for k, v in counts.items() if tuple(k) in PALETTE)
    return inpal / total, len(counts)


# ---------------------------------------------------------------- Win32

user32 = ctypes.windll.user32
user32.SetProcessDPIAware()


def find_window(pid):
    found = []

    @ctypes.WINFUNCTYPE(ctypes.c_bool, wt.HWND, wt.LPARAM)
    def cb(hwnd, _):
        p = wt.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(p))
        if p.value == pid and user32.IsWindowVisible(hwnd):
            buf = ctypes.create_unicode_buffer(256)
            user32.GetWindowTextW(hwnd, buf, 256)
            if buf.value == "PicoLink":
                found.append(hwnd)
        return True

    user32.EnumWindows(cb, 0)
    return found[0] if found else None


def win_rect(hwnd):
    r = wt.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(r))
    return r.left, r.top, r.right, r.bottom


def client_origin(hwnd):
    p = wt.POINT(0, 0)
    user32.ClientToScreen(hwnd, ctypes.byref(p))
    return p.x, p.y


MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP = 0x0002, 0x0004


def mouse_to(x, y):
    user32.SetCursorPos(int(x), int(y))
    time.sleep(0.05)


def mouse_click(x, y, double=False):
    mouse_to(x, y)
    for _ in range(2 if double else 1):
        user32.mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0)
        time.sleep(0.03)
        user32.mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0)
        time.sleep(0.06)


def mouse_drag(x0, y0, x1, y1, steps=12):
    mouse_to(x0, y0)
    user32.mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0)
    time.sleep(0.15)
    for i in range(1, steps + 1):
        mouse_to(x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps)
        time.sleep(0.02)
    time.sleep(0.1)
    user32.mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0)
    time.sleep(0.4)


gdi32 = ctypes.windll.gdi32
gdi32.CreateRectRgn.restype = ctypes.c_void_p
gdi32.GetRegionData.argtypes = [ctypes.c_void_p, wt.DWORD, ctypes.c_void_p]
gdi32.DeleteObject.argtypes = [ctypes.c_void_p]
user32.GetWindowRgn.argtypes = [wt.HWND, ctypes.c_void_p]
user32.WindowFromPoint.restype = wt.HWND
user32.SetWindowPos.argtypes = [wt.HWND, wt.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wt.UINT]
user32.GetAncestor.restype = wt.HWND
user32.GetAncestor.argtypes = [wt.HWND, wt.UINT]


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [("biSize", wt.DWORD), ("biWidth", wt.LONG), ("biHeight", wt.LONG), ("biPlanes", wt.WORD),
                ("biBitCount", wt.WORD), ("biCompression", wt.DWORD), ("biSizeImage", wt.DWORD),
                ("biXPelsPerMeter", wt.LONG), ("biYPelsPerMeter", wt.LONG), ("biClrUsed", wt.DWORD), ("biClrImportant", wt.DWORD)]


def grab(x, y, w, h):
    """从屏幕上直接截取物理像素（不是 CDP 的重新渲染），返回 PNG 字节"""
    x, y, w, h = int(x), int(y), int(w), int(h)
    sdc = user32.GetDC(0)
    mdc = gdi32.CreateCompatibleDC(sdc)
    bmp = gdi32.CreateCompatibleBitmap(sdc, w, h)
    gdi32.SelectObject(mdc, bmp)
    gdi32.BitBlt(mdc, 0, 0, w, h, sdc, x, y, 0x00CC0020)  # SRCCOPY
    bi = BITMAPINFOHEADER(ctypes.sizeof(BITMAPINFOHEADER), w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
    buf = ctypes.create_string_buffer(w * h * 4)
    gdi32.GetDIBits(mdc, bmp, 0, h, buf, ctypes.byref(bi), 0)
    gdi32.DeleteObject(bmp)
    gdi32.DeleteDC(mdc)
    user32.ReleaseDC(0, sdc)
    raw = bytearray()
    data = buf.raw
    for row in range(h):
        raw.append(0)
        line = data[row * w * 4:(row + 1) * w * 4]
        for i in range(0, len(line), 4):
            raw += bytes((line[i + 2], line[i + 1], line[i]))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b""))


def client_rect(hwnd):
    r = wt.RECT()
    user32.GetClientRect(hwnd, ctypes.byref(r))
    ox, oy = client_origin(hwnd)
    return ox, oy, r.right - r.left, r.bottom - r.top


# ---------------------------------------------------------------- 启动

def launch():
    env = dict(os.environ)
    # 这个环境变量会盖过 tauri.conf.json 里的 additionalBrowserArgs，所以把那边的参数也带上
    conf = json.load(open(os.path.join(ROOT, "src-tauri", "tauri.conf.json"), encoding="utf-8"))
    base = conf["app"]["windows"][0].get("additionalBrowserArgs", "")
    env["WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS"] = f"{base} --remote-debugging-port={PORT}".strip()
    proc = subprocess.Popen([EXE], env=env, cwd=os.path.dirname(EXE))
    t0 = time.time()
    while time.time() - t0 < 30:
        try:
            targets = json.load(urllib.request.urlopen(f"http://127.0.0.1:{PORT}/json", timeout=2))
            pages = [t for t in targets if t.get("type") == "page"]
            if pages:
                ui = UI(WS(pages[0]["webSocketDebuggerUrl"]))
                if ui.wait_text("局域网里的设备", 20):
                    time.sleep(0.8)
                    for _ in range(20):
                        ui.hwnd = find_window(proc.pid)
                        if ui.hwnd:
                            break
                        time.sleep(0.3)
                    return proc, ui
        except OSError:
            pass
        time.sleep(0.5)
    proc.kill()
    sys.exit("界面没有起来")


def stop(proc):
    if proc.poll() is None:
        proc.kill()
        proc.wait(5)


def sel_center(ui, hwnd, selector):
    """元素中心的屏幕坐标（物理像素）"""
    d = ui.js("window.devicePixelRatio")
    x, y, w, h = ui.rect(selector)
    ox, oy = client_origin(hwnd)
    return ox + (x + w / 2) * d, oy + (y + h / 2) * d


# ---------------------------------------------------------------- 窗口区域

class RGNDATAHEADER(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("iType", wt.DWORD), ("nCount", wt.DWORD), ("nRgnSize", wt.DWORD), ("rcBound", wt.RECT)]


def region_rects(hwnd):
    """窗口区域的矩形列表（窗口坐标，物理像素）；没有设区域时返回 None"""
    rgn = gdi32.CreateRectRgn(0, 0, 0, 0)
    try:
        if user32.GetWindowRgn(hwnd, rgn) in (0, 1):  # ERROR / NULLREGION
            return None
        size = gdi32.GetRegionData(rgn, 0, None)
        buf = ctypes.create_string_buffer(size)
        gdi32.GetRegionData(rgn, size, buf)
        hdr = RGNDATAHEADER.from_buffer_copy(buf.raw[:ctypes.sizeof(RGNDATAHEADER)])
        out = []
        for i in range(hdr.nCount):
            l, t, r, b = struct.unpack_from("<4i", buf.raw, hdr.dwSize + 16 * i)
            out.append((l, t, r, b))
        return out
    finally:
        gdi32.DeleteObject(rgn)


def region_mask(rects, w, h):
    mask = [bytearray(w) for _ in range(h)]
    for l, t, r, b in rects:
        for y in range(max(0, t), min(h, b)):
            mask[y][max(0, l):min(w, r)] = b"\x01" * (min(w, r) - max(0, l))
    return mask


def rgba_png(rows_rgb, mask, w, h):
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        row = rows_rgb[y]
        for x in range(w):
            raw += row[x * 3:x * 3 + 3] + (b"\xff" if mask[y][x] else b"\x00")

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b""))


def shape_shot(ui, name):
    """整窗截图，窗口区域以外透明。返回 (区域内属于调色板的比例, 颜色数, 区域最外一圈是墨黑的比例, 区域像素数)"""
    hwnd = ui.hwnd
    user32.SetForegroundWindow(hwnd)
    # 截图时临时置顶，免得别的置顶窗口（通知、悬浮条）压在上面
    user32.SetWindowPos(hwnd, wt.HWND(-1), 0, 0, 0, 0, 0x0001 | 0x0002 | 0x0010)
    time.sleep(0.5)
    l, t, r, b = win_rect(hwnd)
    w, h = r - l, b - t
    png = grab(l, t, w, h)
    user32.SetWindowPos(hwnd, wt.HWND(-2), 0, 0, 0, 0, 0x0001 | 0x0002 | 0x0010)
    _, _, bpp, rows = png_pixels(png)
    rects = region_rects(hwnd) or [(0, 0, w, h)]
    mask = region_mask(rects, w, h)
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(rgba_png(rows, mask, w, h))
    print(f"    截图 docs/screenshots/{name}（{w}×{h}，透明背景）")
    counts, inpal, total, edge, edge_ink = {}, 0, 0, 0, 0
    for y in range(h):
        row, m = rows[y], mask[y]
        for x in range(w):
            if not m[x]:
                continue
            px = row[x * bpp:x * bpp + 3]
            total += 1
            counts[px] = counts.get(px, 0) + 1
            if tuple(px) in PALETTE:
                inpal += 1
            # 最外一圈：上下左右有一个不在区域里
            if x == 0 or y == 0 or x == w - 1 or y == h - 1 or not (m[x - 1] and m[x + 1] and mask[y - 1][x] and mask[y + 1][x]):
                edge += 1
                if px == INK:
                    edge_ink += 1
    return inpal / max(1, total), len(counts), edge_ink / max(1, edge), total


# ---------------------------------------------------------------- 后面的窗口（证明点击穿透）

BACKDROP_SRC = r'''
import ctypes, sys, tkinter as tk
ctypes.windll.user32.SetProcessDPIAware()  # 和 ui_shots 一样按物理像素摆窗口
x, y, w, h, path = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
root = tk.Tk()
root.overrideredirect(True)
root.geometry(f"{w}x{h}+{x}+{y}")
root.configure(bg="#5c5a55")
n = [0]
lab = tk.Label(root, text="后面的窗口 · 收到点击 0 次", bg="#5c5a55", fg="#eeebe3", font=("Microsoft YaHei", 12))
lab.place(x=w - 500, y=8)
def hit(e):
    n[0] += 1
    lab.config(text=f"后面的窗口 · 收到点击 {n[0]} 次")
    open(path, "w").write(str(n[0]))
root.bind("<Button-1>", hit)
open(path, "w").write("0")
root.mainloop()
'''


def backdrop(x, y, w, h):
    path = os.path.join(os.environ.get("TEMP", "."), "picolink_backdrop_clicks.txt")
    if os.path.exists(path):
        os.remove(path)
    p = subprocess.Popen([sys.executable, "-I", "-c", BACKDROP_SRC, str(x), str(y), str(w), str(h), path])
    for _ in range(50):
        if os.path.exists(path):
            break
        time.sleep(0.1)
    time.sleep(0.5)

    def clicks():
        try:
            return int(open(path).read() or 0)
        except (OSError, ValueError):
            return -1

    return p, clicks


# ---------------------------------------------------------------- 主流程

def rail(ui, title):
    ui.js(f"document.querySelector('.rail-btn[title={json.dumps(title)}]').click()")
    time.sleep(0.4)


def shape_checks(ui, tag, name):
    hwnd = ui.hwnd
    n = ui.js("window.devicePixelRatio")
    ox, oy, cw, ch = client_rect(hwnd)
    l, t, r, b = win_rect(hwnd)
    check(f"{tag}窗口大小 = {DESIGN[0]}×{DESIGN[1]} × {n:g} = {cw}×{ch} 物理像素，没有系统边框（窗口矩形 = 客户区）",
          (cw, ch) == (DESIGN[0] * n, DESIGN[1] * n) and (l, t, r - l, b - t) == (ox, oy, cw, ch), f"客户区 {(cw, ch)}，窗口 {(l, t, r - l, b - t)}")
    rects = region_rects(hwnd)
    check(f"{tag}设了窗口区域（{len(rects or [])} 个矩形）", bool(rects) and len(rects) > 1)
    pal, ncol, edge, total = shape_shot(ui, name)
    check(f"{tag}窗口区域占外接矩形的 {total / (cw * ch) * 100:.1f}%，其余 {(1 - total / (cw * ch)) * 100:.1f}% 透明", total < cw * ch * 0.97)
    check(f"{tag}窗口区域最外一圈 {edge * 100:.2f}% 是墨黑描边（画出来的边和窗口的边对齐）", edge > 0.999, f"{edge * 100:.3f}%")
    # 剩下的主要是 12 px 字的灰边（DirectWrite 灰度抗锯齿，约 10% 渗到相邻像素，已知限制）
    check(f"{tag}区域内 {pal * 100:.2f}% 的像素属于调色板（共 {ncol} 种颜色；其余主要是字边的灰阶抗锯齿）", pal > 0.97)
    return n


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pair-page", action="store_true", help="临时挪开令牌文件，截配对页")
    ap.add_argument("--no-window", action="store_true", help="不做鼠标检查（不动鼠标）")
    ap.add_argument("--only-pair", action="store_true", help="只截配对页")
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    if a.only_pair:
        pair_page_shot()
        bad = [x for x in RESULTS if not x[0]]
        sys.exit(1 if bad else 0)

    print("[1] 未连接：设备列表、设置、对话框")
    mouse_to(4, 4)  # 鼠标挪开，免得截图里有按钮是悬停状态
    proc, ui = launch()
    try:
        ui.js("document.fonts.ready.then(() => true)", wait=True)
        check("像素字体已加载", ui.js("document.fonts.check('12px PicoPixel')") is True)
        n1 = ui.js("window.devicePixelRatio")
        check(f"页面 devicePixelRatio = {n1}，是整数（1 设计像素 = {n1} 个物理像素）", abs(n1 - round(n1)) < 1e-6, n1)
        ui.wait_text("Pico-71A4", 10)
        time.sleep(1)
        shape_checks(ui, "1×：", "01_整窗_未连接.png")

        rail(ui, "设置")
        shape_shot(ui, "02_设置.png")
        rail(ui, "设备")

        ui.click("暂停扫描")
        time.sleep(0.6)
        shape_shot(ui, "03_暂停扫描.png")
        ui.click("继续扫描")

        # 手动添加一个不存在的地址（TEST-NET-1，保证没有设备）
        ui.fill(".device-card input", "192.0.2.1")
        ui.click("添加")
        ui.wait("!!document.querySelector('.device-card .error-line')", 20)
        ui.js("document.querySelector('.device-card .error-line').scrollIntoView({block: 'center'})")
        time.sleep(0.3)
        shape_shot(ui, "04_手动添加失败.png")
        ui.js("document.querySelector('.page').scrollTop = 0")

        if ui.click_in_card("Pico-E5F6", "取消配对") or ui.click_in_card("Pico-71A4", "取消配对"):
            time.sleep(0.4)
            shape_shot(ui, "05_确认对话框.png")
            ui.js("window.dispatchEvent(new KeyboardEvent('keydown', {key: 'Escape'}))")  # 取消，不真的取消配对
            time.sleep(0.3)
            check("确认框按 Esc 关闭，没有取消配对", not ui.js("!!document.querySelector('.modal')") and "已配对" in ui.text())

        # 离线的旧设备：点连接会连不上，显示错误横幅（不会影响真机）
        if ui.click_in_card("Pico-E5F6", "连接"):
            ui.wait("!!document.querySelector('.banner-error')", 20)
            time.sleep(0.3)
            shape_shot(ui, "06_连接失败.png")
            ui.js("(document.querySelector('.banner-error button')||{click(){}}).click()")

        print("\n[2] 界面 2×（150%、200% 屏上的样子）")
        set_scale(ui, 2)
        n2 = ui.js("window.devicePixelRatio")
        if abs(n2 - 2) < 1e-6:
            shape_checks(ui, "2×：", "07_整窗_2x.png")
        else:
            check(f"这块显示器放不下 2× 的窗口，固定 2× 时退回 {n2}×", abs(n2 - n1) < 1e-6, n2)
        set_scale(ui, "auto")
        check("回到自动档", abs(ui.js("window.devicePixelRatio") - n1) < 1e-6)

        if not a.no_window:
            print("\n[3] 点击穿透和窗口操作（会移动鼠标）")
            window_checks(proc, ui)
    finally:
        stop(proc)

    if a.pair_page:
        print("\n[4] 配对页（临时挪开令牌文件）")
        pair_page_shot()

    bad = [x for x in RESULTS if not x[0]]
    print(f"\n结果：{len(RESULTS) - len(bad)} 通过，{len(bad)} 失败")
    sys.exit(1 if bad else 0)


def set_scale(ui, v):
    ui.js(f"localStorage.setItem('picolink.ui.v1', JSON.stringify({{flash: true, pin: false, scale: {json.dumps(v)}}})); location.reload()")
    time.sleep(1.5)
    ui.wait_text("局域网里的设备", 15)
    ui.js("document.fonts.ready.then(() => true)", wait=True)
    time.sleep(1.5)


def window_checks(proc, ui):
    hwnd = ui.hwnd
    n = ui.js("window.devicePixelRatio")
    user32.SetForegroundWindow(hwnd)
    time.sleep(0.3)

    # ---- 点击穿透：后面放一个记录点击的窗口
    l, t, r, b = win_rect(hwnd)
    bp, clicks = backdrop(l, t, r - l, b - t)
    try:
        user32.SetForegroundWindow(hwnd)
        time.sleep(0.6)
        # 透明处：面板上方、机身右边（设计像素 (700, 20)）
        tx, ty = l + 700 * n, t + 20 * n
        root = user32.GetAncestor(user32.WindowFromPoint(wt.POINT(int(tx), int(ty))), 2)  # GA_ROOT
        check("透明处的 WindowFromPoint 不是 PicoLink（命中测试落到后面）", root != hwnd)
        mouse_click(tx, ty)
        time.sleep(0.6)
        check("点透明处 → 后面的窗口收到点击", clicks() == 1, f"后面的窗口收到 {clicks()} 次")
        # 再点机身左上角阶梯外的那一小块（设计像素 (2, 2)，在外接矩形里但不在形状里）
        mouse_click(l + 2 * n, t + 2 * n)
        time.sleep(0.6)
        check("点机身圆角外的缺口 → 也落到后面的窗口", clicks() == 2, f"后面的窗口收到 {clicks()} 次")
        # 形状里面（面板空白处）不会穿透
        user32.SetForegroundWindow(hwnd)
        time.sleep(0.4)
        mouse_click(*sel_center(ui, hwnd, ".statusbar"))
        time.sleep(0.6)
        check("点形状里面 → 后面的窗口收不到", clicks() == 2, f"后面的窗口收到 {clicks()} 次")
        # 截一张说明图：整个外接矩形（不抠透明），能看到后面窗口的计数
        mouse_click(tx, ty)
        time.sleep(0.6)
        user32.SetWindowPos(hwnd, wt.HWND(-1), 0, 0, 0, 0, 0x0001 | 0x0002 | 0x0010)  # 临时置顶，保证截图时盖在后面窗口上
        time.sleep(0.4)
        png = grab(l, t, r - l, b - t)
        user32.SetWindowPos(hwnd, wt.HWND(-2), 0, 0, 0, 0, 0x0001 | 0x0002 | 0x0010)
        with open(os.path.join(OUT, "08_点击穿透.png"), "wb") as f:
            f.write(png)
        print("    截图 docs/screenshots/08_点击穿透.png（后面深灰色的是另一个程序的窗口，透明处点了 3 次，它都收到了）")
    finally:
        bp.kill()
    user32.SetForegroundWindow(hwnd)
    time.sleep(0.4)

    # ---- 拖动机身外壳（左边框，屏幕和按键以外）
    l0, t0, r0, b0 = win_rect(hwnd)
    x, y = l0 + 12 * n, t0 + 300 * n
    mouse_drag(x, y, x + 120, y + 60)
    l1, t1, r1, b1 = win_rect(hwnd)
    check("拖机身外壳 → 窗口移动", abs((l1 - l0) - 120) <= 4 and abs((t1 - t0) - 60) <= 4, f"{(l0, t0)} → {(l1, t1)}")
    check("拖动时大小不变", (r1 - l1, b1 - t1) == (r0 - l0, b0 - t0))
    # ---- 拖面板页眉
    x, y = sel_center(ui, hwnd, ".ph-link")
    mouse_drag(x, y, x - 120, y - 60)
    l2, t2, _, _ = win_rect(hwnd)
    check("拖面板页眉 → 窗口移动", abs((l2 - l1) + 120) <= 4 and abs((t2 - t1) + 60) <= 4, f"{(l1, t1)} → {(l2, t2)}")
    # ---- 双击页眉不最大化
    mouse_click(*sel_center(ui, hwnd, ".ph-link"), double=True)
    time.sleep(0.8)
    l3, t3, r3, b3 = win_rect(hwnd)
    check("双击页眉 → 不最大化，大小不变（异形窗口固定大小）", not user32.IsZoomed(hwnd) and (r3 - l3, b3 - t3) == (r0 - l0, b0 - t0))
    # ---- 拖动后区域还在
    check("移动后窗口区域还在", bool(region_rects(hwnd)))

    # ---- 置顶
    WS_EX_TOPMOST = 0x8
    mouse_click(*sel_center(ui, hwnd, '.tb-btn[aria-label="窗口置顶"]'))
    time.sleep(0.6)
    check("点图钉 → 窗口置顶", bool(user32.GetWindowLongW(hwnd, -20) & WS_EX_TOPMOST))
    mouse_click(*sel_center(ui, hwnd, '.tb-btn[aria-label="窗口置顶"]'))
    time.sleep(0.6)
    check("再点 → 取消置顶", not (user32.GetWindowLongW(hwnd, -20) & WS_EX_TOPMOST))

    # ---- 最小化 / 还原
    mouse_click(*sel_center(ui, hwnd, '.tb-btn[title="最小化"]'))
    time.sleep(0.8)
    check("点最小化 → 窗口最小化", bool(user32.IsIconic(hwnd)))
    user32.ShowWindow(hwnd, 9)  # SW_RESTORE
    time.sleep(0.8)
    check("还原后窗口区域还在", bool(region_rects(hwnd)))
    user32.SetForegroundWindow(hwnd)
    time.sleep(0.4)

    # ---- 关闭按钮悬停反色，然后关闭
    mouse_to(*sel_center(ui, hwnd, ".tb-close"))
    time.sleep(0.3)
    bg = ui.js("getComputedStyle(document.querySelector('.tb-close')).backgroundColor")
    check("关闭按钮悬停时整块反色（墨黑底）", bg == "rgb(27, 27, 27)", bg)
    shape_shot(ui, "09_关闭悬停.png")
    mouse_click(*sel_center(ui, hwnd, ".tb-close"))
    try:
        proc.wait(5)
        check("点关闭 → 程序退出", True)
    except subprocess.TimeoutExpired:
        check("点关闭 → 程序退出", False, "5 秒内没退出")


def pair_page_shot():
    cfg = os.path.join(os.environ["APPDATA"], "com.picoos.picolink")
    tok = os.path.join(cfg, "tokens.json")
    bak = os.path.join(cfg, "tokens.json.ui_shots_bak")
    if not os.path.exists(tok):
        tok = None
    digest = hashlib.sha256(open(tok, "rb").read()).hexdigest() if tok else None
    if tok:
        shutil.copy2(tok, bak)
        os.remove(tok)
    try:
        proc, ui = launch()
        try:
            ui.wait("[...document.querySelectorAll('.device-card')].some(c => c.innerText.includes('Pico-71A4') && c.innerText.includes('在线'))", 40)
            if ui.click_in_card("Pico-71A4", "配对"):
                ui.wait_text("开始配对", 5)
                time.sleep(0.5)
                pal, ncol, _, _ = shape_shot(ui, "10_整窗_配对.png")
                check(f"配对页：区域内 {pal * 100:.2f}% 的像素属于调色板（共 {ncol} 种颜色）", pal > 0.97)
                ui.click("返回")
            else:
                check("配对页", False, "设备列表里没有在线的 Pico-71A4")
        finally:
            stop(proc)
    finally:
        if tok:
            if os.path.exists(tok):
                os.replace(tok, tok + ".created_during_shots")
            os.replace(bak, tok)
            check("令牌文件已原样放回", hashlib.sha256(open(tok, "rb").read()).hexdigest() == digest)


if __name__ == "__main__":
    main()
