######################################################################################
#
# compat.py
#
# Subsystem firmware compatibility: run the ESP32 firmware under test against older firmware on one of the
# unit's subsystems (LoRa radio, tilt IMU, GNSS receiver). A deep test, run rarely and attended.
#
#   python compat.py --port COM6 --subsystem lora --have sky
#   python compat.py --port COM48 --subsystem imu --have sky
#   python compat.py --port COM6 --subsystem gnss --versions LG290P03AANR01A06S --have sky
#   python compat.py --port COM6 --subsystem lora --list        (show what would run, change nothing)
#
# For each older version in the firmware binaries repo:
#   1. Serve that one image from this computer (a local firmware list, like the update tests)
#   2. Set the subsystem's request type to "Always update" (firmware menu, developer options) and run
#      $SPEXE,UPDATEFIRMWARE, so the unit's own updater installs it
#   3. Confirm the subsystem now reports that version, then run the subsystem's tests (--tests to change)
# Then install the version the unit started with, confirm it, and put the request type and csvUrl back.
#
# Safety:
#   - Before changing anything, the starting version must be found in the binaries repo, so it can be restored.
#   - The local list offers only the one subsystem image: the ESP32 and other subsystems are never updated.
#   - mosaic-X5: never. Firmware 4.16 locks out downgrades and this unit's version is older than every image
#     in the repo, so any install would be an irreversible upgrade. Update a mosaic by hand.
#   - UM980 and ZED-F9P: the ESP32 has no update path for them (UPrecise / u-center by hand).
#   - ZED-X20P: only images built for the X20P are used (the repo also holds a ZED-F20P image).
#
# Needs station Wi-Fi in hwtest_config.json (the unit fetches the image from this computer).
# Downloads are cached in compat_cache/ (not committed). Results: results/<date>_compat_<subsystem>_<unit>/.
#
######################################################################################

import argparse
import datetime
import json
import os
import re
import sys
import time
import urllib.request
import zlib

import hwtest
from hwtest import discover, safe_name
from rtk_device import RtkDevice
from testlib import FAIL, PASS, SKIP, TESTS, Ctx, Result, run_one
import tests_hardware
from tests_hardware import menu_capture
from tests_update import FirmwareServer, prepare

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = "sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries"
RAW = f"https://raw.githubusercontent.com/{REPO}/main/"

# The tests run after each install, per subsystem (--tests replaces these). Tests whose needs are missing skip.
DEFAULT_TESTS = {
    "lora": ["Q-LORA-01", "R-LORA-01", "R-LORA-02", "R-LORA-10", "R-LORA-11"],
    "imu": ["Q-TILT-01", "Q-TILT-02", "Q-TILT-03"],
    "gnss": ["Q-ID-01", "Q-GNSS-01", "Q-SKY-01", "M-ROVER-01", "M-FIXED-01", "C-GNSS-01", "C-GNSS-03"],
}

# Firmware menu: key and label of each subsystem's request type line (developer options)
MENU_KEY = {"lora": ("L", "LoRa"), "imu": ("I", "IMU"), "gnss": ("G", "GNSS")}


# =====================================================================================
# Images in the binaries repo
# =====================================================================================

def repo_files():
    with urllib.request.urlopen(f"https://api.github.com/repos/{REPO}/git/trees/main?recursive=1", timeout=30) as r:
        tree = json.load(r)["tree"]
    return [e["path"] for e in tree if e["type"] == "blob"]


def images_for(subsystem, chip, product, files):
    """[(version, path, csv_chip)] the unit's updater can install, oldest first."""
    found = []
    for p in files:
        name = p.rsplit("/", 1)[-1]
        if subsystem == "lora":
            m = re.match(r"lora/stm32wl/SparkPNT_LoRa_(\d+\.\d+\.\d+)\.bin$", p)
            if m:
                found.append((m.group(1), p, "STM32WL"))
            m = re.match(r"STM32_LoRa/RTK_Torch_STM32_LoRa_v(\d+)_(\d+)_(\d+)\.bin$", p)
            if m and product == "Torch":
                found.append((".".join(m.groups()), p, "STM32WL"))
        elif subsystem == "imu":
            m = re.match(r"imu/im19/.*_A(\d+(?:\.\d+)+)_[0-9a-f]+\.enc$", p)
            if m:
                found.append((m.group(1), p, "IM19"))  # A11.4.1 -> 11.4.1
        elif subsystem == "gnss" and chip == "LG290P":
            m = re.match(r"gnss/lg290p/(LG290P\w+)\.pkg$", p)
            if m:
                found.append((m.group(1), p, "LG290P"))
        elif subsystem == "gnss" and chip == "ZED-X20P":
            m = re.match(r"gnss/zed-x20p/UBX_20_HPG_(\d)(\d+)_ZED_X20P.*\.bin$", p)
            if m:
                found.append((f"{m.group(1)}.{m.group(2)}", p, "ZED-X20P"))

    def key(v):
        return [int(n) for n in re.findall(r"\d+", v[0])]

    return sorted(found, key=key)


