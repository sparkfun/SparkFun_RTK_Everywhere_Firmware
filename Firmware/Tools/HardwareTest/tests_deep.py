######################################################################################
#
# tests_deep.py
#
# The deep suite: run once (or after big changes) to hunt for bugs. Slower, more
# aggressive, and some tests are expected to find things. See TEST_PLAN.md.
#
######################################################################################

import random
import time

from rtk_device import CommandError, frame
from testlib import test
from tests_quick import ANY_STEADY, BASE_FIXED_STEADY, ROVER_STEADY, wait_state


@test("D-CLI-01", "Overlong and odd command lines", suite="deep")
def cli_overlong(ctx):
    """cmdBuffer is 200 bytes; the input routine returns OVERFLOW at the limit and the rest of
    the line arrives as a new command. Check the unit survives and answers afterwards."""
    dev = ctx.dev
    ctx.restore.setdefault("profileName", dev.get("profileName"))
    dev.enter_cli()
    for length in (150, 199, 200, 201, 260, 400):
        since = dev.mark()
        dev.write(frame("SPSET,profileName," + "A" * length) + "\r")
        time.sleep(1.0)
        resp = [l for l in dev.lines_since(since) if l.startswith("$SP")]
        ctx.note(f"len {length}: {resp[:3]}")
        ctx.check(len(resp) == 1, f"len {length}: exactly one reply ({len(resp)})")
        if resp:
            from rtk_device import RESPONSE_PATTERN, nmea_checksum
            m = RESPONSE_PATTERN.match(resp[0])
            ctx.check(m is not None and nmea_checksum(f"{m.group(1)},{m.group(2)}") == int(m.group(3), 16)
                      and resp[0].count("$") == 1, f"len {length}: reply is one well-formed sentence")
        ok = dev.command("SPCMD")
        ctx.check(ok.is_ok, f"still answers after a {length}-character value")
    # The value must not have been stored longer than char[50]
    name = dev.get("profileName")
    ctx.check(len(name) <= 50, f"profileName length {len(name)} <= 50")
    ctx.note(f"profileName now {name!r}")


@test("D-CLI-02", "Quotes, commas and escapes in string settings", suite="deep")
def cli_quotes(ctx):
    """Known: commandSendExecuteListResponse() builds escapedSettingValue but prints settingValue,
    so a value containing a quote is not escaped in LIST (menuCommands.ino ~977)."""
    dev = ctx.dev
    orig = dev.get("ntripClientMountPoint")
    ctx.restore.setdefault("ntripClientMountPoint", orig)
    cases = [
        ('"a,b"', "a,b"),
        ('"he said \\"hi\\""', 'he said "hi"'),
        ('"back\\\\slash"', "back\\slash"),
        ('"  spaces  "', "  spaces  "),
        ('""', ""),
    ]
    for sent, expected in cases:
        r = dev.try_set("ntripClientMountPoint", sent)
        got = dev.get("ntripClientMountPoint")
        ctx.check(got == expected, f"SET {sent} -> GET {got!r} (expected {expected!r}; set reply {r.raw})")
        # LIST must round-trip too
        s = dev.list_settings()
        listed = s.get("ntripClientMountPoint", ("", None))[1]
        ctx.check(listed == expected, f"LIST shows {listed!r} for {expected!r}")
        # The raw LIST line must escape quotes the way GET does (F-004)
        raw = dev.last_list_raw.get("ntripClientMountPoint", "")
        if '"' in expected:
            ctx.check('\\"' in raw, f"LIST escapes the quotes: {raw}")


