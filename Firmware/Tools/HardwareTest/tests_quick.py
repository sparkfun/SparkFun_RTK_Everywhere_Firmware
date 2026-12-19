######################################################################################
#
# tests_quick.py
#
# The quick suite: run on every release candidate, on every product. About 10-15
# minutes per unit. Most tests need nothing but USB ("bench"); see TEST_PLAN.md.
#
######################################################################################

import math
import re
import time

from rtk_device import APP_BOOT_PATTERN, BANNER_PATTERN, REBOOT_PATTERN, DeviceCrashed, DeviceTimeout, frame
from testlib import test

ROVER_STEADY = r"--> STATE_ROVER_(NO_FIX|FIX|RTK_FLOAT|RTK_FIX)\b"
BASE_SURVEY_STEADY = r"--> STATE_BASE_TEMP_(SETTLE|SURVEY_STARTED|TRANSMITTING)\b"
BASE_FIXED_STEADY = r"--> STATE_BASE_FIXED_TRANSMITTING\b"
ANY_STEADY = r"--> STATE_(ROVER_(NO_FIX|FIX|RTK_FLOAT|RTK_FIX)|BASE_TEMP_(SETTLE|SURVEY_STARTED|TRANSMITTING)|BASE_FIXED_TRANSMITTING|NTPSERVER_\w+)\b"

# Boot log lines that point at a problem. Each is (regex, why).
BOOT_PROBLEMS = [
    (r"\bERROR\b", "error printed"),
    (r"(?i)\bfail(ed|ure)?\b", "failure printed"),
    (r"(?i)\boffline\b", "something offline"),
    (r"(?i)not detected|not found", "hardware not detected"),
    (r"(?i)unknown (platform|product|variant)", "unknown platform"),
]
# Known-benign lines that would otherwise match BOOT_PROBLEMS
BOOT_ALLOW = [
    r"No GNSS date/time available",
    r"SD card not present",
    r"^microSD: Offline @ 1970",  # Begin.ino closes the card after reading the settings, then mounts it again
    r"Not Compiled",
]


def gnss_name(caps):
    return caps.get("gnss", "unknown")


def hard_reboot(ctx, timeout=60):
    """Reset through RTS, falling back to $SPEXE,REBOOT. Returns the log index of the reboot."""
    dev = ctx.dev
    since = dev.mark()
    try:
        dev.hardware_reset(boot_timeout=5)
        ctx.expected_reboots += 1
    except DeviceTimeout:
        ctx.note("RTS reset had no effect, using $SPEXE,REBOOT")
        dev.reboot(boot_timeout=timeout)
        ctx.expected_reboots += 1
        return since
    dev.wait_for_boot(since, timeout)
    return since


def wait_state(ctx, pattern, timeout, since):
    """Wait for a state-change line; returns seconds from 'since' or None."""
    idx, m = ctx.dev.wait_for(pattern, timeout, since, raise_on_timeout=False)
    if idx is None:
        return None
    return ctx.dev.lines[idx].t - (ctx.dev.lines[since].t if since < len(ctx.dev.lines) else time.time())


# =====================================================================================
# Identity and boot
# =====================================================================================


@test("Q-ID-01", "Product, GNSS and firmware identity")
def identity(ctx):
    from hwtest import EXPECTED_GNSS, FP_SUFFIX_GNSS

    c = ctx.caps
    ctx.metric("firmware", c["firmware"])
    ctx.metric("gnss", c["gnssModuleInfo"])
    ctx.require(c["product"] in EXPECTED_GNSS, f"known product ({c['deviceName']})")
    ctx.check(c["gnss"] in EXPECTED_GNSS[c["product"]],
              f"{c['product']} has an expected GNSS ({c['gnss']} in {EXPECTED_GNSS[c['product']]})")
    if c["product"] == "FP":
        suffix = c["deviceName"][2:3]
        ctx.check(FP_SUFFIX_GNSS.get(suffix) == c["gnss"],
                  f"FP deviceName suffix '{suffix}' matches the detected GNSS ({c['gnss']})")
    ctx.check(re.match(r"^[0-9A-F]{6}$", c["bluetoothId"] or "") is not None, f"bluetoothId looks valid ({c['bluetoothId']})")
    ctx.check(re.match(r"^[0-9A-F]{12,}", c["deviceId"] or "") is not None, f"deviceId looks valid ({c['deviceId']})")
    ctx.check(bool(re.search(r"Firmware|ID", c["gnssModuleInfo"])), "GNSS module reports firmware/ID")
    ctx.check(c["firmware"] in c["menu_header"], "menu header shows the same firmware version")


