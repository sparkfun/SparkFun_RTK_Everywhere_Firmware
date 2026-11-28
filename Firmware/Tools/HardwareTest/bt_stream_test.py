######################################################################################
#
# bt_stream_test.py
#
# The Bluetooth data link, the way a GIS app such as SW Maps uses it: the NMEA stream
# from the unit, and (with --rtcm) RTCM corrections sent back to the unit over the same
# link. Covers the BLE serial service (6e400001) and, with --spp, Bluetooth Classic SPP
# through the COM port Windows creates once the laptop is paired with the unit.
#
# Requires: pip install bleak pyserial
#
#   python bt_stream_test.py --name FPL
#   python bt_stream_test.py --name FPL --spp COM12 --rtcm
#
# --rtcm pulls corrections from the caster in hwtest_config.json (caster_host,
# caster_port, caster_mountpoint, caster_user). rtk2go needs a valid email as
# caster_user: the test refuses to connect to rtk2go without one.
#
######################################################################################

import argparse
import asyncio
import base64
import json
import os
import re
import socket
import sys
import threading
import time
from functools import reduce

import serial
from bleak import BleakClient

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from ble_cli import find_device  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
SERIAL_RX_UUID = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"  # Unit receives (RTCM goes here)
SERIAL_TX_UUID = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"  # Unit sends (NMEA)
NMEA_PATTERN = re.compile(r"\$([A-Z]{2}[A-Z]{3}),[^*$]*\*([0-9A-F]{2})")
FIX_QUALITY = {0: "no fix", 1: "GPS", 2: "DGPS", 4: "RTK fixed", 5: "RTK float", 6: "dead reckoning"}


class NmeaStream:
    """Collects NMEA sentences from a byte stream and keeps the statistics the checks need."""

    def __init__(self):
        self.buffer = ""
        self.sentences = []  # (time, talker+type, body)
        self.bad_checksums = 0
        self.bytes = 0
        self.lock = threading.Lock()

    def feed(self, data):
        with self.lock:
            self.bytes += len(data)
            self.buffer += data.decode("latin-1")
            while "\n" in self.buffer:
                line, self.buffer = self.buffer.split("\n", 1)
                for m in NMEA_PATTERN.finditer(line):
                    body = m.group(0)[1:-3]
                    if reduce(lambda a, c: a ^ ord(c), body, 0) == int(m.group(2), 16):
                        self.sentences.append((time.monotonic(), m.group(1), body))
                    else:
                        self.bad_checksums += 1

    def gga_times(self):
        return [t for t, kind, _ in self.sentences if kind.endswith("GGA")]

    def fix_qualities(self, since=0.0):
        qualities = []
        for t, kind, body in self.sentences:
            if kind.endswith("GGA") and t >= since:
                fields = body.split(",")
                if len(fields) > 6 and fields[6].isdigit():
                    qualities.append(int(fields[6]))
        return qualities


class Results:
    def __init__(self):
        self.rows = []

    def check(self, ok, what, detail=""):
        self.rows.append(ok)
        print(f"{'PASS' if ok else 'FAIL'}  {what}" + (f"  ({detail})" if detail else ""), flush=True)


