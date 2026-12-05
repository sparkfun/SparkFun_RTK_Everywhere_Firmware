######################################################################################
#
# tests_hardware.py
#
# Product hardware: tilt sensor, LoRa radio, e-paper display frames, Ethernet and NTP
# mode, battery and charger. Each test skips on a product without the part.
#
# Display golden frames live in golden/display/<product>/<scenario>.txt. A scenario
# without a golden frame is recorded as the new golden frame and reported as a note:
# look at it (the frame is ASCII art) before committing it.
#
######################################################################################

import os
import re
import socket
import struct
import time

from rtk_device import CommandError, DeviceTimeout, frame
from testlib import test
from tests_quick import ROVER_STEADY, wait_state

HERE = os.path.dirname(os.path.abspath(__file__))
GOLDEN_DIR = os.path.join(HERE, "golden", "display")


def get_or_none(dev, name):
    """$SPGET value, or None when the setting doesn't exist on this build or product."""
    try:
        return dev.get(name)
    except CommandError:
        return None


def menu_capture(dev, keys, done_pattern, timeout=10.0):
    """Open the main menu, send each key in turn and return the lines printed until done_pattern
    shows after the last key. Backs out to the main menu and leaves the menus."""
    dev.exit_cli()
    dev.enter_menu()
    since = dev.mark()
    for key in keys:
        mark = dev.mark()
        dev.write(key + "\r")
        dev.wait_for(r"^x\) Exit|^Menu:", timeout, mark, raise_on_timeout=False)
        time.sleep(0.3)
    dev.wait_for(done_pattern, timeout, since, raise_on_timeout=False)
    dev.quiet_for(0.5, 5)
    lines = dev.lines_since(since)
    for _ in keys:
        dev.write("x\r")
        time.sleep(0.3)
    dev.wait_for(r"^Menu: Main", 5.0, since, raise_on_timeout=False)
    dev.in_menu = True
    dev.exit_cli()
    return lines


# =====================================================================================
# Tilt
# =====================================================================================

TILT_STATES = {0: "NOT_PRESENT", 1: "DISABLED", 2: "OFFLINE", 3: "STARTED", 4: "INITIALIZED", 5: "CORRECTING",
               6: "REQUEST_STOP"}


@test("Q-TILT-01", "Tilt sensor online", timeout_s=120)
def tilt_online(ctx):
    dev = ctx.dev
    state = get_or_none(dev, "tiltState")
    if state is None or state == "0":
        ctx.skip("no tilt sensor (tiltState 0 or not available)")
    since = dev.mark()
    ctx.set_temp("enableTiltCompensation", 1)
    dev.exit_cli()
    # Configured is STARTED (3). It moves on to INITIALIZED/CORRECTING only with an RTK fix and pole motion.
    deadline = time.time() + 60
    while time.time() < deadline:
        state = int(dev.get("tiltState"))
        if state >= 3:
            break
        dev.exit_cli()
        time.sleep(3)
    ctx.metric("tiltState", f"{state} {TILT_STATES.get(state, '?')}")
    ctx.check(state >= 3, f"tilt sensor configured within 60 s (tiltState {state} {TILT_STATES.get(state, '?')})")
    failed = [l for l in dev.lines_since(since) if "Tilt sensor failed" in l]
    ctx.check(not failed, "no 'Tilt sensor failed to configure'")
    lines = menu_capture(dev, ["t"], r"^x\) Exit")
    fw = next((l.split(":", 1)[1].strip() for l in lines if l.startswith("IMU firmware:")), None)
    ctx.metric("imu_firmware", fw)
    ctx.check(fw is not None, f"Instrument Setup menu shows the IMU firmware ({fw})")



def tilt_ready(ctx):
    """Skip unless a tilt sensor is online; enable tilt compensation for the test."""
    state = get_or_none(ctx.dev, "tiltState")
    if state is None or state == "0":
        ctx.skip("no tilt sensor (tiltState 0 or not available)")
    ctx.set_temp("enableTiltCompensation", 1)
    ctx.set_temp("measurementRateMs", 200)