def same_version(reported, image_version, images):
    """True if the unit's report matches this image. The IM19 can report fewer parts (11.4 for 11.4.1): accept that
    only when exactly one image has that prefix."""
    if not reported:
        return False
    if reported == image_version:
        return True
    if reported.startswith(image_version + "_"):
        return True  # LG290P builds can add a suffix: LG290P03AANR01A06S_PPP_TEMP0829
    prefixed = [v for v, _, _ in images if v.startswith(reported + ".")]
    return (len(prefixed) == 1) and (prefixed[0] == image_version)


def cached(path):
    """Download a repo file once into compat_cache/ (its own folder, never executed here)."""
    local = os.path.join(HERE, "compat_cache", *path.split("/"))
    if not os.path.isfile(local):
        os.makedirs(os.path.dirname(local), exist_ok=True)
        print(f"  downloading {path} ...", flush=True)
        with urllib.request.urlopen(RAW + urllib.request.quote(path), timeout=120) as r:
            data = r.read()
        with open(local + ".part", "wb") as f:
            f.write(data)
        os.replace(local + ".part", local)
    return local


# =====================================================================================
# The unit
# =====================================================================================

def gnss_chip(caps):
    return caps["gnss"]  # LG290P, mosaic-X5, UM980, ZED-F9P, ZED-X20P


def current_version(dev, subsystem, caps):
    """The subsystem firmware version as the unit reports it, normalized to the image names."""
    if subsystem == "lora":
        lines = menu_capture(dev, ["r"], r"^x\) Exit")
        v = next((l.split(":", 1)[1].strip() for l in lines if l.startswith("LoRa firmware:")), "")
        return v
    if subsystem == "imu":
        lines = menu_capture(dev, ["t"], r"^x\) Exit")
        v = next((l.split(":", 1)[1].strip() for l in lines if l.startswith("IMU firmware:")), "")
        m = re.search(r"_A(\d+(?:\.\d+)+)$", v)  # IM19_H2_B2.2_A11.4.1 or just 11.4
        return m.group(1) if m else v
    info = dev.identity().get("gnssModuleInfo", "")
    dev.exit_cli()
    m = re.search(r"Firmware: (\S+(?: \d+\.\d+)?)", info)
    v = m.group(1) if m else info
    m = re.match(r"HPG (\d+\.\d+)", v)  # ZED: "HPG 2.10"
    return m.group(1) if m else v


def set_request_type(dev, subsystem, wanted):
    """Firmware menu with developer options: step the subsystem's request type until it reads 'wanted'.
    Returns the type it read first."""
    key, label = MENU_KEY[subsystem]
    dev.exit_cli()
    dev.enter_menu()
    since = dev.mark()
    dev.write("f\r")
    dev.wait_for(r"^x\) Exit", 20, since)
    time.sleep(0.5)
    if not any(l.startswith("d) Disable developer options") for l in dev.lines_since(since)):
        since = dev.mark()
        dev.write("d\r")
        dev.wait_for(r"^x\) Exit", 20, since)
        time.sleep(0.5)
    rx = re.compile(rf"^{key}\) {label}: (.*)$")
    first = None
    for _ in range(8):
        current = [m.group(1).strip() for l in dev.lines_since(since) for m in [rx.match(l)] if m]
        if not current:
            raise RuntimeError(f"no '{key}) {label}:' line in the firmware menu")
        if first is None:
            first = current[-1]
        if current[-1] == wanted:
            break
        since = dev.mark()
        dev.write(f"{key}\r")
        dev.wait_for(r"^x\) Exit", 20, since)
        time.sleep(0.5)
    else:
        raise RuntimeError(f"could not set {label} request type to '{wanted}'")
    since = dev.mark()
    dev.write("x\r")
    dev.wait_for(r"^Menu: Main", 10, since, raise_on_timeout=False)
    dev.in_menu = True
    dev.exit_cli()
    return first


