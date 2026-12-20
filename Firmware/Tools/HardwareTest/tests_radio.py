######################################################################################
#
# tests_radio.py
#
# ESP-NOW and LoRa with one unit: what can be checked without a second radio.
# Suite "radio": python hwtest.py --suite radio --have sky --mosaic-usb COM54 ...
#
# With one unit these check the sending side, pairing, the peer list and the configuration.
# With a second unit (--peer COM6, and --have sky with both on antennas) the R-*-1x tests pair
# the two and send corrections from one to the other over ESP-NOW and LoRa, both ways.
#
######################################################################################

import re
import time

from testlib import test
from tests_config import MosaicUsb
from rtk_device import CommandError, DeviceTimeout
from tests_modes import BASE_FIXED_STEADY, ROVER_STEADY, save_fixed_coordinates, to_rover
from tests_quick import wait_state

ESPNOW_MAX_PEERS = 5
ZERO_MAC = "00:00:00:00:00:00"


def with_debug(ctx, item, label):
    """Turn a Debug Hardware menu item on for this test; restored afterwards by the caller's finally."""
    previous = ctx.dev.set_debug_software(item, label, True, submenu="h")
    return previous


def restore_debug(ctx, item, label, previous):
    if previous is False:
        ctx.dev.set_debug_software(item, label, False, submenu="h")


def save_peers(ctx):
    dev = ctx.dev
    peers = []
    for i in range(ESPNOW_MAX_PEERS):
        peers.append(dev.get(f"espnowPeer_{i}"))
    return peers, dev.get("espnowPeerCount"), dev.get("enableEspNow")


def restore_peers(ctx, saved):
    dev = ctx.dev
    peers, count, enabled = saved
    for i, mac in enumerate(peers):
        dev.set(f"espnowPeer_{i}", f'"{mac or ZERO_MAC}"')
    dev.set("espnowPeerCount", count)
    dev.set("enableEspNow", enabled)
    dev.exe("SAVE")


def esp_now_peer_lines(lines):
    return [m.group(1) for l in lines for m in [re.search(r"Added ESP-NOW peer ([0-9A-F:]{17})", l)] if m]


# =====================================================================================
# ESP-NOW
# =====================================================================================

@test("R-ESPNOW-01", "ESP-NOW starts with the paired radios only (no empty 00:00:00:00:00:00 peer)",
      suite="radio", timeout_s=300)
def espnow_peers_at_start(ctx):
    dev = ctx.dev
    saved = save_peers(ctx)
    previous = with_debug(ctx, 15, "Print ESP-NOW Debugging")
    try:
        # One paired radio, and a radio that is no longer paired left in the next slot (Web Config or an
        # SPSET of espnowPeerCount can leave one there)
        dev.set("enableEspNow", 1)
        dev.set("espnowPeer_0", '"02:11:22:33:44:01"')
        dev.set("espnowPeer_1", '"02:11:22:33:44:02"')
        dev.set("espnowPeerCount", 1)
        dev.exe("SAVE")
        ctx.expected_reboots += 1
        since = dev.reboot()
        dev.wait_for(r"ESP-NOW: \w+ --> (ESPNOW_)?(PAIRED|BROADCASTING)", 60, since, raise_on_timeout=False)
        time.sleep(2)
        added = esp_now_peer_lines(dev.lines_since(since))
        ctx.metric("peers_added", added)
        ctx.check("02:11:22:33:44:01" in added, f"the paired radio is added ({added})")
        ctx.check("02:11:22:33:44:02" not in added, "the slot past espnowPeerCount is not added")
        ctx.check(ZERO_MAC not in added, "no 00:00:00:00:00:00 peer")
        state = dev.wait_for(r"ESP-NOW: \w+ --> (ESPNOW_)?(\w+)", 1, since, raise_on_timeout=False)[1]
        ctx.check(state is not None and state.group(2) == "PAIRED",
                  f"ESP-NOW reaches PAIRED ({state.group(2) if state else 'no state line'})")
    finally:
        restore_peers(ctx, saved)
        restore_debug(ctx, 15, "Print ESP-NOW Debugging", previous)


@test("R-ESPNOW-02", "ESP-NOW peer list full: a sixth radio is refused, the five are kept", suite="radio",
      timeout_s=300)