@test("Q-TILT-02", "Tilt compensation on: the CLI refuses a measurement rate slower than 5Hz", timeout_s=120)
def tilt_rate_refused(ctx):
    dev = ctx.dev
    tilt_ready(ctx)
    for name, value in (("measurementRateMs", 1000), ("measurementRateMs", 250), ("measurementRateHz", 1),
                        ("measurementRateSec", 1)):
        r = dev.try_set(name, value)
        ctx.check(r.is_error and "Tilt compensation" in r.raw, f"{name} {value} refused ({r.raw})")
    ctx.check(dev.get("measurementRateMs") == "200", "measurementRateMs stays 200")
    r = dev.try_set("measurementRateMs", 100)
    ctx.check(r.is_ok, f"10Hz still allowed ({r.raw})")


@test("Q-TILT-03", "Tilt: back in rover after a fixed base, the receiver is confirmed at 5Hz", needs="sky",
      timeout_s=600)
def tilt_rate_after_base(ctx):
    from tests_modes import BASE_FIXED_STEADY, save_fixed_coordinates, to_rover
    dev = ctx.dev
    if ctx.caps.get("gnss") in ("UM980", "mosaic-X5"):
        ctx.skip(f"the {ctx.caps['gnss']} feeds the tilt sensor at a fixed 5Hz; base mode doesn't change it")
    tilt_ready(ctx)
    save_fixed_coordinates(ctx)
    to_rover(ctx)
    since = dev.mark()
    dev.set_state(4)  # Base assist: fixed base at the current position (the receiver runs at 1Hz)
    ctx.require(wait_state(ctx, BASE_FIXED_STEADY, 180, since) is not None, "fixed base transmitting")
    time.sleep(10)
    since = dev.mark()
    to_rover(ctx)
    time.sleep(15)
    lines = dev.lines_since(since)
    fixed = [l for l in lines if re.search(r"GNSS measurement rate was \d+ ms.*setting 200 ms", l)]
    ctx.note(" | ".join(fixed)[:200])
    ctx.check(fixed, "rover start found the receiver at the base rate and set 200 ms")
    # Reboot: the receiver is read again and is already at 200 ms
    since = dev.reboot()
    ctx.expected_reboots += 1
    dev.wait_for(ROVER_STEADY, 120, since, raise_on_timeout=False)
    time.sleep(10)
    again = [l for l in dev.lines_since(since) if "GNSS measurement rate was" in l]
    ctx.check(not again, f"after a reboot the receiver is already at 200 ms ({again[:1]})")


# =====================================================================================
# LoRa
# =====================================================================================


@test("Q-LORA-01", "LoRa radio online", timeout_s=120)
def lora_online(ctx):
    dev = ctx.dev
    lines = menu_capture(dev, ["r"], r"^x\) Exit")
    fw_line = next((l for l in lines if l.startswith("LoRa firmware:")), None)
    if fw_line is None:
        ctx.skip("no LoRa radio (the Radios menu has no LoRa firmware line)")
    fw = fw_line.split(":", 1)[1].strip()
    ctx.metric("lora_firmware", fw)
    ctx.require(fw != "Unknown", f"LoRa firmware version read ({fw})")
    expected = ctx.config.get("lora_firmware")
    if expected:
        ctx.check(fw == expected, f"LoRa firmware is {expected} ({fw})")

    # Enable the radio and let it configure
    since = dev.mark()
    ctx.set_temp("enableLora", 1)
    dev.exit_cli()
    time.sleep(20)
    errors = [l for l in dev.lines_since(since) if re.search(r"LoRa (Error|radio failed)", l)]
    ctx.check(not errors, f"no LoRa errors with the radio enabled ({'; '.join(errors[:2])})")


# =====================================================================================
# Display
# =====================================================================================


def display_command(dev, arg, timeout=5.0):
    """$SPEXE,DISPLAYTEST,<arg>. Returns (ok, lines). OK leaves the menus; LIST and errors don't."""
    dev.enter_cli()
    since = dev.mark()
    dev.write(frame(f"SPEXE,DISPLAYTEST,{arg}") + "\r")
    if arg == "LIST":
        dev.quiet_for(0.5, timeout)
        return True, dev.lines_since(since)
    idx, m = dev.wait_for(r"\$SPEXE,DISPLAYTEST,OK|DISPLAYTEST: (only supported|scenario must be)", timeout, since,
                          raise_on_timeout=False)
    ok = m is not None and m.group(0).startswith("$")
    if ok:
        dev.in_cli = dev.in_menu = False
    return ok, dev.lines_since(since)


