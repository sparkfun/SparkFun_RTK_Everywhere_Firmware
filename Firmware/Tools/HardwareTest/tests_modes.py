######################################################################################
#
# tests_modes.py
#
# Rover, base and base caster modes, the changes between them, and changes made in the
# middle of a survey-in. Suite "modes": python hwtest.py --suite modes --have sky ...
#
# With --spp COMx (the outgoing Bluetooth SPP port Windows creates when the unit is
# paired), the tests also read what the unit sends over Bluetooth: NMEA in rover, RTCM
# in base. Without it they check the state changes only.
#
######################################################################################

import math
import re
import socket
import time

import serial

from rtk_device import BOOT_START_PATTERN
from testlib import test
from tests_network import crc24q, nmea_ok, return_to_rover, start_station, wait_station_ip, wifi_ready
from tests_quick import BASE_FIXED_STEADY, ROVER_STEADY, hard_reboot, wait_state

SURVEY_STARTED = r"--> STATE_BASE_TEMP_SURVEY_STARTED\b"
SURVEY_DONE = r"--> STATE_BASE_TEMP_TRANSMITTING\b"
BASE_CONFIG_WAIT = r"--> STATE_BASE_CONFIG_WAIT\b"
OBSERVATION_S = 60  # Survey-in length used by these tests (the default is longer)


# =====================================================================================
# Reading the Bluetooth stream
# =====================================================================================

class Stream:
    """What arrived over SPP: NMEA sentences and RTCM3 frames (CRC checked)."""

    def __init__(self, data, seconds):
        self.data = data
        self.seconds = seconds
        self.nmea = []
        self.rtcm = []  # (message type, payload)
        self.bad_rtcm = 0
        self._parse()

    def _parse(self):
        buf = self.data
        text = []
        i = 0
        while i < len(buf):
            if buf[i] == 0xD3 and i + 3 <= len(buf):
                length = ((buf[i + 1] & 0x03) << 8) | buf[i + 2]
                end = i + 3 + length + 3
                if end <= len(buf) and crc24q(buf[i:i + 3 + length]) == int.from_bytes(buf[i + 3 + length:end], "big"):
                    payload = buf[i + 3:i + 3 + length]
                    self.rtcm.append(((payload[0] << 4) | (payload[1] >> 4) if length >= 2 else 0, payload))
                    i = end
                    continue
                if end <= len(buf):
                    self.bad_rtcm += 1
            text.append(buf[i])
            i += 1
        for line in bytes(text).decode(errors="replace").splitlines():
            line = line.strip()
            if line.startswith("$") and nmea_ok(line):
                self.nmea.append(line)

    def types(self):
        return sorted({t for t, _ in self.rtcm})

    def gga(self):
        return [l for l in self.nmea if l[3:6] == "GGA"]


def _read_rfcomm(address, seconds):
    """Read from the unit's SPP service over an RFCOMM socket (channel 1), without a Windows COM port."""
    s = socket.socket(socket.AF_BLUETOOTH, socket.SOCK_STREAM, socket.BTPROTO_RFCOMM)
    try:
        s.settimeout(20)
        s.connect((address, 1))
        s.settimeout(0.5)
        data, start = b"", time.time()
        while time.time() - start < seconds:
            try:
                data += s.recv(4096)
            except socket.timeout:
                pass
        return data
    finally:
        s.close()


def _read_com(port, seconds):
    with serial.Serial(port, 115200, timeout=0.5) as s:
        data, start = b"", time.time()
        while time.time() - start < seconds:
            data += s.read(4096)
        return data


def spp_read(ctx, seconds):
    """Read the unit's Bluetooth SPP stream for 'seconds'. --spp is a COM port (COM55) or bt:<MAC> (an RFCOMM
    socket, which also works when the paired COM port has gone stale). Returns a Stream, or None without --spp."""
    port = getattr(ctx.args, "spp", None)
    if not port:
        return None
    last_error = None
    for attempt in range(3):  # F-027: the link can refuse for a while after another Bluetooth session
        try:
            if port.lower().startswith("bt:"):
                data = _read_rfcomm(port[3:], seconds)
            else:
                data = _read_com(port, seconds)
            return Stream(data, seconds)
        except (serial.SerialException, OSError) as e:
            last_error = e
            time.sleep(15)
    ctx.note(f"SPP {port} could not be opened: {last_error}")
    return Stream(b"", 0)


