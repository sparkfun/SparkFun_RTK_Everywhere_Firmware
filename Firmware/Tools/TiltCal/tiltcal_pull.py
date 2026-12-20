#!/usr/bin/env python3
"""
Copy the tilt geometry calibration sessions (tiltcal_NN.csv) from a unit's LittleFS over its USB console.

The script opens the menus (System > Debug hardware > Tilt geometry calibration), asks the unit to send
every session file, checks each file's length and CRC, and saves it.

Usage:
  python tiltcal_pull.py COM72 [--out folder] [--listen]

  --listen  Don't drive the menus: just capture. Open the menu yourself in another terminal and press 'd'.

Needs pyserial.
"""

import argparse
import os
import re
import sys
import time
import zlib

import serial

MENU_KEYS = ["x", "x", "x", "x", "", "s", "h", "30", "d"]  # Back out to the top, then down to the dump
EXIT_KEYS = ["x", "x", "x", "x"]


def send_keys(port, keys, pause=0.6):
    for key in keys:
        port.write((key + "\r").encode())
        time.sleep(pause)


def capture(port, timeout_s):
    """Read until #TILTCAL-DONE or until nothing arrives for timeout_s."""
    data = bytearray()
    last = time.time()
    while True:
        chunk = port.read(4096)
        if chunk:
            data += chunk
            last = time.time()
            if b"#TILTCAL-DONE" in data:
                return bytes(data)
        elif time.time() - last > timeout_s:
            return bytes(data)


def split_files(data):
    files = []
    position = 0
    begin = re.compile(rb"#TILTCAL-BEGIN (\S+) (\d+)\r\n")
    end = re.compile(rb"\r\n#TILTCAL-END (\S+) (\d+) ([0-9A-F]{8})\r\n")
    while True:
        b = begin.search(data, position)
        if not b:
            break
        e = end.search(data, b.end())
        if not e:
            print(f"{b.group(1).decode()}: transfer cut short")
            break
        content = data[b.end():e.start()]
        name = b.group(1).decode().lstrip("/")
        size = int(e.group(2))
        crc = int(e.group(3), 16)
        ok = (len(content) == size) and (zlib.crc32(content) & 0xFFFFFFFF) == crc
        files.append((name, content, ok))
        position = e.end()
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("port", help="ESP32 console port, for example COM72")
    parser.add_argument("--out", default=".", help="folder for the files (default: current folder)")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--listen", action="store_true", help="capture only; press 'd' in the menu yourself")
    parser.add_argument("--timeout", type=float, default=15.0, help="seconds of silence that end the capture")
    args = parser.parse_args()

    os.makedirs(args.out, exist_ok=True)
    with serial.Serial(args.port, args.baud, timeout=0.2) as port:
        port.reset_input_buffer()
        if args.listen:
            print("Listening. Open System > Debug hardware > Tilt geometry calibration and press d.")
        else:
            send_keys(port, MENU_KEYS)
        data = capture(port, args.timeout)
        if not args.listen:
            send_keys(port, EXIT_KEYS, 0.3)

    files = split_files(data)
    if not files:
        print("No session files received.")
        if b"Stop the session first" in data:
            print("A session is running: stop it from the menu first.")
        return 1

    failures = 0
    for name, content, ok in files:
        path = os.path.join(args.out, name)
        if not ok:
            path += ".bad"
            failures += 1
        with open(path, "wb") as f:
            f.write(content)
        print(f"{'OK ' if ok else 'BAD'} {path} ({len(content)} bytes)")
    if failures:
        print("Files marked .bad failed the length or CRC check: pull them again.")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
