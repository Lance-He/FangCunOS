#!/usr/bin/env python3
"""Watch a Read Pico's serial log for a long time, surviving USB re-enumeration.

    python tools/serial_watch.py --port COM6 --minutes 30 --out build/watch_log.txt

Why not serial_log.py: the USB Serial/JTAG port drops off the bus while the chip
restarts and comes back as a new device. A handle opened before that keeps
returning no data instead of failing, so a capture that started before a reset
records nothing afterwards. This script reopens the port whenever it vanishes
from the port list, when a read fails, and after every few seconds of silence,
so later lines are not lost. Each line is prefixed with the PC time. A line
"[watch] ..." marks port events (gone / back / reopened).

Read-only: it never sends anything and never toggles DTR/RTS (no reset).
Needs pyserial (part of the ESP-IDF Python environment).
"""

from __future__ import annotations

import argparse
import sys
import time

import serial
from serial.tools import list_ports


def present(port: str) -> bool:
    return any(p.device.upper() == port.upper() for p in list_ports.comports())


def open_port(port: str) -> serial.Serial | None:
    try:
        s = serial.Serial()
        s.port = port
        s.baudrate = 115200
        s.timeout = 0.2
        s.dtr = False   # never assert: keeps EN and the boot strap released
        s.rts = False
        s.open()
        return s
    except (serial.SerialException, OSError):
        return None


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)
    ap.add_argument("--minutes", type=float, default=30)
    ap.add_argument("--out", required=True)
    ap.add_argument("--reopen-silence", type=float, default=5.0, help="reopen after this many silent seconds")
    a = ap.parse_args()

    end = time.time() + a.minutes * 60
    ser = None
    last_data = time.time()
    was_present = None
    pending = b""

    with open(a.out, "a", encoding="utf-8", newline="\n") as out:
        def emit(line: str) -> None:
            stamped = f"{time.strftime('%H:%M:%S')} {line}"
            print(stamped, flush=True)
            out.write(stamped + "\n")
            out.flush()

        emit(f"[watch] start port={a.port} minutes={a.minutes}")
        while time.time() < end:
            now_present = present(a.port)
            if now_present != was_present:
                emit(f"[watch] port {'present' if now_present else 'gone'}")
                was_present = now_present
                if not now_present and ser is not None:
                    try:
                        ser.close()
                    except Exception:
                        pass
                    ser = None
            if not now_present:
                time.sleep(0.2)
                continue
            if ser is None:
                ser = open_port(a.port)
                if ser is None:
                    time.sleep(0.3)
                    continue
                last_data = time.time()
            try:
                data = ser.read(4096)
            except (serial.SerialException, OSError) as e:
                emit(f"[watch] read failed: {e}; reopening")
                try:
                    ser.close()
                except Exception:
                    pass
                ser = None
                continue
            if not data:
                if time.time() - last_data > a.reopen_silence:
                    try:
                        ser.close()
                    except Exception:
                        pass
                    ser = None   # silent: reopen, in case the handle went stale after a reset
                continue
            last_data = time.time()
            pending += data
            *lines, pending = pending.split(b"\n")
            for raw in lines:
                emit(raw.decode("utf-8", errors="replace").rstrip("\r"))
        emit("[watch] end")
    return 0


if __name__ == "__main__":
    sys.exit(main())
