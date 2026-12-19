######################################################################################
#
# tests_config.py
#
# Receiver and base settings: fixed base coordinates in every input format, satellite
# elevation and signal masks, and constellation enable / disable.
# Suite "config": python hwtest.py --suite config --have sky ...
#
# With --mosaic-usb COMx (one of the mosaic-X5's own USB serial ports, on the Facet
# mosaic and Facet FP), the GNSS tests read the setting back from the receiver itself.
# With --spp they also check what the receiver does with it: satellites used, and the
# constellations in the NMEA GSV sentences.
#
######################################################################################

import math
import re
import time

import serial

from rtk_device import BOOT_START_PATTERN
from testlib import test
from tests_modes import BASE_FIXED_STEADY, check_base_stream, rtcm_1005, save_fixed_coordinates, spp_read, to_rover
from tests_quick import wait_state

# CoordinateInputType in settings.h
DD, DDMM, DDDMM, DD_MM, DD_MM_DASH, DD_MM_SYMBOL, DDMMSS, DD_MM_SS, DD_MM_SS_DASH, DD_MM_SS_SYMBOL, \
    DDMMSS_ND, DD_MM_SS_ND, DD_MM_SS_DASH_ND = range(13)
TYPE_NAMES = ["DD", "DDMM", "DDDMM", "DD MM", "DD-MM", "DD°MM'", "DDMMSS", "DD MM SS", "DD-MM-SS", "DD°MM'SS\"",
              "DDMMSS no decimal", "DD MM SS no decimal", "DD-MM-SS no decimal"]

# Places that exercise the formats: both hemispheres, three-digit longitude, and coordinates between -1 and 0
PLACES = [
    ("Boulder", 40.090335429, -105.184774720),
    ("London", 51.500729, -0.124625),
    ("Sydney", -33.856784, 151.215297),
    ("Quito", -0.180653, -78.467838),
]


# =====================================================================================
# Coordinate strings
# =====================================================================================

def format_coordinate(value, typ, longitude=False):
    """The coordinate in the given input format, as a user would type it."""
    sign = "-" if value < 0 else ""
    a = abs(value)
    if typ == DD:
        return f"{value:.9f}"
    if typ in (DDMM, DDDMM, DD_MM, DD_MM_DASH, DD_MM_SYMBOL):
        units = round(a * 60 * 1e8)
        d = units // int(60e8)
        m = (units - d * int(60e8)) / 1e8
        width = 3 if (typ == DDDMM or (typ == DDMM and longitude)) else 2
        sep = {DDMM: "", DDDMM: "", DD_MM: " ", DD_MM_DASH: "-", DD_MM_SYMBOL: "°"}[typ]
        return f"{sign}{d:0{width}d}{sep}{m:011.8f}" + ("'" if typ == DD_MM_SYMBOL else "")
    no_decimal = typ in (DDMMSS_ND, DD_MM_SS_ND, DD_MM_SS_DASH_ND)
    per_s = 1 if no_decimal else 1000000
    units = round(a * 3600 * per_s)
    d = units // (3600 * per_s)
    units -= d * 3600 * per_s
    m = units // (60 * per_s)
    s = (units - m * 60 * per_s) / per_s
    s_text = f"{int(s):02d}" if no_decimal else f"{s:09.6f}"
    if typ in (DDMMSS, DDMMSS_ND):
        return f"{sign}{d:02d}{m:02d}{s_text}"
    if typ in (DD_MM_SS, DD_MM_SS_ND):
        return f"{sign}{d:02d} {m:02d} {s_text}"
    if typ in (DD_MM_SS_DASH, DD_MM_SS_DASH_ND):
        return f"{sign}{d:02d}-{m:02d}-{s_text}"
    return f"{sign}{d:02d}°{m:02d}'{s_text}\""


# What the firmware prints for each display type: (regex, has minutes, has seconds)
DISPLAY = {
    DD: r"(-?)(\d{1,3}\.\d{9})",
    DDMM: r"(-?)(\d{2})(\d{2}\.\d{8})",
    DDDMM: r"(-?)(\d{3})(\d{2}\.\d{8})",
    DD_MM: r"(-?)(\d{2,3}) (\d{2}\.\d{8})",
    DD_MM_DASH: r"(-?)(\d{2,3})-(\d{2}\.\d{8})",
    DD_MM_SYMBOL: r"(-?)(\d{2,3})°(\d{2}\.\d{8})'",
    DDMMSS: r"(-?)(\d{2,3})(\d{2})(\d{2}\.\d{6})",
    DD_MM_SS: r"(-?)(\d{2,3}) (\d{2}) (\d{2}\.\d{6})",
    DD_MM_SS_DASH: r"(-?)(\d{2,3})-(\d{2})-(\d{2}\.\d{6})",
    DD_MM_SS_SYMBOL: r"(-?)(\d{2,3})°(\d{2})'(\d{2}\.\d{6})\"",
    DDMMSS_ND: r"(-?)(\d{2,3})(\d{2})(\d{2})",
    DD_MM_SS_ND: r"(-?)(\d{2,3}) (\d{2}) (\d{2})",
    DD_MM_SS_DASH_ND: r"(-?)(\d{2,3})-(\d{2})-(\d{2})",
}


