######################################################################################
#
# tests_radio.py
#
# ESP-NOW and LoRa with one unit: what can be checked without a second radio.
# Suite "radio": python hwtest.py --suite radio --have sky --mosaic-usb COM54 ...
#
# A second unit is needed to check that corrections arrive over either radio; these tests
# check the sending side, pairing, the peer list and the configuration.
#
######################################################################################

import re
import time

from testlib import test
from tests_config import MosaicUsb
from tests_modes import BASE_FIXED_STEADY, save_fixed_coordinates, to_rover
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
        elapsed = dev.lines[idx].t - dev.lines[since].t if idx is not None and since < len(dev.lines) else None
        scans = [l for l in dev.lines_since(since) if l.startswith("Scanning for other radio")]
        ctx.metric("pairing_s", round(elapsed, 1) if elapsed else None)
        ctx.metric("pair_broadcasts", len(scans))
        ctx.check(idx is not None, "pairing times out")
        ctx.check(elapsed is not None and 28 <= elapsed <= 40, f"after about 30 s ({elapsed and round(elapsed, 1)} s)")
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
    to_rover(ctx)
    idx, m = dev.wait_for(r"LoRa radio (configured for receiving|failed.*)", 60, since, raise_on_timeout=False)
    ctx.check(idx is not None and "receiving" in m.group(1), f"back to rover: {m.group(0) if m else 'no line'}")