@test("D-SET-01", "Fuzz every setting with edge values", suite="deep", timeout_s=1800)
def settings_fuzz(ctx):
    """For each setting: try boundary/invalid values and check that the unit stays alive, the
    reply is well formed, and the stored value is either the new value or unchanged."""
    dev = ctx.dev
    # Settings that could cut the USB link, change the boot path, or that the run depends on
    skip = {"setState", "usbSerialBaud", "dataPortBaud", "radioPortBaud", "bluetoothRadioType",
            "enablePrintStates", "enableHeapReport", "enablePrintRoverAccuracy", "debugCLI", "echoUserInput",
            "enableGnssToUsbSerial", "profileName", "lastState", "haltOnPanic", "csvUrl"}
    read_only = {"batteryLevelPercent", "batteryVoltage", "batteryChargingPercentPerHour", "bluetoothId",
                 "deviceId", "deviceName", "gnssModuleInfo", "espFirmwareVersion", "espNewFirmwareVersion",
                 "tiltState", "loggingState"}
    if ctx.caps.get("product") == "Torch":
        # The Torch's radio shares the USB serial port: LoRa on (or a short interaction timeout) can hand
        # the port to the radio and the run loses the unit
        skip |= {"enableLora", "loraSerialInteractionTimeout"}
    s = dev.list_settings()
    findings, overlong, nan_ok, lax = [], [], [], []
    for name, (typ, val) in s.items():
        if name in skip or name in read_only or val == "********" or name.startswith("wifiNetwork") \
                or "Password" in name or "PW" in name:
            continue
        if typ == "bool":
            probes = ["2", "-1", "true", "x"]
        elif typ.startswith("char["):
            n = int(typ[5:-1])
            probes = ["X" * n, "X" * (n + 1)]
        elif typ in ("float", "double"):
            probes = ["-1", "1e30", "nan", "abc"]
        else:
            probes = ["-1", "4294967296", "abc", "0"]
        try:
            original = dev.get(name)  # GET form (LIST and GET agree, Q-CLI-03)
        except CommandError as e:
            ctx.note(f"{name}: can't read it, not fuzzed ({e})")
            continue
        for p in probes:
            try:
                r = dev.try_set(name, p)
                after = dev.get(name)
            except Exception as e:
                findings.append(f"{name}={p}: {e}")
                break
            if not r.checksum_ok:
                findings.append(f"{name}={p}: bad checksum in reply")
            accepted = not r.is_error
            if accepted and typ.startswith("char[") and len(after) > int(typ[5:-1]):
                # F-005: no terminating NUL, the read runs into the next setting
                overlong.append(f"{name}: stored {len(after)} chars in {typ}")
            if accepted and p == "nan":
                nan_ok.append(name)
            elif accepted and p in ("abc", "x"):
                lax.append(name)  # F-010: no validation; atoi/atof-style parsing
            elif accepted and typ == "bool" and p in ("2", "-1"):
                lax.append(name)
        # Put it back before moving on: leaving the menu saves settings
        from testlib import bool_to_cli
        r = dev.try_set(name, '"' + original + '"' if typ.startswith("char[") else bool_to_cli(original))
        if dev.get(name) != original:
            findings.append(f"{name}: could not restore {original!r} (now {dev.get(name)!r})")
        if dev.events.panics:
            findings.append(f"panic after {name}")
            break
    overlong = sorted(set(overlong))
    lax = sorted(set(lax))
    for f in findings + overlong:
        ctx.note(f)
    if nan_ok:
        ctx.note(f"accepted nan ({len(nan_ok)}): {', '.join(nan_ok)}")
    if lax:
        ctx.note(f"F-010 accepted non-numeric or out-of-range input ({len(lax)} settings): {', '.join(lax)}")
    ctx.metric("crash_or_protocol", len(findings))
    ctx.metric("overlong", len(overlong))
    ctx.metric("nan_accepted", len(nan_ok))
    ctx.metric("lax_parsing", len(lax))
    ctx.check(not findings, f"no crashes, bad replies or failed restores ({len(findings)})")
    ctx.check(not overlong, f"no char setting stored past its length ({len(overlong)}, F-005)")
    coords = [n for n in nan_ok if n.startswith("fixed")]
    ctx.check(not coords, f"fixed base coordinates reject nan ({len(coords)} accept it)")
    # Lax parsing (F-010) is reported, not failed: it is one design issue, not 100 bugs


@test("D-SET-02", "Setting names with an index out of range are refused", suite="deep")
def settings_bad_index(ctx):
    """F-013: suffixed settings (wifiNetwork_0SSID, ntripServerCasterHost_1, ...) must check their index."""
    dev = ctx.dev
    before = dev.list_settings()
    cases = [
        ("wifiNetwork_99SSID", '"x"'),
        ("wifiNetwork_-1SSID", '"x"'),
        ("wifiNetwork_4Password", '"x"'),  # MAX_WIFI_NETWORKS is 4
        ("ntripServerCasterHost_9", '"x"'),
        ("ntripServerCasterHost_-1", '"x"'),
        ("ntripServerCasterPort_99", "2101"),
        ("ntripServerCasterEnabled_-5", "1"),
        ("espnowPeer_99", '"01:02:03:04:05:06"'),
    ]
    for name, value in cases:
        r = dev.try_set(name, value)
        ctx.check(r.is_error, f"SPSET {name} refused ({r.error_text or r.raw})")
        r = dev.command(f"SPGET,{name}")
        ctx.check(r.is_error, f"SPGET {name} refused ({r.error_text or r.raw})")
    after = dev.list_settings()
    live = {"batteryLevelPercent", "batteryVoltage", "batteryChargingPercentPerHour", "tiltState", "loggingState"}
    changed = [n for n in before if n not in live and before[n] != after.get(n)]
    ctx.check(not changed, f"no setting changed ({changed[:5]})")