@test("Q-BOOT-01", "Clean boot from reset")
def boot_clean(ctx):
    dev = ctx.dev
    reopens = dev.events.port_reopens
    since = hard_reboot(ctx)
    t0 = dev.lines[since].t if since < len(dev.lines) else time.time()
    idx, _ = dev.wait_for(ANY_STEADY, 60, since, raise_on_timeout=False)
    ctx.require(idx is not None, "reached a steady rover/base state within 60 s of reset")
    ctx.metric("boot_to_steady_s", round(dev.lines[idx].t - t0, 1))

    boot = dev.lines_since(since)[: idx - since + 1]
    banner = [l for l in boot if BANNER_PATTERN.match(l)]
    if not banner and dev.events.port_reopens > reopens:
        # The Torch drops off USB for ~1.5 s when RTS resets it: the start of the boot output is lost
        ctx.note("boot banner not seen: the USB serial port reopened during the boot")
    else:
        ctx.check(bool(banner), "boot banner printed")
    ctx.check(any(re.search(r"(?i)gnss \w+ online|GNSS .*online", l) for l in boot), "GNSS reported online")
    resets = sum(1 for l in boot if REBOOT_PATTERN.search(l)) or sum(1 for l in boot if APP_BOOT_PATTERN.search(l))
    ctx.check(resets == 1, f"exactly one reset during boot ({resets})")

    problems = []
    for line in boot:
        if any(re.search(a, line) for a in BOOT_ALLOW):
            continue
        for rx, why in BOOT_PROBLEMS:
            if re.search(rx, line):
                problems.append(f"{why}: {line.strip()}")
                break
    for p in problems:
        ctx.note(p)
    ctx.check(not problems, f"no error/failure lines in the boot log ({len(problems)} found)")

    # Record the I2C devices: a golden list per product is built up from these
    i2c = [l.strip() for l in boot if re.match(r"\s+0x[0-9A-Fa-f]{2} - ", l)]
    ctx.metric("i2c", "; ".join(i2c))
    unknown = [l for l in i2c if l.endswith("- Unknown")]
    if unknown:
        ctx.note(f"unknown I2C device(s): {unknown}")


# =====================================================================================
# Command line interface
# =====================================================================================


@test("Q-CLI-01", "CLI rejects malformed commands and keeps working")
def cli_errors(ctx):
    dev = ctx.dev
    dev.enter_cli()

    def raw(line, expect):
        since = dev.mark()
        dev.write(line + "\r")
        idx, m = dev.wait_for(r"^\$" + expect + r",.*\*[0-9A-F]{2}", 5, since, raise_on_timeout=False)
        return dev.lines[idx].text if idx is not None else None

    cases = [
        ("bad checksum", "$SPGET,elvMask*00", "SP", "Bad command structure or checksum"),
        ("no checksum", "$SPGET,elvMask", "SP", "Bad command structure or checksum"),
        ("unknown command", frame("SPFOO,elvMask"), "SPFOO", "Unknown command"),
        ("SPGET no setting", frame("SPGET"), "SPGET", "Incorrect number of arguments"),
        ("SPGET unknown setting", frame("SPGET,noSuchSetting"), "SPGET", "Unknown setting"),
        ("SPSET missing value", frame("SPSET,elvMask"), "SPSET", "Incorrect number of arguments"),
        ("SPSET unknown setting", frame("SPSET,noSuchSetting,1"), "SPSET", "Unknown setting"),
        ("unclosed quote", frame('SPSET,profileName,"abc'), "SP(SET)?", "Unclosed quote"),
        ("bad setState", frame("SPSET,setState,99"), "SPSET", "Unknown or unsupported state"),
        ("bad usbSerialBaud", frame("SPSET,usbSerialBaud,12345"), "SPSET", "Must be 115200 or 921600"),
    ]
    for name, line, expect, text in cases:
        resp = raw(line, expect)
        ctx.check(resp is not None and "ERROR" in resp and text in resp, f"{name}: {resp!r}")

    # F-002: no reply at all over USB. Harmless to trigger: it only costs the wait.
    resp = raw(frame("SPEXE,NOSUCHCOMMAND"), "SPEXE")
    ctx.check(resp is not None and "Unknown command" in resp,
              f"SPEXE unknown: {resp!r}" + ("" if resp else " (F-002: no reply over USB)"))

    ok = dev.command("SPCMD")
    ctx.check(ok.is_ok and ok.checksum_ok, "SPCMD still answers OK afterwards")
    ctx.check(dev.get("usbSerialBaud") in ("115200", "921600"), "usbSerialBaud unchanged after rejected value")