def gga_quality(line):
    f = line.split(",")
    return int(f[6]) if len(f) > 6 and f[6].isdigit() else -1


def gga_position(line):
    """(lat, lon, height above ellipsoid) from a GGA sentence, or None."""
    f = line.split(",")
    try:
        lat = int(f[2][:2]) + float(f[2][2:]) / 60.0
        lat = -lat if f[3] == "S" else lat
        lon = int(f[4][:3]) + float(f[4][3:]) / 60.0
        lon = -lon if f[5] == "W" else lon
        return lat, lon, float(f[9]) + float(f[11])
    except (ValueError, IndexError):
        return None


def geodetic_to_ecef(lat, lon, h):
    a, e2 = 6378137.0, 6.69437999014e-3
    la, lo = math.radians(lat), math.radians(lon)
    n = a / math.sqrt(1 - e2 * math.sin(la) ** 2)
    return ((n + h) * math.cos(la) * math.cos(lo), (n + h) * math.cos(la) * math.sin(lo),
            (n * (1 - e2) + h) * math.sin(la))


def bits(payload, start, count, signed=False):
    value = int.from_bytes(payload, "big") >> (len(payload) * 8 - start - count) & ((1 << count) - 1)
    if signed and value & (1 << (count - 1)):
        value -= 1 << count
    return value


def rtcm_1005(payload):
    """ECEF X, Y, Z in metres from a 1005 or 1006 message."""
    return (bits(payload, 34, 38, True) / 1e4, bits(payload, 74, 38, True) / 1e4, bits(payload, 114, 38, True) / 1e4)


# =====================================================================================
# Mode helpers
# =====================================================================================

def to_rover(ctx, timeout=120):
    dev = ctx.dev
    since = dev.mark()
    dev.set_state(0)
    t = wait_state(ctx, ROVER_STEADY, timeout, since)
    ctx.check(t is not None, f"reached rover ({t:.0f} s)" if t is not None else "reached rover")
    return since


def start_survey(ctx):
    """Survey-in base with a short observation time. Returns the log mark, or None if survey-in didn't start."""
    dev = ctx.dev
    ctx.set_temp("fixedBase", 0)
    ctx.set_temp("observationSeconds", OBSERVATION_S)
    since = dev.mark()
    dev.set_state(1)
    t = wait_state(ctx, SURVEY_STARTED, 180, since)
    ctx.check(t is not None, f"survey-in started ({t:.0f} s)" if t is not None else "survey-in started")
    return since if t is not None else None


def survey_progress(ctx, since):
    """Observation times printed during the survey-in since 'since'."""
    return [int(m.group(1)) for l in ctx.dev.lines_since(since) for m in [re.match(r"Time elapsed: (\d+)", l)] if m]


def check_rover_stream(ctx, label):
    s = spp_read(ctx, 12)
    if s is None:
        return None
    gga = s.gga()
    ctx.check(len(gga) >= 8, f"{label}: NMEA over SPP ({len(s.nmea)} sentences, {len(gga)} GGA in {s.seconds} s)")
    ctx.check(not s.rtcm, f"{label}: no RTCM over SPP in rover ({len(s.rtcm)} frames, types {s.types()})")
    if gga:
        ctx.metric(f"{label}_gga_quality", gga_quality(gga[-1]))
    return s


def check_base_stream(ctx, label):
    s = spp_read(ctx, 12)
    if s is None:
        return None
    types = s.types()
    ctx.metric(f"{label}_rtcm_types", types)
    ctx.check(len(s.rtcm) >= 10, f"{label}: RTCM over SPP ({len(s.rtcm)} frames in {s.seconds} s, types {types})")
    ctx.check(1005 in types or 1006 in types, f"{label}: base position message (1005/1006) present")
    ctx.check(any(1070 < t < 1138 for t in types), f"{label}: MSM observation messages present")
    ctx.check(s.bad_rtcm == 0, f"{label}: no RTCM CRC errors ({s.bad_rtcm})")
    return s


def save_fixed_coordinates(ctx):
    """Keep the fixed base settings so a test that writes them can be undone."""
    for name in ("fixedBase", "fixedBaseCoordinateType", "fixedLat", "fixedLong", "fixedAltitude",
                 "fixedEcefX", "fixedEcefY", "fixedEcefZ"):
        if name not in ctx.restore:
            ctx.restore[name] = ctx.dev.get(name)


# =====================================================================================
# Rover
# =====================================================================================