def check_stream(results, label, stream, seconds):
    gga = stream.gga_times()
    total = len(stream.sentences)
    gaps = [b - a for a, b in zip(gga, gga[1:])]
    longest = max(gaps) if gaps else None
    kinds = sorted({kind for _, kind, _ in stream.sentences})
    results.check(total > 0, f"{label}: NMEA arrives", f"{total} sentences, {stream.bytes} bytes in {seconds} s: {kinds}")
    results.check(len(gga) >= seconds * 0.8, f"{label}: GGA at least once a second", f"{len(gga)} GGA")
    results.check(stream.bad_checksums <= max(1, total // 100), f"{label}: checksums good",
                  f"{stream.bad_checksums} bad of {total + stream.bad_checksums}")
    results.check(longest is not None and longest < 3.0, f"{label}: no gap over 3 s",
                  f"longest gap {longest:.1f} s" if longest is not None else "no GGA")


def ntrip_rtcm(config, stop, on_data):
    """Minimal NTRIP 1.0 client on the laptop: calls on_data with each block of RTCM until stop is set."""
    host = config.get("caster_host", "rtk2go.com")
    user = config.get("caster_user", "")
    if "rtk2go" in host.lower() and "@" not in user:
        raise SystemExit("rtk2go needs a valid email: set caster_user in hwtest_config.json")
    auth = base64.b64encode(f"{user}:none".encode()).decode()
    request = (f"GET /{config['caster_mountpoint']} HTTP/1.0\r\nUser-Agent: NTRIP SparkFun-HardwareTest/1.0\r\n"
               f"Authorization: Basic {auth}\r\n\r\n")
    with socket.create_connection((host, int(config.get("caster_port", 2101))), timeout=15) as s:
        s.sendall(request.encode())
        reply = s.recv(4096)
        if not (reply.startswith(b"ICY 200") or reply.startswith(b"HTTP/1.1 200") or reply.startswith(b"HTTP/1.0 200")):
            raise SystemExit(f"caster refused: {reply[:120]!r}")
        header_end = reply.find(b"\r\n\r\n")
        if header_end >= 0 and len(reply) > header_end + 4:
            on_data(reply[header_end + 4:])
        s.settimeout(2)
        while not stop.is_set():
            try:
                data = s.recv(4096)
            except socket.timeout:
                continue
            if not data:
                break
            on_data(data)


async def ble_serial(args, config, results):
    address = await find_device(args.name, args.address)
    stream = NmeaStream()
    async with BleakClient(address) as client:
        await client.start_notify(SERIAL_TX_UUID, lambda _s, data: stream.feed(bytes(data)))
        await asyncio.sleep(args.seconds)
        check_stream(results, "BLE serial", stream, args.seconds)

        if args.rtcm:
            await rtcm_over(results, "BLE serial", stream, config,
                            lambda data: client.write_gatt_char(SERIAL_RX_UUID, data, response=False),
                            max(20, (getattr(client, "mtu_size", 23) or 23) - 3), args.rtcm_seconds)


async def rtcm_over(results, label, stream, config, write, chunk, seconds):
    """Forward the caster's RTCM to the unit over the link, as an app's NTRIP client does."""
    loop = asyncio.get_running_loop()
    queue = asyncio.Queue()
    stop = threading.Event()
    before = stream.fix_qualities()
    worker = threading.Thread(target=ntrip_rtcm, args=(config, stop, lambda d: loop.call_soon_threadsafe(queue.put_nowait, d)),
                              daemon=True)
    worker.start()
    start = time.monotonic()
    sent = 0
    while time.monotonic() - start < seconds:
        try:
            data = await asyncio.wait_for(queue.get(), 5.0)
        except asyncio.TimeoutError:
            continue
        for i in range(0, len(data), chunk):
            await write(data[i : i + chunk])
        sent += len(data)
    stop.set()
    after = stream.fix_qualities(since=start + seconds / 2)
    best_before = max(before) if before else 0
    best_after = max(after, key=lambda q: {4: 9, 5: 8, 2: 7}.get(q, q)) if after else 0
    results.check(sent > 0, f"{label}: RTCM sent to the unit", f"{sent} bytes in {seconds} s")
    results.check(best_after in (2, 4, 5), f"{label}: fix uses the corrections",
                  f"GGA quality {FIX_QUALITY.get(best_before, best_before)} -> {FIX_QUALITY.get(best_after, best_after)}")


async def spp(args, config, results):
    stream = NmeaStream()
    port = serial.Serial(args.spp, 115200, timeout=0.2)
    try:
        end = time.monotonic() + args.seconds
        while time.monotonic() < end:
            stream.feed(port.read(4096))
        check_stream(results, "SPP", stream, args.seconds)

        if args.rtcm:
            reader_stop = threading.Event()

            def reader():
                while not reader_stop.is_set():
                    stream.feed(port.read(4096))

            t = threading.Thread(target=reader, daemon=True)
            t.start()

            async def write(data):
                port.write(data)

            await rtcm_over(results, "SPP", stream, config, write, 512, args.rtcm_seconds)
            reader_stop.set()
            t.join(1)
    finally:
        port.close()


async def main():
    ap = argparse.ArgumentParser(description="Bluetooth NMEA stream and RTCM corrections test")
    ap.add_argument("--name", help="Part of the unit's Bluetooth name")
    ap.add_argument("--address", help="BLE address (skips the scan)")
    ap.add_argument("--spp", help="COM port of the paired unit's SPP link (Windows creates it when pairing)")
    ap.add_argument("--no-ble", action="store_true", help="skip the BLE serial checks")
    ap.add_argument("--seconds", type=int, default=30, help="how long to read the NMEA stream")
    ap.add_argument("--rtcm", action="store_true", help="also send caster RTCM to the unit over the link")
    ap.add_argument("--rtcm-seconds", type=int, default=90)
    ap.add_argument("--config", default=os.path.join(HERE, "hwtest_config.json"))
    args = ap.parse_args()
    config = json.load(open(args.config)) if os.path.exists(args.config) else {}

    results = Results()
    if not args.no_ble:
        await ble_serial(args, config, results)
    if args.spp:
        await spp(args, config, results)
    failed = sum(1 for ok in results.rows if not ok)
    print(f"\n{len(results.rows) - failed} passed, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
