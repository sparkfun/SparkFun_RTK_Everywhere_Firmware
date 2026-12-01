######################################################################################
#
# ble_test.py
#
# CLI checks over the BLE command service, the way a phone app talks to the unit, then
# the stack high watermark of the Bluetooth command task (4000 byte stack), read over USB.
# The BLE checks cover the fixes that change the response path: long string replies
# (F-001, F-008), LIST escaping (F-004), errors (F-002, F-009, F-010), string lengths
# (F-005), backslashes (F-012) and profileNumber (F-007).
#
# Requires: pip install bleak pyserial
#
#   python ble_test.py --port COM3 --name FPL
#
# The USB port is used for the log and the watermark. Every setting changed over BLE is
# put back, and nothing is saved.
#
######################################################################################

import argparse
import asyncio
import os
import re
import sys
import time
from functools import reduce

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
from ble_cli import BleakClient, RtkBle, find_device, frame  # noqa: E402

from rtk_device import RtkDevice  # noqa: E402

WATERMARK_PATTERN = re.compile(r"bluetoothCommandTask High watermark: (\d+)")
MIN_FREE_STACK = 512  # Bytes left at the deepest point that we accept


def checksum_ok(line):
    m = re.match(r"^\$(.*)\*([0-9A-F]{2})$", line)
    return bool(m) and reduce(lambda a, c: a ^ ord(c), m.group(1), 0) == int(m.group(2), 16)


def unescape(text):
    """Remove the CLI escapes: \\x becomes x."""
    return re.sub(r"\\(.)", r"\1", text)


def escape(text):
    return text.replace("\\", "\\\\").replace('"', '\\"')


def quoted_value(line):
    """The value of a $SPGET/$SPSET/$SPLST reply holding a quoted string, unescaped."""
    m = re.search(r',"((?:[^"\\]|\\.)*)"(?:,OK)?\*[0-9A-F]{2}$', line or "")
    return unescape(m.group(1)) if m else None


class Results:
    def __init__(self):
        self.rows = []

    def check(self, ok, what, detail=""):
        self.rows.append((ok, what, detail))
        print(f"{'PASS' if ok else 'FAIL'}  {what}" + (f"  ({detail})" if detail else ""), flush=True)
        return ok


async def ble_checks(rtk, results):
    # Basic command
    r = await rtk.query("SPCMD")
    results.check(r is not None and r.startswith("$SPCMD,OK"), "SPCMD answers OK", r)

    # F-002: an unknown SPEXE is answered
    r = await rtk.query("SPEXE,NOSUCHCOMMAND")
    results.check(r is not None and "ERROR" in r, "F-002 unknown SPEXE gets an error", r)

    # F-001, F-008: the longest string setting comes back whole
    r = await rtk.query("SPGET,csvUrl")
    url = quoted_value(r)
    results.check(r is not None and checksum_ok(r) and url is not None and url.startswith("https://")
                  and url.endswith(".csv"), "F-001/F-008 GET csvUrl is whole and checksummed",
                  f"{len(url or '')} characters")

    # F-007
    r = await rtk.query("SPGET,profileNumber")
    results.check(r is not None and re.match(r"^\$SPGET,profileNumber,\d+\*", r) is not None,
                  "F-007 GET profileNumber", r)

    # F-010: a value that doesn't fit the type is refused (minElev is uint8_t)
    before = await rtk.query("SPGET,minElev")
    for bad, error in (("abc", "Not a whole number"), ("300", "Out of range")):
        r = await rtk.query(f"SPSET,minElev,{bad}")
        after = await rtk.query("SPGET,minElev")
        results.check(r is not None and error in r and before == after, f"F-010 SET minElev={bad} refused", r)

    # F-009 equivalent over BLE: too many arguments is refused
    r = await rtk.query("SPSET," + ",".join(["a"] * 12))
    results.check(r is not None and "ERROR" in r, "too many arguments refused", r)

    # String settings: lengths, quotes and backslashes (char[50])
    name = "ntripClientMountPoint"
    original = quoted_value(await rtk.query(f"SPGET,{name}"))
    try:
        cases = [
            ("49 characters with quotes", 'q"' * 24 + "x", True),
            ("backslash", "back\\slash", True),
            ("trailing backslash", "ends\\", True),
            ("50 characters", "A" * 50, False),
        ]
        for label, value, accepted in cases:
            r = await rtk.query(f'SPSET,{name},"{escape(value)}"')
            if accepted:
                got = quoted_value(await rtk.query(f"SPGET,{name}"))
                results.check(r is not None and r.endswith(",OK*" + r[-2:]) and quoted_value(r) == value
                              and got == value, f"SET/GET {label} round trip", f"stored {got!r}")
            else:
                results.check(r is not None and "Too long" in r, f"F-005/F-010 {label} refused", r)

        # F-004: LIST shows the escaped value
        await rtk.query(f'SPSET,{name},"{escape(cases[0][1])}"')
        listed = await list_settings(rtk, results)
        row = next((l for l in listed if l.startswith(f"$SPLST,{name},")), None)
        results.check(quoted_value(row) == cases[0][1], "F-004 LIST escapes quotes", row)
    finally:
        if original is not None:
            await rtk.query(f'SPSET,{name},"{escape(original)}"')