def read_dump(dev, since, timeout=20.0):
    """The 88 rows of 184 '#'/'.' between DUMP BEGIN and DUMP END."""
    idx, _ = dev.wait_for(r"^DUMP BEGIN", timeout, since, raise_on_timeout=False)
    if idx is None:
        return None
    end, _ = dev.wait_for(r"^DUMP END", 10.0, idx, raise_on_timeout=False)
    if end is None:
        return None
    return [l.text for l in dev.lines[idx + 1:end]]


@test("Q-DISP-01", "Display golden frames (184x88 e-paper)", timeout_s=900)
def display_frames(ctx):
    dev = ctx.dev
    ok, lines = display_command(dev, "LIST")
    scenarios = [(int(m.group(1)), m.group(2).strip()) for l in lines for m in [re.match(r"^\s*(\d+): (.+)$", l)] if m]
    ok, lines = display_command(dev, "1")
    if not ok:
        reason = next((l for l in lines if "DISPLAYTEST:" in l), "no reply")
        ctx.skip(f"no 184x88 e-paper display ({reason})")
    ctx.require(len(scenarios) > 0, f"DISPLAYTEST,LIST names the scenarios ({len(scenarios)})")
    product = re.sub(r"[^A-Za-z0-9]+", "_", ctx.caps.get("product", "unknown"))
    folder = os.path.join(GOLDEN_DIR, product)
    os.makedirs(folder, exist_ok=True)
    only = ctx.config.get("display_scenarios")  # optional list of scenario numbers
    matched, recorded, differed, missing = 0, [], [], []
    try:
        for number, name in scenarios:
            if only and number not in only:
                continue
            ok, _ = display_command(dev, str(number))
            if not ok:
                missing.append(f"{number} (no OK)")
                continue
            time.sleep(1.5)  # let the scenario draw
            since = dev.mark()
            ok, _ = display_command(dev, "DUMP")
            rows = read_dump(dev, since) if ok else None
            if rows is None:
                missing.append(f"{number} {name}")  # strip tests and font-only screens aren't captured
                continue
            if len(rows) != 88 or any(len(r) != 184 for r in rows):
                differed.append(f"{number} {name} (bad size {len(rows)} rows)")
                continue
            path = os.path.join(folder, f"{number:02d}.txt")
            text = "\n".join(rows) + "\n"
            if not os.path.exists(path):
                with open(path, "w", encoding="ascii", newline="\n") as f:
                    f.write(f"# {name}\n" + text)
                recorded.append(f"{number} {name}")
                continue
            with open(path, encoding="ascii") as f:
                # Only the first line is the "# name" header: pixel rows use '#' for black and can start with it
                golden = [l.rstrip("\n") for l in f][1:]
            # Rows 17-18 are the heartbeat line, which grows every 10 s (epPaintHeartbeat): not compared
            diff = sum(a != b for y, (ga, ra) in enumerate(zip(golden, rows)) if y not in (17, 18)
                       for a, b in zip(ga, ra))
            if diff == 0:
                matched += 1
            else:
                differed.append(f"{number} {name} ({diff} pixels)")
                actual = os.path.join(HERE, "results", f"display_{product}_{number:02d}_actual.txt")
                with open(actual, "w", encoding="ascii", newline="\n") as f:
                    f.write(f"# {name}\n" + text)
    finally:
        display_command(dev, "0")
    ctx.metric("matched", matched)
    if recorded:
        ctx.note(f"recorded new golden frames in {folder} (review them): {'; '.join(recorded)}")
    if missing:
        ctx.note(f"no dump for: {'; '.join(missing)}")
    ctx.check(not differed, f"frames match the golden frames ({'; '.join(differed) or f'{matched} matched'})")


# =====================================================================================
# Ethernet and NTP (EVK)
# =====================================================================================


def ntp_query(host, timeout=5.0):
    """One SNTP request. Returns (stratum, server time as Unix seconds)."""
    packet = b"\x23" + 47 * b"\0"  # LI 0, version 4, client mode
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.settimeout(timeout)
        s.sendto(packet, (host, 123))
        data, _ = s.recvfrom(512)
    stratum = data[1]
    secs, frac = struct.unpack("!II", data[40:48])
    return stratum, secs - 2208988800 + frac / 2**32


# NTP needs GNSS time: without an antenna the server never answers, so the test needs sky too
@test("Q-ETH-01", "Ethernet online and NTP mode serves time", needs="sky_ethernet", timeout_s=300,
      requires=lambda c: None if c.get("has_ethernet") else "no Ethernet on this product")