@test("M-ROVER-01", "Rover: fix, NMEA over Bluetooth, no RTCM out", suite="modes", needs="sky", timeout_s=300)
def rover(ctx):
    dev = ctx.dev
    to_rover(ctx)
    since = dev.mark()
    idx, m = dev.wait_for(r"GNSS State: (3D Fix|RTK Float|RTK Fix|DGPS|PPP\w*)", 120, since, raise_on_timeout=False)
    ctx.check(idx is not None, f"rover reports a fix ({m.group(1) if m else 'none'})")
    s = check_rover_stream(ctx, "rover")
    if s and s.gga():
        ctx.check(gga_quality(s.gga()[-1]) >= 1, f"GGA reports a fix (quality {gga_quality(s.gga()[-1])})")


# =====================================================================================
# Base: survey-in and fixed
# =====================================================================================

@test("M-BASE-01", "Survey-in base completes and transmits RTCM", suite="modes", needs="sky", timeout_s=600)
def base_survey(ctx):
    dev = ctx.dev
    to_rover(ctx)
    since = start_survey(ctx)
    ctx.require(since is not None, "survey-in running")
    t = wait_state(ctx, SURVEY_DONE, OBSERVATION_S + 240, since)
    ctx.check(t is not None, f"survey-in completes ({t:.0f} s)" if t is not None else "survey-in completes")
    if t is not None:
        ctx.metric("survey_s", round(t, 1))
    progress = survey_progress(ctx, since)
    ctx.check(not progress or max(progress) >= OBSERVATION_S - 5,
              f"observation time reached {OBSERVATION_S} s before completing (max {max(progress or [0])})")
    ctx.check(dev.get("setState") == "1", "setState reads 1")
    check_base_stream(ctx, "survey_base")
    to_rover(ctx)
    check_rover_stream(ctx, "after_base")


@test("M-BASE-02", "Base assist: fixed base at the current position, 1005 matches", suite="modes", needs="sky",
      timeout_s=400)
def base_assist(ctx):
    dev = ctx.dev
    save_fixed_coordinates(ctx)
    ctx.set_temp("fixedBaseCoordinateType", 0)  # ECEF: the 1005 position is then the antenna position
    to_rover(ctx)
    rover_stream = spp_read(ctx, 6)
    since = dev.mark()
    dev.set_state(4)
    t = wait_state(ctx, BASE_FIXED_STEADY, 180, since)
    ctx.require(t is not None, "base assist reaches BASE_FIXED_TRANSMITTING")
    ctx.metric("to_fixed_s", round(t, 1))
    ctx.check(dev.get("setState") == "1", "setState reads 1 in fixed base")
    ctx.check(dev.get("fixedBase") == "true", "fixedBase set by base assist")
    fixed = tuple(float(dev.get(n)) for n in ("fixedEcefX", "fixedEcefY", "fixedEcefZ"))
    s = check_base_stream(ctx, "assist_base")
    if s:
        pos = [rtcm_1005(p) for t_, p in s.rtcm if t_ in (1005, 1006)]
        if pos:
            d = math.dist(pos[-1], fixed)
            ctx.metric("rtcm1005_vs_settings_m", round(d, 3))
            ctx.check(d < 0.01, f"1005 position matches the fixed settings ({d:.3f} m)")
        if rover_stream and rover_stream.gga():
            p = gga_position(rover_stream.gga()[-1])
            if p and pos:
                d = math.dist(geodetic_to_ecef(*p), pos[-1])
                ctx.metric("rtcm1005_vs_rover_m", round(d, 2))
                ctx.check(d < 10, f"1005 position is near the rover position ({d:.2f} m)")
    to_rover(ctx)


# =====================================================================================
# Moving between rover and base
# =====================================================================================

