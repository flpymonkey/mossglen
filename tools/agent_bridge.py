#!/usr/bin/env python3
"""Bridge between the local Mossglen Gemini Agent server and the CrowPanel 4.2" over USB."""

from __future__ import annotations

import argparse
import sys
import time
import httpx
import serial


def send_cmd(ser: serial.Serial, cmd: str, wait: float = 0.25) -> str:
    ser.write((cmd + "\n").encode("utf-8"))
    ser.flush()
    time.sleep(wait)
    out = ser.read(ser.in_waiting or 256)
    return out.decode("utf-8", errors="replace")


def main() -> int:
    parser = argparse.ArgumentParser(description="Sync local Gemini villager agents to CrowPanel over USB")
    parser.add_argument("--server", default="http://127.0.0.1:8080", help="Local Mossglen server URL")
    parser.add_argument("--port", default="/dev/cu.usbserial-120", help="CrowPanel serial port")
    parser.add_argument("--reflect", action="store_true", help="Wake all 5 Gemini agents before syncing")
    parser.add_argument("--anchor", default="Patron Check-In", help="Reflection anchor label")
    parser.add_argument("--note", default=None, help="Optional Patron Note for the villagers")
    parser.add_argument("--proposals", action="store_true", help="Ask villagers to invent new buildings")
    args = parser.parse_args()

    with httpx.Client(timeout=60.0) as client:
        if args.reflect:
            print(f"[BRIDGE] Waking all 5 Gemini villager agents ({args.anchor})...")
            r = client.post(
                f"{args.server}/api/reflect",
                json={
                    "anchor": args.anchor,
                    "patron_note": args.note,
                    "ask_proposals": args.proposals,
                },
            )
            if r.status_code != 200:
                print(f"[ERROR] /api/reflect failed ({r.status_code}): {r.text}", file=sys.stderr)
                return 1
            res = r.json()
            print(f"[BRIDGE] Model: {res.get('model')} | New Chronicle entries: {len(res.get('new_chronicles', []))}")

        sync = client.get(f"{args.server}/api/sync").json()

    print(f"[BRIDGE] Syncing {len(sync['villagers'])} Gemini villagers to {args.port}...")
    ser = serial.Serial()
    ser.port = args.port
    ser.baudrate = 115200
    ser.timeout = 0.3
    ser.dtr = False
    ser.rts = False
    ser.open()

    with ser:
        time.sleep(0.2)
        ser.reset_input_buffer()
        for v in sync["villagers"]:
            thought = v["thought"].replace("\n", " ").strip()
            cmd = f"agent {v['id']} {v['activity']} {thought}"
            print(f"  -> {v['name']} ({v['activity']}): {thought}")
            send_cmd(ser, cmd, wait=0.15)

        if sync.get("latest_chronicle"):
            chron = sync["latest_chronicle"].replace("\n", " ").strip()
            send_cmd(ser, f"chronicle {chron}", wait=0.15)

        print("[BRIDGE] Refreshing CrowPanel 4.2\" display...")
        send_cmd(ser, "apply", wait=3.5)

    print("[BRIDGE] Sync complete!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
