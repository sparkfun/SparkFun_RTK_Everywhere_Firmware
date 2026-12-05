######################################################################################
#
# tests_ntp.py
#
# NTP server mode (EVK, Ethernet only). The unit answers SNTP requests on UDP port 123
# with the ESP32 system time, which the ZED-F9P time pulse sets once a minute (tpISR).
#
#   python hwtest.py --port COM24 --suite ntp --have ethernet --have sky --zed-usb COM25
#
# This computer queries the unit over Ethernet. Its own clock is not a reference: each
# timing test also queries a public NTP server (ntp_reference_servers in
# hwtest_config.json, default time.cloudflare.com, pool.ntp.org, time.windows.com) to
# estimate this computer's offset, and reports the unit against both.
#
# Without sky the unit never synchronizes, so only the mode and unsynchronized tests run.
# --zed-usb (the ZED-F9P's own USB port) lets N-NTP-10 stop and restart the GNSS
# (UBX-CFG-RST) to see what the server does when GNSS time goes away.
#
# Manual steps that can't be automated here are listed in TEST_PLAN.md (NTP suite).
#
######################################################################################

import math
import random
import re
import socket
import statistics
import struct
import threading
import time

from testlib import test
from tests_hardware import menu_capture
from tests_quick import ROVER_STEADY, hard_reboot, wait_state

NTP_EPOCH_OFFSET = 2208988800  # Seconds from 1900-01-01 (NTP) to 1970-01-01 (Unix)
NTP_STATE = r"--> STATE_NTPSERVER_(NO_SYNC|SYNC)\b"
NTP_SYNC = r"--> STATE_NTPSERVER_SYNC\b"
SET_STATE_NTP = 2
DEFAULT_REFERENCES = ["time.cloudflare.com", "pool.ntp.org", "time.windows.com"]

ETHERNET_ONLY = lambda c: None if c.get("has_ethernet") else "no Ethernet on this product"


# =====================================================================================
# SNTP client
# =====================================================================================


def to_ntp(t):
    """Unix seconds -> (NTP seconds, 32-bit fraction)."""
    s = t + NTP_EPOCH_OFFSET
    sec = int(s)
    return sec & 0xFFFFFFFF, int((s - sec) * 2**32) & 0xFFFFFFFF


def from_ntp(sec, frac):
    return sec - NTP_EPOCH_OFFSET + frac / 2**32


def fraction_to_micros(frac):
    """The firmware's convertFractionToMicros(): truncated microseconds."""
    return int(frac / 2**32 * 1000000) % 1000000


def build_request(t1, vn=4, mode=3, li=0, length=48):
    """An SNTP request with the transmit timestamp set to t1 (Unix seconds)."""
    sec, frac = to_ntp(t1)
    packet = bytes([(li << 6) | (vn << 3) | mode]) + 39 * b"\0" + struct.pack("!II", sec, frac)
    if length > 48:
        packet += bytes(length - 48)
    return packet[:length]


class NtpReply:
    def __init__(self, data, t1, t4, sent):
        self.raw = data
        self.t1, self.t4, self.sent = t1, t4, sent  # sent: the (seconds, fraction) we put in our transmit field
        b0 = data[0]
        self.li, self.vn, self.mode = b0 >> 6, (b0 >> 3) & 7, b0 & 7
        self.stratum, self.poll = data[1], data[2]
        self.precision = struct.unpack("!b", data[3:4])[0]
        self.root_delay_raw, self.root_disp_raw = struct.unpack("!II", data[4:12])
        self.ref_id = data[12:16]
        self.ref_raw, self.org_raw, self.rec_raw, self.xmt_raw = (struct.unpack("!II", data[o:o + 8])
                                                                  for o in (16, 24, 32, 40))
        self.ref, self.rec, self.xmt = from_ntp(*self.ref_raw), from_ntp(*self.rec_raw), from_ntp(*self.xmt_raw)

    @property
    def offset(self):
        """Server clock minus this computer's clock (RFC 5905 theta)."""
        return ((self.rec - self.t1) + (self.xmt - self.t4)) / 2

    @property
    def delay(self):
        return (self.t4 - self.t1) - (self.xmt - self.rec)

    @property
    def ref_id_text(self):
        return self.ref_id.rstrip(b"\0").decode("ascii", "replace")


def query(host, port=123, timeout=2.0, vn=4, mode=3):
    """One SNTP request. Returns an NtpReply, or None when nothing came back."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.settimeout(timeout)
        t1 = time.time()
        packet = build_request(t1, vn=vn, mode=mode)
        s.sendto(packet, (host, port))
        try:
            while True:
                data, addr = s.recvfrom(1024)
                t4 = time.time()
                if len(data) >= 48:
                    return NtpReply(data, t1, t4, struct.unpack("!II", packet[40:48]))
        except (socket.timeout, OSError):
            return None


def send_raw(host, payload, port=123, wait=1.0):
    """Send any datagram and return what comes back within 'wait' seconds (or None)."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.settimeout(wait)
        s.sendto(payload, (host, port))
        try:
            data, _ = s.recvfrom(2048)
            return data
        except (socket.timeout, OSError):
            return None