@test("Q-CLI-02", "LIST is complete and well formed")
def cli_list(ctx):
    dev = ctx.dev
    # Start a fresh command mode session: the first LIST of a session is the one most likely to
    # lose the command sent straight after it (F-019). It is a race, so try a few sessions.
    lost = 0
    for _ in range(3):
        dev.exit_cli()
        s = dev.list_settings()
        dropped = len(dev.events.dropped)
        dev.command("SPCMD")
        lost += len(dev.events.dropped) - dropped
    ctx.check(lost == 0, f"a command sent straight after LIST is answered the first time (F-019: {lost} of 3 lost)")
    ctx.metric("settings", len(s))
    ctx.check(dev.last_list_announced == dev.last_list_rows,
              f"announced row count {dev.last_list_announced} == rows sent {dev.last_list_rows}")
    ctx.check(dev.last_list_bad_checksums == 0, f"no bad checksums ({dev.last_list_bad_checksums})")
    ctx.check(len(s) == dev.last_list_rows - 1, "no duplicate setting names")

    bad = []
    for name, (typ, val) in s.items():
        problem = check_type(typ, val)
        if problem:
            bad.append(f"{name} ({typ}) = {val!r}: {problem}")
    for b in bad[:20]:
        ctx.note(b)
    ctx.check(not bad, f"every value matches its type ({len(bad)} bad)")


INT_RANGES = {
    "uint8_t": (0, 255), "int8_t": (-128, 127), "uint16_t": (0, 65535), "int16_t": (-32768, 32767),
    "uint32_t": (0, 2**32 - 1), "int32_t": (-(2**31), 2**31 - 1), "int": (-(2**31), 2**31 - 1),
    "uint64_t": (0, 2**64 - 1), "int64_t": (-(2**63), 2**63 - 1),
}


def check_type(typ, val):
    if typ == "bool":
        return None if val in ("true", "false") else "not true/false"
    if typ in INT_RANGES:
        try:
            v = int(val)
        except ValueError:
            return "not an integer"
        lo, hi = INT_RANGES[typ]
        return None if lo <= v <= hi else "out of range"
    if typ in ("float", "double"):
        try:
            v = float(val)
        except ValueError:
            return "not a number"
        return None if math.isfinite(v) else "not finite"
    m = re.match(r"char\[(\d+)\]", typ)
    if m:
        return None if len(val) <= int(m.group(1)) else f"longer than {m.group(1)}"
    return None  # other types (enums, arrays) aren't checked here


# Pseudo-settings whose GET does something (menuCommands.ino getSettingValue())
SIDE_EFFECT_GETS = {
    "espNewFirmwareVersion": "GET starts an online firmware check, answers OK and leaves command mode",
}
# Live readings: LIST and GET a moment apart may differ
LIVE_VALUES = {"batteryLevelPercent", "batteryVoltage", "batteryChargingPercentPerHour", "tiltState", "tiltAngle",
               "tiltCompensating", "loggingState"}


@test("Q-CLI-03", "GET matches LIST for every setting")
def cli_get_matches_list(ctx):
    dev = ctx.dev
    s = dev.list_settings()  # fresh: earlier tests may have changed values
    mismatch, errors = [], []
    for name, (typ, val) in s.items():
        if val == "********":
            continue
        if name in SIDE_EFFECT_GETS:
            ctx.note(f"not reading {name}: {SIDE_EFFECT_GETS[name]}")
            continue
        try:
            got = dev.get(name)
        except DeviceCrashed:
            raise  # the unit is down: stop here, the runner recovers it
        except Exception as e:
            errors.append(f"{name}: {e}")
            continue
        if not same_value(typ, val, got) and name not in LIVE_VALUES:
            mismatch.append(f"{name} ({typ}): LIST={val!r} GET={got!r}")
    for m in (mismatch + errors)[:25]:
        ctx.note(m)
    ctx.metric("checked", len(s))
    ctx.check(not errors, f"GET works for every LIST setting ({len(errors)} errors)")
    ctx.check(not mismatch, f"GET value equals LIST value ({len(mismatch)} mismatches)")