async def list_settings(rtk, results, timeout=90.0):
    """$SPEXE,LIST over BLE: every row checksummed and the announced count matches."""
    while not rtk.lines.empty():
        rtk.lines.get_nowait()
    start = time.monotonic()
    await rtk.send("SPEXE,LIST")
    rows = []
    while time.monotonic() - start < timeout:
        try:
            line = await asyncio.wait_for(rtk.lines.get(), 10.0)
        except asyncio.TimeoutError:
            break
        if line.startswith("$SPLST"):
            rows.append(line)
        elif line.startswith("$SPEXE,LIST"):
            break
    announced = next((int(re.search(r",int,(\d+)\*", l).group(1)) for l in rows if l.startswith("$SPLST,list,")), -1)
    bad = [l for l in rows if not checksum_ok(l)]
    results.check(announced == len(rows) and not bad, "LIST over BLE complete and checksummed",
                  f"{len(rows)} rows, announced {announced}, {len(bad)} bad, {time.monotonic() - start:.0f} s")
    return rows


def read_watermark(dev, seconds=3.0):
    """Enable task reports briefly and return the lowest bluetoothCommandTask watermark seen."""
    since = dev.mark()
    dev.set_task_reports(True)
    time.sleep(seconds)
    values = [int(m.group(1)) for l in dev.lines_since(since) for m in [WATERMARK_PATTERN.search(l)] if m]
    dev.set_task_reports(False)
    return min(values) if values else None


async def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", required=True, help="USB serial port, for the log and the watermark")
    ap.add_argument("--name", help="Part of the device's Bluetooth name")
    ap.add_argument("--address", help="BLE address (skips the scan)")
    args = ap.parse_args()

    results = Results()
    os.makedirs(os.path.join(HERE, "results"), exist_ok=True)
    log_path = os.path.join(HERE, "results", f"_ble_test_serial_{re.sub(r'[^A-Za-z0-9]+', '_', args.port)}.log")
    log_file = open(log_path, "w", encoding="utf-8")
    print(f"USB log: {log_path}")
    dev = RtkDevice(args.port, log_file=log_file)
    try:
        dev.silence_beeper()
        dev.exit_cli()  # The main loop must run, and task reports print only outside the menus
        address = await find_device(args.name, args.address)
        print(f"Connecting to {address}")
        async with BleakClient(address) as client:
            rtk = RtkBle(client)
            await rtk.start()
            await ble_checks(rtk, results)
            since = dev.mark()

        # Wait for the unit to see the disconnect before using the USB menu (firmware before the F-021 fix
        # also left the USB menus at that point).
        dev.wait_for(r"BT client disconnected", 15.0, since, raise_on_timeout=False)
        time.sleep(0.5)

        # The watermark is the lowest the stack has ever reached, so it covers the checks above
        watermark = read_watermark(dev)
        results.check(watermark is not None and watermark > MIN_FREE_STACK,
                      f"Bluetooth command task stack: more than {MIN_FREE_STACK} bytes left at its deepest",
                      f"{watermark} bytes free of 4000")
        crashes = [l for l in dev.lines_since(0) if re.search(r"Guru Meditation|Stack canary|stack overflow", l)]
        results.check(not crashes, "no crash in the USB log", "; ".join(crashes[:2]))
    finally:
        dev.close()

    failed = sum(1 for ok, _, _ in results.rows if not ok)
    print(f"\n{len(results.rows) - failed} passed, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