def local_address(host):
    """This computer's address on the route to host."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.connect((host, 123))
        return s.getsockname()[0]


def public_reference(ctx, tries=4):
    """This computer's offset from a public NTP server: the lowest-delay sample of a few.
    Returns (host, offset, delay) or None when no server answers."""
    for host in ctx.config.get("ntp_reference_servers", DEFAULT_REFERENCES):
        replies = []
        for _ in range(tries):
            r = query(host, timeout=1.5)
            if r and r.stratum and r.stratum < 16:
                replies.append(r)
            time.sleep(0.2)
        if replies:
            best = min(replies, key=lambda r: r.delay)
            return host, best.offset, best.delay
    return None


def percentile(values, p):
    v = sorted(values)
    if not v:
        return float("nan")
    k = (len(v) - 1) * p / 100
    lo, hi = math.floor(k), math.ceil(k)
    return v[lo] + (v[hi] - v[lo]) * (k - lo)


def slope_per_minute(points):
    """Least squares slope of (t, y) in y units per minute."""
    if len(points) < 2:
        return float("nan")
    ts = [p[0] for p in points]
    ys = [p[1] for p in points]
    mt, my = statistics.fmean(ts), statistics.fmean(ys)
    den = sum((t - mt) ** 2 for t in ts)
    if den == 0:
        return float("nan")
    return 60 * sum((t - mt) * (y - my) for t, y in zip(ts, ys)) / den


# =====================================================================================
# Unit helpers
# =====================================================================================


def ethernet_ip(ctx):
    """The unit's Ethernet address from the System status screen. Stops the test when offline."""
    if ctx.caps.get("ethernet_ip"):
        return ctx.caps["ethernet_ip"]
    lines = menu_capture(ctx.dev, ["s"], r"^x\) Exit")
    status = next((l for l in lines if l.startswith("Ethernet:")), "")
    ip = next((m.group(1) for l in lines for m in [re.search(r"IPv4 Address: ([0-9.]+)", l)] if m), None)
    ctx.require("Online" in status and ip, f"Ethernet online with an address ({status}, {ip})")
    ctx.caps["ethernet_ip"] = ip
    return ip


def ensure_ntp_mode(ctx, timeout=90):
    """Put the unit in NTP mode (if it isn't) and leave the CLI so the main loop serves requests."""
    dev = ctx.dev
    if dev.get("setState") != str(SET_STATE_NTP):
        since = dev.mark()
        dev.set_state(SET_STATE_NTP)
        ctx.require(wait_state(ctx, NTP_STATE, timeout, since) is not None, "entered NTP mode")
    dev.exit_cli()


def wait_served(ctx, ip, timeout=300, port=123):
    """Poll until the server answers with stratum 1. Returns the reply (stops the test if none)."""
    deadline = time.time() + timeout
    while time.time() < deadline:
        r = query(ip, port=port, timeout=1.5)
        if r is not None and r.stratum == 1:
            return r
        time.sleep(2)
    ctx.require(False, f"NTP server answers with stratum 1 within {timeout} s")


def ready(ctx, timeout=300):
    """Ethernet address, NTP mode, and a synchronized server. Returns the address."""
    ip = ethernet_ip(ctx)
    ensure_ntp_mode(ctx)
    wait_served(ctx, ip, timeout)
    return ip


def to_rover(ctx, timeout=120):
    dev = ctx.dev
    since = dev.mark()
    dev.set_state(0)
    return wait_state(ctx, ROVER_STEADY, timeout, since)


def set_debug_ntp(dev, enable):
    """debugNtp (System > Debug Network > 20) is not in the CLI. Returns the previous value."""
    return dev.set_debug_software(20, "Debug NTP", enable, submenu="n")


# =====================================================================================
# Mode
# =====================================================================================


@test("N-NTP-01", "NTP mode: enter and leave by setState and the System menu, survives a reboot", suite="ntp",
      needs="ethernet", requires=ETHERNET_ONLY, timeout_s=600)
def ntp_mode(ctx):
    dev = ctx.dev
    ip = ethernet_ip(ctx)
    if dev.get("setState") != "0":
        ctx.require(to_rover(ctx) is not None, "starts from rover")

    since = dev.mark()
    dev.set_state(SET_STATE_NTP)
    t = wait_state(ctx, NTP_STATE, 60, since)
    ctx.require(t is not None, "setState 2 enters NTP mode")
    ctx.metric("enter_s", round(t, 1))
    ctx.check(dev.get("setState") == "2", "setState reads 2")
    # GET returns the state number (23, STATE_NTPSERVER_NOT_STARTED), although SET takes 0-3
    last = dev.get("lastState")
    ctx.check(last == "23", f"lastState reads STATE_NTPSERVER_NOT_STARTED, NTP mode is remembered ({last})")
    dev.exit_cli()
    synced = wait_state(ctx, NTP_SYNC, 30, since) is not None
    served = query(ip, timeout=2) if synced else None
    if synced:
        ctx.check(served is not None, "the synchronized server answers")

    since = hard_reboot(ctx)
    t = wait_state(ctx, NTP_STATE, 90, since)
    ctx.check(t is not None, "boots back into NTP mode")
    ctx.check(dev.get("setState") == "2", "setState reads 2 after the reboot")
    dev.exit_cli()
    if synced:
        r = None
        deadline = time.time() + 120
        while r is None and time.time() < deadline:
            r = query(ip, timeout=1.5)
        ctx.check(r is not None, "serves time again after the reboot")
        if r is not None:
            ctx.metric("served_after_boot_s", round(time.time() - dev.lines[since].t, 1))

    t = to_rover(ctx)
    ctx.require(t is not None, "setState 0 returns to rover")
    ctx.check(dev.wait_config_done(90) is not None, "rover GNSS configuration completes")
    dev.exit_cli()
    ctx.check(query(ip, timeout=2) is None, "no NTP answer in rover")

    # The System menu's N key
    dev.enter_menu()
    since = dev.mark()
    dev.write("s\r")
    dev.wait_for(r"^x\) Exit", 5, since)
    menu = dev.lines_since(since)
    ctx.check(any("N) Switch to NTP Server mode" in l for l in menu), "System menu offers NTP Server mode")
    time.sleep(0.3)
    mark = dev.mark()
    dev.write("N\r")
    dev.wait_for(r"^x\) Exit", 5, mark)
    time.sleep(0.3)
    mark = dev.mark()
    dev.write("x\r")
    dev.wait_for(r"^Menu: Main", 5, mark)
    dev.in_menu = True
    dev.exit_cli()
    ctx.check(wait_state(ctx, NTP_STATE, 60, since) is not None, "System menu N enters NTP mode")
    ctx.check(dev.get("setState") == "2", "setState reads 2 after the menu change")

    ctx.require(to_rover(ctx) is not None, "back to rover")
    dev.wait_config_done(90)


@test("N-NTP-02", "Unsynchronized: no time is served until GNSS time sets the clock", suite="ntp",
      needs="ethernet", requires=ETHERNET_ONLY, timeout_s=400)