def same_value(typ, a, b):
    if a == b:
        return True
    if typ in ("float", "double"):
        try:
            fa, fb = float(a), float(b)
        except ValueError:
            return False
        # LIST and GET may print different numbers of decimals
        decimals = min(len(a.split(".")[1]) if "." in a else 0, len(b.split(".")[1]) if "." in b else 0)
        return abs(fa - fb) <= 0.51 * 10 ** (-decimals) + 1e-12
    return False


# =====================================================================================
# Settings
# =====================================================================================

# One setting of each type that is harmless to change; (name, new value)
ROUNDTRIP = [
    ("observationSeconds", "73"),                # int
    ("observationPositionAccuracy", "4.25"),     # float
    ("ntripClientTransmitGGA", None),            # bool: flipped
    ("ntripClientMountPoint", "hwtest_MP-1"),    # char[]
    ("measurementRateMs", None),                 # uint16_t: picked from allowed values below
]


@test("Q-CLI-04", "$SPEXE,EXIT over USB leaves the menus, so the change applies without another key")
def cli_exit_applies(ctx):
    """F-035: after $SPEXE,EXIT the unit sat in the main menu, with the main loop stopped, until a further x."""
    dev = ctx.dev
    start = dev.get("setState")
    if start != "0":
        dev.set_state(0)
        ctx.require(wait_state(ctx, ROVER_STEADY, 90, dev.mark()) is not None or dev.get("setState") == "0", "rover")
    ctx.set_temp("fixedBase", 1)
    dev.command("SPSET,setState,1")
    since = dev.mark()
    # Exit the way a program would: only the EXIT command, no menu key afterwards
    dev.write(frame("SPEXE,EXIT") + "\r")
    dev.in_cli = dev.in_menu = False
    t = wait_state(ctx, r"--> STATE_BASE_NOT_STARTED\b", 15, since)
    menu = [l for l in dev.lines_since(since) if l.startswith("Menu: Main")]
    ctx.check(t is not None, f"the mode change starts without a menu key ({t:.1f} s)" if t is not None
              else "the mode change starts without a menu key (waited 15 s)")
    ctx.check(not menu, "the main menu isn't shown again after EXIT")
    if t is None:
        dev.in_menu = True  # Still in the menu: let exit_cli() leave it
        dev.exit_cli()
    since = dev.mark()
    dev.set_state(0)
    wait_state(ctx, ROVER_STEADY, 120, since)


@test("Q-SET-01", "Settings round trip and persist across a reboot")
def settings_roundtrip(ctx):
    dev = ctx.dev
    names = ctx.caps["settings"]
    plan = []
    for name, value in ROUNDTRIP:
        if name not in names:
            continue
        orig = dev.get(name)
        if value is None:
            if names[name][0] == "bool":
                value = "0" if orig == "true" else "1"
            elif name == "measurementRateMs":
                # With tilt compensation on, the unit refuses rates slower than 5Hz
                if "enableTiltCompensation" in names and dev.get("enableTiltCompensation") == "true":
                    value = "100" if orig != "100" else "200"
                else:
                    value = "500" if orig != "500" else "1000"
        ctx.restore.setdefault(name, orig)
        plan.append((name, names[name][0], value))
    ctx.require(len(plan) >= 3, f"found test settings on this platform ({len(plan)})")
    orig_gsv = dev.get("ubxMessageRate_NMEA_GSV") if "ubxMessageRate_NMEA_GSV" in names else None

    def expect(typ, value):
        if typ == "bool":
            return "true" if value == "1" else "false"
        return value

    for name, typ, value in plan:
        dev.set(name, value)
        ctx.check(same_value(typ, expect(typ, value), dev.get(name)), f"{name} reads back {value}")

    changed, count = dev.changed_settings()
    for name, typ, value in plan:
        ctx.check(name in changed, f"{name} listed in changedSettings")
    ctx.check(count == len(changed), f"changedSettings count {count} matches rows {len(changed)}")

    dev.exe("SAVE")
    dev.reboot()
    ctx.expected_reboots += 1
    for name, typ, value in plan:
        ctx.check(same_value(typ, expect(typ, value), dev.get(name)), f"{name} = {value} after reboot")

    # A ZED receiver rescales the GSV rate to 1Hz output whenever the measurement rate changes. Put the rate
    # back and let it reach the receiver first, so the restore below sets the original GSV rate last.
    gsv = "ubxMessageRate_NMEA_GSV"
    if "measurementRateMs" in ctx.restore and gsv in names:
        ctx.restore[gsv] = orig_gsv
        dev.set("measurementRateMs", ctx.restore["measurementRateMs"])
        dev.wait_config_done()
    # ctx.restore puts the originals back and saves