def parse_display(text, typ, longitude=False):
    """Value of a coordinate printed in display format 'typ', or None when the text doesn't follow the format
    (zero padded fields, minutes and seconds below 60)."""
    pattern = DISPLAY[typ]
    if typ == DDMM and longitude:
        pattern = DISPLAY[DDDMM]  # The menu prints longitudes as DDDMM when the format is DDMM
    m = re.fullmatch(pattern, text.strip())
    if not m:
        return None
    parts = [float(x) for x in m.groups()[1:]]
    if any(p >= 60 for p in parts[1:]):
        return None
    value = parts[0] + sum(p / 60 ** (i + 1) for i, p in enumerate(parts[1:]))
    return -value if m.group(1) else value


def tolerance(typ):
    """Degrees: the resolution of the format."""
    if typ in (DDMMSS_ND, DD_MM_SS_ND, DD_MM_SS_DASH_ND):
        return 0.51 / 3600
    if typ in (DDMMSS, DD_MM_SS, DD_MM_SS_DASH, DD_MM_SS_SYMBOL):
        return 1e-6 / 3600 * 0.51 + 1e-9
    return 2e-9


def utf8(text):
    """Text whose characters are the UTF-8 bytes of 'text': RtkDevice writes and reads latin-1."""
    return text.encode("utf-8").decode("latin-1")


def from_device(text):
    return text.encode("latin-1").decode("utf-8", errors="replace")


def save_geodetic(ctx):
    save_fixed_coordinates(ctx)
    for name in ("coordinateInputType", "antennaHeight", "antennaPhaseCenter"):
        if name not in ctx.restore:
            ctx.restore[name] = ctx.dev.get(name)


# =====================================================================================
# Coordinate entry
# =====================================================================================

@test("C-COORD-01", "Fixed base coordinates over the CLI, every input format", suite="config", timeout_s=600)
def coord_cli(ctx):
    dev = ctx.dev
    save_geodetic(ctx)
    entered = 0
    for name, lat, lon in PLACES:
        for typ in range(13):
            if typ in (DD_MM_SS_SYMBOL,):
                continue  # The CLI treats '"' as a quote: covered by C-COORD-03 (serial menu)
            lat_text = format_coordinate(lat, typ)
            lon_text = format_coordinate(lon, typ, longitude=True)
            for label, text in (("lat", lat_text), ("lon", lon_text)):
                # The degree symbol is accepted in UTF-8 (Web Config, most terminals) and in Latin-1
                sent = utf8(text) if (typ == DD_MM_SYMBOL and label == "lat") else text
                r = dev.try_set("fixedLatText" if label == "lat" else "fixedLongText", sent)
                ctx.check(r.is_ok, f"{name} {TYPE_NAMES[typ]} {label} '{text}' accepted ({r.raw})")
            got_lat, got_lon = float(dev.get("fixedLat")), float(dev.get("fixedLong"))
            want_lat = parse_display(lat_text, typ) if typ != DDMM else parse_display(lat_text, DDMM)
            want_lon = parse_display(lon_text, typ, longitude=True)
            tol = tolerance(typ) + 1e-9
            ok = (want_lat is not None and want_lon is not None and abs(got_lat - want_lat) <= tol
                  and abs(got_lon - want_lon) <= tol and abs(got_lat - lat) <= tolerance(typ) + 1e-8
                  and abs(got_lon - lon) <= tolerance(typ) + 1e-8)
            ctx.check(ok, f"{name} {TYPE_NAMES[typ]}: '{lat_text}', '{lon_text}' -> {got_lat:.9f}, {got_lon:.9f}")
            expect_type = DDMM if typ == DDDMM else typ
            got_type = int(dev.get("coordinateInputType"))
            ctx.check(got_type == expect_type,
                      f"{name} {TYPE_NAMES[typ]}: coordinateInputType {got_type} (expected {expect_type})")
            entered += 1
    ctx.metric("formats_x_places", entered)


@test("C-COORD-02", "Invalid coordinates are refused and the previous value kept", suite="config", timeout_s=300)
def coord_invalid(ctx):
    dev = ctx.dev
    save_geodetic(ctx)
    dev.set("fixedLatText", "40.090335429")
    dev.set("fixedLongText", "-105.184774720")
    for name, value in (("fixedLatText", "40 75.0"), ("fixedLatText", "40 05 60"), ("fixedLatText", "91.0"),
                        ("fixedLatText", "40.09.03"), ("fixedLatText", "40x05"), ("fixedLatText", "-40-"),
                        ("fixedLatText", "40-05-"), ("fixedLatText", "4005°30"), ("fixedLongText", "-181.0"),
                        ("fixedLongText", "-105 11 05 01"), ("fixedLongText", "12345678")):
        dev.try_set(name, value)
        lat, lon = float(dev.get("fixedLat")), float(dev.get("fixedLong"))
        ctx.check(abs(lat - 40.090335429) < 1e-9 and abs(lon + 105.184774720) < 1e-9,
                  f"{name} '{value}' refused, coordinates kept ({lat:.9f}, {lon:.9f})")
    for value in ("13", "99", "-1"):
        r = dev.try_set("coordinateInputType", value)
        ctx.check(r.is_error, f"coordinateInputType {value} refused ({r.raw})")