@test("M-TRANS-01", "Rover <-> base, three times each way", suite="modes", needs="sky", timeout_s=1500)
def transitions(ctx):
    dev = ctx.dev
    save_fixed_coordinates(ctx)
    ctx.set_temp("observationSeconds", OBSERVATION_S)
    to_rover(ctx)
    start = dev.mark()
    times = []
    for cycle in range(3):
        fixed = cycle % 2 == 0  # alternate fixed base and survey-in
        dev.set("fixedBase", 1 if fixed else 0)
        since = dev.mark()
        dev.set_state(1)
        target = BASE_FIXED_STEADY if fixed else SURVEY_STARTED
        t = wait_state(ctx, target, 180, since)
        ctx.check(t is not None, f"cycle {cycle + 1}: rover -> {'fixed' if fixed else 'survey-in'} base")
        if fixed and t is not None:
            check_base_stream(ctx, f"cycle{cycle + 1}_base")
        since = dev.mark()
        dev.set_state(0)
        t2 = wait_state(ctx, ROVER_STEADY, 120, since)
        ctx.check(t2 is not None, f"cycle {cycle + 1}: base -> rover")
        ctx.check(dev.wait_config_done(90) is not None, f"cycle {cycle + 1}: rover configuration completes")
        check_rover_stream(ctx, f"cycle{cycle + 1}_rover")
        times.append([round(t or -1, 1), round(t2 or -1, 1)])
    ctx.metric("to_base_to_rover_s", times)
    reboots = [l for l in dev.lines_since(start) if (re.search(r"Guru Meditation", l) or BOOT_START_PATTERN.search(l))]
    ctx.check(not reboots, f"no reboot or panic ({len(reboots)})")


@test("M-TRANS-02", "Fixed base -> survey-in base -> fixed base without going through rover", suite="modes",
      needs="sky", timeout_s=600)
def base_to_base(ctx):
    dev = ctx.dev
    save_fixed_coordinates(ctx)
    ctx.set_temp("observationSeconds", OBSERVATION_S)
    to_rover(ctx)
    dev.set("fixedBase", 1)
    since = dev.mark()
    dev.set_state(1)
    ctx.require(wait_state(ctx, BASE_FIXED_STEADY, 180, since) is not None, "fixed base")
    dev.set("fixedBase", 0)
    since = dev.mark()
    dev.set_state(1)
    ctx.check(wait_state(ctx, SURVEY_STARTED, 180, since) is not None, "fixed -> survey-in")
    dev.set("fixedBase", 1)
    since = dev.mark()
    dev.set_state(1)
    ctx.check(wait_state(ctx, BASE_FIXED_STEADY, 180, since) is not None, "survey-in -> fixed")
    check_base_stream(ctx, "fixed_again")
    to_rover(ctx)


# =====================================================================================
# Changes during a survey-in
# =====================================================================================

@test("M-SURV-01", "Survey-in: setting rover in the middle stops the survey", suite="modes", needs="sky",
      timeout_s=400)
def survey_to_rover(ctx):
    dev = ctx.dev
    to_rover(ctx)
    since = start_survey(ctx)
    ctx.require(since is not None, "survey-in running")
    time.sleep(15)
    mid = to_rover(ctx)
    time.sleep(OBSERVATION_S)  # long enough for the abandoned survey to have finished
    later = dev.lines_since(mid)
    ctx.check(not any(re.search(r"survey complete|--> STATE_BASE", l) for l in later),
              "no base state or survey completion after going to rover")
    check_rover_stream(ctx, "after_abort")


@test("M-SURV-02", "Survey-in: restart the survey with setState 1", suite="modes", needs="sky", timeout_s=500)
def survey_restart(ctx):
    dev = ctx.dev
    to_rover(ctx)
    since = start_survey(ctx)
    ctx.require(since is not None, "survey-in running")
    time.sleep(20)
    before = max(survey_progress(ctx, since) or [0])
    since2 = dev.mark()
    dev.set_state(1)
    ctx.check(wait_state(ctx, SURVEY_STARTED, 180, since2) is not None, "survey-in starts again")
    time.sleep(10)
    after = survey_progress(ctx, since2)
    ctx.metric("observation_before_after", [before, after[:3]])
    ctx.check(bool(after) and min(after) < before, f"observation time restarts ({before} s -> {after[:3]})")
    t = wait_state(ctx, SURVEY_DONE, OBSERVATION_S + 240, since2)
    ctx.check(t is not None, "restarted survey completes")
    to_rover(ctx)