def espnow_full(ctx):
    dev = ctx.dev
    saved = save_peers(ctx)
    previous = with_debug(ctx, 15, "Print ESP-NOW Debugging")
    try:
        dev.set("enableEspNow", 1)
        for i in range(ESPNOW_MAX_PEERS):
            dev.set(f"espnowPeer_{i}", f'"02:11:22:33:44:{i + 1:02X}"')
        dev.set("espnowPeerCount", ESPNOW_MAX_PEERS)
        r = dev.try_set("espnowPeerCount", ESPNOW_MAX_PEERS + 1)
        ctx.check(r.is_error, f"espnowPeerCount {ESPNOW_MAX_PEERS + 1} refused ({r.raw})")
        # Radio menu, debug item 5: add a (dummy) peer, as a successful pairing does
        dev.exit_cli()
        dev.enter_menu()
        since = dev.mark()
        dev.write("r\r")
        dev.wait_for(r"^x\) Exit", 5, since, raise_on_timeout=False)
        time.sleep(0.3)
        since = dev.mark()
        dev.write("5\r")
        idx, _ = dev.wait_for(r"radios are already paired", 5, since, raise_on_timeout=False)
        ctx.check(idx is not None, "adding a sixth radio reports the list is full")
        dev.wait_for(r"^x\) Exit", 5, since, raise_on_timeout=False)
        time.sleep(0.3)
        since = dev.mark()
        dev.write("x\r")
        dev.wait_for(r"^Menu: Main", 5, since, raise_on_timeout=False)
        time.sleep(0.3)
        dev.in_menu = True
        count = int(dev.get("espnowPeerCount"))
        ctx.check(count == ESPNOW_MAX_PEERS, f"espnowPeerCount stays {ESPNOW_MAX_PEERS} ({count})")
        kept = [dev.get(f"espnowPeer_{i}") for i in range(ESPNOW_MAX_PEERS)]
        ctx.check(all(k.upper() == f"02:11:22:33:44:{i + 1:02X}" for i, k in enumerate(kept)),
                  f"the five paired radios are kept ({kept})")
    finally:
        restore_peers(ctx, saved)
        restore_debug(ctx, 15, "Print ESP-NOW Debugging", previous)
        ctx.expected_reboots += 1
        dev.reboot()  # Start ESP-NOW again with the restored peers


@test("R-ESPNOW-03", "ESP-NOW pairing with no other radio times out after 30 s and changes nothing",
      suite="radio", timeout_s=200)
def espnow_pair_timeout(ctx):
    dev = ctx.dev
    saved = save_peers(ctx)
    try:
        dev.set("enableEspNow", 1)
        count = dev.get("espnowPeerCount")
        since = dev.mark()
        r = dev.command("SPEXE,PAIR")
        ctx.check(r.is_ok, f"SPEXE,PAIR answers OK ({r.raw})")
        dev.in_cli = dev.in_menu = False  # PAIR leaves command mode
        idx, _ = dev.wait_for(r"ESP-NOW pairing timed out", 50, since, raise_on_timeout=False)
        scans = [l for l in dev.lines_since(since) if l.startswith("Scanning for other radio")]
        # The pairing time starts with the first broadcast: with the WiFi station up, PAIR restarts WiFi first
        first = next((l for l in dev.lines[since:] if l.text.startswith("Scanning for other radio")), None)
        elapsed = dev.lines[idx].t - first.t + 1 if idx is not None and first is not None else None
        ctx.metric("pairing_s", round(elapsed, 1) if elapsed else None)
        ctx.metric("pair_broadcasts", len(scans))
        ctx.check(idx is not None, "pairing times out")
        # Measured from the first broadcast, which can come a few seconds into the 30 s pairing window
        ctx.check(elapsed is not None and 25 <= elapsed <= 40, f"after about 30 s ({elapsed and round(elapsed, 1)} s)")
        ctx.check(len(scans) >= 20, f"pairing broadcasts about once a second ({len(scans)})")
        success = [l for l in dev.lines_since(since) if "Pairing complete" in l or "UPDATEPAIR" in l]
        ctx.check(not success, f"no pairing reported ({success[:1]})")
        ctx.check(dev.get("espnowPeerCount") == count, "espnowPeerCount unchanged")
    finally:
        restore_peers(ctx, saved)