def read_base_menu(ctx):
    """Open Base menu and return (lat text, lon text) from the '3) Set Lat/Long/Altitude' line."""
    dev = ctx.dev
    dev.exit_cli()
    dev.enter_menu()
    since = dev.mark()
    dev.write("3\r")
    idx, m = dev.wait_for(r"^3\) Set Lat/Long/Altitude coordinates: (.*), (.*), (-?[\d.]+)m", 5, since,
                          raise_on_timeout=False)
    dev.wait_for(r"^x\) Exit", 5, since, raise_on_timeout=False)
    time.sleep(0.3)
    return (from_device(m.group(1)), from_device(m.group(2))) if m else (None, None)


def leave_base_menu(ctx):
    dev = ctx.dev
    since = dev.mark()
    dev.write("x\r")
    dev.wait_for(r"^Menu: Main", 5, since, raise_on_timeout=False)
    dev.wait_for(r"^x\) Exit", 5, since, raise_on_timeout=False)
    time.sleep(0.2)
    dev.in_menu = True
    dev.exit_cli()


@test("C-COORD-03", "Base menu shows the coordinates in every display format, and takes them in each",
      suite="config", timeout_s=900)
def coord_menu(ctx):
    dev = ctx.dev
    save_geodetic(ctx)
    ctx.set_temp("fixedBase", 1)
    ctx.set_temp("fixedBaseCoordinateType", 1)  # Geodetic
    dev.set("setState", 0)  # Stay in rover: only the settings change
    for name, lat, lon in PLACES:
        dev.set("fixedLat", f"{lat:.9f}")
        dev.set("fixedLong", f"{lon:.9f}")
        for typ in range(13):
            dev.set("coordinateInputType", typ)
            lat_text, lon_text = read_base_menu(ctx)
            leave_base_menu(ctx)
            if lat_text is None:
                ctx.check(False, f"{name} {TYPE_NAMES[typ]}: base menu coordinate line not found")
                continue
            got_lat = parse_display(lat_text, typ)
            got_lon = parse_display(lon_text, typ, longitude=True)
            ok = (got_lat is not None and got_lon is not None and abs(got_lat - lat) <= tolerance(typ)
                  and abs(got_lon - lon) <= tolerance(typ))
            ctx.check(ok, f"{name} {TYPE_NAMES[typ]}: menu shows '{lat_text}', '{lon_text}'")

    # Typing them in: the formats the CLI can't carry, and the lat/long/altitude prompts
    for typ, lat, lon in ((DD_MM_SS_SYMBOL, 40.090335429, -105.184774720), (DD_MM_SYMBOL, 51.500729, -0.124625),
                          (DD_MM_SS, -0.180653, -78.467838)):
        lat_text, lon_text = format_coordinate(lat, typ), format_coordinate(lon, typ, longitude=True)
        dev.exit_cli()
        dev.enter_menu()
        for key, prompt in (("3", r"^x\) Exit"), ("3", r"Latitude in degrees"), (utf8(lat_text), r"Longitude in degrees"),
                            (utf8(lon_text), r"Altitude in meters"), ("1560.2284", r"^x\) Exit")):
            since = dev.mark()
            dev.write(key + "\r")
            dev.wait_for(prompt, 5, since, raise_on_timeout=False)
            time.sleep(0.2)
        leave_base_menu(ctx)
        got_lat, got_lon = float(dev.get("fixedLat")), float(dev.get("fixedLong"))
        got_type = int(dev.get("coordinateInputType"))
        ok = abs(got_lat - lat) <= tolerance(typ) and abs(got_lon - lon) <= tolerance(typ)
        ctx.check(ok, f"menu entry {TYPE_NAMES[typ]} '{lat_text}', '{lon_text}' -> {got_lat:.9f}, {got_lon:.9f}")
        ctx.check(got_type == typ, f"menu entry {TYPE_NAMES[typ]}: coordinateInputType {got_type}")
        ctx.check(abs(float(dev.get("fixedAltitude")) - 1560.2284) < 1e-4, "menu entry: altitude set")


def ecef_to_geodetic(x, y, z):
    a, e2 = 6378137.0, 6.69437999014e-3
    b = a * math.sqrt(1 - e2)
    ep2 = (a * a - b * b) / (b * b)
    p = math.hypot(x, y)
    th = math.atan2(a * z, b * p)
    lat = math.atan2(z + ep2 * b * math.sin(th) ** 3, p - e2 * a * math.cos(th) ** 3)
    n = a / math.sqrt(1 - e2 * math.sin(lat) ** 2)
    return math.degrees(lat), math.degrees(math.atan2(y, x)), p / math.cos(lat) - n


@test("C-COORD-04", "Fixed base from a DD MM SS entry: the RTCM 1005 position matches", suite="config", needs="sky",
      timeout_s=500)