@test("Q-SET-02", "Rejected values leave the setting unchanged")
def settings_reject(ctx):
    dev = ctx.dev
    cases = [("usbSerialBaud", "9600"), ("usbSerialBaud", "abc")]
    names = ctx.caps["settings"]
    if "dataPortBaud" in names:
        cases += [("dataPortBaud", "1"), ("dataPortBaud", "99999999"), ("dataPortBaud", "115200x")]
    if "radioPortBaud" in names:
        cases += [("radioPortBaud", "0")]
    for name, value in cases:
        before = dev.get(name)
        r = dev.try_set(name, value)
        after = dev.get(name)
        ctx.check(r.is_error, f"SPSET {name}={value} rejected ({r.error_text or r.raw})")
        ctx.check(before == after, f"{name} unchanged ({before} -> {after})")


# =====================================================================================
# Modes
# =====================================================================================


@test("Q-MODE-01", "Rover -> survey-in base -> fixed base -> rover", timeout_s=400)
def mode_cycle(ctx):
    dev = ctx.dev
    have_sky = "sky" in ctx.args.have

    # Start from rover
    if dev.get("setState") != "0":
        since = dev.mark()
        dev.set_state(0)
        ctx.require(wait_state(ctx, ROVER_STEADY, 90, since) is not None, "reached rover")

    # Survey-in base. Without an antenna, the base waits in TEMP_SETTLE for accuracy.
    ctx.set_temp("fixedBase", 0)
    since = dev.mark()
    dev.set_state(1)
    t = wait_state(ctx, r"--> STATE_BASE_CONFIG_WAIT", 30, since)
    ctx.check(t is not None, "survey-in: entered BASE_CONFIG_WAIT")
    t = wait_state(ctx, BASE_SURVEY_STEADY, 120, since)
    ctx.check(t is not None, "survey-in: reached TEMP_SETTLE/SURVEY")
    if t is not None:
        ctx.metric("to_survey_s", round(t, 1))
    ctx.check(dev.get("setState") == "1", "setState reads 1 in survey-in base")
    ctx.check(dev.wait_config_done(90) is not None, "GNSS configuration completes in survey-in base")
    if have_sky:
        t = wait_state(ctx, r"--> STATE_BASE_TEMP_SURVEY_STARTED", 180, since)
        ctx.check(t is not None, "survey-in started (accuracy reached)")

    # Fixed base. The fixed coordinates already in settings are used.
    dev.set("fixedBase", 1)
    since = dev.mark()
    dev.set_state(1)
    t = wait_state(ctx, BASE_FIXED_STEADY, 120, since)
    ctx.check(t is not None, "fixed: reached BASE_FIXED_TRANSMITTING")
    if t is not None:
        ctx.metric("to_fixed_s", round(t, 1))
    _, failed = dev.wait_for(r"Failed to start fixed base", 0.1, since, raise_on_timeout=False)
    ctx.check(failed is None, "no 'Failed to start fixed base'")
    ctx.check(dev.get("setState") == "1", "setState reads 1 in fixed base")
    ctx.check(dev.get("gnssConfigPending") == "0" or dev.wait_config_done(60) is not None,
              "GNSS configuration completes in fixed base")

    # Back to rover
    since = dev.mark()
    dev.set_state(0)
    t = wait_state(ctx, ROVER_STEADY, 120, since)
    ctx.check(t is not None, "rover: reached ROVER_NO_FIX/FIX")
    if t is not None:
        ctx.metric("to_rover_s", round(t, 1))
    ctx.check(dev.get("setState") == "0", "setState reads 0 in rover")
    ctx.check(dev.wait_config_done(90) is not None, "GNSS configuration completes in rover")


