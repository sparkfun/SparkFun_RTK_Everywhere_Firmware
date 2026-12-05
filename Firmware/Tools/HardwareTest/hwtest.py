######################################################################################
#
# hwtest.py
#
# Hardware test runner for RTK Everywhere units. See README.md and TEST_PLAN.md.
#
#   python hwtest.py --port COM24                      # quick suite, bench-only tests
#   python hwtest.py --port COM24 --have sky           # also run tests that need a fix
#   python hwtest.py --port COM24 --suite deep         # the deep suite
#   python hwtest.py --port COM24 --only Q-MODE        # tests whose ID starts with Q-MODE
#   python hwtest.py --list                            # list the tests
#
# Results go to results/<date>_<device>_<firmware>/ (serial.log, results.csv, summary.md),
# and one row per test is appended to results/history.csv.
#
######################################################################################

import argparse
import csv
import datetime
import json
import os
import re
import shutil
import sys
import time

from rtk_device import MENU_HEADER_PATTERN, RtkDevice
from testlib import ERROR, FAIL, PASS, SKIP, TESTS, Ctx, Result, run_one

import tests_quick  # noqa: F401  (registers tests)
import tests_deep  # noqa: F401
import tests_network  # noqa: F401
import tests_hardware  # noqa: F401
import tests_modes  # noqa: F401
import tests_config  # noqa: F401
import tests_radio  # noqa: F401
import tests_update  # noqa: F401
import tests_webconfig  # noqa: F401
import tests_ntp  # noqa: F401

HERE = os.path.dirname(os.path.abspath(__file__))

# needs -> what --have must include
NEEDS_ORDER = {"bench": set(), "sky": {"sky"}, "rtcm": {"sky", "rtcm"}, "wifi": {"wifi"}, "ethernet": {"ethernet"},
               "peer": {"peer"}, "sky_peer": {"sky", "peer"}, "sky_wifi": {"sky", "wifi"},
               "sky_ethernet": {"sky", "ethernet"}}

# Product name (from the boot banner and deviceName prefix) -> GNSS receivers allowed
EXPECTED_GNSS = {
    "EVK": ["ZED-F9P"],
    "Facet X5": ["mosaic-X5"],
    "Torch": ["UM980"],
    "Postcard": ["LG290P"],
    "FP": ["LG290P", "mosaic-X5", "ZED-X20P", "ZED-F9P"],
    "TX2": ["LG290P"],
}

# Facet FP deviceName suffix (support.ino: platformPrefix = name + gnssModelIdentifier)
FP_SUFFIX_GNSS = {"L": "LG290P", "M": "mosaic-X5", "X": "ZED-X20P", "F": "ZED-F9P", "U": "UM980"}


def gnss_from_module_info(info: str) -> str:
    s = info.upper()
    for name in ("ZED-X20P", "ZED-F9P", "LG290P", "UM980"):
        if name in s:
            return name
    if "MOSAIC" in s:
        return "mosaic-X5"
    return "unknown"


def discover(dev) -> dict:
    """Work out what this unit is and what its firmware build supports."""
    caps = {}
    since = dev.mark()
    dev.enter_menu()
    menu = dev.lines_since(since)
    header = next((l for l in menu if MENU_HEADER_PATTERN.match(l)), "")
    caps["menu_header"] = header
    caps["compiled_bt"] = not any("Bluetooth Not Compiled" in l for l in menu)
    caps["compiled_wifi"] = not any("WiFi Not Compiled" in l for l in menu)
    caps["compiled_network"] = not any("TCP/UDP Not Compiled" in l for l in menu)
    caps["has_logging_menu"] = any(l.startswith("5) Configure Logging") for l in menu)
    caps["has_ethernet"] = any(l.startswith("e) Configure Ethernet") for l in menu)

    dev.silence_beeper()
    ident = dev.identity()
    caps.update(ident)
    caps["gnss"] = gnss_from_module_info(ident.get("gnssModuleInfo", ""))
    caps["firmware"] = ident.get("espFirmwareVersion", "")

    settings = dev.list_settings()
    caps["settings"] = settings
    names = set(settings)
    caps["has_tilt"] = any(n.startswith("enableTilt") or n.startswith("tilt") for n in names)
    caps["has_lora"] = any(n.lower().startswith("lora") for n in names)
    caps["has_logging"] = "enableLogging" in names

    # Product: the deviceName prefix (FP variants carry a GNSS letter: FPL, FPM, FPX)
    dn = ident.get("deviceName", "")
    product = dn
    for p in sorted(EXPECTED_GNSS, key=len, reverse=True):
        if dn.startswith(p.replace(" ", "")) or dn.startswith(p):
            product = p
            break
    caps["product"] = product
    caps["state"] = dev.get("setState")
    dev.exit_cli()
    return caps