def coord_base(ctx):
    dev = ctx.dev
    if not getattr(ctx.args, "spp", None):
        ctx.skip("needs --spp to read the RTCM")
    save_geodetic(ctx)
    # Near where the unit is: the last base-assist position, else the current fixed position
    x, y, z = (float(dev.get(n)) for n in ("fixedEcefX", "fixedEcefY", "fixedEcefZ"))
    lat, lon, h = ecef_to_geodetic(x, y, z)
    if not (-90 < lat < 90) or abs(h) > 9000:
        ctx.skip("no plausible fixed ECEF position stored to start from (run M-BASE-02 first)")
    lat_text, lon_text = format_coordinate(lat, DD_MM_SS), format_coordinate(lon, DD_MM_SS, longitude=True)
    to_rover(ctx)
    ctx.set_temp("fixedBase", 1)
    ctx.set_temp("fixedBaseCoordinateType", 1)
    dev.set("fixedLatText", lat_text)
    dev.set("fixedLongText", lon_text)
    dev.set("fixedAltitude", f"{h:.4f}")
    ctx.set_temp("antennaHeight", 0)
    ctx.set_temp("antennaPhaseCenter", 0)
    entered = (parse_display(lat_text, DD_MM_SS), parse_display(lon_text, DD_MM_SS, longitude=True))
    since = dev.mark()
    dev.set_state(1)
    t = wait_state(ctx, BASE_FIXED_STEADY, 180, since)
    ctx.require(t is not None, "fixed base (geodetic) transmitting")
    s = check_base_stream(ctx, "geodetic_base")
    pos = [rtcm_1005(p) for t_, p in s.rtcm if t_ in (1005, 1006)] if s else []
    ctx.require(pos, "1005/1006 received")
    rlat, rlon, rh = ecef_to_geodetic(*pos[-1])
    north = (rlat - entered[0]) * 111320
    east = (rlon - entered[1]) * 111320 * math.cos(math.radians(rlat))
    ctx.metric("rtcm_vs_entry_m", [round(north, 4), round(east, 4), round(rh - h, 4)])
    ctx.check(abs(north) < 0.005 and abs(east) < 0.005,
              f"1005 horizontal position matches '{lat_text}', '{lon_text}' (N {north:.4f} m, E {east:.4f} m)")
    ctx.check(abs(rh - h) < 0.01, f"1005 height matches the entered altitude ({rh - h:+.4f} m)")
    to_rover(ctx)


# =====================================================================================
# Receiver settings: read back from the mosaic-X5 over its own USB port
# =====================================================================================

class MosaicUsb:
    """Read-only queries on one of the mosaic-X5's USB serial ports (get commands only)."""

    def __init__(self, port):
        self.port = port

    def query(self, command, timeout=3.0):
        with serial.Serial(self.port, 115200, timeout=0.2) as s:
            s.reset_input_buffer()
            s.write(command.encode() + b"\r\n")
            data, start = b"", time.time()
            while time.time() - start < timeout:
                data += s.read(4096)
                if re.search(rb"\n(USB|COM|IP)\d+>", data):
                    break
            return data.decode(errors="replace")

    def elevation_mask(self):
        m = re.search(r"ElevationMask, PVT, (-?\d+)", self.query("gem"))
        return int(m.group(1)) if m else None

    def cn0_masks(self):
        return {k: int(v) for k, v in re.findall(r"CN0Mask, (\w+), (\d+)", self.query("gcm"))}

    def geoid_undulation(self):
        """(mode, undulation) from getGeoidUndulation, ie: ("manual", -16.422)"""
        m = re.search(r"GeoidUndulation, (\w+), (-?[\d.]+)", self.query("ggu"))
        return (m.group(1), float(m.group(2))) if m else None

    def tracked_systems(self):
        m = re.search(r"SatelliteTracking, ([\w+]+)", self.query("gst"))
        if not m:
            return None
        return {SYSTEM_BY_PREFIX.get(prn[0], prn[0]) for prn in m.group(1).split("+") if prn}


SYSTEM_BY_PREFIX = {"G": "GPS", "R": "GLONASS", "E": "Galileo", "S": "SBAS", "C": "BeiDou", "J": "QZSS",
                    "I": "NavIC"}
# Talker IDs of GSV sentences for each system (NMEA 4.10)
GSV_TALKERS = {"GPS": "GP", "GLONASS": "GL", "Galileo": "GA", "BeiDou": "GB", "QZSS": "GQ", "NavIC": "GI"}


def mosaic(ctx):
    port = getattr(ctx.args, "mosaic_usb", None)
    return MosaicUsb(port) if port else None


def poll(fn, want, timeout=20):
    """Call fn until it returns want (or a value for which want(value) is true). Returns the last value."""
    value = None
    deadline = time.time() + timeout
    while time.time() < deadline:
        value = fn()
        if (want(value) if callable(want) else value == want):
            return value
        time.sleep(1)
    return value