@test("M-SURV-03", "Survey-in: switch to fixed base in the middle", suite="modes", needs="sky", timeout_s=400)
def survey_to_fixed(ctx):
    dev = ctx.dev
    save_fixed_coordinates(ctx)
    to_rover(ctx)
    since = start_survey(ctx)
    ctx.require(since is not None, "survey-in running")
    time.sleep(15)
    dev.set("fixedBase", 1)
    since2 = dev.mark()
    dev.set_state(1)
    t = wait_state(ctx, BASE_FIXED_STEADY, 180, since2)
    ctx.check(t is not None, "survey-in -> fixed base")
    time.sleep(OBSERVATION_S)
    late = [l for l in dev.lines_since(since2) if re.search(r"Base survey complete|--> STATE_BASE_TEMP", l)]
    ctx.check(not late, f"the abandoned survey doesn't take over ({late[:2]})")
    check_base_stream(ctx, "fixed_from_survey")
    if getattr(ctx.args, "spp", None):
        s = spp_read(ctx, 6)
        pos = [rtcm_1005(p) for t_, p in s.rtcm if t_ in (1005, 1006)]
        if pos and dev.get("fixedBaseCoordinateType") == "0":
            fixed = tuple(float(dev.get(n)) for n in ("fixedEcefX", "fixedEcefY", "fixedEcefZ"))
            d = math.dist(pos[-1], fixed)
            ctx.check(d < 0.01, f"1005 uses the fixed coordinates, not the survey ({d:.3f} m)")
    to_rover(ctx)


@test("M-SURV-04", "Survey-in: GNSS settings changed in the middle are applied and the survey completes",
      suite="modes", needs="sky", timeout_s=600)
def survey_change_gnss(ctx):
    dev = ctx.dev
    to_rover(ctx)
    since = start_survey(ctx)
    ctx.require(since is not None, "survey-in running")
    time.sleep(15)
    old = int(dev.get("minElev"))
    ctx.set_temp("minElev", 15 if old != 15 else 10)
    r = dev.exe("APPLY")
    ctx.check("OK" in r.raw, f"APPLY answers OK ({r.raw})")
    dev.exit_cli()
    ctx.check(dev.wait_config_done(90) is not None, "configuration completes during the survey")
    mid = dev.mark()
    t = wait_state(ctx, SURVEY_DONE, OBSERVATION_S + 240, since)
    lines = dev.lines_since(mid)
    ctx.check(t is not None, "survey-in completes after the change")
    ctx.check(not any("--> STATE_ROVER" in l for l in lines), "unit stays in base")
    ctx.check(dev.get("setState") == "1", "setState reads 1")
    check_base_stream(ctx, "after_change")
    to_rover(ctx)


@test("M-SURV-05", "Survey-in: observationSeconds changed in the middle", suite="modes", needs="sky", timeout_s=600)
def survey_change_duration(ctx):
    """Records what happens: the new length applies, or the survey keeps the length it started with."""
    dev = ctx.dev
    to_rover(ctx)
    since = start_survey(ctx)
    ctx.require(since is not None, "survey-in running")
    time.sleep(10)
    dev.set("observationSeconds", OBSERVATION_S * 2)
    dev.exit_cli()
    t = wait_state(ctx, SURVEY_DONE, OBSERVATION_S * 2 + 240, since)
    progress = survey_progress(ctx, since)
    final = max(progress or [0])
    ctx.metric("observation_at_completion_s", final)
    ctx.check(t is not None, "survey-in completes")
    ctx.note(f"survey completed after {final} s of observation (started at {OBSERVATION_S} s, changed to "
             f"{OBSERVATION_S * 2} s)")
    to_rover(ctx)


@test("M-SURV-06", "Survey-in: a reboot in the middle restarts the survey", suite="modes", needs="sky",
      timeout_s=600)
def survey_reboot(ctx):
    dev = ctx.dev
    to_rover(ctx)
    since = start_survey(ctx)
    ctx.require(since is not None, "survey-in running")
    time.sleep(15)
    since2 = hard_reboot(ctx)
    ctx.check(wait_state(ctx, SURVEY_STARTED, 240, since2) is not None, "boots back into survey-in")
    t = wait_state(ctx, SURVEY_DONE, OBSERVATION_S + 300, since2)
    ctx.check(t is not None, "survey after the reboot completes")
    to_rover(ctx)


@test("M-FIXED-01", "Fixed base: changing the coordinates while transmitting", suite="modes", needs="sky",
      timeout_s=400)
def fixed_change_coordinates(ctx):
    dev = ctx.dev
    save_fixed_coordinates(ctx)
    ctx.set_temp("fixedBaseCoordinateType", 0)
    to_rover(ctx)
    since = dev.mark()
    dev.set_state(4)
    ctx.require(wait_state(ctx, BASE_FIXED_STEADY, 180, since) is not None, "fixed base via base assist")
    x = float(dev.get("fixedEcefX"))
    dev.set("fixedEcefX", f"{x + 1.0:.4f}")
    r = dev.exe("APPLY")
    dev.exit_cli()
    ctx.check(dev.wait_config_done(90) is not None, "configuration completes")
    time.sleep(5)
    ctx.check(dev.get("setState") == "1", "still a base")
    if getattr(ctx.args, "spp", None):
        s = spp_read(ctx, 8)
        pos = [rtcm_1005(p) for t_, p in s.rtcm if t_ in (1005, 1006)]
        ctx.check(bool(pos), "1005 present after the change")
        if pos:
            d = pos[-1][0] - (x + 1.0)
            ctx.metric("x_error_m", round(d, 4))
            ctx.check(abs(d) < 0.01, f"1005 X follows the new coordinate (off by {d:.4f} m)")
    to_rover(ctx)