def ethernet_ntp(ctx):
    dev = ctx.dev
    lines = menu_capture(dev, ["s"], r"^x\) Exit")
    status = next((l for l in lines if l.startswith("Ethernet:")), "")
    ip = next((m.group(1) for l in lines for m in [re.search(r"IPv4 Address: ([0-9.]+)", l)] if m), None)
    ctx.note(status)
    ctx.require("Online" in status and ip, f"Ethernet online with an address ({status}, {ip})")
    ctx.metric("ip", ip)

    since = dev.mark()
    try:
        dev.set_state(2)
        ctx.check(wait_state(ctx, r"--> STATE_NTPSERVER_", 60, since) is not None, "entered NTP mode")
        reply, deadline = None, time.time() + 120
        while time.time() < deadline and reply is None:
            try:
                reply = ntp_query(ip)
            except OSError:
                time.sleep(5)
        ctx.require(reply is not None, "NTP server answers within 120 s")
        stratum, server_time = reply
        offset = server_time - time.time()
        ctx.metric("stratum", stratum)
        ctx.metric("offset_s", round(offset, 3))
        ctx.check(stratum == 1, f"stratum 1 (GNSS time) ({stratum})")
        # 0.5 s catches a whole-second error (F-069) on a computer kept in step by Windows time
        ctx.check(abs(offset) < 0.5, f"time within 0.5 s of this computer ({offset:+.3f} s)")
    finally:
        if dev.get("setState") != "0":
            mark = dev.mark()
            dev.set_state(0)
            wait_state(ctx, ROVER_STEADY, 90, mark)


# =====================================================================================
# Battery and charger
# =====================================================================================

BATT_LINE = re.compile(r"^Batt \((\d+)%\): Voltage: ([\d.]+)V (Disc|C)harging: (-?[\d.]+)%/hr")


@test("Q-PWR-01", "Battery and charger readings", timeout_s=120)
def battery(ctx):
    dev = ctx.dev
    lines = menu_capture(dev, ["s"], r"^x\) Exit")
    gauge = next((l for l in lines if l.startswith("Fuel Gauge:")), None)
    if gauge is None:
        ctx.skip("no fuel gauge on this product")
    ctx.note(gauge)
    ctx.require("Online" in gauge, f"fuel gauge online ({gauge})")

    percent = int(dev.get("batteryLevelPercent"))
    volts = float(dev.get("batteryVoltage"))
    rate = float(dev.get("batteryChargingPercentPerHour") or 0)
    ctx.metric("percent", percent)
    ctx.metric("voltage", volts)
    ctx.metric("percent_per_hour", rate)
    ctx.check(0 <= percent <= 100, f"level 0-100% ({percent})")
    # One cell (3.0-4.35 V) or two cells in series (6.0-8.7 V)
    ctx.check(3.0 <= volts <= 4.35 or 6.0 <= volts <= 8.7, f"voltage fits a 1S or 2S pack ({volts:.2f} V)")
    ctx.check(-100 <= rate <= 100, f"charge rate plausible ({rate} %/hr)")

    # The periodic line (every 5 s outside the menus) agrees with the GET
    since = dev.mark()
    dev.exit_cli()
    idx, m = dev.wait_for(BATT_LINE, 15, since, raise_on_timeout=False)
    if idx is None:
        ctx.note("no periodic Batt line in 15 s (battery messages may be turned off)")
    else:
        ctx.check(abs(int(m.group(1)) - percent) <= 2 and abs(float(m.group(2)) - volts) < 0.2,
                  f"periodic line agrees with GET ({m.group(0)})")

    # Charger STAT on the Facet FP: the debug hardware configuration (System, h, c)
    cfg = menu_capture(dev, ["s", "h", "c"], r"^(Charger STAT|USB power detect):")
    stat = next((l for l in cfg if l.startswith("Charger STAT:")), None)
    usb = next((l for l in cfg if l.startswith("USB power detect:")), None)
    if stat:
        ctx.metric("charger_stat", stat)
        ctx.check("Fault" not in stat, f"charger STAT not faulted ({stat})")
    elif usb:
        ctx.metric("usb_power", usb)
    faults = [l for l in dev.lines_since(0) if l.startswith("Charger fault:")]
    ctx.check(not faults, f"no charger fault reported ({'; '.join(faults[:1])})")