def ntp_unsynced(ctx):
    """rtcSyncd is set once per boot and kept (until a time zone change), so the unsynchronized window
    is right after a reboot. Reboot in NTP mode and query from the moment Ethernet is up."""
    dev = ctx.dev
    ip = ethernet_ip(ctx)
    ensure_ntp_mode(ctx)
    was = set_debug_ntp(dev, True)
    try:
        since = hard_reboot(ctx)
        boot_t = dev.lines[since].t if since < len(dev.lines) else time.time()
        replies = []
        sent = 0
        have_sky = "sky" in ctx.args.have
        deadline = time.time() + (150 if have_sky else 60)
        sync_idx = None
        while time.time() < deadline:
            r = query(ip, timeout=0.4)
            sent += 1
            if r is not None:
                replies.append(r)
            if sync_idx is None:
                sync_idx, _ = dev.wait_for(NTP_SYNC, 0, since, raise_on_timeout=False)
            if sync_idx is not None and len(replies) >= 3:
                break
            time.sleep(0.2)
        ignored = [l for l in dev.lines_since(since) if "NTP request ignored" in l]
        sync_t = dev.lines[sync_idx].t if sync_idx is not None else None
        # The SYNC line can reach this computer a few hundred ms after the first reply (USB serial batching)
        early = [r for r in replies if sync_t is None or r.t4 < sync_t - 0.3]
        ctx.metric("requests", sent)
        ctx.metric("ignored_lines", len(ignored))
        if sync_t:
            ctx.metric("boot_to_sync_s", round(sync_t - boot_t, 1))
        ctx.check(not early, f"no reply before NTP_SYNC ({len(early)} early replies"
                  + (f", first stratum {early[0].stratum} LI {early[0].li}" if early else "") + ")")
        if ignored:
            ctx.check(True, f"requests while unsynchronized are dropped ({len(ignored)} 'NTP request ignored')")
        else:
            ctx.note("no request reached the server before it synchronized (Ethernet came up after the sync)")
        if have_sky:
            ctx.check(sync_t is not None, "reaches STATE_NTPSERVER_SYNC with sky")
            if sync_t:
                ctx.check(len(replies) > 0, "answers after SYNC")
                # Until the next resync (59 s) the time served is from the first sync after boot. Compare
                # it with the time after that resync: they should agree to a millisecond or so (F-069)
                first = [r.offset for r in replies]
                deadline = time.time() + 75
                last_ref = replies[-1].ref_raw
                after = []
                while time.time() < deadline and len(after) < 5:
                    r = query(ip, timeout=1)
                    if r is None:
                        continue
                    if r.ref_raw == last_ref and not after:
                        first.append(r.offset)
                    else:
                        after.append(r.offset)
                    time.sleep(1)
                if after:
                    error = statistics.median(first) - statistics.median(after)
                    ctx.metric("first_sync_error_ms", round(error * 1000, 3))
                    ctx.check(abs(error) < 0.01, f"the first sync after boot agrees with the next one "
                              f"({error * 1000:+.3f} ms) (F-069)")
                else:
                    ctx.note("no second resync seen within 75 s")
        else:
            ctx.check(sync_t is None and not replies, "no sky: stays unsynchronized and silent for 60 s")
        ctx.note("an unsynchronized server drops requests instead of answering with LI 3 / stratum 0 (by design)")
    finally:
        dev.exit_cli()
        if was is False:
            set_debug_ntp(dev, False)


# =====================================================================================
# Replies
# =====================================================================================


@test("N-NTP-03", "Reply fields: header, reference ID, timestamps, offset and delay", suite="ntp",
      needs="sky_ethernet", requires=ETHERNET_ONLY, timeout_s=400)
def ntp_reply_fields(ctx):
    dev = ctx.dev
    ip = ethernet_ip(ctx)
    poll = int(dev.get("ntpPollExponent"))
    precision = int(dev.get("ntpPrecision"))
    ref_id = dev.get("ntpReferenceId")
    root_delay_us = int(dev.get("ntpRootDelay"))
    root_disp_us = int(dev.get("ntpRootDispersion"))
    ready(ctx)

    replies = [query(ip) for _ in range(5)]
    replies = [r for r in replies if r]
    ctx.require(len(replies) == 5, f"5 of 5 queries answered ({len(replies)})")
    r = min(replies, key=lambda x: x.delay)
    ctx.check(len(r.raw) == 48, f"reply is 48 bytes ({len(r.raw)})")
    ctx.check(r.li == 0, f"leap indicator 0 ({r.li})")
    ctx.check(r.vn == 4, f"version 4 ({r.vn})")
    ctx.check(r.mode == 4, f"mode 4, server ({r.mode})")
    ctx.check(r.stratum == 1, f"stratum 1 ({r.stratum})")
    ctx.check(r.poll == poll, f"poll {poll} from ntpPollExponent ({r.poll})")
    ctx.check(r.precision == precision, f"precision {precision} from ntpPrecision ({r.precision})")
    ctx.check(abs(r.root_delay_raw / 65536 - root_delay_us / 1e6) < 2 / 65536,
              f"root delay {root_delay_us} us ({r.root_delay_raw / 65536 * 1e6:.0f} us)")
    ctx.check(abs(r.root_disp_raw / 65536 - root_disp_us / 1e6) < 2 / 65536,
              f"root dispersion {root_disp_us} us ({r.root_disp_raw / 65536 * 1e6:.0f} us)")
    ctx.check(r.ref_id_text == ref_id, f"reference ID '{ref_id}' ({r.ref_id!r})")
    ctx.check(all(x.org_raw == x.sent for x in replies), "originate timestamp echoes our transmit timestamp (5 of 5)")
    ctx.check(all(x.rec <= x.xmt for x in replies), "receive <= transmit timestamp (5 of 5)")
    age = r.rec - r.ref
    ctx.metric("ref_age_s", round(age, 1))
    ctx.check(0 <= age <= 65, f"reference timestamp 0-65 s before the receive timestamp ({age:.1f} s; "
              "resync every 59 s)")
    ctx.check(abs(r.ref % 1) < 0.001 or abs(r.ref % 1) > 0.999,
              f"reference timestamp on a whole second, the time pulse ({r.ref % 1:.6f})")

    proc = [(x.xmt - x.rec) * 1000 for x in replies]
    ctx.metric("server_ms", round(max(proc), 3))
    ctx.metric("delay_ms", round(r.delay * 1000, 3))
    ctx.metric("offset_vs_pc_ms", round(r.offset * 1000, 3))
    ctx.check(r.delay < 0.020, f"round trip under 20 ms on the LAN ({r.delay * 1000:.2f} ms)")

    ref = public_reference(ctx)
    if ref is None:
        ctx.note("no public NTP server answered: offset only against this computer")
        ctx.check(abs(r.offset) < 1.0, f"within 1 s of this computer ({r.offset * 1000:+.1f} ms)")
    else:
        host, pc_offset, pc_delay = ref
        evk_vs_ref = r.offset - pc_offset
        ctx.metric("pc_vs_public_ms", round(pc_offset * 1000, 2))
        ctx.metric("public_delay_ms", round(pc_delay * 1000, 2))
        ctx.metric("evk_vs_public_ms", round(evk_vs_ref * 1000, 2))
        ctx.note(f"this computer is {pc_offset * 1000:+.2f} ms from {host} (delay {pc_delay * 1000:.1f} ms); "
                 f"the unit is {r.offset * 1000:+.3f} ms from this computer, so {evk_vs_ref * 1000:+.2f} ms "
                 f"from {host}")
        # A public server over the internet is good to a few ms (half the delay at worst)
        bound = max(0.005, pc_delay / 2 + 0.002)
        whole = " (F-069: a whole second)" if abs(abs(evk_vs_ref) - 1) < 0.05 else ""
        ctx.check(abs(evk_vs_ref) < bound, f"unit within {bound * 1000:.1f} ms of {host} "
                  f"({evk_vs_ref * 1000:+.2f} ms){whole}")

    # Version: RFC 4330 has the server copy the request's version
    r3 = query(ip, vn=3)
    ctx.check(r3 is not None, "a version 3 request is answered")
    if r3:
        ctx.check(r3.vn == 3, f"version 3 request gets a version 3 reply ({r3.vn}) (F-068)")