# =====================================================================================
# Base caster
# =====================================================================================

@test("M-CAST-01", "Base caster mode (setState 3): soft AP caster starts, and leaving it clears the override",
      suite="modes", needs="sky", timeout_s=500)
def base_caster(ctx):
    dev = ctx.dev
    save_fixed_coordinates(ctx)
    ctx.set_temp("fixedBaseCoordinateType", 0)
    to_rover(ctx)
    # Fixed coordinates at the current position, so the caster has RTCM to serve right away
    since = dev.mark()
    dev.set_state(4)
    ctx.require(wait_state(ctx, BASE_FIXED_STEADY, 180, since) is not None, "fixed base via base assist")
    since = dev.mark()
    dev.set_state(3)
    t = wait_state(ctx, BASE_FIXED_STEADY, 180, since)
    ctx.check(t is not None, "base caster reaches BASE_FIXED_TRANSMITTING")
    ctx.check(dev.get("setState") == "3", "setState reads 3")
    ctx.check(dev.get("baseCasterOverride") == "true", "baseCasterOverride is set")
    idx, m = dev.wait_for(r"(?i)(NTRIP Caster|TCP Server).*online.*2101|Soft AP.*online|soft AP.*started", 90, since,
                          raise_on_timeout=False)
    ctx.check(idx is not None, f"caster or soft AP reported online ({m.group(0) if m else 'no line'})")
    check_base_stream(ctx, "caster")

    since = hard_reboot(ctx)
    t = wait_state(ctx, BASE_FIXED_STEADY, 180, since)
    ctx.check(t is not None, "boots back into base after a reboot in caster mode")
    ctx.metric("setState_after_reboot", dev.get("setState"))

    to_rover(ctx)
    ctx.check(dev.get("baseCasterOverride") == "false", "baseCasterOverride cleared in rover")
    ctx.check(dev.get("setState") == "0", "setState reads 0")


@test("M-CAST-02", "NTRIP caster over the WiFi station: an NTRIP client on this computer gets RTCM",
      suite="modes", needs="wifi", timeout_s=500)
def station_caster(ctx):
    dev = ctx.dev
    save_fixed_coordinates(ctx)
    ctx.set_temp("fixedBaseCoordinateType", 0)
    wifi_ready(ctx)
    ctx.set_temp("enableNtripCaster", 1)
    ctx.set_temp("tcpOverWiFiStation", 1)
    ctx.set_temp("enableTcpServer", 1)
    port = int(dev.get("tcpServerPort"))
    # System messages are on, but NTRIP Caster clients must receive only RTCM
    for name in ("systemMessageRate_PSPNBAT", "systemMessageRate_PSPNCOR", "systemMessageRate_PSPNSYS"):
        if name in ctx.caps["settings"]:
            ctx.set_temp(name, 1.0)
    dev.exe("SAVE")
    to_rover(ctx)
    since = dev.mark()
    dev.set_state(4)
    ctx.require(wait_state(ctx, BASE_FIXED_STEADY, 180, since) is not None, "fixed base via base assist")
    unit_ip = wait_station_ip(ctx, since, 120)
    time.sleep(5)

    # The source table
    with socket.create_connection((unit_ip, port), timeout=10) as s:
        s.sendall(b"GET / HTTP/1.0\r\nUser-Agent: NTRIP hwtest\r\n\r\n")
        table = b""
        s.settimeout(3)
        try:
            while True:
                chunk = s.recv(2048)
                if not chunk:
                    break
                table += chunk
        except socket.timeout:
            pass
    text = table.decode(errors="replace")
    ctx.metric("sourcetable", text[:200])
    ctx.check(text.startswith("SOURCETABLE 200 OK"), "source table answers SOURCETABLE 200 OK")
    ctx.check("STR;" in text, "source table lists a stream")
    ctx.check("ENDSOURCETABLE" in text, "source table ends with ENDSOURCETABLE (NTRIP 1.0)")
    head, _, body = text.partition("\r\n\r\n")
    m = re.search(r"Content-Length: (\d+)", head)
    if m:
        ctx.check(int(m.group(1)) == len(body.encode()), f"Content-Length {m.group(1)} matches the body ({len(body)})")

    # A mount point request gets RTCM
    with socket.create_connection((unit_ip, port), timeout=10) as s:
        s.sendall(b"GET /SparkBase HTTP/1.0\r\nUser-Agent: NTRIP hwtest\r\n\r\n")
        s.settimeout(1)
        data, start = b"", time.time()
        while time.time() - start < 15:
            try:
                chunk = s.recv(4096)
            except socket.timeout:
                continue
            if not chunk:
                break
            data += chunk
    ctx.check(data.startswith(b"ICY 200 OK"), f"mount point answers ICY 200 OK ({data[:20]!r})")
    st = Stream(data.partition(b"\r\n")[2], 15)
    ctx.metric("caster_rtcm_frames", len(st.rtcm))
    ctx.metric("caster_rtcm_types", st.types())
    ctx.check(len(st.rtcm) >= 10, f"caster sends RTCM ({len(st.rtcm)} frames in 15 s, types {st.types()})")
    ctx.check(1005 in st.types() or 1006 in st.types(), "1005/1006 present")
    ctx.check(st.bad_rtcm == 0, f"no RTCM CRC errors ({st.bad_rtcm})")
    ctx.check(b"$PSPN" not in data, f"no system messages in the caster stream ({data.count(b'$PSPN')})")
    to_rover(ctx)