def install(ctx, server, image, subsystem, timeout=1200):
    """Offer one image and let the unit's updater install it. Returns (ok, seconds, note)."""
    version, path, csv_chip = image
    host = prepare(ctx)  # Station Wi-Fi (tests in between restore their settings, which turns it off)
    ctx.dev.set("csvUrl", f'"http://{host}:{server.port}/variants.csv"')
    local = cached(path)
    with open(local, "rb") as f:
        data = f.read()
    server.firmware = data
    server.crc = zlib.crc32(data)
    major = [int(n) for n in re.findall(r"\d+", version)][:4] + [0, 0, 0, 0]
    subsys_csv = {"lora": "LoRa", "imu": "IMU", "gnss": "GNSS"}[subsystem]
    server.csv = ("model,subsystem,chip,version_major,version_minor,version_patch,version_revision,"
                  "release_candidate,file_name,file_bytes,file_crc32\n"
                  "Placeholder,None,None,0,0,0,0,0,none,0,0x00000000\n"
                  f"*,{subsys_csv},{csv_chip},{major[0]},{major[1]},{major[2]},{major[3]},0,"
                  f"http://{host}:{server.port}/firmware.bin,{len(data)},0x{server.crc:08x}\n")
    dev = ctx.dev
    set_request_type(dev, subsystem, "Always update")
    since = dev.mark()
    panics_before = len(dev.events.panics)
    requests_before = len(server.requests)
    ctx.expected_reboots += 1
    dev.exe("UPDATEFIRMWARE", timeout=10)
    dev.in_cli = dev.in_menu = False
    start = time.time()
    idx, m = dev.wait_for(r"rst:0x|ets [A-Z][a-z]{2} |UPDATEFIRMWARE,ERROR.*|[Ff]irmware update failed.*", timeout,
                          since, raise_on_timeout=False)
    seconds = round(time.time() - start)
    sent = sum(n for p, n in server.requests[requests_before:] if p.startswith("/firmware.bin"))
    if idx is None:
        return False, seconds, f"no restart within {timeout} s ({sent} of {len(data)} bytes sent)"
    if "rst:" not in m.group(0) and "ets " not in m.group(0):
        ctx.expected_reboots -= 1
        return False, seconds, m.group(0)
    dev.wait_for_boot(idx, 90)
    time.sleep(20)  # Subsystems report their versions during start-up
    if len(dev.events.panics) > panics_before:
        # The restart was a crash, not the end of the update
        return False, seconds, f"crashed: {dev.events.panics[panics_before].text} ({sent} bytes sent)"
    return True, seconds, f"{sent} bytes sent"


# =====================================================================================
# Main
# =====================================================================================