@test("R-ESPNOW-04", "Fixed base sends its RTCM over ESP-NOW", suite="radio", needs="sky", timeout_s=400)
def espnow_base(ctx):
    dev = ctx.dev
    save_fixed_coordinates(ctx)
    previous = with_debug(ctx, 15, "Print ESP-NOW Debugging")
    try:
        ctx.set_temp("enableEspNow", 1)
        to_rover(ctx)
        since = dev.mark()
        dev.set_state(4)  # Base assist: fixed base at the current position
        t = wait_state(ctx, BASE_FIXED_STEADY, 180, since)
        ctx.require(t is not None, "fixed base transmitting")
        start = dev.mark()
        time.sleep(15)
        sent = [int(m.group(1)) for l in dev.lines_since(start)
                for m in [re.search(r"ESPNOW transmitted (\d+) RTCM bytes", l)] if m]
        ctx.metric("espnow_bytes_15s", sum(sent))
        ctx.check(len(sent) >= 10, f"RTCM sent over ESP-NOW about every second ({len(sent)} in 15 s)")
        ctx.check(sum(sent) > 1000, f"{sum(sent)} RTCM bytes sent in 15 s")
        to_rover(ctx)
    finally:
        restore_debug(ctx, 15, "Print ESP-NOW Debugging", previous)


# =====================================================================================
# LoRa (Facet FP: the mosaic's COM2 drives the radio)
# =====================================================================================

def com2_nmea_streams(rx):
    """NMEA streams the mosaic sends to COM2: {stream: messages}."""
    text = rx.query("gno")
    return {m.group(1): m.group(2) for m in re.finditer(r"NMEAOutput, (Stream\d+), COM2, ([\w+]+)", text)}


@test("R-LORA-01", "Enabling LoRa over the CLI configures the radio and stops NMEA to it", suite="radio",
      timeout_s=400)
def lora_enable(ctx):
    dev = ctx.dev
    lines = dev.list_settings()
    if "enableLora" not in lines:
        ctx.skip("no LoRa radio")
    port = getattr(ctx.args, "mosaic_usb", None)
    rx = MosaicUsb(port) if port else None
    ctx.set_temp("enableLora", 0)
    if "enableNmeaOnRadio" in lines:
        ctx.set_temp("enableNmeaOnRadio", 1)
    to_rover(ctx)
    dev.wait_config_done(60)
    if rx and "enableNmeaOnRadio" in lines:
        before = com2_nmea_streams(rx)
        ctx.note(f"COM2 NMEA with LoRa off and NMEA on radio: {before}")
        ctx.check(any(v != "none" for v in before.values()), "NMEA goes to the radio port with LoRa off")
    since = dev.mark()
    dev.set("enableLora", 1)
    dev.exit_cli()
    idx, m = dev.wait_for(r"LoRa radio (configured for receiving|failed.*)", 60, since, raise_on_timeout=False)
    ctx.check(idx is not None and "receiving" in m.group(1), f"rover: {m.group(0) if m else 'no LoRa configure line'}")
    dev.wait_config_done(60)
    if rx and "enableNmeaOnRadio" in lines:
        after = com2_nmea_streams(rx)
        ctx.check(after and all(v == "none" for v in after.values()),
                  f"no NMEA to the LoRa radio once LoRa is enabled ({after})")
    since = dev.mark()
    dev.set("enableLora", 0)
    dev.exit_cli()
    time.sleep(5)
    errors = [l for l in dev.lines_since(since) if re.search(r"LoRa (Error|radio failed)", l)]
    ctx.check(not errors, f"LoRa turns off cleanly ({errors[:1]})")


def torch_leave_lora_base(ctx, timeout=180):
    """Back to rover from a Torch LoRa base. The Torch's USB serial port and its LoRa radio share one ESP32 UART:
    while the base transmits, the port is switched to the radio for each RTCM message and USB input is lost or
    garbled, sometimes for 30-45 s. Users send commands over Bluetooth in this mode; here, resend until the unit
    takes the command."""
    dev = ctx.dev
    since = dev.mark()
    end = time.time() + timeout
    attempt = 0
    while True:
        attempt += 1
        try:
            dev.set_state(0)
            break
        except (DeviceTimeout, CommandError) as e:
            dev.in_cli = dev.in_menu = False
            if time.time() > end:
                raise
            ctx.note(f"Torch LoRa base: attempt {attempt} to leave base not taken over USB ({e})")
            time.sleep(5)
    t = wait_state(ctx, ROVER_STEADY, 120, since)
    ctx.check(t is not None, f"reached rover ({t:.0f} s)" if t is not None else "reached rover")
    ctx.metric("torch_leave_base_attempts", attempt)


