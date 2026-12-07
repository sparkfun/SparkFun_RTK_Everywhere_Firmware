######################################################################################
#
# gate.py
#
# Release gate: run the test suites on every unit on the bench and write one report for the firmware build,
# with regressions against each unit's previous results.
#
#   python gate.py --unit COM48 --unit COM80 --unit COM116:8M --firmware16 build16.bin --firmware8 build8.bin
#   python gate.py --config gate.json
#   python gate.py ... --list        (the plan and the estimated time; nothing runs)
#
# A unit is PORT[:8M]. Its capabilities are found automatically: Wi-Fi when hwtest_config.json has a network,
# sky when the unit reports satellites. The suites per unit:
#   quick, config, radio (one unit), update (needs the unit's firmware .bin), modes (sky only), webconfig
# Units run one at a time, so one unit's base or radios can't feed another's tests.
#
# gate.json (local, not committed):
#   {"units": [{"port": "COM48"}, {"port": "COM116", "flash": "8M", "have": ["wifi"]}],
#    "firmware16": "path/to/RTK_Everywhere.ino.bin", "firmware8": "path/to/8MB.bin"}
#
# Report: results/<date>_gate/report.md (+ report.csv). Exit code 1 if anything failed.
#
######################################################################################

import argparse
import csv
import datetime
import json
import os
import re
import subprocess
import sys
import time

import serial

HERE = os.path.dirname(os.path.abspath(__file__))
RESULTS = os.path.join(HERE, "results")
SUITES = ["quick", "config", "radio", "update", "modes", "webconfig"]


def probe(port, seconds=45):
    """Read the console without resetting the unit: name, and the most satellites seen."""
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, 115200, 0.3
    s.dtr = s.rts = False
    s.open()
    end = time.time() + seconds
    text = ""
    siv = 0
    while time.time() < end:
        text += s.read(4096).decode(errors="replace")
        for m in re.finditer(r"SIV: (\d+)", text):
            siv = max(siv, int(m.group(1)))
        if siv >= 6:
            break
    s.close()
    return siv


def plan_for(unit, config):
    have = set(unit.get("have", []))
    if not unit.get("have"):
        if config.get("wifi") or config.get("wifiNetworks") or config.get("wifi_ssid"):
            have.add("wifi")
        if probe(unit["port"]) >= 6:
            have.add("sky")
    suites = ["quick", "config", "radio"]
    if unit.get("firmware") and "wifi" in have:
        suites.append("update")
    if "sky" in have:
        suites.append("modes")
    if "wifi" in have:
        suites.append("webconfig")
    return sorted(have), suites


def hwtest_args(unit, suite, have):
    args = [sys.executable, "-u", os.path.join(HERE, "hwtest.py"), "--port", unit["port"], "--suite", suite]
    for h in have:
        args += ["--have", h]
    if suite == "update":
        args += ["--firmware", unit["firmware"]]
    if unit.get("mosaic_usb"):
        args += ["--mosaic-usb", unit["mosaic_usb"]]
    return args


def estimate(unit, suite, have):
    """hwtest's estimate for this suite (runs --list style without a unit)."""
    sys.path.insert(0, HERE)
    import hwtest
    from testlib import TESTS
    ns = argparse.Namespace(have=list(have), allow_destructive=False)
    tests = [t for t in TESTS if t.suite == suite]
    seconds, _ = hwtest.estimate_seconds(tests, {"product": unit.get("product", "")}, ns, RESULTS)
    return seconds + 45  # Discovery


