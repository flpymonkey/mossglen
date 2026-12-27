#!/usr/bin/env python3
"""USB Bridge & Auto-Watcher between the Mossglen Agent server (Pi or Mac) and CrowPanel 4.2"."""

from __future__ import annotations

import argparse
import sys
import time
import httpx
import serial
from serial.tools import list_ports


def detect_crowpanel_port() -> str | None:
    """Auto-detect CrowPanel CH340 USB-serial port (VID 0x1A86, PID 0x7523) on macOS or Linux/Pi."""
    for p in list_ports.comports():
        if p.vid == 0x1A86 and p.pid == 0x7523:
            return p.device
    for p in list_ports.comports():
        dev = p.device.lower()
        if "usbserial" in dev or "ttyusb" in dev:
            return p.device
    return None


def send_cmd(ser: serial.Serial, cmd: str, wait: float = 0.2) -> str:
    ser.write((cmd + "\n").encode("utf-8"))
    ser.flush()
    time.sleep(wait)
    out = ser.read(ser.in_waiting or 256)
    return out.decode("utf-8", errors="replace")


def push_sync_to_serial(ser: serial.Serial, server_url: str, do_reflect: bool, anchor: str, note: str | None, proposals: bool) -> bool:
    with httpx.Client(timeout=120.0) as client:
        if do_reflect:
            print(f"[BRIDGE] Waking all 5 villager agents ({anchor})...", flush=True)
            r = client.post(
                f"{server_url}/api/reflect",
                json={"anchor": anchor, "patron_note": note, "ask_proposals": proposals},
            )
            if r.status_code != 200:
                print(f"[ERROR] /api/reflect failed ({r.status_code}): {r.text}", file=sys.stderr, flush=True)
                return False
            res = r.json()
            print(f"[BRIDGE] Provider: {res.get('provider')} ({res.get('model')})", flush=True)

        sync = client.get(f"{server_url}/api/sync").json()

    print(f"[BRIDGE] Pushing {len(sync['villagers'])} villagers over USB...", flush=True)
    for v in sync["villagers"]:
        thought = v["thought"].replace("\n", " ").strip()
        cmd = f"agent {v['id']} {v['activity']} {thought}"
        print(f"  -> {v['name']} ({v['activity']}): {thought}", flush=True)
        send_cmd(ser, cmd, wait=0.12)

    if sync.get("latest_chronicle"):
        chron = sync["latest_chronicle"].replace("\n", " ").strip()
        send_cmd(ser, f"chronicle {chron}", wait=0.12)

    send_cmd(ser, "apply", wait=0.4)
    print("[BRIDGE] Sync applied!", flush=True)
    return True


def open_serial_no_reset(port: str) -> serial.Serial:
    ser = serial.Serial()
    ser.port = port
    ser.baudrate = 115200
    ser.timeout = 0.25
    ser.dtr = False
    ser.rts = False
    ser.open()
    return ser


def watch_loop(args: argparse.Namespace) -> int:
    print(f"[WATCH] Waiting for CrowPanel USB [SYNC_REQ] (server={args.server})...", flush=True)
    while True:
        port = args.port or detect_crowpanel_port()
        if not port:
            time.sleep(2.0)
            continue
        try:
            with open_serial_no_reset(port) as ser:
                print(f"[WATCH] Listening on {port}...", flush=True)
                while True:
                    line = ser.readline().decode("utf-8", errors="replace").strip()
                    if not line:
                        continue
                    if "[SYNC_REQ]" in line:
                        print(f"[WATCH] Handshake requested by CrowPanel on {port}!", flush=True)
                        send_cmd(ser, "pi-ack", wait=0.15)
                        push_sync_to_serial(
                            ser, args.server, args.reflect, args.anchor, args.note, args.proposals
                        )
        except (serial.SerialException, OSError) as exc:
            print(f"[WATCH] Port {port} disconnected ({exc}); retrying in 2s...", flush=True)
            time.sleep(2.0)
        except KeyboardInterrupt:
            return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Mossglen USB Bridge & Raspberry Pi Auto-Watcher")
    parser.add_argument("--server", default="http://127.0.0.1:8080", help="Mossglen agent server URL")
    parser.add_argument("--port", default=None, help="Serial port (auto-detects CH340 if omitted)")
    parser.add_argument("--watch", action="store_true", help="Daemon mode: listen for CrowPanel [SYNC_REQ] handshakes")
    parser.add_argument("--reflect", action="store_true", help="Wake all 5 LLM agents before syncing")
    parser.add_argument("--anchor", default="Patron Check-In", help="Reflection anchor label")
    parser.add_argument("--note", default=None, help="Optional Patron Note")
    parser.add_argument("--proposals", action="store_true", help="Ask villagers to invent new buildings")
    args = parser.parse_args()

    if args.watch:
        return watch_loop(args)

    port = args.port or detect_crowpanel_port()
    if not port:
        print("[ERROR] Could not find CrowPanel CH340 serial port. Pass --port explicitly.", file=sys.stderr)
        return 1

    with open_serial_no_reset(port) as ser:
        time.sleep(0.2)
        ser.reset_input_buffer()
        ok = push_sync_to_serial(ser, args.server, args.reflect, args.anchor, args.note, args.proposals)
        return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