@test("R-LORA-02", "LoRa in fixed base: the radio is configured to transmit", suite="radio", needs="sky",
      timeout_s=400)
def lora_base(ctx):
    dev = ctx.dev
    if "enableLora" not in dev.list_settings():
        ctx.skip("no LoRa radio")
    save_fixed_coordinates(ctx)
    ctx.set_temp("enableLora", 1)
    to_rover(ctx)
    since = dev.mark()
    dev.set_state(4)
    t = wait_state(ctx, BASE_FIXED_STEADY, 180, since)
    ctx.require(t is not None, "fixed base transmitting")
    idx, m = dev.wait_for(r"LoRa radio (configured for transmitting|failed.*)", 60, since, raise_on_timeout=False)
    ctx.check(idx is not None and "transmitting" in m.group(1), f"base: {m.group(0) if m else 'no LoRa configure line'}")
    since = dev.mark()
    if ctx.caps["product"] == "Torch":
        torch_leave_lora_base(ctx)
    else:
        to_rover(ctx)
    idx, m = dev.wait_for(r"LoRa radio (configured for receiving|failed.*)", 60, since, raise_on_timeout=False)
    ctx.check(idx is not None and "receiving" in m.group(1), f"back to rover: {m.group(0) if m else 'no line'}")


# =====================================================================================
# Two units (--peer): pairing, and corrections from one unit to the other
# =====================================================================================

RTK_STATE = r"GNSS State: (RTK Float|RTK Fix)"
NOT_RTK_STATE = r"GNSS State: (3D Fix|DGPS Fix|No Fix|PPP Converging|PPP Converged)"


def espnow_mac(caps):
    """ESP-NOW uses the Wi-Fi station MAC: the Bluetooth MAC (the start of deviceId) minus 2."""
    bt = int(caps["deviceId"][:12], 16)
    mac = f"{bt - 2:012X}"
    return ":".join(mac[i:i + 2] for i in range(0, 12, 2))


def set_peers(c, macs, enable_espnow):
    """Replace a unit's ESP-NOW peer list (save_peers() first; restore_peers() puts it back)."""
    dev = c.dev
    for i in range(ESPNOW_MAX_PEERS):
        dev.set(f"espnowPeer_{i}", f'"{macs[i] if i < len(macs) else ZERO_MAC}"')
    dev.set("espnowPeerCount", len(macs))
    dev.set("enableEspNow", 1 if enable_espnow else 0)
    dev.exe("SAVE")


def corrections_off(c):
    """Turn off the other correction sources a rover could use, for this test only."""
    names = c.dev.list_settings()
    for name in ("enableNtripClient", "enablePointPerfectCorrections"):
        if name in names:
            c.set_temp(name, 0)
    # Galileo HAS / B2b PPP: a converged PPP solution is reported as RTK Float on the ZED-X20P (F-049), which would
    # hide whether the RTK came from the base
    if "pppMode" in names:
        c.set_temp("pppMode", 0)
    c.dev.exe("SAVE")
    c.dev.exit_cli()


def wait_not_rtk(c, timeout=150):
    """After a previous test's base stops, wait until the rover has dropped RTK."""
    idx, _ = c.dev.wait_for(NOT_RTK_STATE, timeout, c.dev.mark(), raise_on_timeout=False)
    return idx is not None


def start_fixed_base(c):
    """Base assist: a fixed base at the unit's current position. Returns the log mark, or None."""
    save_fixed_coordinates(c)
    to_rover(c)
    since = c.dev.mark()
    c.dev.set_state(4)
    t = wait_state(c, BASE_FIXED_STEADY, 180, since)
    return since if t is not None else None


def rover_rtk(ctx, rover, since, timeout, label):
    """Wait for the rover to report RTK Float or Fix. Returns the seconds it took, or None."""
    idx, m = rover.dev.wait_for(RTK_STATE, timeout, since, raise_on_timeout=False)
    if idx is None:
        ctx.check(False, f"{label}: rover reaches RTK Float or Fix within {timeout} s")
        return None
    t = rover.dev.lines[idx].t - rover.dev.lines[since].t
    ctx.check(True, f"{label}: rover reaches {m.group(1)} in {t:.0f} s")
    ctx.metric(f"{label}_rtk_s", round(t))
    fixed, _ = rover.dev.wait_for(r"GNSS State: RTK Fix", max(10, timeout - t), since, raise_on_timeout=False)
    ctx.metric(f"{label}_rtk_fix", fixed is not None)
    return t