def previous_status(device_name, before):
    """{test: status} of each test's latest run on this unit before 'before' (history.csv)."""
    last = {}
    path = os.path.join(RESULTS, "history.csv")
    if not os.path.exists(path):
        return last
    with open(path, newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            if row.get("deviceName") != device_name or row.get("date", "") >= before:
                continue
            last[row["test"]] = row["status"]
    return last


def read_results(run_dir):
    rows = []
    path = os.path.join(run_dir, "results.csv")
    if os.path.exists(path):
        with open(path, newline="", encoding="utf-8") as f:
            rows = list(csv.DictReader(f))
    return rows


def main():
    ap = argparse.ArgumentParser(description="Release gate: every suite on every unit, one report")
    ap.add_argument("--unit", action="append", default=[], help="PORT or PORT:8M (repeatable)")
    ap.add_argument("--firmware16", help="ESP32 .bin of the build under test, 16MB units (update suite)")
    ap.add_argument("--firmware8", help="ESP32 .bin of the build under test, 8MB units (update suite)")
    ap.add_argument("--config", help="gate.json")
    ap.add_argument("--suites", help="comma-separated subset of " + ",".join(SUITES))
    ap.add_argument("--list", action="store_true")
    args = ap.parse_args()

    gate = json.load(open(args.config)) if args.config else {}
    units = gate.get("units", [])
    for u in args.unit:
        port, _, flash = u.partition(":")
        units.append({"port": port, "flash": flash or "16M"})
    fw16 = args.firmware16 or gate.get("firmware16")
    fw8 = args.firmware8 or gate.get("firmware8")
    for u in units:
        u["firmware"] = u.get("firmware") or (fw8 if u.get("flash") == "8M" else fw16)
    if not units:
        ap.error("no units (--unit or --config)")
    hw_config_path = os.path.join(HERE, "hwtest_config.json")
    hw_config = json.load(open(hw_config_path)) if os.path.exists(hw_config_path) else {}

    stamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    started = datetime.datetime.now().strftime("%Y-%m-%dT%H:%M:%S")
    print("Planning (each unit is watched for up to 45 s for satellites) ...", flush=True)
    total = 0
    for u in units:
        u["have"], u["suites"] = plan_for(u, hw_config)
        if args.suites:
            u["suites"] = [s for s in u["suites"] if s in args.suites.split(",")]
        u["estimate"] = sum(estimate(u, s, u["have"]) for s in u["suites"])
        total += u["estimate"]
        print(f"  {u['port']}: have {','.join(u['have']) or 'bench only'}; suites {', '.join(u['suites'])}; "
              f"about {u['estimate'] / 60:.0f} min", flush=True)
    done = datetime.datetime.now() + datetime.timedelta(seconds=total)
    print(f"Estimated run time: about {total / 60:.0f} min (finish around {done.strftime('%H:%M')})", flush=True)
    if args.list:
        return 0

    gate_dir = os.path.join(RESULTS, f"{stamp}_gate")
    os.makedirs(gate_dir, exist_ok=True)
    runs = []  # (unit, suite, run_dir, exit code, rows)
    for u in units:
        for suite in u["suites"]:
            print(f"\n=== {u['port']} {suite} ===", flush=True)
            log_path = os.path.join(gate_dir, f"{u['port']}_{suite}.txt")
            with open(log_path, "w", encoding="utf-8") as log:
                p = subprocess.run(hwtest_args(u, suite, u["have"]), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   text=True, encoding="utf-8", errors="replace", cwd=HERE)
                log.write(p.stdout)
            m = re.search(r"^Results: (.+)$", p.stdout, re.M)
            run_dir = m.group(1).strip() if m else None
            rows = read_results(run_dir) if run_dir else []
            summary = re.search(r"^(\d+ passed, \d+ failed, \d+ errors, \d+ skipped)", p.stdout, re.M)
            print(f"    {summary.group(1) if summary else 'no summary (see ' + log_path + ')'}", flush=True)
            runs.append((u, suite, run_dir, p.returncode, rows))
    write_report(gate_dir, started, units, runs)
    print(f"\nReport: {os.path.join(gate_dir, 'report.md')}")
    failed = any(r["status"] in ("FAIL", "ERROR") for _, _, _, _, rows in runs for r in rows)
    crashed = any(not rows for _, _, _, _, rows in runs)
    return 1 if failed or crashed else 0


def write_report(gate_dir, started, units, runs):
    lines = [f"# Release gate {started}", ""]
    firmware = next((r["firmware"] for _, _, _, _, rows in runs for r in rows), "?")
    lines += [f"Firmware under test: {firmware}", "",
              "| Unit | Product | GNSS | Suite | Pass | Fail | Error | Skip | Regressions |",
              "|---|---|---|---|---|---|---|---|---|"]
    regressions, fixed, failures, firsts = [], [], [], []
    csv_rows = []
    for u, suite, run_dir, code, rows in runs:
        name = rows[0]["deviceName"] if rows else u["port"]
        prev = previous_status(name, started) if rows else {}
        counts = {s: sum(1 for r in rows if r["status"] == s) for s in ("PASS", "FAIL", "ERROR", "SKIP")}
        reg = []
        for r in rows:
            before = prev.get(r["test"])
            if r["status"] in ("FAIL", "ERROR"):
                failures.append(f"{name} {r['test']} ({r['status']}): {r.get('failed_checks', '')[:300]}")
                if before == "PASS":
                    reg.append(r["test"])
                    regressions.append(f"{name} {r['test']}: PASS before, {r['status']} now")
            if r["status"] == "PASS" and before in ("FAIL", "ERROR"):
                fixed.append(f"{name} {r['test']}: {before} before, PASS now")
            if before is None and r["status"] != "SKIP":
                firsts.append(f"{name} {r['test']}")
            csv_rows.append({"unit": name, "suite": suite, "test": r["test"], "status": r["status"],
                             "previous": before or "", "seconds": r.get("seconds", ""),
                             "failed_checks": r.get("failed_checks", "")})
        product = rows[0]["product"] if rows else "?"
        gnss = (rows[0]["gnssModuleInfo"] if rows else "")[:30]
        status = "" if rows else f" (no results: see {u['port']}_{suite}.txt)"
        lines.append(f"| {name}{status} | {product} | {gnss} | {suite} | {counts['PASS']} | {counts['FAIL']} | "
                     f"{counts['ERROR']} | {counts['SKIP']} | {', '.join(reg)} |")
    for title, items in (("Regressions (passed on the previous run, fail now)", regressions),
                         ("Failures", failures), ("Newly passing", fixed), ("First runs on this unit", firsts)):
        lines += ["", f"## {title}", ""]
        lines += [f"- {i}" for i in items] or ["- none"]
    lines += ["", "Per-suite logs and run folders: " + ", ".join(sorted({os.path.basename(r[2]) for r in runs if r[2]}))]
    with open(os.path.join(gate_dir, "report.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    with open(os.path.join(gate_dir, "report.csv"), "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=["unit", "suite", "test", "status", "previous", "seconds", "failed_checks"])
        w.writeheader()
        w.writerows(csv_rows)


if __name__ == "__main__":
    sys.exit(main())
