#!/usr/bin/env python3
"""Capture the serial log of a Read Pico (USB Serial/JTAG) to a file.

    python tools/serial_log.py --port COM7 --seconds 150 --out build/boot_log.txt --reset

--reset   pulse the reset line first so the log starts at boot
--until   stop early, a few seconds after a line containing this text

The port disappears for about a second while the chip resets; the reader keeps
retrying. Read-only: nothing is sent to the device. Needs pyserial (part of the
ESP-IDF Python environment).
"""

from __future__ import annotations

import argparse
import sys
import time

import serial


def open_port(port: str, deadline: float) -> serial.Serial | None:
    while time.time() < deadline:
        try:
            s = serial.Serial()
            s.port = port
            s.baudrate = 115200
            s.timeout = 0.2
            s.dtr = False  # keep the boot strap released
            s.rts = False
            s.open()
            return s
        except (serial.SerialException, OSError):
            time.sleep(0.2)
    return None


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)
    ap.add_argument("--seconds", type=float, default=60)
    ap.add_argument("--out", required=True)
    ap.add_argument("--reset", action="store_true")
    ap.add_argument("--until", default="")
    args = ap.parse_args()

    end = time.time() + args.seconds
    ser = open_port(args.port, end)
    if ser is None:
        print(f"serial_log: cannot open {args.port}", file=sys.stderr)
        return 1

    if args.reset:
        # Same sequence esptool uses for a hard reset: RTS drives the chip's EN low.
        try:
            ser.dtr = False
            ser.rts = True
            time.sleep(0.1)
            ser.rts = False
        except (serial.SerialException, OSError):
            pass

    stop_at = None
    pending = b""
    with open(args.out, "wb") as out:
        while time.time() < end and (stop_at is None or time.time() < stop_at):
            try:
                data = ser.read(4096)
            except (serial.SerialException, OSError):
                try:
                    ser.close()
                except Exception:
                    pass
                ser = open_port(args.port, end)
                if ser is None:
                    break
                continue
            if not data:
                continue
            out.write(data)
            out.flush()
            pending += data
            *lines, pending = pending.split(b"\n")
            for raw in lines:
                line = raw.decode("utf-8", errors="replace").rstrip("\r")
                print(line)
                if args.until and stop_at is None and args.until in line:
                    stop_at = time.time() + 3
    try:
        ser.close()
    except Exception:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
