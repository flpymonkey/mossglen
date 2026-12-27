#!/usr/bin/env python3
"""Lightweight USB serial console & command runner for Mossglen CrowPanel 4.2"."""

import argparse
import sys
import time

try:
    import serial
except ImportError:
    print("pyserial is not installed. Run: pip install pyserial", file=sys.stderr)
    sys.exit(1)


def main() -> int:
    parser = argparse.ArgumentParser(description="Mossglen USB Serial Helper")
    parser.add_argument("--port", default="/dev/cu.usbserial-120", help="Serial port path")
    parser.add_argument("--baud", type=int, default=115200, help="Baud rate")
    parser.add_argument("--cmd", help="Send a single command and print response")
    parser.add_argument("--wait", type=float, default=2.0, help="Seconds to read output after --cmd")
    args = parser.parse_args()

    ser = serial.Serial()
    ser.port = args.port
    ser.baudrate = args.baud
    ser.timeout = 0.2
    ser.dtr = False
    ser.rts = False
    ser.open()

    with ser:
        time.sleep(0.2)
        ser.reset_input_buffer()

        if args.cmd:
            ser.write((args.cmd + "\n").encode("utf-8"))
            ser.flush()
            deadline = time.time() + args.wait
            while time.time() < deadline:
                line = ser.readline().decode("utf-8", errors="replace")
                if line:
                    print(line, end="", flush=True)
            return 0

        print(f"Connected to {args.port} @ {args.baud}. Press Ctrl-C to exit.")
        try:
            while True:
                line = ser.readline().decode("utf-8", errors="replace")
                if line:
                    print(line, end="", flush=True)
        except KeyboardInterrupt:
            return 0


if __name__ == "__main__":
    raise SystemExit(main())