def check_corrections_status(ctx, rover, name):
    """$SPGET,correctionsStatus on the rover: the source is active, in use and seen in the last 5 s."""
    since = rover.dev.mark()
    resp = rover.dev.command("SPGET,correctionsStatus")
    rows = [l for l in rover.dev.lines_since(since) if l.startswith("$SPCOR,")]
    row = next((r for r in rows if f'"{name}"' in r), None)
    fields = row.split("*")[0].split(",") if row else []  # $SPCOR,priority,"name",active,inUse,age
    ctx.check(not resp.is_error and len(fields) == 6 and fields[3] == "1" and fields[4] == "1"
              and fields[5] != "" and float(fields[5]) < 5,
              f"correctionsStatus: {name} active, in use and seen in the last 5 s ({row})")
    rover.dev.exit_cli()


def reboot_both(a, b):
    """Reboot both units, then wait until both answer and have finished configuring the GNSS (an LG290P
    with no satellites can keep the menu from answering for half a minute after boot)."""
    a.expected_reboots += 1
    b.expected_reboots += 1
    a.dev.reboot()
    b.dev.reboot()
    for c in (a, b):
        try:
            c.dev.wait_config_done(90)
        except Exception as e:
            c.note(f"{c.caps['deviceName']}: {e}")


def has_fix(c, timeout=90):
    """True once the unit reports a position (the radio tests need it to start a base or reach RTK)."""
    idx, _ = c.dev.wait_for(r"GNSS State: (3D Fix|DGPS Fix|RTK Float|RTK Fix|PPP Converging|PPP Converged)", timeout, c.dev.mark(),
                            raise_on_timeout=False)
    return idx is not None


@test("R-ESPNOW-10", "Two units pair over ESP-NOW: each records the other's radio MAC", suite="radio",
      needs="peer", timeout_s=400)
def espnow_pair_two(ctx):
    a, b = ctx, ctx.peer
    saved_a, saved_b = save_peers(a), save_peers(b)
    mac_a, mac_b = espnow_mac(a.caps), espnow_mac(b.caps)
    ctx.note(f"radio MACs: {a.caps['deviceName']} {mac_a}, {b.caps['deviceName']} {mac_b}")
    try:
        set_peers(a, [], True)
        set_peers(b, [], True)
        reboot_both(a, b)
        a.dev.enter_cli()
        b.dev.enter_cli()
        since_a, since_b = a.dev.mark(), b.dev.mark()
        ra = a.dev.command("SPEXE,PAIR")
        rb = b.dev.command("SPEXE,PAIR")
        a.dev.in_cli = a.dev.in_menu = b.dev.in_cli = b.dev.in_menu = False
        ctx.check(ra.is_ok and rb.is_ok, f"SPEXE,PAIR answers OK on both ({ra.raw} / {rb.raw})")
        ia, _ = a.dev.wait_for(r"Pairing complete", 45, since_a, raise_on_timeout=False)
        ib, _ = b.dev.wait_for(r"Pairing complete", 15, since_b, raise_on_timeout=False)
        ctx.check(ia is not None, f"{a.caps['deviceName']} reports pairing complete")
        ctx.check(ib is not None, f"{b.caps['deviceName']} reports pairing complete")
        for c, since, other in ((a, since_a, mac_b), (b, since_b, mac_a)):
            ok = [l for l in c.dev.lines_since(since) if re.search(r'UPDATEPAIR,"?SUCCESS"?,OK', l)]
            ctx.check(ok, f"{c.caps['deviceName']}: $SPEXE,UPDATEPAIR,SUCCESS sent to the CLI")
            count = c.dev.get("espnowPeerCount")
            peer0 = c.dev.get("espnowPeer_0").upper()
            ctx.check(count == "1", f"{c.caps['deviceName']}: one paired radio ({count})")
            ctx.check(peer0 == other, f"{c.caps['deviceName']}: paired with {other} ({peer0})")
            c.dev.exit_cli()
        # Pairing again with the same radio does not add it twice
        a.dev.enter_cli()
        b.dev.enter_cli()
        since_a, since_b = a.dev.mark(), b.dev.mark()
        a.dev.command("SPEXE,PAIR")
        b.dev.command("SPEXE,PAIR")
        a.dev.in_cli = a.dev.in_menu = b.dev.in_cli = b.dev.in_menu = False
        a.dev.wait_for(r"Pairing complete|pairing timed out", 45, since_a, raise_on_timeout=False)
        b.dev.wait_for(r"Pairing complete|pairing timed out", 15, since_b, raise_on_timeout=False)
        counts = (a.dev.get("espnowPeerCount"), b.dev.get("espnowPeerCount"))
        ctx.check(counts == ("1", "1"), f"pairing again keeps one paired radio on each ({counts})")
        a.dev.exit_cli()
        b.dev.exit_cli()
    finally:
        restore_peers(a, saved_a)
        restore_peers(b, saved_b)
        reboot_both(a, b)