def main():
    ap = argparse.ArgumentParser(description="Subsystem firmware compatibility (deep, attended)")
    ap.add_argument("--port", required=True)
    ap.add_argument("--subsystem", required=True, choices=["lora", "imu", "gnss"])
    ap.add_argument("--versions", help="comma-separated versions to install (default: every version but the current)")
    ap.add_argument("--tests", help="comma-separated test IDs to run after each install")
    ap.add_argument("--have", action="append", default=[], choices=["sky", "rtcm", "wifi", "ethernet"])
    ap.add_argument("--peer", help="second unit, for the two-unit LoRa tests")
    ap.add_argument("--mosaic-usb")
    ap.add_argument("--list", action="store_true", help="show the plan and exit without changing anything")
    ap.add_argument("--recover", metavar="VERSION",
                    help="install this one image whatever the unit reports (ie, after a failed install left the "
                         "subsystem without firmware), then stop")
    ap.add_argument("--config", default=os.path.join(HERE, "hwtest_config.json"))
    args = ap.parse_args()
    args.have = list(set(args.have) | {"wifi"})
    args.allow_destructive = False
    args.probe_known = False
    args.spp = None
    args.firmware = None

    config = json.load(open(args.config)) if os.path.exists(args.config) else {}
    stamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    os.makedirs(os.path.join(HERE, "results"), exist_ok=True)
    log_file = open(os.path.join(HERE, "results", f"_current_serial_{safe_name(args.port)}.log"), "w", encoding="utf-8")
    dev = RtkDevice(args.port, 115200, log_file=log_file)
    time.sleep(0.5)
    caps = discover(dev)
    print(f"{caps['menu_header']}  ({caps['gnssModuleInfo']})")
    ctx = Ctx(dev, caps, config, args)
    if args.peer:
        args.have.append("peer")
        peer_dev = RtkDevice(args.peer, 115200)
        ctx.peer = Ctx(peer_dev, discover(peer_dev), config, args)

    chip = gnss_chip(caps)
    sub = args.subsystem
    if sub == "gnss" and chip == "mosaic-X5":
        sys.exit("mosaic-X5: not installed by this tool (4.16 locks out downgrades; every repo image is newer "
                 "than this unit). Update a mosaic by hand.")
    if sub == "gnss" and chip in ("UM980", "ZED-F9P"):
        sys.exit(f"{chip}: the ESP32 has no update path for it. Use the vendor tool by hand.")
    if sub == "lora" and not caps["has_lora"]:
        sys.exit("this unit has no LoRa radio")
    if sub == "imu" and tests_hardware.get_or_none(dev, "tiltState") in (None, "0"):
        sys.exit("this unit has no tilt sensor online (tiltState 0)")
    dev.exit_cli()

    start_version = current_version(dev, sub, caps)
    images = images_for(sub, chip, caps["product"], repo_files())
    print(f"{sub} on {caps['deviceName']}: currently {start_version or 'unknown'}")
    print("repo images: " + ", ".join(v for v, _, _ in images))
    if args.recover:
        image = next((i for i in images if i[0] == args.recover), None)
        if image is None:
            sys.exit(f"{args.recover} is not in the repo")
        ctx._result = Result("recover", "recover", PASS, 0.0)
        ctx.expected_reboots = 0
        server = FirmwareServer(None)
        csv_url_was = dev.get("csvUrl")
        done = False
        try:
            print(f"\n== recovering {sub}: installing {args.recover} ...", flush=True)
            ok, seconds, note = install(ctx, server, image, sub)
            back = current_version(dev, sub, caps)
            done = ok and same_version(back, args.recover, images)
            print(f"   {'recovered' if done else 'RECOVER FAILED'}: {note}, {seconds} s, reports {back}", flush=True)
        finally:
            set_request_type(dev, sub, "Update to product release")
            dev.set("csvUrl", f'"{csv_url_was}"')
            ctx.restore_settings()
            dev.exe("SAVE")
            dev.exit_cli()
            server.close()
            dev.close()
            log_file.close()
            hwtest.move_log(log_file.name, os.path.join(HERE, "results", f"{stamp}_compat_recover_{sub}.log"))
        return 0 if done else 1
    restore = next((i for i in images if same_version(start_version, i[0], images)), None)
    if restore is None:
        sys.exit(f"the current version '{start_version}' is not in the binaries repo, so it could not be restored. "
                 "Nothing changed.")
    if restore and restore[0] != start_version:
        print(f"the unit reports {start_version}: taken as image {restore[0]}")
    targets = [i for i in images if i is not restore]
    if args.versions:
        wanted = [v.strip() for v in args.versions.split(",")]
        targets = [i for i in images if i[0] in wanted and i is not restore]
        missing = set(wanted) - {i[0] for i in images}
        if missing:
            sys.exit(f"not in the repo: {', '.join(sorted(missing))}")
    test_ids = args.tests.split(",") if args.tests else DEFAULT_TESTS[sub]
    tests = [t for t in TESTS if t.id in test_ids]
    print("install: " + (", ".join(v for v, _, _ in targets) or "nothing") + f"; then restore {start_version}")
    print("tests after each: " + ", ".join(t.id for t in tests))
    # Install time per image (download to the unit, flashing, restart, version check), then the tests
    install_s = {"lora": 180, "imu": 300, "gnss": 900}[sub]
    test_s, _ = hwtest.estimate_seconds(tests, caps, args, os.path.join(HERE, "results"))
    total_min = ((install_s + test_s) * len(targets) + install_s) / 60
    print(f"Estimated run time: about {total_min:.0f} min ({len(targets)} version(s) plus the restore)")
    if total_min >= 5:
        done = datetime.datetime.now() + datetime.timedelta(minutes=total_min)
        print(f"  this is a long run: expect it to finish around {done.strftime('%H:%M')}")
    if args.list or not targets:
        dev.close()
        return 0

    run_dir = os.path.join(HERE, "results", safe_name(f"{stamp}_compat_{sub}_{caps['deviceName']}"))
    os.makedirs(run_dir, exist_ok=True)
    rows = []  # (version, install note, {test: status}, failures)
    restore_res = Result("restore", "restore", PASS, 0.0)
    ctx._result = restore_res
    ctx.expected_reboots = 0
    server = FirmwareServer(None)
    csv_url_was = dev.get("csvUrl")
    try:
        for image in targets:
            version = image[0]
            print(f"\n== {sub} {version}: installing ...", flush=True)
            ok, seconds, note = install(ctx, server, image, sub)
            reported = current_version(dev, sub, caps) if ok else None
            installed = ok and same_version(reported, version, images)
            note = f"{note}, {seconds} s, reports {reported}"
            print(f"   {'installed' if installed else 'INSTALL FAILED'}: {note}", flush=True)
            results = {}
            failures = []
            if installed:
                for t in tests:
                    reason = hwtest.capability_reason(t, caps, args)
                    if reason:
                        results[t.id] = SKIP
                        continue
                    r = run_one(t, ctx)
                    results[t.id] = r.status
                    failures += [f"{t.id}: {c}" for c in r.checks_failed[:3]]
                    print(f"   {r.status:5} {t.id}  {'; '.join(r.checks_failed[:2])}", flush=True)
            rows.append((version, ("ok: " if installed else "FAILED: ") + note, results, failures))
            if not installed:
                break
    finally:
        print(f"\n== restoring {sub} {start_version} ...", flush=True)
        try:
            ctx._result = restore_res
            ok, seconds, note = install(ctx, server, restore, sub)
            back = current_version(dev, sub, caps)
            restored = ok and same_version(back, restore[0], images)
            rows.append((f"restore {start_version}", ("ok: " if restored else "FAILED: ") + f"{note}, reports {back}",
                         {}, []))
            print(f"   {'restored' if restored else 'RESTORE FAILED'}: {note}, reports {back}", flush=True)
            set_request_type(dev, sub, "Update to product release")
            dev.set("csvUrl", f'"{csv_url_was}"')
            ctx.restore_settings()  # Station Wi-Fi settings from prepare()
            dev.exe("SAVE")
            dev.exit_cli()
        except Exception as e:
            rows.append((f"restore {start_version}", f"FAILED: {e}", {}, []))
            print(f"   RESTORE FAILED: {e}. Restore {sub} {start_version} by hand; csvUrl was {csv_url_was}")
        server.close()
        write_summary(run_dir, caps, sub, start_version, tests, rows)
        dev.close()
        log_file.close()
        hwtest.move_log(log_file.name, os.path.join(run_dir, "serial.log"))
        print(f"Results: {run_dir}")
    return 0 if all(r[1].startswith("ok") and FAIL not in r[2].values() for r in rows) else 1


def write_summary(run_dir, caps, sub, start_version, tests, rows):
    lines = [f"# Subsystem compatibility: {sub}", "",
             f"- Unit: {caps['deviceName']} ({caps['gnssModuleInfo']})",
             f"- ESP32 firmware under test: {caps['firmware']}",
             f"- {sub} firmware at the start: {start_version}", "",
             "| Version | Install | " + " | ".join(t.id for t in tests) + " |",
             "|---|---|" + "---|" * len(tests)]
    for version, note, results, _ in rows:
        lines.append(f"| {version} | {note} | " + " | ".join(results.get(t.id, "") for t in tests) + " |")
    lines.append("")
    for version, _, _, failures in rows:
        if failures:
            lines.append(f"## {version}")
            lines += [f"- {f}" for f in failures]
            lines.append("")
    with open(os.path.join(run_dir, "summary.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


if __name__ == "__main__":
    sys.exit(main())