def estimate_seconds(tests, caps, args, results_root):
    """Estimated run time from results/history.csv: each test's median past time, preferring this product's runs.
    Tests that will skip count as zero; tests with no history are guessed at a third of their timeout.
    Returns (seconds, number of tests guessed)."""
    past = {}
    try:
        with open(os.path.join(results_root, "history.csv"), newline="", encoding="utf-8") as f:
            for row in csv.DictReader(f):
                if row.get("status") in ("PASS", "FAIL") and row.get("seconds"):
                    past.setdefault(row["test"], []).append((row.get("product"), float(row["seconds"])))
    except (OSError, ValueError):
        pass
    total = 0.0
    guessed = 0
    for t in tests:
        try:
            if capability_reason(t, caps, args):
                continue
        except Exception:
            pass  # Can't tell: count it
        runs = past.get(t.id, [])
        times = [s for p, s in runs if p == caps.get("product")] or [s for _, s in runs]
        if times:
            times.sort()
            total += times[len(times) // 2]
        else:
            total += t.timeout_s / 3
            guessed += 1
    return total, guessed


def print_estimate(tests, caps, args, results_root):
    seconds, guessed = estimate_seconds(tests, caps, args, results_root)
    minutes = seconds / 60
    text = f"about {minutes:.0f} min" if minutes >= 1.5 else "under 2 min"
    note = f" ({guessed} test(s) with no past runs guessed from their timeouts)" if guessed else ""
    print(f"Estimated run time: {text}{note}", flush=True)
    if minutes >= 5:
        done = datetime.datetime.now() + datetime.timedelta(seconds=seconds)
        print(f"  this is a long run: expect it to finish around {done.strftime('%H:%M')}", flush=True)


def capability_reason(t, caps, args):
    have = set(args.have)
    missing = NEEDS_ORDER.get(t.needs, {t.needs}) - have
    if missing == {"peer"}:
        return "needs a second unit (use --peer)"
    if missing:
        return f"needs {', '.join(sorted(missing - {'peer'}))} (use --have)"
    if t.destructive and not args.allow_destructive:
        return "destructive (wipes settings): use --allow-destructive"
    if t.requires:
        return t.requires(caps)
    return None


def move_log(src, dst):
    """Move the serial log into the run folder. A sync client (Dropbox) can hold the file open for a
    moment, so retry, then fall back to a copy."""
    for _ in range(10):
        try:
            os.replace(src, dst)
            return
        except PermissionError:
            time.sleep(1)
    shutil.copyfile(src, dst)


def safe_name(s):
    return re.sub(r"[^A-Za-z0-9._-]+", "_", s).strip("_")


def main():
    ap = argparse.ArgumentParser(description="RTK Everywhere hardware tests")
    ap.add_argument("--port", help="USB serial port of the unit (ie, COM24)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--suite", default="quick", choices=["quick", "deep", "modes", "config", "radio", "update", "webconfig", "ntp", "all"])
    ap.add_argument("--only", action="append", default=[], help="run tests whose ID starts with this (repeatable)")
    ap.add_argument("--skip", action="append", default=[], help="skip tests whose ID starts with this")
    ap.add_argument("--have", action="append", default=[], choices=["sky", "rtcm", "wifi", "ethernet"],
                    help="what this bench has besides USB: sky (antenna with sky view), rtcm (corrections), wifi, "
                         "ethernet (a cable to a network this computer can reach)")
    ap.add_argument("--spp", help="outgoing Bluetooth SPP port of the paired unit (ie, COM55): the mode tests "
                    "also check what the unit sends over Bluetooth")
    ap.add_argument("--mosaic-usb", help="a USB serial port of the unit's mosaic-X5 (ie, COM54): the config "
                    "tests read GNSS settings back from the receiver")
    ap.add_argument("--zed-usb", help="the USB serial port of the unit's ZED-F9P (ie, COM25): the NTP tests stop "
                    "and restart its GNSS to see what the NTP server does without GNSS time")
    ap.add_argument("--firmware", help="an ESP32 .bin of the firmware on the unit: the update tests serve it "
                    "from this computer and install it")
    ap.add_argument("--peer", help="USB serial port of a second unit (ie, COM6): the radio tests pair the two "
                    "and send corrections between them over ESP-NOW and LoRa")
    ap.add_argument("--allow-destructive", action="store_true", help="allow tests that factory reset the unit")
    ap.add_argument("--probe-known", action="store_true",
                    help="trigger known firmware bugs (FINDINGS.md) instead of only reporting them")
    ap.add_argument("--config", default=os.path.join(HERE, "hwtest_config.json"),
                    help="local settings: Wi-Fi, caster, ... (not committed)")
    ap.add_argument("--results", default=os.path.join(HERE, "results"))
    ap.add_argument("--echo", action="store_true", help="print the serial log as it arrives")
    ap.add_argument("--list", action="store_true", help="list tests and exit")
    args = ap.parse_args()

    selected = [t for t in TESTS if args.suite == "all" or t.suite == args.suite]
    if args.only:
        selected = [t for t in selected if any(t.id.startswith(o) for o in args.only)]
    if args.skip:
        selected = [t for t in selected if not any(t.id.startswith(s) for s in args.skip)]

    if args.list:
        for t in selected:
            flags = t.needs + (", destructive" if t.destructive else "")
            print(f"{t.id:14} {t.suite:6} [{flags}] {t.title}")
        return 0
    if not args.port:
        ap.error("--port is required")

    config = {}
    if os.path.exists(args.config):
        with open(args.config) as f:
            config = json.load(f)

    os.makedirs(args.results, exist_ok=True)
    # Per port, so runs on two units at once keep their own logs
    tmp_log_path = os.path.join(args.results, f"_current_serial_{safe_name(args.port or 'port')}.log")
    log_file = open(tmp_log_path, "w", encoding="utf-8")
    dev = RtkDevice(args.port, args.baud, log_file=log_file, echo=args.echo)
    time.sleep(0.5)

    print(f"Discovering unit on {args.port} ...")
    caps = discover(dev)
    caps["zed_usb"] = args.zed_usb
    print(f"  {caps['menu_header']}")
    print(f"  product={caps['product']} deviceName={caps['deviceName']} gnss={caps['gnss']} "
          f"({caps['gnssModuleInfo']})")
    print(f"  compiled: BT={caps['compiled_bt']} WiFi={caps['compiled_wifi']} TCP/UDP={caps['compiled_network']}")

    stamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    run_dir = os.path.join(args.results, safe_name(f"{stamp}_{caps['deviceName']}_{caps['deviceId']}_{caps['firmware']}"))
    os.makedirs(run_dir, exist_ok=True)

    ctx = Ctx(dev, caps, config, args)

    peer_dev = peer_log = peer_restore = None
    if args.peer:
        args.have.append("peer")
        peer_log_path = os.path.join(args.results, f"_current_serial_{safe_name(args.peer)}.log")
        peer_log = open(peer_log_path, "w", encoding="utf-8")
        peer_dev = RtkDevice(args.peer, args.baud, log_file=peer_log)
        time.sleep(0.5)
        print(f"Discovering second unit on {args.peer} ...")
        peer_caps = discover(peer_dev)
        print(f"  {peer_caps['menu_header']}  ({peer_caps['gnssModuleInfo']})")
        ctx.peer = Ctx(peer_dev, peer_caps, config, args)
        peer_restore = {}
        for name in ("enablePrintStates", "enablePrintRoverAccuracy"):
            if name in peer_caps["settings"]:
                value = peer_dev.get(name)
                peer_restore[name] = value
                if value != "true":
                    peer_dev.set(name, 1)
        peer_dev.exe("SAVE")
        peer_dev.exit_cli()

    # Run-wide setup: the tests read state changes and heap reports from the log
    run_restore = {}
    for name in ("enablePrintStates", "enableHeapReport", "enablePrintRoverAccuracy"):
        if name in caps["settings"]:
            value = dev.get(name)
            run_restore[name] = value
            if value != "true":
                dev.set(name, 1)
    dev.exit_cli()

    # Builds without enableHeapReport in the CLI: use the debug menu
    heap_report_was = None
    if "enableHeapReport" not in caps["settings"]:
        heap_report_was = dev.set_heap_report(True)
        if heap_report_was is None:
            print("  could not find Heap Reporting in System > Debug Software; Q-HEAP-01 will skip")
    start_state = caps["state"]

    print_estimate(selected, caps, args, args.results)

    results = []
    for t in selected:
        reason = capability_reason(t, caps, args)
        if reason:
            results.append(Result(t.id, t.title, SKIP, 0.0, [reason]))
            print(f"SKIP  {t.id:14} {t.title}  ({reason})")
            continue
        print(f"RUN   {t.id:14} {t.title} ...", flush=True)
        r = run_one(t, ctx)
        results.append(r)
        extra = "; ".join(r.checks_failed[:3]) if r.status in (FAIL, ERROR) else ""
        if r.status == ERROR:
            extra = r.details[-1] if r.details else ""
        if r.status == SKIP:
            extra = r.details[-1] if r.details else ""
        print(f"{r.status:5} {t.id:14} {r.seconds:7.1f}s  {extra}")

    # Run-wide teardown: put the unit back the way it was found
    try:
        for name, value in run_restore.items():
            if value != "true":
                dev.set(name, 0)
        if heap_report_was is False:
            dev.set_heap_report(False)
        if dev.get("setState") != start_state and start_state in ("0", "1"):
            dev.set_state(int(start_state))
        else:
            dev.exe("SAVE")
        dev.exit_cli()
    except Exception as e:
        print(f"Teardown warning: {e}")

    # The run should leave every setting as it found it
    settings_diff = []
    try:
        after = dev.list_settings()
        dev.exit_cli()
        live = {"batteryLevelPercent", "batteryVoltage", "batteryChargingPercentPerHour", "tiltState",
                "loggingState", "espNewFirmwareVersion"}
        before = caps["settings"]
        for name in sorted(set(before) | set(after)):
            if name in live:
                continue
            b, a = before.get(name, ("", "<missing>"))[1], after.get(name, ("", "<missing>"))[1]
            if a != b:
                settings_diff.append(f"{name}: {b!r} -> {a!r}")
        write_settings(os.path.join(run_dir, "settings_before.csv"), before)
        write_settings(os.path.join(run_dir, "settings_after.csv"), after)
    except Exception as e:
        settings_diff.append(f"could not read settings after the run: {e}")
    caps["settings_diff"] = settings_diff
    if settings_diff:
        print(f"WARNING: {len(settings_diff)} setting(s) differ from before the run:")
        for d in settings_diff[:20]:
            print(f"  {d}")
    caps["dropped"] = list(dev.events.dropped)
    if dev.events.port_reopens:
        print(f"WARNING: the USB serial port went away and was reopened {dev.events.port_reopens} time(s)")
    if caps["dropped"]:
        print(f"WARNING: {len(caps['dropped'])} command(s) got no reply and were sent again (F-019): "
              + ", ".join(caps["dropped"][:10]))

    dev.close()
    log_file.close()
    move_log(tmp_log_path, os.path.join(run_dir, "serial.log"))
    if peer_dev:
        try:
            for name, value in peer_restore.items():
                if value != "true":
                    peer_dev.set(name, 0)
            if peer_dev.get("setState") != ctx.peer.caps["state"] and ctx.peer.caps["state"] in ("0", "1"):
                peer_dev.set_state(int(ctx.peer.caps["state"]))
            else:
                peer_dev.exe("SAVE")
            peer_dev.exit_cli()
        except Exception as e:
            print(f"Peer teardown warning: {e}")
        peer_dev.close()
        peer_log.close()
        move_log(peer_log_path, os.path.join(run_dir, "serial_peer.log"))

    write_results(run_dir, args.results, caps, results)
    counts = {s: sum(1 for r in results if r.status == s) for s in (PASS, FAIL, ERROR, SKIP)}
    print(f"\n{counts[PASS]} passed, {counts[FAIL]} failed, {counts[ERROR]} errors, {counts[SKIP]} skipped")
    print(f"Results: {run_dir}")
    return 1 if counts[FAIL] or counts[ERROR] else 0


def write_settings(path, settings):
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["name", "type", "value"])
        for name, (typ, val) in settings.items():
            w.writerow([name, typ, val])