def espnow_corrections(ctx, base, rover):
    saved_base, saved_rover = save_peers(base), save_peers(rover)
    debug_was = with_debug(rover, 15, "Print ESP-NOW Debugging")
    try:
        for c in (base, rover):
            if "enableLora" in c.caps["settings"]:
                c.set_temp("enableLora", 0)
        corrections_off(rover)
        set_peers(base, [espnow_mac(rover.caps)], True)
        set_peers(rover, [espnow_mac(base.caps)], True)
        reboot_both(base, rover)
        if not has_fix(base):
            ctx.skip(f"{base.caps['deviceName']} has no fix, so it can't start a base (no GNSS antenna or sky?)")
        to_rover(rover)
        rover_fix = has_fix(rover)
        if rover_fix:
            ctx.check(wait_not_rtk(rover), "rover starts without RTK")
        since_base = start_fixed_base(base)
        ctx.require(since_base is not None, f"{base.caps['deviceName']} fixed base transmitting")
        since = rover.dev.mark()
        if rover_fix:
            rover_rtk(ctx, rover, since, 240, "espnow")
            time.sleep(15)  # RTK can come within a couple of seconds: keep counting the RTCM packets
        else:
            ctx.note(f"{rover.caps['deviceName']} has no fix: RTK not checked, only that the RTCM arrives")
            time.sleep(30)
        lines = rover.dev.lines_since(since)
        rx = [(int(m.group(1)), int(m.group(2))) for l in lines
              for m in [re.search(r"ESPNOW received (\d+) RTCM bytes, pushed to GNSS, RSSI: (-?\d+)", l)] if m]
        refused = [l for l in lines if "NOT pushed due to priority" in l]
        ctx.metric("espnow_rx_packets", len(rx))
        ctx.metric("espnow_rx_bytes", sum(n for n, _ in rx))
        if rx:
            ctx.metric("espnow_rssi_median", sorted(r for _, r in rx)[len(rx) // 2])
        ctx.check(len(rx) >= 10, f"rover receives RTCM over ESP-NOW and pushes it to the GNSS ({len(rx)} packets)")
        ctx.check(not refused, f"no ESP-NOW RTCM refused for priority ({refused[:1]})")
        if rx:
            check_corrections_status(ctx, rover, "ESP-NOW")
        to_rover(base)
    finally:
        restore_debug(rover, 15, "Print ESP-NOW Debugging", debug_was)
        restore_peers(base, saved_base)
        restore_peers(rover, saved_rover)
        reboot_both(base, rover)


@test("R-ESPNOW-11", "ESP-NOW corrections: this unit as fixed base, the second unit reaches RTK", suite="radio",
      needs="sky_peer", timeout_s=900)
def espnow_to_peer(ctx):
    espnow_corrections(ctx, ctx, ctx.peer)


@test("R-ESPNOW-12", "ESP-NOW corrections: the second unit as fixed base, this unit reaches RTK", suite="radio",
      needs="sky_peer", timeout_s=900)
def espnow_from_peer(ctx):
    espnow_corrections(ctx, ctx.peer, ctx)


def lora_corrections(ctx, base, rover):
    for c in (base, rover):
        if "enableLora" not in c.caps["settings"]:
            ctx.skip(f"{c.caps['deviceName']} has no LoRa radio")
    if rover.caps["product"] == "Torch":
        # The Torch's radio shares the USB serial port: 30 s after the last USB input the rover switches the port
        # to the radio and ignores USB until the cable is unplugged, so its rover state can't be read
        ctx.skip("a Torch LoRa rover can't be watched over USB (shared port); use the Torch as the base")
    debug_was = with_debug(base, 16, "Print LoRa Debugging")
    gnss_debug_was = None
    try:
        for c in (base, rover):
            c.set_temp("enableEspNow", 0)
            c.set_temp("enableLora", 1)
            c.dev.exe("SAVE")
            c.dev.exit_cli()
        corrections_off(rover)
        if rover.caps["gnss"] == "mosaic-X5":
            # COM2 byte count in the SBF health line
            gnss_debug_was = with_debug(rover, 9, "Print GNSS Debugging")
        if not has_fix(base):
            ctx.skip(f"{base.caps['deviceName']} has no fix, so it can't start a base (no GNSS antenna or sky?)")
        to_rover(rover)
        if not has_fix(rover):
            ctx.skip(f"{rover.caps['deviceName']} has no fix: LoRa reception on the Facet FP shows only as RTK "
                     "(the radio feeds the GNSS directly)")
        ctx.check(wait_not_rtk(rover), "rover starts without RTK")
        since_base = start_fixed_base(base)
        ctx.require(since_base is not None, f"{base.caps['deviceName']} fixed base transmitting")
        idx, m = base.dev.wait_for(r"LoRa radio (configured for transmitting|failed.*)", 60, since_base,
                                   raise_on_timeout=False)
        ctx.check(idx is not None and "transmitting" in m.group(1),
                  f"base radio: {m.group(0) if m else 'no LoRa configure line'}")
        since = rover.dev.mark()
        tx_since = base.dev.mark()
        t = rover_rtk(ctx, rover, since, 300, "lora")
        time.sleep(10)  # The base reports what it sent every 3 s, and RTK can come sooner than that
        # On the Facet FP the GNSS feeds the base radio directly: the ESP32 reports what it "should have" sent
        tx = [int(m.group(1)) for l in base.dev.lines_since(tx_since)
              for m in [re.search(r"LoRa (?:should have )?transmitted (\d+) RTCM bytes", l)] if m]
        ctx.metric("lora_tx_bytes", sum(tx))
        ctx.check(sum(tx) > 0, f"base sends RTCM over LoRa ({sum(tx)} bytes)")
        if t is not None:
            # The radio feeds the GNSS directly: the ESP32 marks LoRa seen while the GNSS reports corrections on that port
            check_corrections_status(ctx, rover, "LoRa Radio")
        # The radio also feeds the rover's GNSS directly. A mosaic-X5 rover reports its COM2 byte count
        # (debugGnss): it shows whether anything arrived even without RTK.
        rx = [int(m.group(1)) for l in rover.dev.lines_since(since)
              for m in [re.search(r"COM2 received (\d+) bytes", l)] if m]
        if len(rx) >= 2:
            ctx.metric("lora_rover_com2_bytes", rx[-1] - rx[0])
            ctx.check(rx[-1] > rx[0], f"rover GNSS receives bytes from the LoRa radio ({rx[-1] - rx[0]} bytes)")
        # Stopping the base shows the RTK came from it.
        if base.caps["product"] == "Torch":
            # A Torch in rover with LoRa on hands its USB port to the radio after 30 s without USB input
            base.dev.set("enableLora", 0)
        to_rover(base)
        if t is not None:
            idx, _ = rover.dev.wait_for(NOT_RTK_STATE, 150, rover.dev.mark(), raise_on_timeout=False)
            ctx.check(idx is not None, "rover drops RTK once the base stops (the corrections came over LoRa)")
    finally:
        restore_debug(base, 16, "Print LoRa Debugging", debug_was)
        if gnss_debug_was is not None:
            restore_debug(rover, 9, "Print GNSS Debugging", gnss_debug_was)


@test("R-LORA-10", "LoRa corrections: this unit as fixed base, the second unit reaches RTK", suite="radio",
      needs="sky_peer", timeout_s=900)
def lora_to_peer(ctx):
    lora_corrections(ctx, ctx, ctx.peer)


@test("R-LORA-11", "LoRa corrections: the second unit as fixed base, this unit reaches RTK", suite="radio",
      needs="sky_peer", timeout_s=900)
def lora_from_peer(ctx):
    lora_corrections(ctx, ctx.peer, ctx)