def satellites_used(ctx, seconds=10):
    """Median satellites used from GGA over SPP, or None without --spp."""
    s = spp_read(ctx, seconds)
    if s is None:
        return None
    counts = sorted(int(f[7]) for f in (l.split(",") for l in s.gga()) if len(f) > 7 and f[7].isdigit())
    return counts[len(counts) // 2] if counts else 0


def gsv_talkers(ctx, seconds=12):
    """Talker IDs of the GSV sentences that report a signal level for at least one satellite. The mosaic also
    lists satellites it is not tracking (from the almanac), with the signal level empty."""
    s = spp_read(ctx, seconds)
    if s is None:
        return None
    talkers = set()
    for line in s.nmea:
        if line[3:6] != "GSV":
            continue
        fields = line.split("*")[0].split(",")
        # $xxGSV,count,number,in view, then PRN, elevation, azimuth, C/N0 for up to 4 satellites [, signal ID]
        if any(fields[i].strip() for i in range(7, len(fields), 4)):
            talkers.add(line[1:3])
    return talkers


def require_mosaic(ctx):
    if ctx.caps.get("gnss") != "mosaic-X5":
        ctx.skip("mosaic-X5 receiver commands")


@test("C-GNSS-01", "Elevation mask: applied to the receiver, fewer satellites used, kept over a reboot",
      suite="config", needs="sky", timeout_s=600)
def elevation(ctx):
    dev = ctx.dev
    rx = mosaic(ctx)
    original = int(dev.get("minElev"))
    ctx.restore.setdefault("minElev", str(original))
    to_rover(ctx)
    base_used = satellites_used(ctx)
    for value in (40, 0, original):
        dev.set("minElev", value)
        dev.exit_cli()
        if rx:
            got = poll(rx.elevation_mask, value)
            ctx.check(got == value, f"minElev {value}: receiver elevation mask {got}")
        if value == 40 and base_used is not None:
            time.sleep(5)
            used = satellites_used(ctx)
            ctx.metric("sats_used_10_vs_40", [base_used, used])
            ctx.check(used < base_used, f"minElev 40: fewer satellites used ({base_used} at {original} -> {used})")
    # Out of range values: the menu allows 0 to 90
    for bad in (91, 255, -1):
        r = dev.try_set("minElev", bad)
        ctx.check(r.is_error, f"minElev {bad} refused ({r.raw})")
        if r.is_ok:
            dev.set("minElev", original)
    # Persistence
    dev.set("minElev", 25)
    dev.exe("SAVE")
    ctx.expected_reboots += 1
    dev.reboot()
    ctx.check(dev.get("minElev") == "25", "minElev 25 kept over a reboot")
    if rx:
        dev.exit_cli()
        got = poll(rx.elevation_mask, 25, 60)
        ctx.check(got == 25, f"after the reboot the receiver elevation mask is {got}")


@test("C-GNSS-02", "Signal (C/N0) mask: applied to the receiver, out of range refused", suite="config",
      needs="sky", timeout_s=400)
def cn0(ctx):
    dev = ctx.dev
    rx = mosaic(ctx)
    original = int(dev.get("minCN0"))
    ctx.restore.setdefault("minCN0", str(original))
    to_rover(ctx)
    base_used = satellites_used(ctx)
    for value in (45, original):
        dev.set("minCN0", value)
        dev.exit_cli()
        if rx:
            got = poll(lambda: rx.cn0_masks(), lambda v: v and all(x == value for x in v.values()))
            ctx.check(got and all(x == value for x in got.values()), f"minCN0 {value}: receiver CN0 masks {got}")
        if value == 45 and base_used is not None:
            time.sleep(5)
            used = satellites_used(ctx)
            ctx.metric("sats_used_cn0", [base_used, used])
            ctx.check(used < base_used, f"minCN0 45: fewer satellites used ({base_used} -> {used})")
    for bad in (61, 100, -1):
        r = dev.try_set("minCN0", bad)
        ctx.check(r.is_error, f"minCN0 {bad} refused ({r.raw})")
        if r.is_ok:
            dev.set("minCN0", original)


# Setting names (constellation_<name>) and the names used here for what the receiver tracks
CONSTELLATIONS = ["GPS", "GLONASS", "Galileo", "SBAS", "BeiDou", "QZSS", "NavIC"]


@test("C-GNSS-03", "Constellations: each one off and on again, receiver tracking and NMEA follow", suite="config",
      needs="sky", timeout_s=900)
def constellations(ctx):
    dev = ctx.dev
    rx = mosaic(ctx)
    require_mosaic(ctx)
    original = {c: dev.get(f"constellation_{c}") for c in CONSTELLATIONS}
    for c, v in original.items():
        ctx.restore.setdefault(f"constellation_{c}", v)
    ctx.metric("constellations", {c: v for c, v in original.items()})
    to_rover(ctx)
    for c in ("GLONASS", "Galileo", "BeiDou"):
        if original[c] not in ("1", "true"):
            continue
        dev.set(f"constellation_{c}", 0)
        dev.exit_cli()
        if rx:
            got = poll(rx.tracked_systems, lambda s: s is not None and c not in s)
            ctx.check(got is not None and c not in got, f"{c} off: receiver tracks {sorted(got or [])}")
        talkers = gsv_talkers(ctx) if c in GSV_TALKERS else None
        if talkers is not None:
            time.sleep(3)
            talkers = gsv_talkers(ctx)
            ctx.check(GSV_TALKERS[c] not in talkers, f"{c} off: no {GSV_TALKERS[c]}GSV ({sorted(talkers)})")
        dev.set(f"constellation_{c}", 1)
        dev.exit_cli()
        if rx:
            got = poll(rx.tracked_systems, lambda s: s is not None and c in s)
            ctx.check(got is not None and c in got, f"{c} on again: receiver tracks it")
    # GPS only, then everything back
    for c in CONSTELLATIONS:
        dev.set(f"constellation_{c}", 1 if c == "GPS" else 0)
    dev.exit_cli()
    if rx:
        got = poll(rx.tracked_systems, lambda s: s == {"GPS"})
        ctx.check(got == {"GPS"}, f"GPS only: receiver tracks {sorted(got or [])}")
    used = satellites_used(ctx, 15)
    if used is not None:
        time.sleep(10)
        used = satellites_used(ctx, 15)
        ctx.metric("gps_only_sats_used", used)
        ctx.check(0 < used <= 16, f"GPS only: a fix with {used} satellites")
    for c, v in original.items():
        dev.set(f"constellation_{c}", 1 if v in ("1", "true") else 0)
    dev.exit_cli()
    if rx:
        want = {c for c, v in original.items() if v in ("1", "true")}
        got = poll(rx.tracked_systems, lambda s: s is not None and want <= s)
        ctx.check(got is not None and want <= got, f"all restored: receiver tracks {sorted(got or [])}")


@test("C-GNSS-04", "No constellations enabled: no crash, and the unit recovers when one is enabled",
      suite="config", needs="sky", timeout_s=400)
def no_constellations(ctx):
    dev = ctx.dev
    require_mosaic(ctx)
    original = {c: dev.get(f"constellation_{c}") for c in CONSTELLATIONS}
    for c, v in original.items():
        ctx.restore.setdefault(f"constellation_{c}", v)
    to_rover(ctx)
    start = dev.mark()
    for c in CONSTELLATIONS:
        dev.set(f"constellation_{c}", 0)
    dev.exit_cli()
    time.sleep(20)
    lost = dev.wait_for(r"GNSS State: (No Fix|None)|Fix type: 0", 30, start, raise_on_timeout=False)[0]
    ctx.note(f"fix lost: {lost is not None}")
    for c, v in original.items():
        dev.set(f"constellation_{c}", 1 if v in ("1", "true") else 0)
    dev.exit_cli()
    idx, m = dev.wait_for(r"GNSS State: (3D Fix|RTK Float|RTK Fix|DGPS)", 120, dev.mark(), raise_on_timeout=False)
    ctx.check(idx is not None, "fix regained after re-enabling the constellations")
    reboots = [l for l in dev.lines_since(start) if (re.search(r"Guru Meditation", l) or BOOT_START_PATTERN.search(l))]
    ctx.check(not reboots, f"no reboot or panic ({len(reboots)})")


@test("C-GNSS-05", "PPP / HAS settings are not offered on a receiver without PPP", suite="config", timeout_s=120)
def ppp_absent(ctx):
    dev = ctx.dev
    if ctx.caps.get("gnss") in ("LG290P", "UM980", "ZED-X20P"):  # ZED-X20P: Galileo HAS
        ctx.skip("receiver may support PPP")
    names = dev.list_settings()
    offered = [n for n in names if n.startswith("ppp")]
    ctx.check(not offered, f"no ppp* settings listed ({offered})")
    r = dev.try_set("pppMode", 2)
    ctx.check(r.is_error, f"SET pppMode refused ({r.raw})")


# =====================================================================================
# Value ranges
# =====================================================================================

# The limits the serial menus put on these settings (getNewSetting() calls). The CLI must refuse values the
# menus refuse. (name, minimum, maximum, step just outside the range)
MENU_RANGES = [
    ("antennaHeight", -15000, 15000, 1),
    ("antennaPhaseCenter", -200.0, 200.0, 0.1),
    ("autoFirmwareCheckMinutes", 1, 999999, 1),
    ("correctionsSourcesLifetime", 5, 120, 1),
    ("espnowPeerCount", 0, 5, 1),
    ("loraCoordinationFrequency", 903.0, 927.0, 0.5),
    ("loraTransmitGain", 0, 13, 1),
    ("minCN0", 0, 60, 1),
    ("minElev", 0, 90, 1),
    ("observationPositionAccuracy", 1.0, 10.0, 0.1),
    ("observationSeconds", 60, 600, 1),
    ("pplFixTimeoutS", 0, 3600, 1),
    ("shutdownNoChargeTimeoutMinutes", 0, 60 * 24 * 7, 1),
    ("surveyInStartingAccuracy", 0.1, 10.0, 0.1),
    ("customGeoidSeparation", -200.0, 200.0, 1),
    ("baseMotionThreshold", 0.5, 10.0, 0.1),
    ("tiltBridgeSeconds", 0, 10, 1),
    ("tiltMinimumFix", 0, 2, 1),
]


@test("C-RANGE-01", "Settings with menu limits: the CLI refuses values outside them and takes the limits",
      suite="config", timeout_s=300)
def menu_ranges(ctx):
    dev = ctx.dev
    tested = 0
    for name, low, high, step in MENU_RANGES:
        try:
            original = dev.get(name)
        except Exception:
            ctx.note(f"{name}: not on this product")
            continue
        tested += 1
        for value in (low - step, high + step):
            r = dev.try_set(name, round(value, 3))
            ctx.check(r.is_error, f"{name} {round(value, 3)} refused (limits {low} to {high}) ({r.raw})")
            if r.is_ok:
                dev.set(name, original)
        for value in (low, high):
            r = dev.try_set(name, value)
            ctx.check(r.is_ok, f"{name} {value} accepted ({r.raw})")
        dev.set(name, original)
    ctx.metric("settings_checked", tested)


# ----------------------------------------------------------------------------------------------------------------
# Geoid separation
# ----------------------------------------------------------------------------------------------------------------

GEOID_SETTINGS = lambda caps: None if "customGeoidSeparation" in caps["settings"] else "no geoid separation setting"


@test("C-GEOID-01", "Custom geoid separation: set, applied to the receiver, back to the built-in model",
      suite="config", requires=GEOID_SETTINGS, timeout_s=300)
def geoid_custom(ctx):
    dev = ctx.dev
    rx = mosaic(ctx)
    for name in ("enableCustomGeoidSeparation", "customGeoidSeparation"):
        ctx.restore.setdefault(name, dev.get(name))
    dev.set("customGeoidSeparation", "-16.422")
    dev.set("enableCustomGeoidSeparation", "true")
    ctx.check(dev.get("customGeoidSeparation") == "-16.4220", "customGeoidSeparation reads back -16.4220")
    dev.exe("APPLY")
    dev.wait_config_done(60)
    if rx:
        got = poll(rx.geoid_undulation, ("manual", -16.422))
        ctx.check(got == ("manual", -16.422), f"receiver geoid undulation {got}")
    for bad in (200.5, -201, "abc"):
        r = dev.try_set("customGeoidSeparation", bad)
        ctx.check(r.is_error, f"customGeoidSeparation {bad} refused ({r.raw})")
    ctx.check(dev.get("customGeoidSeparation") == "-16.4220", "a refused value leaves the setting unchanged")
    dev.set("enableCustomGeoidSeparation", "false")
    dev.exe("APPLY")
    dev.wait_config_done(60)
    if rx:
        got = poll(rx.geoid_undulation, lambda v: v is not None and v[0] == "auto")
        ctx.check(got is not None and got[0] == "auto", f"receiver back to its built-in model {got}")


GEOID_LOOKUP_LOG = r"Geoid separation at (-?[\d.]+), (-?[\d.]+): (-?[\d.]+) m \((\w+)\)"


@test("C-GEOID-02", "Geoid separation lookup over WiFi: value matches the NGS API, saved and applied",
      suite="config", needs="sky_wifi", requires=GEOID_SETTINGS, timeout_s=300)
def geoid_lookup(ctx):
    import json
    import urllib.request
    from tests_network import wifi_ready
    dev = ctx.dev
    rx = mosaic(ctx)
    for name in ("enableCustomGeoidSeparation", "customGeoidSeparation"):
        ctx.restore.setdefault(name, dev.get(name))
    # The lookup uses the unit's stored WiFi networks
    wifi_ready(ctx)
    dev.set("enableCustomGeoidSeparation", "false")
    since = dev.mark()
    r = dev.command("SPEXE,LOOKUPGEOID", timeout=10)
    if r.is_error and "No Fix" in r.raw:
        ctx.skip("no GNSS fix")
    ctx.require(r.is_ok, f"LOOKUPGEOID accepted ({r.raw})")
    # The command leaves the menus so the lookup can run
    dev.in_cli = dev.in_menu = False
    found, _ = dev.wait_for(r"\$SPGET,customGeoidSeparation,|\$SPEXE,LOOKUPGEOID,ERROR", 90, since,
                            raise_on_timeout=False)
    result = dev.lines[found].text if found is not None else None
    ctx.require(result is not None and "SPGET,customGeoidSeparation" in result, f"lookup result ({result})")
    value = float(result.split(",")[2].split("*")[0])
    found, m = dev.wait_for(GEOID_LOOKUP_LOG, 5, since, raise_on_timeout=False)
    ctx.require(m is not None, "lookup position in the log")
    lat, lon, model = float(m.group(1)), float(m.group(2)), m.group(4)
    ctx.note(f"{lat}, {lon}: {value} m ({model})")
    # The same position from this computer
    url = f"https://geodesy.noaa.gov/api/geoid/ght?lat={lat}&lon={lon}"
    reply = json.loads(urllib.request.urlopen(url, timeout=30).read().decode())
    ctx.check(abs(reply["geoidHeight"] - value) < 0.0005, f"NGS reply {reply.get('geoidHeight')} ({reply.get('geoidModel')})")
    time.sleep(2)
    ctx.check(dev.get("enableCustomGeoidSeparation") == "true", "lookup enables the custom separation")
    ctx.check(abs(float(dev.get("customGeoidSeparation")) - value) < 0.00005, "lookup stores the value")
    dev.exit_cli()
    if rx:
        got = poll(rx.geoid_undulation, lambda v: v is not None and v[0] == "manual" and abs(v[1] - value) < 0.001, 60)
        ctx.check(got is not None and got[0] == "manual" and abs(got[1] - value) < 0.001, f"receiver geoid undulation {got}")


GEOID_GRID_LOG = (r"Geoid separation at (-?[\d.]+), (-?[\d.]+): (-?[\d.]+) m \((.+) lookup table, "
                  r"99% within (\d+) cm, (\d+) cm worst case\)")


@test("C-GEOID-03", "Geoid separation from the GEOID18 lookup table: within the stated error of the NGS API",
      suite="config", requires=GEOID_SETTINGS, timeout_s=120)
def geoid_lookup_internal(ctx):
    import json
    import urllib.request
    dev = ctx.dev
    for name in ("enableCustomGeoidSeparation", "customGeoidSeparation"):
        ctx.restore.setdefault(name, dev.get(name))
    dev.set("enableCustomGeoidSeparation", "false")
    since = dev.mark()
    r = dev.command("SPEXE,LOOKUPGEOIDINTERNAL", timeout=10)
    if r.is_error and "No Fix" in r.raw:
        ctx.skip("no GNSS fix")
    if r.is_error and "Outside Coverage" in r.raw:
        ctx.skip("bench is outside the lookup table")
    ctx.require(r.is_ok, f"LOOKUPGEOIDINTERNAL accepted ({r.raw})")
    found, _ = dev.wait_for(r"\$SPGET,customGeoidSeparation,", 5, since, raise_on_timeout=False)
    ctx.require(found is not None, "result follows the OK")
    value = float(dev.lines[found].text.split(",")[2].split("*")[0])
    found, m = dev.wait_for(GEOID_GRID_LOG, 5, since, raise_on_timeout=False)
    ctx.require(m is not None, "lookup position in the log")
    lat, lon, worst_m = float(m.group(1)), float(m.group(2)), int(m.group(6)) / 100
    url = f"https://geodesy.noaa.gov/api/geoid/ght?lat={lat}&lon={lon}"
    reply = json.loads(urllib.request.urlopen(url, timeout=30).read().decode())
    ngs = reply.get("geoidHeight")
    ctx.note(f"{lat}, {lon}: grid {value} m, NGS {ngs} m")
    ctx.check(ngs is not None and abs(ngs - value) <= worst_m, f"grid within {worst_m} m of NGS ({ngs})")
    ctx.check(dev.get("enableCustomGeoidSeparation") == "true", "lookup enables the custom separation")
    ctx.check(abs(float(dev.get("customGeoidSeparation")) - value) < 0.00005, "lookup stores the value")


def _gga_from_usb(dev, seconds):
    """GGA sentences the ESP32 sends on USB (enableGnssToUsbSerial), then back to the CLI."""
    dev.set("enableGnssToUsbSerial", "true")
    since = dev.mark()
    dev.exit_cli()
    time.sleep(seconds)
    lines = [str(l) for l in dev.lines_since(since)]
    dev.enter_cli()
    dev.set("enableGnssToUsbSerial", "false")
    gga = []
    for line in lines:
        i = line.find("$G")
        if i >= 0 and line[i + 3:i + 6] == "GGA":
            fields = line[i:].split("*")[0].split(",")
            if len(fields) > 11 and fields[9]:
                gga.append(line[i:].strip())
    return gga


def _nmea_checksum_ok(sentence):
    m = re.match(r"\$([^*]+)\*([0-9A-F]{2})", sentence)
    if not m:
        return False
    c = 0
    for ch in m.group(1):
        c ^= ord(ch)
    return c == int(m.group(2), 16)


@test("C-GEOID-04", "ZED: custom geoid separation rewritten into GGA by the ESP32, ellipsoidal height kept",
      suite="config", requires=lambda caps: None if "ZED" in caps.get("gnss", "") else "not a ZED receiver",
      timeout_s=300)
def geoid_zed_nmea(ctx):
    dev = ctx.dev
    for name in ("enableCustomGeoidSeparation", "customGeoidSeparation", "enableGnssToUsbSerial"):
        ctx.restore.setdefault(name, dev.get(name))
    dev.set("enableCustomGeoidSeparation", "false")
    dev.exe("APPLY")
    dev.wait_config_done(60)
    before = _gga_from_usb(dev, 6)
    if not before:
        ctx.skip("no GGA with a position")
    dev.set("customGeoidSeparation", "-10.5")
    dev.set("enableCustomGeoidSeparation", "true")
    dev.exe("APPLY")
    dev.wait_config_done(60)
    after = _gga_from_usb(dev, 6)
    ctx.require(after, "GGA with the custom separation")
    ctx.check(all(_nmea_checksum_ok(g) for g in after), "rewritten GGA checksums valid")
    seps = {g.split(",")[11] for g in after}
    ctx.check(all(abs(float(s) + 10.5) < 0.006 for s in seps), f"GGA separation is -10.5 ({seps})")
    hae = lambda g: float(g.split(",")[9]) + float(g.split(",")[11])
    hb = sorted(map(hae, before))[len(before) // 2]
    ha = sorted(map(hae, after))[len(after) // 2]
    ctx.check(abs(ha - hb) < 0.5, f"altitude + separation unchanged ({hb:.3f} -> {ha:.3f} m)")
    dev.set("enableCustomGeoidSeparation", "false")
    dev.exe("APPLY")
    dev.wait_config_done(60)
    restored = _gga_from_usb(dev, 5)
    builtin = float(before[-1].split(",")[11])
    ctx.check(restored and all(abs(float(g.split(",")[11]) - builtin) < 0.2 for g in restored),
              "GGA separation back to the receiver's model")
