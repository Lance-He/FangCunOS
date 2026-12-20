#!/usr/bin/env python3
"""Tests for fc_install.py against a fake device on 127.0.0.1 (no real device, no network).

    python sdk/tools/test_fc_install.py        (or: python -m unittest sdk/tools/test_fc_install.py)

The fake device speaks the FCLink protocol subset fc_install uses: hello, pair/request,
pair/confirm, GET apps, PUT stage, DELETE stage, commit, launch, stop. Packing uses the real
fc_pack.py on sdk/examples/hello (needs Pillow and a built hello.app.elf; that test is skipped
without them).
"""
from __future__ import annotations

import json
import os
import sys
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fc_install as pi  # noqa: E402

TOKEN = "0123456789abcdef0123456789abcdef"
CODE = "246810"
APP = "com.fangcun.hello"


class FakeDevice:
    def __init__(self):
        self.m5 = True              # firmware 0.5.0 on: disabled/crashes/has_data per app, launch / stop exist
        self.os = "FangCunOS"       # "PicoOS": a device not yet flashed with FangCunOS
        self.os_version = "0.6.0"
        self.locked = False
        self.running: str | None = None
        self.apps: dict[str, dict] = {}
        self.staged: dict[str, dict[str, bytes]] = {}
        self.runnable = True
        self.commit_status = 200
        self.fail_stage = False
        self.paired_tokens = {TOKEN}
        self.calls: list[str] = []
        self.pair_hosts: list[str] = []
        self.httpd = ThreadingHTTPServer(("127.0.0.1", 0), self._handler())
        self.port = self.httpd.server_address[1]
        threading.Thread(target=self.httpd.serve_forever, daemon=True).start()

    def close(self):
        self.httpd.shutdown()
        self.httpd.server_close()

    def _handler(self):
        dev = self

        class H(BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def _send(self, status, obj):
                body = json.dumps(obj).encode()
                self.send_response(status)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Connection", "close")
                self.end_headers()
                self.wfile.write(body)

            def _err(self, status, code, msg=""):
                self._send(status, {"ok": False, "error": code, "message": msg})

            def _authed(self):
                return self.headers.get("Authorization") in {f"Bearer {t}" for t in dev.paired_tokens}

            def _body(self):
                n = int(self.headers.get("Content-Length") or 0)
                return self.rfile.read(n) if n else b""

            def _route(self, method):
                path = self.path.removeprefix("/api/v1/")
                body = self._body()
                dev.calls.append(f"{method} {path}")
                if method == "GET" and path == "hello":
                    return self._send(200, {"ok": True, "proto": 1, "os": dev.os, "os_version": dev.os_version,
                                            "build": "1234abcd", "device_id": "84c7bb5f71a4", "name": "Pico-71A4",
                                            "model": "RDP-G01-W", "port": dev.port, "paired": self._authed()})
                if method == "POST" and path == "pair/request":
                    dev.pair_hosts.append(json.loads(body)["host"])
                    return self._send(200, {"ok": True, "pair_id": "00112233445566ff", "expires_in": 120})
                if method == "POST" and path == "pair/confirm":
                    req = json.loads(body)
                    if req["code"] != CODE:
                        return self._err(403, "declined")
                    dev.paired_tokens.add(TOKEN)
                    return self._send(200, {"ok": True, "token": TOKEN})
                if not self._authed():
                    return self._err(401, "unauthorized")
                if method == "GET" and path == "apps":
                    apps = [{"dir": d, "id": d, "name": d, "version": "1", "runnable": True, "reason": "",
                             "has_icon": False, "bytes": 1} for d in dev.apps]
                    if dev.m5:
                        for a in apps:
                            a.update(disabled=False, crashes=0, has_data=False)
                    # "running" is in the list since protocol v1 (M4), old firmware included
                    return self._send(200, {"ok": True, "running": dev.running, "apps": apps})
                if method == "POST" and path == "apps/stop" and dev.m5:
                    if dev.locked:
                        return self._err(409, "locked")
                    was, dev.running = dev.running, None
                    return self._send(200, {"ok": True, "stopped": was is not None})
                parts = path.split("/")
                if len(parts) >= 4 and parts[0] == "apps" and parts[2] == "stage" and method == "PUT":
                    if dev.fail_stage:
                        return self._err(500, "internal", "写卡失败")
                    dev.staged.setdefault(parts[1], {})["/".join(parts[3:])] = body
                    return self._send(200, {"ok": True, "bytes": len(body)})
                if len(parts) == 3 and parts[0] == "apps" and parts[2] == "stage" and method == "DELETE":
                    dev.staged.pop(parts[1], None)
                    return self._send(200, {"ok": True})
                if len(parts) == 3 and parts[0] == "apps" and parts[2] == "commit" and method == "POST":
                    if parts[1] not in dev.staged:
                        return self._err(404, "not_found")
                    if dev.commit_status == 422:
                        return self._err(422, "invalid", "id 和目录名不一致")
                    dev.apps[parts[1]] = dev.staged.pop(parts[1])
                    return self._send(200, {"ok": True, "runnable": dev.runnable,
                                            "reason": "" if dev.runnable else "需要接口 0.9"})
                if len(parts) == 3 and parts[0] == "apps" and parts[2] == "launch" and method == "POST" and dev.m5:
                    if parts[1] not in dev.apps:
                        return self._err(404, "not_found")
                    if dev.locked:
                        return self._err(409, "locked")
                    dev.running = parts[1]
                    return self._send(200, {"ok": True})
                return self._err(404, "not_found")

            def do_GET(self):
                self._route("GET")

            def do_POST(self):
                self._route("POST")

            def do_PUT(self):
                self._route("PUT")

            def do_DELETE(self):
                self._route("DELETE")

        return H


FILES = [("manifest.json", b'{"id": "com.fangcun.hello"}'), ("app.elf", b"\x7fELF" + b"\0" * 60), ("icon.g4", b"\0" * 4608)]


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        os.environ["FANGCUN_SDK_HOME"] = str(Path(self.tmp.name) / "new")
        os.environ["FANGCUN_SDK_LEGACY_HOME"] = str(Path(self.tmp.name) / "old")   # never the real %APPDATA%
        self.dev = FakeDevice()
        self.out: list[str] = []
        self.answers = [CODE]

    def tearDown(self):
        self.dev.close()
        os.environ.pop("FANGCUN_SDK_HOME", None)
        os.environ.pop("FANGCUN_SDK_LEGACY_HOME", None)
        self.tmp.cleanup()

    def log(self, s):
        self.out.append(str(s))

    def ask(self, prompt):
        self.out.append(prompt)
        return self.answers.pop(0)

    def device(self):
        return pi.Device("127.0.0.1", self.dev.port)

    def paired(self):
        d = self.device()
        h = d.req("GET", "hello", auth=False).json
        pi.ensure_paired(d, h, self.ask, self.log)
        return d


class Pairing(Base):
    def test_pairs_once_and_saves_the_token_without_printing_it(self):
        self.answers = ["12345", "111111", CODE]  # not 6 digits, wrong code, right code
        d = self.paired()
        self.assertEqual(d.token, TOKEN)
        saved = json.loads(pi.token_file().read_text(encoding="utf-8"))
        self.assertEqual(saved["84c7bb5f71a4"]["token"], TOKEN)
        self.assertEqual(saved["84c7bb5f71a4"]["port"], self.dev.port)
        self.assertTrue(pi.token_file().is_relative_to(self.tmp.name))
        self.assertNotIn(TOKEN, "\n".join(self.out))
        self.assertEqual(self.dev.calls.count("POST pair/confirm"), 2)  # "12345" never reached the device
        # printable ASCII, at most 32 characters (protocol §4)
        host = self.dev.pair_hosts[0]
        self.assertTrue(0 < len(host) <= 32 and all(0x20 <= ord(c) < 0x7F for c in host), host)

        # second time: the saved token is used, no pairing
        self.dev.calls.clear()
        self.paired()
        self.assertNotIn("POST pair/request", self.dev.calls)

    def test_invalid_saved_token_pairs_again(self):
        pi.save_token("84c7bb5f71a4", "f" * 32, "127.0.0.1", self.dev.port, "Pico-71A4")
        d = self.paired()
        self.assertEqual(d.token, TOKEN)
        self.assertIn("POST pair/request", self.dev.calls)

    def test_three_wrong_codes_give_up(self):
        self.answers = ["000000", "000001", "000002"]
        with self.assertRaises(pi.InstallError):
            self.paired()
        self.assertFalse(pi.token_file().exists())


class LegacyTokens(Base):
    """Tokens saved before the rename (the picoos-sdk folder) are carried over once."""

    def old_file(self) -> Path:
        return pi.legacy_token_file()

    def write_old(self, text: str) -> None:
        self.old_file().parent.mkdir(parents=True, exist_ok=True)
        self.old_file().write_text(text, encoding="utf-8")

    def test_paths_are_separate_and_overridable(self):
        self.assertEqual(pi.token_file(), Path(self.tmp.name) / "new" / "token.json")
        self.assertEqual(self.old_file(), Path(self.tmp.name) / "old" / "token.json")
        os.environ.pop("FANGCUN_SDK_HOME")
        os.environ.pop("FANGCUN_SDK_LEGACY_HOME")
        self.assertEqual(pi.token_file().parent.name, "fangcun-sdk")
        self.assertEqual(pi.legacy_token_file().parent.name, "picoos-sdk")
        self.assertEqual(pi.token_file().parent.parent, pi.legacy_token_file().parent.parent)

    def test_copies_once_and_keeps_the_old_file(self):
        old = json.dumps({"84c7bb5f71a4": {"token": TOKEN, "host": "1.2.3.4", "port": 7880, "name": "Pico-71A4"}})
        self.write_old(old)
        self.assertFalse(pi.token_file().exists())
        self.assertEqual(pi.load_tokens()["84c7bb5f71a4"]["token"], TOKEN)
        self.assertEqual(pi.token_file().read_text(encoding="utf-8"), old)
        self.assertEqual(self.old_file().read_text(encoding="utf-8"), old)      # left in place
        self.assertFalse(pi.migrate_legacy_tokens())                           # second call does nothing

    def test_existing_new_file_is_never_overwritten(self):
        pi.save_token("aaaaaaaaaaaa", "f" * 32, "127.0.0.1", 7880, "Pico-AAAA")
        self.write_old(json.dumps({"bbbbbbbbbbbb": {"token": TOKEN}}))
        self.assertFalse(pi.migrate_legacy_tokens())
        self.assertEqual(list(pi.load_tokens()), ["aaaaaaaaaaaa"])

    def test_nothing_to_copy(self):
        self.assertFalse(pi.migrate_legacy_tokens())
        self.assertEqual(pi.load_tokens(), {})
        self.assertFalse(pi.token_file().exists())

    def test_broken_old_file_is_ignored(self):
        for text in ("not json", "[1, 2]"):
            self.write_old(text)
            self.assertFalse(pi.migrate_legacy_tokens())
            self.assertFalse(pi.token_file().exists())
            self.assertEqual(pi.load_tokens(), {})

    def test_paired_device_from_before_the_rename_needs_no_new_pairing(self):
        self.write_old(json.dumps({"84c7bb5f71a4": {"token": TOKEN, "host": "127.0.0.1", "port": self.dev.port,
                                                    "name": "Pico-71A4"}}))
        d = self.paired()
        self.assertEqual(d.token, TOKEN)
        self.assertNotIn("POST pair/request", self.dev.calls)


class Install(Base):
    def test_upload_commit_launch(self):
        d = self.paired()
        self.assertTrue(pi.install(d, APP, FILES, True, self.log))
        self.assertEqual(set(self.dev.apps[APP]), {"manifest.json", "app.elf", "icon.g4"})
        self.assertEqual(self.dev.apps[APP]["icon.g4"], b"\0" * 4608)
        self.assertEqual(self.dev.running, APP)
        self.assertNotIn("POST apps/stop", self.dev.calls)

    def test_stops_the_same_app_first(self):
        self.dev.running = APP
        d = self.paired()
        pi.install(d, APP, FILES, True, self.log)
        calls = self.dev.calls
        self.assertLess(calls.index("POST apps/stop"), calls.index(f"PUT apps/{APP}/stage/manifest.json"))
        self.assertEqual(self.dev.running, APP)

    def test_other_running_app_is_left_to_the_device(self):
        self.dev.running = "com.fangcun.sketch"
        d = self.paired()
        pi.install(d, APP, FILES, True, self.log)
        self.assertNotIn("POST apps/stop", self.dev.calls)  # launch itself closes the other app
        self.assertEqual(self.dev.running, APP)

    def test_no_launch(self):
        d = self.paired()
        self.assertTrue(pi.install(d, APP, FILES, False, self.log))
        self.assertNotIn(f"POST apps/{APP}/launch", self.dev.calls)
        self.assertIsNone(self.dev.running)

    def test_old_firmware_installs_but_cannot_launch(self):
        self.dev.m5 = False
        d = self.paired()
        self.assertTrue(pi.install(d, APP, FILES, True, self.log))
        self.assertIn(APP, self.dev.apps)
        self.assertIsNone(self.dev.running)
        self.assertTrue(any("0.5.0" in s for s in self.out))

    def test_old_firmware_running_same_app(self):
        self.dev.m5 = False
        self.dev.apps[APP] = {}
        self.dev.running = APP
        d = self.paired()
        with self.assertRaisesRegex(pi.InstallError, "先在设备上退出"):
            pi.install(d, APP, FILES, True, self.log)
        self.assertNotIn(f"POST apps/{APP}/commit", self.dev.calls)

    def test_not_runnable_is_not_launched(self):
        self.dev.runnable = False
        d = self.paired()
        self.assertFalse(pi.install(d, APP, FILES, True, self.log))
        self.assertNotIn(f"POST apps/{APP}/launch", self.dev.calls)
        self.assertTrue(any("需要接口 0.9" in s for s in self.out))

    def test_commit_422(self):
        self.dev.commit_status = 422
        d = self.paired()
        with self.assertRaisesRegex(pi.InstallError, "id 和目录名不一致"):
            pi.install(d, APP, FILES, True, self.log)

    def test_upload_failure_discards_the_stage(self):
        self.dev.fail_stage = True
        d = self.paired()
        with self.assertRaisesRegex(pi.InstallError, "写卡失败"):
            pi.install(d, APP, FILES, True, self.log)
        self.assertIn(f"DELETE apps/{APP}/stage", self.dev.calls)
        self.assertNotIn(f"POST apps/{APP}/commit", self.dev.calls)

    def test_launch_while_locked(self):
        self.dev.locked = True
        d = self.paired()
        with self.assertRaisesRegex(pi.InstallError, "锁屏"):
            pi.install(d, APP, FILES, True, self.log)


class Command(Base):
    def test_host_parsing(self):
        self.assertEqual(pi.parse_host("192.168.1.23"), ("192.168.1.23", 7880))
        self.assertEqual(pi.parse_host("192.168.1.23:8000"), ("192.168.1.23", 8000))
        with self.assertRaises(pi.InstallError):
            pi.parse_host("192.168.1.23:x")

    def test_no_device_exit_code_2(self):
        real = pi.discover
        pi.discover = lambda *a, **k: {}
        try:
            app = pi.SDK / "examples" / "hello"
            elf = next((app / "build").glob("*.app.elf"), None)
            if elf is None:
                self.skipTest("hello is not built")
            self.assertEqual(pi.run(["--app", str(app), "--elf", str(elf)], self.ask, self.log), 2)
            self.assertTrue(any("未找到设备" in s for s in self.out))
        finally:
            pi.discover = real

    def test_check_os(self):
        pi.check_os({"os": "FangCunOS", "os_version": "0.6.0"})
        pi.check_os({})                                   # no "os" field: let the other checks decide
        with self.assertRaisesRegex(pi.InstallError, "PicoOS 0.5.0.*USB"):
            pi.check_os({"os": "PicoOS", "os_version": "0.5.0"})
        with self.assertRaisesRegex(pi.InstallError, "不是 FangCunOS"):
            pi.check_os({"os": "SomethingElse"})

    def test_device_still_on_picoos_is_refused_before_pairing(self):
        app = pi.SDK / "examples" / "hello"
        elf = next((app / "build").glob("*.app.elf"), None)
        if elf is None:
            self.skipTest("hello is not built")
        try:
            import PIL  # noqa: F401
        except ImportError:
            self.skipTest("Pillow missing")
        self.dev.os, self.dev.os_version = "PicoOS", "0.5.0"
        code = pi.run(["--app", str(app), "--elf", str(elf), "--host", f"127.0.0.1:{self.dev.port}"], self.ask, self.log)
        self.assertEqual(code, 1)
        self.assertTrue(any("PicoOS 0.5.0" in s and "USB" in s for s in self.out), self.out)
        self.assertEqual(self.dev.calls, ["GET hello"])     # no pairing, no upload
        self.assertEqual(self.dev.apps, {})

    def test_whole_command_on_the_hello_example(self):
        """fc_check_syms + fc_pack on the real example, then the fake device."""
        app = pi.SDK / "examples" / "hello"
        elf = next((app / "build").glob("*.app.elf"), None)
        if elf is None:
            self.skipTest("hello is not built")
        try:
            import PIL  # noqa: F401
        except ImportError:
            self.skipTest("Pillow missing")
        code = pi.run(["--app", str(app), "--elf", str(elf), "--host", f"127.0.0.1:{self.dev.port}"], self.ask, self.log)
        self.assertEqual(code, 0, "\n".join(self.out))
        files = self.dev.apps[APP]
        self.assertEqual(files["app.elf"], elf.read_bytes())
        self.assertEqual(len(files["icon.g4"]), 4608)
        manifest = json.loads(files["manifest.json"])
        self.assertEqual(manifest["id"], APP)
        self.assertEqual(manifest["elf_size"], len(files["app.elf"]))
        self.assertEqual(self.dev.running, APP)
        self.assertNotIn(TOKEN, "\n".join(self.out))


if __name__ == "__main__":
    unittest.main(verbosity=2)