# =====================================================================================
# More base and survey-in tests
# =====================================================================================

MOSAIC_1005 = "messageIntervalRTCMBase_RTCM1005|6"
MOSAIC_1005_ON = "messageEnabledRTCMBase_RTCM1005"


def count_type(stream, msg_type):
    return sum(1 for t, _ in stream.rtcm if t == msg_type)


@test("M-BASE-03", "Base RTCM intervals follow the settings (mosaic-X5)", suite="modes", needs="sky",
      requires=lambda caps: None if MOSAIC_1005 in caps["settings"] else "no mosaic RTCM interval settings",
      timeout_s=400)
def base_rtcm_intervals(ctx):
    dev = ctx.dev
    if not getattr(ctx.args, "spp", None):
        ctx.skip("needs --spp to read the RTCM")
    save_fixed_coordinates(ctx)
    ctx.set_temp("fixedBaseCoordinateType", 0)
    ctx.set_temp(MOSAIC_1005_ON, 1)
    ctx.set_temp(MOSAIC_1005, 1)
    to_rover(ctx)
    since = dev.mark()
    dev.set_state(4)
    ctx.require(wait_state(ctx, BASE_FIXED_STEADY, 180, since) is not None, "fixed base via base assist")
    time.sleep(3)
    s = spp_read(ctx, 20)
    n1 = count_type(s, 1005)
    ctx.metric("rtcm1005_per_20s_at_1s", n1)
    ctx.check(17 <= n1 <= 23, f"1005 every 1 s: {n1} in 20 s")

    dev.set(MOSAIC_1005, 5)
    dev.exe("APPLY")
    dev.exit_cli()
    ctx.check(dev.wait_config_done(90) is not None, "configuration completes")
    time.sleep(3)
    s = spp_read(ctx, 20)
    n5 = count_type(s, 1005)
    ctx.metric("rtcm1005_per_20s_at_5s", n5)
    ctx.check(3 <= n5 <= 5, f"1005 every 5 s after the change: {n5} in 20 s")
    ctx.check(dev.get("setState") == "1", "still a base")
    to_rover(ctx)


@test("M-SURV-07", "Survey-in: an RTCM interval changed in the middle applies once transmitting", suite="modes",
      needs="sky", requires=lambda caps: None if MOSAIC_1005 in caps["settings"] else "no mosaic RTCM interval settings",
      timeout_s=500)