@test("N-NTP-04", "Accuracy and stability: 100 queries over about 3.5 minutes", suite="ntp",
      needs="sky_ethernet", requires=ETHERNET_ONLY, timeout_s=600)
def ntp_stability(ctx):
    ip = ready(ctx)
    count = int(ctx.config.get("ntp_stability_queries", 100))
    interval = 2.0
    evk, refs, lost = [], [], 0
    host = None
    start = time.time()
    for i in range(count):
        if i % 10 == 0:
            ref = public_reference(ctx, tries=3)
            if ref:
                host = ref[0]
                refs.append((time.time() - start, ref[1], ref[2]))
        r = query(ip, timeout=1.5)
        if r is None:
            lost += 1
        else:
            evk.append(r)
        time.sleep(max(0, start + (i + 1) * interval - time.time()))
    ctx.metric("answered", f"{len(evk)}/{count}")
    ctx.check(lost == 0, f"every query answered ({lost} lost)")
    ctx.require(len(evk) >= count // 2, "enough replies to analyse")

    ctx.check(all(r.stratum == 1 and r.li == 0 and r.org_raw == r.sent for r in evk),
              "every reply stratum 1, LI 0, originate echoed")
    ctx.check(all(r.rec <= r.xmt for r in evk), "receive <= transmit in every reply")

    # The ESP32 clock is reset to the time pulse every ~59 s. The step at each resync is the
    # error it built up since the last one; a step of a whole second is a wrong sync (F-069).
    # Median of up to 3 replies each side of the resync, so one late reply doesn't count as drift.
    steps = []
    for i in range(1, len(evk)):
        a, b = evk[i - 1], evk[i]
        if b.ref_raw != a.ref_raw and b.t1 - a.t1 < 3 * interval:
            before = [r.offset for r in evk[max(0, i - 3):i] if r.ref_raw == a.ref_raw]
            after = [r.offset for r in evk[i:i + 3] if r.ref_raw == b.ref_raw]
            steps.append(((statistics.median(after) - statistics.median(before)) * 1e6, b.ref - a.ref, b))
    ctx.metric("resync_steps_us", ", ".join(f"{s:+.0f}" for s, _, _ in steps) or "none seen")
    wrong = [(s, r) for s, _, r in steps if abs(s) > 100000]
    ctx.check(not wrong, f"no resync moves the clock by more than 100 ms ("
              + (", ".join(f"{s / 1e6:+.3f} s at {time.strftime('%H:%M:%S', time.localtime(r.t1))}" for s, r in wrong)
                 or "none") + ") (F-069)")
    drift = [(s, span) for s, span, _ in steps if abs(s) <= 100000 and span > 0]
    if drift:
        ppm = [s / span for s, span in drift]
        worst = max(abs(s) for s, _ in drift)
        ctx.metric("esp32_clock_ppm", round(statistics.median(ppm), 2))
        ctx.metric("drift_before_resync_max_us", round(worst))
        ctx.note(f"{len(drift)} normal resyncs; the clock had drifted {worst:.0f} us at most before one "
                 f"(about {statistics.median(ppm):+.1f} ppm)")
        ctx.check(worst < 1000, f"under 1 ms of drift between resyncs ({worst:.0f} us)")

    # Statistics after the last wrong sync, so a whole-second error doesn't swamp them
    if wrong:
        evk = [r for r in evk if r.t1 >= wrong[-1][1].t1]
        ctx.note(f"statistics below use the {len(evk)} replies after the last wrong sync")
    offs = [r.offset * 1000 for r in evk]
    delays = [r.delay * 1000 for r in evk]
    proc = [(r.xmt - r.rec) * 1000 for r in evk]
    ctx.metric("offset_vs_pc_median_ms", round(statistics.median(offs), 3))
    ctx.metric("jitter_sd_ms", round(statistics.pstdev(offs), 3))
    ctx.metric("offset_p5_p95_ms", f"{percentile(offs, 5):.3f}..{percentile(offs, 95):.3f}")
    ctx.metric("delay_median_ms", round(statistics.median(delays), 3))
    ctx.metric("delay_max_ms", round(max(delays), 3))
    ctx.metric("server_median_ms", round(statistics.median(proc), 3))
    ctx.metric("server_max_ms", round(max(proc), 3))

    # Lowest-delay half: the LAN path and a busy main loop add less noise there
    best = sorted(evk, key=lambda r: r.delay)[:max(1, len(evk) // 2)]
    best_offs = [r.offset * 1000 for r in best]
    ctx.metric("jitter_sd_best_half_ms", round(statistics.pstdev(best_offs), 3))

    evk_slope = slope_per_minute([(r.t1 - start, r.offset * 1000) for r in evk])
    ctx.metric("drift_vs_pc_ms_per_min", round(evk_slope, 4))
    if len(refs) >= 2:
        ref_offs = [o * 1000 for _, o, _ in refs]
        ref_slope = slope_per_minute([(t, o * 1000) for t, o, _ in refs])
        ctx.metric("public_reference", host)
        ctx.metric("pc_vs_public_median_ms", round(statistics.median(ref_offs), 2))
        ctx.metric("public_spread_ms", round(max(ref_offs) - min(ref_offs), 2))
        ctx.metric("drift_vs_public_ms_per_min", round(evk_slope - ref_slope, 4))
        evk_vs_ref = statistics.median(offs) - statistics.median(ref_offs)
        ctx.metric("evk_vs_public_median_ms", round(evk_vs_ref, 2))
        ref_delay = min(d for _, _, d in refs) * 1000
        bound = max(5.0, ref_delay / 2 + 2)
        ctx.check(abs(evk_vs_ref) < bound, f"unit within {bound:.1f} ms of {host} ({evk_vs_ref:+.2f} ms)")
    else:
        ctx.note("no public NTP reference: drift is against this computer only")
    ctx.check(statistics.pstdev(best_offs) < 1.0, f"jitter under 1 ms ({statistics.pstdev(best_offs):.3f} ms SD)")

# =====================================================================================
# Load
# =====================================================================================


def burst(ip, n, gap=0.0):
    """Send n requests from one socket as fast as possible, then collect replies for 3 s.
    Returns (replies, sent transmit stamps)."""
    sent = {}
    replies = []
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.settimeout(0.05)
        base = time.time()
        for i in range(n):
            t1 = base + i * 1e-6  # Distinct transmit timestamps even within one clock tick
            packet = build_request(t1)
            sent[struct.unpack("!II", packet[40:48])] = time.time()
            s.sendto(packet, (ip, 123))
            if gap:
                time.sleep(gap)
        deadline = time.time() + 3
        while time.time() < deadline:
            try:
                data, _ = s.recvfrom(1024)
            except (socket.timeout, OSError):
                continue
            t4 = time.time()
            if len(data) >= 48:
                org = struct.unpack("!II", data[24:32])
                replies.append(NtpReply(data, sent.get(org, base), t4, org))
    return replies, sent


@test("N-NTP-05", "Load: bursts of 50 and 8 clients at once; replies valid and the unit responsive", suite="ntp",
      needs="sky_ethernet", requires=ETHERNET_ONLY, timeout_s=400)
def ntp_load(ctx):
    dev = ctx.dev
    ip = ready(ctx)

    answered = []
    for n in range(3):
        replies, sent = burst(ip, 50)
        valid = [r for r in replies if r.org_raw in sent and r.stratum == 1 and r.mode == 4]
        dupes = len(replies) - len({r.org_raw for r in replies})
        answered.append(len(valid))
        ctx.check(len(valid) == len(replies), f"burst {n + 1}: every reply valid ({len(valid)} of {len(replies)})")
        ctx.check(dupes == 0, f"burst {n + 1}: no duplicate replies ({dupes})")
        time.sleep(1)
    ctx.metric("burst50_answered", ",".join(map(str, answered)))

    # Paced at 1 ms: what a busy LAN of clients looks like
    replies, sent = burst(ip, 50, gap=0.001)
    ctx.metric("paced1ms_answered", f"{len(replies)}/50")
    replies, sent = burst(ip, 50, gap=0.010)
    ctx.metric("paced10ms_answered", f"{len(replies)}/50")
    ctx.check(len(replies) >= 48, f"50 requests 10 ms apart: at least 48 answered ({len(replies)})")

    results = []
    lock = threading.Lock()

    def client():
        for _ in range(25):
            r = query(ip, timeout=1.0)
            with lock:
                results.append(r)

    threads = [threading.Thread(target=client) for _ in range(8)]
    t0 = time.time()
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    elapsed = time.time() - t0
    ok = [r for r in results if r and r.stratum == 1 and r.org_raw == r.sent]
    lost = sum(1 for r in results if r is None)
    ctx.metric("clients8x25_answered", f"{len(ok)}/{len(results)}")
    ctx.metric("clients8x25_s", round(elapsed, 1))
    if ok:
        ctx.metric("clients_delay_p95_ms", round(percentile([r.delay * 1000 for r in ok], 95), 2))
    ctx.check(len(ok) == len(results) - lost, "every reply to the 8 clients valid")
    ctx.check(lost <= len(results) * 0.05, f"8 clients: at most 5% lost ({lost} of {len(results)})")

    # Still serving and still answering on USB
    after = [query(ip) for _ in range(5)]
    ctx.check(all(after), f"answers normally after the load ({sum(1 for r in after if r)} of 5)")
    t0 = time.time()
    value = dev.get("ntpPollExponent")
    ctx.check(time.time() - t0 < 3, f"USB command answered in {time.time() - t0:.1f} s ({value})")
    dev.exit_cli()


# =====================================================================================
# Settings
# =====================================================================================


@test("N-NTP-06", "Settings: poll, precision, root delay and dispersion, reference ID and port change the reply",
      suite="ntp", needs="sky_ethernet", requires=ETHERNET_ONLY, timeout_s=600)
def ntp_settings(ctx):
    dev = ctx.dev
    ip = ready(ctx)
    for name in ("ntpPollExponent", "ntpPrecision", "ntpRootDelay", "ntpRootDispersion", "ntpReferenceId"):
        ctx.restore.setdefault(name, dev.get(name))

    cases = [
        ("ntpPollExponent", "10", lambda r: r.poll == 10, lambda r: r.poll),
        ("ntpPrecision", "-10", lambda r: r.precision == -10, lambda r: r.precision),
        ("ntpRootDelay", "1500", lambda r: abs(r.root_delay_raw / 65536 * 1e6 - 1500) < 31,
         lambda r: round(r.root_delay_raw / 65536 * 1e6)),
        ("ntpRootDispersion", "250000", lambda r: abs(r.root_disp_raw / 65536 * 1e6 - 250000) < 31,
         lambda r: round(r.root_disp_raw / 65536 * 1e6)),
        ("ntpReferenceId", "PPS", lambda r: r.ref_id == b"PPS\0", lambda r: r.ref_id),
        ("ntpReferenceId", "GNSS", lambda r: r.ref_id == b"GNSS", lambda r: r.ref_id),
    ]
    for name, value, ok, shown in cases:
        dev.set(name, value)
        ctx.check(dev.get(name) == value, f"{name} reads back {value}")
        dev.exit_cli()
        r = query(ip)
        ctx.check(r is not None and ok(r), f"{name} {value} shows in the reply ({shown(r) if r else 'no reply'})")

    # Limits: the NTP menu refuses these; SPSET should too
    bad = [("ntpPollExponent", "2"), ("ntpPollExponent", "18"), ("ntpPrecision", "1"), ("ntpPrecision", "-31"),
           ("ntpRootDelay", "1000001"), ("ntpRootDispersion", "1000001"), ("ethernetNtpPort", "0")]
    accepted = []
    for name, value in bad:
        before = dev.get(name)
        r = dev.try_set(name, value)
        if r.is_ok:
            accepted.append(f"{name} {value}")
            dev.set(name, before)
    ctx.check(not accepted, f"SPSET refuses values outside the NTP menu limits (accepted: "
              f"{', '.join(accepted) or 'none'}) (F-066)")
    r = dev.try_set("ntpReferenceId", "ABCDE")
    got = dev.get("ntpReferenceId")
    ctx.check(r.is_error or got == "ABCD", f"a 5 character reference ID is refused or cut to 4 ({r.raw}, now {got!r})")

    for name in ("ntpPollExponent", "ntpPrecision", "ntpRootDelay", "ntpRootDispersion", "ntpReferenceId"):
        dev.set(name, ctx.restore[name])
    dev.exit_cli()
    r = query(ip)
    ctx.check(r is not None and r.poll == int(ctx.restore["ntpPollExponent"])
              and r.ref_id_text == ctx.restore["ntpReferenceId"], "restored values show in the reply")

    # Port: the UDP socket is opened when the server starts
    port = int(dev.get("ethernetNtpPort"))
    ctx.restore.setdefault("ethernetNtpPort", str(port))
    new_port = 1123 if port != 1123 else 1124
    dev.set("ethernetNtpPort", new_port)
    dev.exit_cli()
    time.sleep(2)
    live = query(ip, port=new_port, timeout=1.5) is not None
    ctx.metric("new_port_without_restart", live)
    ctx.note(f"port {new_port} {'answers' if live else 'does not answer'} before NTP mode restarts")
    to_rover(ctx)
    ensure_ntp_mode(ctx)
    r = wait_served(ctx, ip, 60, port=new_port)
    ctx.check(r is not None, f"answers on port {new_port} after NTP mode restarts")
    ctx.check(query(ip, port=port, timeout=1.5) is None, f"no longer answers on port {port}")
    dev.set("ethernetNtpPort", port)
    to_rover(ctx)
    ensure_ntp_mode(ctx)
    ctx.check(wait_served(ctx, ip, 60) is not None, f"answers on port {port} again")


# =====================================================================================
# Robustness
# =====================================================================================


@test("N-NTP-07", "Short, long, malformed and wrong-mode packets: no crash, only client requests answered",
      suite="ntp", needs="sky_ethernet", requires=ETHERNET_ONLY, timeout_s=400)
def ntp_malformed(ctx):
    dev = ctx.dev
    ip = ready(ctx)
    rng = random.Random(1234)
    now = time.time()
    cases = [
        ("empty", b"", False),
        ("1 byte", b"\x23", False),
        ("47 bytes", build_request(now)[:47], False),
        ("48 bytes, version 1", build_request(now, vn=1), True),
        ("48 bytes, version 2", build_request(now, vn=2), True),
        ("48 bytes, version 3", build_request(now, vn=3), True),
        ("48 bytes, LI 3", build_request(now, li=3), True),
        ("68 bytes (with a key ID and digest)", build_request(now, length=68), True),
        ("1000 bytes", build_request(now, length=1000), True),
        ("48 bytes, mode 0 (reserved)", build_request(now, mode=0), False),
        ("48 bytes, mode 2 (symmetric passive)", build_request(now, mode=2), False),
        ("48 bytes, mode 4 (server)", build_request(now, mode=4), False),
        ("48 bytes, mode 5 (broadcast)", build_request(now, mode=5), False),
        ("12 bytes, mode 6 (control, READSTAT)", bytes([0x16, 0x01]) + bytes(10), False),
        ("48 bytes, mode 6 (control)", build_request(now, mode=6), False),
        ("8 bytes, mode 7 (private, monlist)", bytes([0x17, 0x00, 0x03, 0x2A]) + bytes(4), False),
        ("48 bytes, mode 7 (private)", build_request(now, mode=7), False),
        ("48 random bytes", bytes(rng.getrandbits(8) for _ in range(48)), None),
        ("48 bytes of 0xFF", b"\xff" * 48, None),
    ]
    answered_wrong, missing, crashed = [], [], []
    for label, payload, expect in cases:
        reply = send_raw(ip, payload, wait=1.0)
        got = reply is not None
        detail = ""
        if got and len(reply) >= 48:
            detail = f" (mode {reply[0] & 7}, VN {(reply[0] >> 3) & 7}, {len(reply)} bytes)"
        ctx.note(f"{label}: {'answered' + detail if got else 'no reply'}")
        if expect is True and not got:
            missing.append(label)
        if expect is False and got:
            answered_wrong.append(label)
        if query(ip, timeout=2) is None:
            crashed.append(label)
    ctx.check(not crashed, f"a normal request is answered after every packet (not after: {', '.join(crashed) or '-'})")
    ctx.check(not missing, f"valid client requests answered (missing: {', '.join(missing) or 'none'})")
    ctx.check(not answered_wrong, f"short and non-client packets not answered (answered: "
              f"{', '.join(answered_wrong) or 'none'}) (F-067)")
    t0 = time.time()
    dev.get("ntpPollExponent")
    ctx.check(time.time() - t0 < 3, "USB commands still answered")
    dev.exit_cli()


# =====================================================================================
# Diagnostics
# =====================================================================================

DIAG_FROM = re.compile(r"NTP request from:\s+Remote IP: ([0-9.]+)\s+Remote Port: (\d+)")
DIAG_TS = re.compile(r"^(Originate Timestamp \(Client Transmit\)|Received Timestamp|Reference Timestamp \(Last Sync\)|"
                     r"Transmit Timestamp):\s+(\d+)\.(\d{6})")


@test("N-NTP-08", "Debug NTP prints the request and timestamps that match the reply", suite="ntp",
      needs="sky_ethernet", requires=ETHERNET_ONLY, timeout_s=300)
def ntp_diagnostics(ctx):
    dev = ctx.dev
    ip = ready(ctx)
    was = set_debug_ntp(dev, True)
    try:
        ensure_ntp_mode(ctx)
        me = local_address(ip)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.settimeout(2)
            since = dev.mark()
            t1 = time.time()
            packet = build_request(t1)
            s.sendto(packet, (ip, 123))
            data, _ = s.recvfrom(1024)
            r = NtpReply(data, t1, time.time(), struct.unpack("!II", packet[40:48]))
            port = s.getsockname()[1]
        idx, _ = dev.wait_for(r"^Transmit Timestamp:", 3, since, raise_on_timeout=False)
        lines = dev.lines_since(since)
        ctx.require(idx is not None, "Debug NTP prints the request")
        m = next((DIAG_FROM.search(l) for l in lines if DIAG_FROM.search(l)), None)
        ctx.check(m is not None and m.group(1) == me and int(m.group(2)) == port,
                  f"request from {me} port {port} ({m.group(0) if m else 'no line'})")
        ts = {}
        for l in lines:
            mt = DIAG_TS.match(l)
            if mt:
                ts[mt.group(1).split()[0]] = (int(mt.group(2)), int(mt.group(3)))
        expect = {"Originate": r.org_raw, "Received": r.rec_raw, "Reference": r.ref_raw, "Transmit": r.xmt_raw}
        for name, (sec, frac) in expect.items():
            got = ts.get(name)
            want = (sec, fraction_to_micros(frac))
            ctx.check(got is not None and got[0] == want[0] and abs(got[1] - want[1]) <= 1,
                      f"{name} printed as {got} matches the packet {want}")

        since = dev.mark()
        send_raw(ip, b"\x23" + bytes(19), wait=0.5)
        idx, m = dev.wait_for(r"Invalid size: (\d+)", 3, since, raise_on_timeout=False)
        ctx.check(idx is not None and m.group(1) == "20", f"a 20 byte packet prints Invalid size: 20 "
                  f"({m.group(0) if m else 'nothing'})")
    finally:
        dev.exit_cli()
        if was is False:
            set_debug_ntp(dev, False)


# =====================================================================================
# Time zone
# =====================================================================================

TZ_LINE = re.compile(r"z\) Set time zone offset: (-?\d+):(-?\d+):(-?\d+)")


def set_time_zone(dev, hours, minutes, seconds):
    """System menu z: three prompts. Returns (offset before, offset after) as the menu shows them."""
    dev.exit_cli()
    dev.enter_menu()
    since = dev.mark()
    dev.write("s\r")
    dev.wait_for(r"^x\) Exit", 5, since)
    m = next((TZ_LINE.search(l) for l in dev.lines_since(since) if TZ_LINE.search(l)), None)
    before = tuple(int(x) for x in m.groups()) if m else None
    # The prompts don't end in a newline, so they show in the log only with the next line: pace the
    # answers instead of waiting for each prompt
    mark = dev.mark()
    for key in ("z", hours, minutes, seconds):
        time.sleep(0.6)
        dev.write(f"{key}\r")
    idx, m = dev.wait_for(TZ_LINE, 5, mark)
    after = tuple(int(x) for x in m.groups())
    dev.wait_for(r"^x\) Exit", 5, idx)
    time.sleep(0.3)
    mark = dev.mark()
    dev.write("x\r")
    dev.wait_for(r"^Menu: Main", 5, mark)
    dev.in_menu = True
    dev.exit_cli()
    return before, after


@test("N-NTP-09", "A time zone offset does not change the time served (NTP is UTC)", suite="ntp",
      needs="sky_ethernet", requires=ETHERNET_ONLY, timeout_s=400)
def ntp_time_zone(ctx):
    dev = ctx.dev
    ip = ready(ctx)
    base = [query(ip) for _ in range(3)]
    base = [r.offset for r in base if r]
    ctx.require(base, "answers before the change")
    lines = menu_capture(dev, ["s"], r"^x\) Exit")
    m = next((TZ_LINE.search(l) for l in lines if TZ_LINE.search(l)), None)
    ctx.require(m is not None, "time zone read from the System menu")
    before = tuple(int(x) for x in m.groups())
    try:
        since = dev.mark()
        _, after = set_time_zone(dev, -7, -30, 0)
        ctx.require(after == (-7, -30, 0), f"time zone set to -07:30 ({after})")
        ctx.metric("time_zone_before", ":".join(map(str, before)))
        ctx.check(wait_state(ctx, r"--> STATE_NTPSERVER_NO_SYNC", 10, since) is not None,
                  "the time zone change drops to NO_SYNC")
        ctx.check(wait_state(ctx, NTP_SYNC, 30, since) is not None, "and synchronizes again")
        r = wait_served(ctx, ip, 30)
        off = [x.offset for x in (r, query(ip), query(ip)) if x]
        delta = (statistics.median(off) - statistics.median(base)) * 1000
        ctx.metric("change_ms", round(delta, 3))
        ctx.check(abs(delta) < 5, f"time served unchanged by a -07:30 time zone ({delta:+.3f} ms)")
        ctx.check(abs(r.rec - r.ref) < 70, f"reference timestamp in UTC too ({r.rec - r.ref:.1f} s old)")
    finally:
        since = dev.mark()
        _, after = set_time_zone(dev, *before)
        ctx.check(after == before, f"time zone restored to {before} ({after})")
        wait_state(ctx, NTP_SYNC, 30, since)
        dev.exit_cli()


# =====================================================================================
# GNSS time lost (holdover)
# =====================================================================================


def ubx_frame(cls, mid, payload=b""):
    body = bytes([cls, mid]) + struct.pack("<H", len(payload)) + payload
    a = b = 0
    for x in body:
        a = (a + x) & 0xFF
        b = (b + a) & 0xFF
    return b"\xb5\x62" + body + bytes([a, b])


def zed_unique_id(port):
    """UBX-SEC-UNIQID over the ZED's USB port, as the hex string the firmware shows in gnssModuleInfo."""
    import serial

    with serial.Serial(port, 115200, timeout=0.2) as zed:
        zed.reset_input_buffer()
        zed.write(ubx_frame(0x27, 0x03))
        data, deadline = b"", time.time() + 2
        while time.time() < deadline:
            data += zed.read(4096)
            i = data.find(b"\xb5\x62\x27\x03")
            if i >= 0 and len(data) >= i + 6:
                length = struct.unpack("<H", data[i + 4:i + 6])[0]
                if len(data) >= i + 6 + length:
                    payload = data[i + 6:i + 6 + length]
                    return payload[4:].hex().upper()  # version, 3 reserved, then the 5 or 6 byte ID
    return None


def zed_gnss(port, start):
    """UBX-CFG-RST on the ZED's USB port: controlled GNSS stop (0x08) or start (0x09). Keeps the
    configuration and the battery-backed data (hot start)."""
    import serial

    with serial.Serial(port, 115200, timeout=0.5) as zed:
        zed.write(ubx_frame(0x06, 0x04, struct.pack("<HBB", 0x0000, 0x09 if start else 0x08, 0)))
        zed.flush()
        time.sleep(0.3)


@test("N-NTP-10", "GNSS time lost: the server stops claiming stratum 1 (ZED GNSS stopped over its USB)",
      suite="ntp", needs="sky_ethernet",
      requires=lambda c: ETHERNET_ONLY(c) or (None if c.get("zed_usb") else "needs --zed-usb (the ZED's USB port)"),
      timeout_s=900)
def ntp_holdover(ctx):
    dev = ctx.dev
    port = ctx.caps["zed_usb"]
    # Stopping the wrong receiver would disturb another unit on the bench: the port must be this unit's ZED
    zed_id = zed_unique_id(port)
    if not zed_id or zed_id not in ctx.caps.get("gnssModuleInfo", "").upper():
        ctx.skip(f"{port} is not this unit's ZED (SEC-UNIQID {zed_id}, unit reports "
                 f"'{ctx.caps.get('gnssModuleInfo', '')}')")
    ip = ready(ctx)
    hold = int(ctx.config.get("ntp_holdover_s", 240))
    base = [r for r in (query(ip) for _ in range(5)) if r]
    ctx.require(base, "answers before the GNSS stops")
    base_off = statistics.median(r.offset for r in base)
    samples = []
    since = dev.mark()
    stopped = time.time()
    try:
        zed_gnss(port, start=False)
        while time.time() - stopped < hold:
            r = query(ip, timeout=1.5)
            samples.append((time.time() - stopped, r))
            time.sleep(5)
    finally:
        zed_gnss(port, start=True)
    lines = dev.lines_since(since)
    left = [l for l in lines if "--> STATE_NTPSERVER_NO_SYNC" in l]
    served = [(t, r) for t, r in samples if r is not None]
    still_synced = [(t, r) for t, r in served if r.stratum == 1 and r.li == 0]
    last_ref = max((r.ref for _, r in served), default=None)
    ctx.metric("hold_s", hold)
    ctx.metric("answered", f"{len(served)}/{len(samples)}")
    ctx.metric("stratum1_LI0_answers", len(still_synced))
    if served:
        drift = [(t, (r.offset - base_off) * 1000) for t, r in served]
        ctx.metric("holdover_error_end_ms", round(drift[-1][1], 3))
        ctx.metric("holdover_ms_per_min", round(slope_per_minute(drift), 4))
        ctx.note(f"free running for {hold} s: {drift[-1][1]:+.3f} ms from the GNSS time "
                 f"({slope_per_minute(drift) / 60 * 1000:+.1f} ppm)")
        if last_ref:
            ctx.metric("last_ref_age_s", round(served[-1][1].rec - last_ref, 1))
    late = [(t, r) for t, r in still_synced if t > 120]
    ctx.check(left or not late, f"the server leaves SYNC or stops claiming stratum 1 within 120 s of losing GNSS "
              f"time ({len(late)} stratum 1 answers after 120 s, last at {late[-1][0]:.0f} s) (F-065)"
              if late else "the server stops claiming stratum 1 within 120 s of losing GNSS time")

    # GNSS back: resynchronizes
    t0 = time.time()
    deadline = t0 + 180
    resynced = False
    while time.time() < deadline:
        r = query(ip, timeout=1.5)
        if r is not None and r.stratum == 1 and r.rec - r.ref < 8:
            resynced = True
            break
        time.sleep(3)
    ctx.check(resynced, "a fresh time pulse sync within 180 s of the GNSS restarting")
    if resynced:
        ctx.metric("resync_s", round(time.time() - t0, 1))
        after = [x.offset for x in (r, query(ip), query(ip)) if x]
        ctx.check(abs(statistics.median(after) - base_off) < 0.002,
                  f"back within 2 ms of the time before ({(statistics.median(after) - base_off) * 1000:+.3f} ms)")