def write_results(run_dir, results_root, caps, results):
    when = datetime.datetime.now().isoformat(timespec="seconds")
    cols = ["date", "product", "deviceName", "deviceId", "firmware", "gnssModuleInfo", "test", "title", "status",
            "seconds", "failed_checks", "metrics"]

    def row(r):
        return {
            "date": when, "product": caps["product"], "deviceName": caps["deviceName"], "deviceId": caps["deviceId"],
            "firmware": caps["firmware"], "gnssModuleInfo": caps["gnssModuleInfo"], "test": r.id, "title": r.title,
            "status": r.status, "seconds": r.seconds, "failed_checks": " | ".join(r.checks_failed),
            "metrics": json.dumps(r.metrics) if r.metrics else "",
        }

    with open(os.path.join(run_dir, "results.csv"), "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        for r in results:
            w.writerow(row(r))

    history = os.path.join(results_root, "history.csv")
    new = not os.path.exists(history)
    with open(history, "a", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        if new:
            w.writeheader()
        for r in results:
            w.writerow(row(r))

    with open(os.path.join(run_dir, "summary.md"), "w", encoding="utf-8") as f:
        f.write(f"# {caps['menu_header']}\n\n")
        f.write(f"- Product: {caps['product']} ({caps['deviceName']}, ID {caps['deviceId']})\n")
        f.write(f"- GNSS: {caps['gnssModuleInfo']}\n")
        f.write(f"- Compiled: BT={caps['compiled_bt']} WiFi={caps['compiled_wifi']} "
                f"TCP/UDP={caps['compiled_network']}\n")
        f.write(f"- Run: {when}\n\n")
        f.write("| Test | Title | Result | Time (s) | Notes |\n|---|---|---|---|---|\n")
        for r in results:
            notes = "; ".join(r.checks_failed) if r.checks_failed else (r.details[-1] if r.status == SKIP and r.details else "")
            if r.metrics:
                notes = (notes + " " if notes else "") + ", ".join(f"{k}={v}" for k, v in r.metrics.items())
            f.write(f"| {r.id} | {r.title} | {r.status} | {r.seconds} | {notes.replace('|', '/')} |\n")
        diff = caps.get("settings_diff", [])
        f.write(f"\nSettings changed by the run: {len(diff)}\n")
        for d in diff:
            f.write(f"- {d}\n")
        dropped = caps.get("dropped", [])
        f.write(f"\nCommands sent again after no reply (F-019): {len(dropped)}\n")
        for d in dropped:
            f.write(f"- {d}\n")
        f.write("\n## Details\n")
        for r in results:
            if r.details:
                f.write(f"\n### {r.id} {r.title}: {r.status}\n")
                for d in r.details:
                    f.write(f"- {d}\n")


if __name__ == "__main__":
    sys.exit(main())