@test("D-MODE-01", "Random mode-change stress", suite="deep", timeout_s=1800)
def mode_stress(ctx):
    """Random rover / survey-in / fixed changes with random dwell times, including changes
    before the previous configuration finished. Seeded for reproducibility."""
    dev = ctx.dev
    seed = int(time.time()) & 0xFFFF
    rng = random.Random(seed)
    ctx.metric("seed", seed)
    ctx.set_temp("fixedBase", 0)
    sequence = []
    for i in range(20):
        mode = rng.choice(["rover", "survey", "fixed"])
        dwell = rng.choice([0.5, 2, 5, 15])
        sequence.append((mode, dwell))
        if mode == "rover":
            dev.set_state(0)
        else:
            dev.set("fixedBase", 1 if mode == "fixed" else 0)
            dev.set_state(1)
        time.sleep(dwell)
        if dev.events.panics:
            break
    ctx.note(f"sequence: {sequence}")
    # Settle and check it ends in the last requested mode
    last = sequence[-1][0]
    since = dev.mark()
    if last == "rover":
        dev.set_state(0)
        ok = wait_state(ctx, ROVER_STEADY, 120, since)
    elif last == "fixed":
        dev.set_state(1)
        ok = wait_state(ctx, BASE_FIXED_STEADY, 120, since)
    else:
        dev.set_state(1)
        ok = wait_state(ctx, ANY_STEADY, 120, since)
    ctx.check(ok is not None, f"settles in {last} after the sequence")
    ctx.check(dev.wait_config_done(120) is not None, "GNSS configuration completes after the sequence")
    since = dev.mark()
    dev.set_state(0)
    ctx.check(wait_state(ctx, ROVER_STEADY, 120, since) is not None, "returns to rover")


@test("D-SOAK-01", "Heap soak across mode cycles", suite="deep", timeout_s=7200)
def heap_soak(ctx):
    """Cycle rover -> fixed -> rover N times and compare the free heap in rover each time.
    A steady drop is a leak."""
    dev = ctx.dev
    cycles = int(ctx.config.get("soak_cycles", 10))
    ctx.set_temp("fixedBase", 1)
    samples = []
    for i in range(cycles):
        since = dev.mark()
        dev.set_state(1)
        if wait_state(ctx, BASE_FIXED_STEADY, 120, since) is None:
            ctx.check(False, f"cycle {i}: reached fixed base")
            break
        since = dev.mark()
        dev.set_state(0)
        if wait_state(ctx, ROVER_STEADY, 120, since) is None:
            ctx.check(False, f"cycle {i}: reached rover")
            break
        time.sleep(15)
        heap = [h for h in dev.events.heap if h[0] >= dev.lines[since].t]
        if heap:
            samples.append(heap[-1][1])
    ctx.metric("free_heap_rover", samples)
    if len(samples) >= 3:
        drop = samples[1] - samples[-1]  # skip the first: one-time allocations
        ctx.metric("heap_drop_bytes", drop)
        ctx.check(drop < 4096, f"free heap in rover dropped {drop} bytes over {len(samples) - 1} cycles")


@test("D-PANIC-01", "A panic reboots the unit and reports ESP_RST_PANIC", suite="deep", timeout_s=180)
def panic_reboots(ctx):
    """F-003: after a panic the unit must reboot on its own (not hang) and report the reason at the next
    boot. Crashes the unit on purpose with $SPEXE,PANIC, which only developer builds have."""
    dev = ctx.dev
    from rtk_device import BOOT_START_PATTERN
    try:
        halt = dev.get("haltOnPanic")
    except CommandError:
        halt = None  # Not exposed over the CLI in every build
    if halt in ("1", "true"):
        ctx.skip("haltOnPanic is on: the unit halts after a panic by design")
    dev.enter_cli()
    since = dev.mark()
    dev.write(frame("SPEXE,PANIC") + "\r")
    idx, m = dev.wait_for(r"^\$SPEXE,PANIC,(OK|ERROR)", 5, since, raise_on_timeout=False)
    if idx is not None and m.group(1) == "ERROR":
        ctx.skip("$SPEXE,PANIC not in this build (release builds leave it out)")
    ctx.require(idx is not None, "$SPEXE,PANIC answered")
    ctx.expected_reboots += 1
    dev.in_cli = dev.in_menu = False
    p_idx, _ = dev.wait_for(r"Guru Meditation|Backtrace", 10, since, raise_on_timeout=False)
    ctx.check(p_idx is not None, "the panic handler reports the crash")
    b_idx, _ = dev.wait_for(BOOT_START_PATTERN, 30, since, raise_on_timeout=False)
    ctx.expected_panics_until = dev.lines[b_idx].t if b_idx is not None else time.time()
    if b_idx is None:
        ctx.note("possible F-003: no reboot within 30 s of the panic; hardware reset")
        dev.hardware_reset()
        ctx.check(False, "reboots on its own within 30 s of the panic")
        return
    reboot_s = dev.lines[b_idx].t - dev.lines[idx].t
    ctx.metric("panic_to_boot_s", round(reboot_s, 1))
    ctx.check(True, f"reboots on its own ({reboot_s:.1f} s after the panic)")
    r_idx, m = dev.wait_for(r"Reset reason: (\w+)", 20, b_idx, raise_on_timeout=False)
    ctx.check(m is not None and m.group(1) == "ESP_RST_PANIC",
              f"the next boot reports ESP_RST_PANIC ({m.group(1) if m else 'no reset reason line'})")
    dev.wait_for_boot(b_idx)
    time.sleep(3)
    ctx.check(dev.command("SPCMD").raw.startswith("$SPCMD,OK"), "answers commands after the reboot")