@test("Q-MODE-02", "Mode survives a reboot", timeout_s=400)
def mode_persist(ctx):
    dev = ctx.dev
    ctx.set_temp("fixedBase", 1)
    since = dev.mark()
    dev.set_state(1)
    ctx.require(wait_state(ctx, BASE_FIXED_STEADY, 120, since) is not None, "reached fixed base")

    since = hard_reboot(ctx)
    t = wait_state(ctx, BASE_FIXED_STEADY, 120, since)
    ctx.check(t is not None, "boots back into fixed base")

    since = dev.mark()
    dev.set_state(0)
    ctx.require(wait_state(ctx, ROVER_STEADY, 120, since) is not None, "back to rover")
    since = hard_reboot(ctx)
    ctx.check(wait_state(ctx, ROVER_STEADY, 90, since) is not None, "boots back into rover")


@test("Q-GNSS-01", "GNSS updates keep arriving in rover")
def gnss_alive(ctx):
    dev = ctx.dev
    if dev.get("setState") != "0":
        since = dev.mark()
        dev.set_state(0)
        ctx.require(wait_state(ctx, ROVER_STEADY, 120, since) is not None, "reached rover")
    dev.exit_cli()
    since = dev.mark()
    time.sleep(12)
    acc = [l for l in dev.lines_since(since) if l.startswith("Rover Accuracy")]
    ctx.metric("rover_accuracy_lines_12s", len(acc))
    ctx.check(len(acc) >= 5, f"at least 5 'Rover Accuracy' reports in 12 s ({len(acc)})")
    if acc:
        ctx.note(acc[-1])


@test("Q-SKY-01", "Rover gets a 3D fix", needs="sky")
def sky_fix(ctx):
    dev = ctx.dev
    since = dev.mark()
    if dev.get("setState") != "0":
        dev.set_state(0)
    dev.exit_cli()
    # PPP: the LG290P reports HAS/B2b convergence instead of 3D Fix
    idx, m = dev.wait_for(r"SIV: (\d+) GNSS State: (3D Fix|RTK|DGPS|PPP)", 180, since, raise_on_timeout=False)
    ctx.require(idx is not None, "fix within 180 s")
    ctx.metric("ttff_s", round(dev.lines[idx].t - (dev.lines[since].t if since < len(dev.lines) else time.time()), 1))
    ctx.check(int(m.group(1)) >= 6, f"SIV >= 6 ({m.group(1)})")


# =====================================================================================
# Storage and display
# =====================================================================================


@test("Q-LOG-01", "microSD logging", requires=lambda c: None if c.get("has_logging") else "no logging on this product")
def logging_sd(ctx):
    dev = ctx.dev
    state = dev.get("loggingState")
    ctx.metric("loggingState", state)
    # LoggingState (settings.h): 0 no SD, 1 SD but not logging, 2 default, 3 PPP, 4 custom, 5 unknown type
    if state == "0":
        ctx.skip("no microSD card (loggingState=0)")
    ctx.set_temp("enableLogging", 1)
    dev.exit_cli()
    time.sleep(5)
    state = dev.get("loggingState")
    ctx.check(state not in ("0", "1"), f"logging active (loggingState={state})")


# =====================================================================================
# Run-wide checks (keep last)
# =====================================================================================


@test("Q-HEAP-01", "Heap stayed healthy during the run")
def heap_health(ctx):
    heap = ctx.dev.events.heap
    if len(heap) < 3:
        ctx.skip("no heap reports in the log (enableHeapReport)")
    lowest = min(h[2] for h in heap)
    largest_min = min(h[3] for h in heap)
    ctx.metric("heap_lowest_point", lowest)
    ctx.metric("free_heap_first_last", [heap[0][1], heap[-1][1]])
    # Once started, the WiFi driver (also used by ESP-NOW) keeps about 35 KB of internal RAM, and its buffers
    # take more while data flows (FINDINGS.md F-018)
    radio = any(re.search(r"ESP-NOW online|WiFi: Station online|Soft AP\w* online", l) for l in ctx.dev.lines_since(0))
    limit = 20000 if radio else 40000
    ctx.metric("heap_limit", limit)
    ctx.check(lowest > limit, f"heap low point {lowest} > {limit} bytes"
              + (" (WiFi or ESP-NOW was running)" if radio else ""))
    ctx.check(largest_min > 20000, f"largest free block never below 20000 ({largest_min})")