def survey_change_rtcm(ctx):
    dev = ctx.dev
    if not getattr(ctx.args, "spp", None):
        ctx.skip("needs --spp to read the RTCM")
    ctx.set_temp(MOSAIC_1005_ON, 1)
    ctx.set_temp(MOSAIC_1005, 1)
    to_rover(ctx)
    since = start_survey(ctx)
    ctx.require(since is not None, "survey-in running")
    time.sleep(10)
    dev.set(MOSAIC_1005, 5)
    dev.exe("APPLY")
    dev.exit_cli()
    t = wait_state(ctx, SURVEY_DONE, OBSERVATION_S + 240, since)
    ctx.require(t is not None, "survey-in completes")
    time.sleep(5)
    s = spp_read(ctx, 20)
    n = count_type(s, 1005)
    ctx.metric("rtcm1005_per_20s", n)
    ctx.check(3 <= n <= 5, f"1005 every 5 s: {n} in 20 s")
    to_rover(ctx)


@test("M-SURV-08", "Survey-in: an accuracy target not reached keeps the survey going; relaxing it completes it",
      suite="modes", needs="sky", timeout_s=500)
def survey_accuracy_gate(ctx):
    dev = ctx.dev
    r = dev.try_set("observationPositionAccuracy", "0.01")  # Tighter than a standalone fix reaches
    if r.is_error:
        # The smallest target the firmware takes (1 m) is reached within seconds with a clear sky view
        ctx.skip(f"an accuracy target below 1 m is refused ({r.raw}); the survey can't be held back")
    ctx.set_temp("observationPositionAccuracy", "0.01")
    to_rover(ctx)
    since = start_survey(ctx)
    ctx.require(since is not None, "survey-in running")
    time.sleep(OBSERVATION_S + 30)
    done = [l for l in dev.lines_since(since) if re.search(r"Base survey complete|--> STATE_BASE_TEMP_TRANSMITTING", l)]
    ctx.check(not done, "not complete while the accuracy is above the target")
    progress = survey_progress(ctx, since)
    ctx.check(max(progress or [0]) >= OBSERVATION_S, f"observation time keeps counting ({max(progress or [0])} s)")
    mark = dev.mark()
    dev.set("observationPositionAccuracy", "5.0")
    dev.exit_cli()
    t = wait_state(ctx, SURVEY_DONE, 60, mark)
    ctx.check(t is not None, f"completes once the target is relaxed ({t:.0f} s)" if t is not None
              else "completes once the target is relaxed")
    to_rover(ctx)


@test("M-SURV-09", "Survey-in: the NTRIP server waits for the survey, then pushes RTCM", suite="modes",
      needs="wifi", timeout_s=600)
def survey_ntrip_server(ctx):
    from tests_network import LocalCaster, local_ip_for
    dev = ctx.dev
    if "sky" not in ctx.args.have:
        ctx.skip("needs sky")
    port = int(ctx.config.get("local_caster_port", 2102))
    unit_ip = wait_station_ip(ctx, start_station(ctx))
    host = local_ip_for(unit_ip)
    caster = LocalCaster(port)
    try:
        ctx.set_temp("ntripServerCasterHost_0", f'"{host}"')
        ctx.set_temp("ntripServerCasterPort_0", port)
        ctx.set_temp("ntripServerMountPoint_0", '"hwtest"')
        ctx.set_temp("ntripServerMountPointPW_0", '"hwtest"')
        ctx.set_temp("ntripServerCasterUser_0", '""')
        ctx.set_temp("ntripServerCasterEnabled_0", 1)
        ctx.set_temp("enableNtripServer", 1)
        dev.exe("SAVE")
        since = start_survey(ctx)
        ctx.require(since is not None, "survey-in running")
        t = wait_state(ctx, SURVEY_DONE, OBSERVATION_S + 240, since)
        ctx.require(t is not None, "survey-in completes")
        lines = dev.lines_since(since)
        done_at = next(i for i, l in enumerate(lines) if "--> STATE_BASE_TEMP_TRANSMITTING" in l)
        early = [l for l in lines[:done_at] if re.search(r"NTRIP Server 0 (start|connected)", l)]
        ctx.check(not early, f"NTRIP server doesn't start during the survey ({early[:1]})")
        idx, m = dev.wait_for(r"^NTRIP Server 0 connected to (.*)", 120, since, raise_on_timeout=False)
        ctx.check(idx is not None, "NTRIP server connects after the survey")
        frames0 = caster.frames
        time.sleep(15)
        ctx.metric("rtcm_frames_15s", caster.frames - frames0)
        ctx.check(caster.frames - frames0 >= 10, f"RTCM reaches the caster ({caster.frames - frames0} frames in 15 s)")
        ctx.check(caster.bad_frames == 0, f"no RTCM CRC errors ({caster.bad_frames})")
    finally:
        caster.close()
        return_to_rover(ctx)
