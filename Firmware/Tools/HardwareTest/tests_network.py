######################################################################################
#
# tests_network.py
#
# Network tests over WiFi. They need an access point with internet access in
# hwtest_config.json (wifi_ssid, wifi_password) and --have wifi. The NTRIP client test
# uses the caster in the unit's settings unless hwtest_config.json names one.
#
# The NTRIP server, TCP/UDP and Web Config tests also need this computer to reach the
# unit over the network (the same LAN as the access point). The computer runs a small
# local caster and opens TCP/UDP sockets, so its firewall must let Python accept
# connections and UDP broadcasts.
#
######################################################################################

import hashlib
import re
import socket
import ssl
import threading
import time
import urllib.request

from testlib import test
from tests_quick import BASE_FIXED_STEADY, ROVER_STEADY, wait_state

UPTIME_PATTERN = re.compile(r"^NTRIP Client (.+?) - .*Uptime: (\d+) (\d+):(\d+):(\d+)\.(\d+)")


def wifi_ready(ctx):
    """Make sure the unit knows the configured WiFi network. Uses slot 0 when no slot has it."""
    dev = ctx.dev
    ssid = ctx.config.get("wifi_ssid")
    ctx.require(bool(ssid), "wifi_ssid set in hwtest_config.json")
    for slot in range(4):
        if dev.get(f"wifiNetwork_{slot}SSID") == ssid:
            return
    ctx.set_temp("wifiNetwork_0SSID", f'"{ssid}"')
    ctx.set_temp("wifiNetwork_0Password", f'"{ctx.config.get("wifi_password", "")}"')
    dev.exe("SAVE")


def system_status(dev):
    """Lines of the System menu's status display (menu s), then back out of the menus."""
    dev.exit_cli()
    dev.enter_menu()
    since = dev.mark()
    dev.write("s\r")
    idx, _ = dev.wait_for(r"^Menu: System", 10.0, since)
    dev.wait_for(r"^x\) Exit", 5.0, idx)
    lines = dev.lines_since(since)
    dev.write("x\r")
    dev.wait_for(r"^Menu: Main", 5.0, idx)
    dev.in_menu = True
    dev.exit_cli()
    return lines


def ntrip_uptime_seconds(lines):
    for line in lines:
        m = UPTIME_PATTERN.match(line.strip())
        if m:
            days, hours, minutes, seconds = (int(m.group(i)) for i in range(2, 6))
            return m.group(1), ((days * 24 + hours) * 60 + minutes) * 60 + seconds
    return None, None


@test("Q-FW-01", "SPEXE,CHECKFIRMWARE reports the firmware check", needs="wifi", timeout_s=180)
def check_firmware(ctx):
    dev = ctx.dev
    wifi_ready(ctx)
    since = dev.mark()
    r = dev.exe("CHECKFIRMWARE")
    ctx.check(r.raw.startswith("$SPEXE,CHECKFIRMWARE,OK"), f"CHECKFIRMWARE answers OK ({r.raw})")
    # The command leaves the menus so the OTA state machine can run
    dev.in_cli = dev.in_menu = False
    # The result, or an error such as No Internet (CHECKFIRMWARE) or No Server (newSubsystemFirmware). Over USB
    # a network that doesn't come up is only printed (the No Internet reply goes to a BLE client).
    idx, m = dev.wait_for(r"^\$(SPGET,newSubsystemFirmware|SPEXE,CHECKFIRMWARE),(?!OK\*)(.*)\*[0-9A-F]{2}$"
                          r"|^Firmware update failed to connect to the network", 120.0, since, raise_on_timeout=False)
    ctx.require(idx is not None, "firmware check answers within 120 s")
    ctx.require(m.group(0).startswith("$"), f"WiFi connects for the check ({m.group(0)})")
    ctx.metric("result", m.group(0))
    ctx.metric("check_s", round(dev.lines[idx].t - dev.lines[since].t, 1))
    ctx.check("ERROR" not in m.group(2), f"firmware check succeeds ({m.group(0)})")


def start_ntrip_client(ctx):
    """Point the NTRIP client at the configured caster, enable it in rover and wait for the connection.
    Returns the log index of the connection line."""
    dev = ctx.dev
    # rtk2go sandboxes or bans a client without a valid email as its user name, so don't connect without one
    host = ctx.config.get("caster_host") or dev.get("ntripClientCasterHost")
    if "rtk2go" in host.lower() and "@" not in ctx.config.get("caster_user", ""):
        ctx.skip("rtk2go needs a valid email: set caster_user in hwtest_config.json")
    wifi_ready(ctx)
    for key, setting in (("caster_host", "ntripClientCasterHost"), ("caster_port", "ntripClientCasterPort"),
                         ("caster_mountpoint", "ntripClientMountPoint"), ("caster_user", "ntripClientCasterUser"),
                         ("caster_password", "ntripClientCasterUserPW")):
        if ctx.config.get(key):
            value = ctx.config[key]
            ctx.set_temp(setting, value if isinstance(value, int) else f'"{value}"')
    if dev.get("setState") != "0":
        dev.set_state(0)
    if "sky" not in (ctx.args.have or []):
        # With GGA transmission on, the client waits for a fix before connecting
        ctx.set_temp("ntripClientTransmitGGA", 0)
    since = dev.mark()
    ctx.set_temp("enableNtripClient", 1)
    dev.exe("SAVE")
    dev.exit_cli()

    idx, m = dev.wait_for(r"^NTRIP Client connected to (.+)", 120.0, since, raise_on_timeout=False)
    ctx.require(idx is not None, "NTRIP client reaches the caster within 120 s")
    ctx.metric("connect_s", round(dev.lines[idx].t - dev.lines[since].t, 1))
    # rtk2go answers a missing or bad email user name with a sandbox or banned error
    ctx.require("responded with" not in m.group(1), f"caster accepts the client: {m.group(0)}")
    return idx


@test("Q-NTRIPC-01", "NTRIP client connects over WiFi and receives RTCM", needs="wifi", timeout_s=240)
def ntrip_client(ctx):
    dev = ctx.dev
    idx = start_ntrip_client(ctx)

    # The uptime counts up only while RTCM keeps arriving
    time.sleep(5)
    first = system_status(dev)
    wifi = [l.strip() for l in first if l.strip().startswith("WiFi Station")]
    ctx.note("; ".join(wifi))
    state1, up1 = ntrip_uptime_seconds(first)
    time.sleep(20)
    state2, up2 = ntrip_uptime_seconds(system_status(dev))
    ctx.metric("ntrip_uptime_s", [up1, up2])
    ctx.check(up1 is not None and up2 is not None and up2 >= up1 + 15,
              f"RTCM keeps arriving: uptime {up1} -> {up2} s over 20 s ({state1} / {state2})")
    failed = [l for l in dev.lines_since(idx) if "NTRIP Client connection" in l and "failed" in l]
    ctx.check(not failed, "no NTRIP client connection failures")

    # The CLI reports the NTRIP client's RTCM as an active correction source, seen within the last few seconds
    since = dev.mark()
    resp = dev.command("SPGET,correctionsStatus")
    rows = [l for l in dev.lines_since(since) if l.startswith("$SPCOR,")]
    ctx.check(not resp.is_error and len(rows) == int(resp.fields[1]),
              f"correctionsStatus: {len(rows)} $SPCOR rows, count {resp.fields[1:2]}")
    tcp = next((r for r in rows if '"TCP (NTRIP)"' in r), None)
    ctx.note(f"correctionsStatus TCP (NTRIP): {tcp}")
    fields = tcp.split("*")[0].split(",") if tcp else []
    ctx.check(len(fields) == 6 and fields[3] == "1" and fields[5] and float(fields[5]) < 5,
              f"correctionsStatus: TCP (NTRIP) active and seen in the last 5 s ({tcp})")


# =====================================================================================
# Helpers for tests that reach the unit over the LAN
# =====================================================================================

STATION_ONLINE = r"^WiFi: Station online \((.*): ([0-9.]+)\)"
# F-025 (firmware before the fix) could report 0.0.0.0 first: the real address follows
STATION_ONLINE_IP = r"^WiFi: Station online \((.*): ((?!0\.0\.0\.0\))[0-9.]+)\)"
STATUS_STATION_IP = r"WiFi Station Online, ()((?!0\.0\.0\.0\b)[0-9.]+)"  # The status screen: "*1: WiFi Station Online, ip"
NMEA_SENTENCE = re.compile(r"^\$(G[A-Z]{4}|P[A-Z]{3,7}),[^*]*\*([0-9A-F]{2})$")  # GNSS and proprietary ($PSPN)


def nmea_ok(line):
    m = NMEA_SENTENCE.match(line)
    if not m:
        return False
    cs = 0
    for c in line[1:line.index("*")]:
        cs ^= ord(c)
    return cs == int(m.group(2), 16)


def ethernet_ip(ctx, timeout=30.0):
    """The unit's Ethernet address while Ethernet is online (EVK with --have ethernet), else None. Ethernet is
    then the default interface: the network services run over it and the WiFi station is not started."""
    if not ctx.caps.get("has_ethernet") or "ethernet" not in (ctx.args.have or []):
        return None
    deadline = time.time() + timeout
    while True:
        in_ethernet, ip = False, None
        for line in system_status(ctx.dev):
            text = line.text if hasattr(line, "text") else str(line)
            if text.startswith("Ethernet:"):
                in_ethernet = "Online" in text
            elif in_ethernet:
                m = re.match(r"^\s+IPv4 Address: ([0-9.]+)", text)
                if m:
                    ip = m.group(1)
                    break
                if not text.startswith(" "):
                    in_ethernet = False
        if ip or time.time() >= deadline:
            return ip
        time.sleep(5)


def wait_station_ip(ctx, since, timeout=90.0):
    """The unit's station IP: on a unit with Ethernet online, its Ethernet address. Otherwise the WiFi station:
    the online line after 'since', else the last one before it while WiFi is still up."""
    dev = ctx.dev
    ip = ethernet_ip(ctx)
    if ip:
        ctx.note(f"Ethernet online ({ip}): network services run over Ethernet")
        ctx.metric("unit_ip", ip)
        return ip
    idx, m = dev.wait_for(STATION_ONLINE_IP, timeout, since, raise_on_timeout=False)
    if idx is None:
        for line in reversed(dev.lines[:since]):
            if "Station offline" in line.text or "lost IPv" in line.text:
                break
            # The station may have come up before this run's log started: the status screen printed at
            # discovery still names its address
            m = re.match(STATION_ONLINE_IP, line.text) or re.search(STATUS_STATION_IP, line.text)
            if m:
                break
    ctx.require(m is not None, f"WiFi station online within {timeout:.0f} s")
    ctx.metric("unit_ip", m.group(2))
    return m.group(2)


def same_subnet_ip(unit_ip):
    """This computer's address on the unit's /24, or None. A VPN or second network adapter can hold a more
    specific route to the units' subnet than the Wi-Fi adapter that is actually on it; traffic sent from the
    Wi-Fi address goes out the Wi-Fi adapter (Windows strong host model)."""
    prefix = unit_ip.rsplit(".", 1)[0] + "."
    try:
        addresses = {a[4][0] for a in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET)}
    except OSError:
        return None
    return next((a for a in sorted(addresses) if a.startswith(prefix)), None)


_create_connection = socket.create_connection


def _create_connection_same_subnet(address, *args, **kwargs):
    """socket.create_connection, sending from this computer's address on the destination's /24 when it has one."""
    # http.client passes (address, timeout, source_address) positionally, source_address usually None
    args = list(args)
    source = kwargs.pop("source_address", args.pop(1) if len(args) > 1 else None)
    host = address[0]
    if not source and re.match(r"^\d+\.\d+\.\d+\.\d+$", str(host)) and not host.startswith("127."):
        local = same_subnet_ip(host)
        if local:
            source = (local, 0)
    return _create_connection(address, *args, source_address=source, **kwargs)


socket.create_connection = _create_connection_same_subnet  # Every test's TCP and HTTP connections to units


def local_ip_for(unit_ip):
    """This computer's address the unit can reach: on the unit's /24 if it has one, else on the route to it."""
    local = same_subnet_ip(unit_ip)
    if local:
        return local
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect((unit_ip, 9))
        return s.getsockname()[0]
    finally:
        s.close()


def start_station(ctx):
    """Bring the WiFi station up in rover, with the TCP server as its consumer. Returns the log mark from
    before the start."""
    dev = ctx.dev
    wifi_ready(ctx)
    since = dev.mark()
    if dev.get("setState") != "0":
        dev.set_state(0)
    ctx.set_temp("tcpOverWiFiStation", 1)
    ctx.set_temp("enableTcpServer", 1)
    dev.exe("SAVE")
    dev.exit_cli()
    return since


def return_to_rover(ctx):
    dev = ctx.dev
    if dev.get("setState") != "0":
        since = dev.mark()
        dev.set_state(0)
        wait_state(ctx, ROVER_STEADY, 90, since)


def crc24q(data):
    crc = 0
    for byte in data:
        crc ^= byte << 16
        for _ in range(8):
            crc <<= 1
            if crc & 0x1000000:
                crc ^= 0x1864CFB
    return crc & 0xFFFFFF


class LocalCaster:
    """A minimal NTRIP caster for one NTRIP server (base): accepts the SOURCE or POST request, answers
    OK and counts the RTCM3 frames that follow."""

    def __init__(self, port):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("", port))
        self.sock.listen(1)
        self.sock.settimeout(1.0)
        self.request = ""
        self.bytes = 0
        self.frames = 0
        self.bad_frames = 0
        self.stop = False
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def _run(self):
        while not self.stop:
            try:
                conn, _ = self.sock.accept()
            except socket.timeout:
                continue
            conn.settimeout(1.0)
            head = b""
            while b"\r\n\r\n" not in head and not self.stop:
                try:
                    chunk = conn.recv(1024)
                except socket.timeout:
                    continue
                if not chunk:
                    break
                head += chunk
            header, _, buf = head.partition(b"\r\n\r\n")
            self.request = header.decode(errors="replace")
            first = self.request.split("\r\n")[0]
            # NTRIP rev1 (SOURCE) gets ICY 200 OK, rev2 (POST) gets HTTP 200
            conn.sendall(b"ICY 200 OK\r\n\r\n" if first.startswith("SOURCE") else
                         b"HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n")
            while not self.stop:
                try:
                    chunk = conn.recv(4096)
                except socket.timeout:
                    continue
                except OSError:
                    break
                if not chunk:
                    break
                self.bytes += len(chunk)
                buf = self._frames(buf + chunk)
            conn.close()

    def _frames(self, buf):
        """Count RTCM3 frames: 0xD3, 6 bits zero, 10 bit length, payload, 3 byte CRC."""
        while True:
            start = buf.find(b"\xd3")
            if start < 0:
                return b""
            buf = buf[start:]
            if len(buf) < 3:
                return buf
            length = ((buf[1] & 0x03) << 8) | buf[2]
            if len(buf) < length + 6:
                return buf
            if crc24q(buf[:length + 3]) == int.from_bytes(buf[length + 3:length + 6], "big"):
                self.frames += 1
                buf = buf[length + 6:]
            else:
                self.bad_frames += 1
                buf = buf[1:]

    def close(self):
        self.stop = True
        self.thread.join(3)
        self.sock.close()


# =====================================================================================
# Tests that reach the unit over the LAN
# =====================================================================================


# A fixed base without a fix never transmits RTCM, so the test needs sky
@test("Q-NTRIPS-01", "Fixed base pushes RTCM to a caster (a local one on this computer)", needs="sky_wifi",
      timeout_s=360)
def ntrip_server(ctx):
    dev = ctx.dev
    port = int(ctx.config.get("local_caster_port", 2102))
    mount = "hwtest"
    # Bring WiFi up first, to learn this computer's address on the unit's network
    unit_ip = wait_station_ip(ctx, start_station(ctx))
    host = local_ip_for(unit_ip)
    caster = LocalCaster(port)
    try:
        ctx.note(f"local caster {host}:{port}/{mount}, unit {unit_ip}")
        ctx.set_temp("ntripServerCasterHost_0", f'"{host}"')
        ctx.set_temp("ntripServerCasterPort_0", port)
        ctx.set_temp("ntripServerMountPoint_0", f'"{mount}"')
        ctx.set_temp("ntripServerMountPointPW_0", '"hwtest"')
        ctx.set_temp("ntripServerCasterUser_0", '""')
        ctx.set_temp("ntripServerCasterEnabled_0", 1)
        ctx.set_temp("enableNtripServer", 1)
        ctx.set_temp("fixedBase", 1)
        dev.exe("SAVE")
        since = dev.mark()
        dev.set_state(1)
        ctx.check(wait_state(ctx, BASE_FIXED_STEADY, 120, since) is not None, "fixed base transmitting")
        idx, m = dev.wait_for(r"^NTRIP Server 0 connected to (.*)", 120, since, raise_on_timeout=False)
        if idx is None and any("NTRIP Server 0 connection to NTRIP caster" in l and "failed" in l
                               for l in dev.lines_since(since)):
            ctx.note(f"the unit could not open a connection to {host}:{port}: this computer's firewall, or a "
                     "network that doesn't route from the unit to this computer")
        ctx.require(idx is not None, "NTRIP server 0 connects to the local caster within 120 s")
        ctx.check("responded with" not in m.group(1), f"caster accepts the server: {m.group(0)}")
        ctx.note(f"request: {caster.request.splitlines()[0] if caster.request else '(none)'}")
        ctx.check(mount in caster.request, f"request names the mount point {mount}")
        frames0, t0 = caster.frames, time.time()
        time.sleep(20)
        rate = (caster.frames - frames0) / (time.time() - t0)
        ctx.metric("rtcm_frames_per_s", round(rate, 2))
        ctx.metric("rtcm_bytes", caster.bytes)
        ctx.check(rate >= 0.5, f"RTCM keeps arriving: {rate:.1f} frames/s over 20 s")
        ctx.check(caster.bad_frames == 0, f"no RTCM CRC errors ({caster.bad_frames})")
    finally:
        caster.close()
        return_to_rover(ctx)


@test("Q-TCP-01", "TCP server and UDP broadcast send NMEA over WiFi", needs="wifi", timeout_s=240)
def tcp_udp_nmea(ctx):
    dev = ctx.dev
    tcp_port = int(dev.get("tcpServerPort"))
    udp_port = int(dev.get("udpServerPort"))
    ctx.set_temp("udpOverWiFiStation", 1)
    ctx.set_temp("enableUdpServer", 1)
    since = start_station(ctx)
    unit_ip = wait_station_ip(ctx, since)
    idx, m = dev.wait_for(r"online, IP address ([0-9.]+):(\d+)", 60, since, raise_on_timeout=False)
    if idx is None:
        # Already running before this test: the status screen lists the server as the station's consumer
        m = next((re.search(r"WiFi Station Online, [0-9.]+, .*TCP_SERVER", l.text) for l in reversed(dev.lines[:since])
                  if "TCP_SERVER" in l.text), None)
        idx = 0 if m else None
    ctx.check(idx is not None, f"TCP server reports online ({m.group(0) if m else 'no line'})")

    # TCP: connect and read for 10 s
    raw, first = b"", None
    try:
        conn = socket.create_connection((unit_ip, tcp_port), timeout=10)
    except OSError as e:
        conn = None
        ctx.require(False, f"TCP: connect to {unit_ip}:{tcp_port} ({e!r}); possible F-018, see the FreeHeap lines")
    with conn as s:
        s.settimeout(1.0)
        t0 = time.time()
        end = t0 + 10
        while time.time() < end:
            try:
                chunk = s.recv(4096)
            except socket.timeout:
                continue
            if not chunk:
                break
            if first is None:
                first = time.time() - t0
            raw += chunk
        tcp_s = time.time() - t0
    good = [l for l in raw.decode(errors="replace").splitlines() if nmea_ok(l)]
    tcp_rate = len(good) / tcp_s
    ctx.metric("tcp_bytes", len(raw))
    ctx.metric("tcp_nmea", len(good))
    ctx.metric("tcp_nmea_per_s", round(tcp_rate, 1))
    ctx.metric("tcp_first_data_s", round(first, 1) if first is not None else None)
    ctx.check(len(good) >= 10, f"TCP: {len(good)} good NMEA sentences in {tcp_s:.0f} s "
              f"({tcp_rate:.1f}/s, {len(raw)} bytes, first data after {first if first is None else round(first, 1)} s)")
    ctx.check(any(l[3:6] == "GGA" for l in good), "TCP: GGA present")

    # UDP: listen for the broadcast for 10 s
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    u.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    u.bind(("", udp_port))
    u.settimeout(1.0)
    data, senders = b"", set()
    t0 = time.time()
    end = t0 + 10
    try:
        while time.time() < end:
            try:
                chunk, addr = u.recvfrom(4096)
            except socket.timeout:
                continue
            data += chunk
            senders.add(addr[0])
    finally:
        u.close()
    udp_s = time.time() - t0
    good = [l for l in data.decode(errors="replace").splitlines() if nmea_ok(l)]
    udp_rate = len(good) / udp_s
    ctx.metric("udp_nmea", len(good))
    ctx.metric("udp_nmea_per_s", round(udp_rate, 1))
    ctx.check(unit_ip in senders, f"UDP: broadcast received from the unit ({sorted(senders)})")
    ctx.check(len(good) >= 10, f"UDP: {len(good)} good NMEA sentences in {udp_s:.0f} s ({udp_rate:.1f}/s)")

    # Both carry the same NMEA stream, so TCP well below UDP means TCP is losing or delaying data
    if udp_rate > 0 and tcp_rate < udp_rate / 2:
        ctx.note(f"TCP rate {tcp_rate:.1f}/s is under half the UDP rate {udp_rate:.1f}/s")


@test("Q-TCP-02", "A TCP client disconnecting leaves USB command mode open", needs="wifi", timeout_s=240)
def tcp_disconnect_keeps_cli(ctx):
    """F-034: a TCP server (or NTRIP caster) client disconnecting forced the USB user out of the menus."""
    dev = ctx.dev
    tcp_port = int(dev.get("tcpServerPort"))
    since = start_station(ctx)
    unit_ip = wait_station_ip(ctx, since)
    dev.wait_for(r"online, IP address ([0-9.]+):(\d+)", 60, since, raise_on_timeout=False)
    time.sleep(2)

    r = dev.command("SPCMD")  # now in command mode, and staying there
    ctx.require(r.raw.startswith("$SPCMD,OK"), "in command mode")
    mark = dev.mark()
    for _ in range(3):
        with socket.create_connection((unit_ip, tcp_port), timeout=10) as s:
            time.sleep(1.5)
        time.sleep(1.5)
    # The TCP server runs while command mode waits for input, so the disconnects have been handled by now
    exited = [l for l in dev.lines_since(mark) if re.search(r"Exiting command mode|^Menu: Main", l)]
    ctx.check(not exited, f"command mode not closed by the disconnects ({exited[:2]})")
    try:
        r = dev.command("SPCMD", timeout=3)
        ok = r.raw.startswith("$SPCMD,OK")
    except Exception as e:
        ok, r = False, e
    ctx.check(ok, f"the same command mode session still answers ({getattr(r, 'raw', r)})")
    if not ok:
        dev.in_cli = dev.in_menu = False


def accept_and_read(listener, accept_s, read_s):
    """Wait up to accept_s for the unit to connect, then read for read_s. Returns (socket or None, good NMEA
    sentences, seconds to connect). The socket is left open."""
    listener.settimeout(accept_s)
    t0 = time.time()
    try:
        conn, _ = listener.accept()
    except socket.timeout:
        return None, [], None
    connect_s = time.time() - t0
    conn.settimeout(0.5)
    raw, end = b"", time.time() + read_s
    while time.time() < end:
        try:
            chunk = conn.recv(4096)
        except socket.timeout:
            continue
        except OSError:
            break
        if not chunk:
            break
        raw += chunk
    return conn, [l for l in raw.decode(errors="replace").splitlines() if nmea_ok(l)], connect_s


def socket_closed_by_peer(conn, timeout):
    """True once the far end closes (recv returns b'' or the connection resets) within timeout."""
    end = time.time() + timeout
    conn.settimeout(0.5)
    while time.time() < end:
        try:
            if not conn.recv(4096):
                return True
        except socket.timeout:
            continue
        except OSError:
            return True
    return False


@test("Q-TCP-03", "TCP client streams NMEA to this computer, reconnects, and stops cleanly", needs="wifi",
      timeout_s=420)
def tcp_client(ctx):
    """The unit as a TCP client of a server on this computer. This computer closing the connection must
    lead to a reconnect, and turning the client off mid-stream (the main loop frees the connection while
    the GNSS data task may be writing to it) must not crash the unit."""
    dev = ctx.dev
    port = int(ctx.config.get("local_tcp_client_port", 2949))
    unit_ip = wait_station_ip(ctx, start_station(ctx))
    host = local_ip_for(unit_ip)
    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    listener.bind(("", port))
    listener.listen(1)
    conn = None
    try:
        ctx.note(f"TCP server {host}:{port}, unit {unit_ip}")
        ctx.set_temp("tcpClientHost", f'"{host}"')
        ctx.set_temp("tcpClientPort", port)
        ctx.set_temp("systemMessageDeviceOnConnect", 1)
        ctx.set_temp("enableTcpClient", 1)
        dev.exit_cli()

        conn, good, connect_s = accept_and_read(listener, 60, 10)
        if conn is None:
            ctx.note(f"no connection from the unit: this computer's firewall must let Python accept on port {port}")
        ctx.require(conn is not None, "the unit connects within 60 s")
        ctx.metric("first_connect_s", round(connect_s, 1))
        ctx.check(len(good) >= 10, f"NMEA streams over the client connection ({len(good)} good sentences in 10 s)")
        ctx.check(any(l[3:6] == "GGA" for l in good), "GGA present")
        devs = [i for i, l in enumerate(good) if l.startswith("$PSPNDEV,")]
        ctx.check(len(devs) == 1 and devs[0] < 5, f"one $PSPNDEV at the start of the connection (at sentence {devs})")

        # This computer closes the connection: the unit must notice and connect again
        reconnects = []
        for i in range(4):
            conn.close()
            conn, good, connect_s = accept_and_read(listener, 45, 3)
            ctx.check(conn is not None and good, f"cycle {i}: reconnects and streams after this computer closed "
                      f"({len(good)} sentences)")
            devs = [j for j, l in enumerate(good) if l.startswith("$PSPNDEV,")]
            ctx.check(len(devs) == 1, f"cycle {i}: one $PSPNDEV after the reconnect (at sentence {devs})")
            if conn is None:
                break
            reconnects.append(round(connect_s, 1))
        ctx.metric("reconnect_s", reconnects)

        # Turn the client off mid-stream, then back on
        for i in range(4):
            if conn is None:
                conn, _, _ = accept_and_read(listener, 45, 2)
            ctx.require(conn is not None, f"stop cycle {i}: connected before the stop")
            since = dev.mark()
            panics_before = len(dev.events.panics)  # Earlier tests may have crashed the unit on purpose
            dev.set("enableTcpClient", 0)
            dev.exit_cli()  # The client is stopped by the main loop, once command mode is left
            ctx.check(socket_closed_by_peer(conn, 15), f"stop cycle {i}: the unit closes the connection")
            conn.close()
            conn = None
            ctx.check(len(dev.events.panics) == panics_before, f"stop cycle {i}: no panic")
            ctx.check(dev.command("SPCMD").raw.startswith("$SPCMD,OK"), f"stop cycle {i}: the unit still answers")
            ctx.note(f"stop cycle {i}: " + "; ".join(l for l in dev.lines_since(since) if "TCP client" in l)[:200])
            dev.set("enableTcpClient", 1)
            dev.exit_cli()
        conn, good, _ = accept_and_read(listener, 45, 3)
        ctx.check(conn is not None and good, f"streams again after the last stop ({len(good)} sentences)")
    finally:
        if conn is not None:
            conn.close()
        listener.close()


def read_stream(sock, seconds):
    """Read a connection for up to 'seconds'. Returns (bytes, closed): closed when the unit ended it."""
    sock.settimeout(0.5)
    raw, end = b"", time.time() + seconds
    while time.time() < end:
        try:
            chunk = sock.recv(4096)
        except (socket.timeout, TimeoutError):
            continue
        except (ssl.SSLError, ConnectionResetError, ConnectionAbortedError):
            return raw, True  # Windows reports the unit closing the socket as a reset
        if not chunk:
            return raw, True
        raw += chunk
    return raw, False


def tls_client(unit_ip, port, token, seconds):
    """Connect with TLS, send the token and read. Returns (fingerprint, bytes, closed)."""
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.check_hostname = False
    context.verify_mode = ssl.CERT_NONE  # The caller compares the pinned fingerprint
    with socket.create_connection((unit_ip, port), timeout=15) as plain:
        with context.wrap_socket(plain) as s:
            digest = hashlib.sha256(s.getpeercert(binary_form=True)).hexdigest().upper()
            fingerprint = ":".join(digest[i:i + 2] for i in range(0, 64, 2))
            s.sendall(token.encode() + b"\n")
            raw, closed = read_stream(s, seconds)
    return fingerprint, raw, closed


def device_sentences(raw):
    """(good NMEA sentences, indexes of the $PSPNDEV sentences among them)."""
    good = [l for l in raw.decode(errors="replace").splitlines() if nmea_ok(l)]
    return good, [i for i, l in enumerate(good) if l.startswith("$PSPNDEV,")]


@test("Q-TCP-04", "TCP server TLS: pairing, NMEA over TLS, a wrong token refused, $PSPNDEV at each connect",
      needs="wifi", timeout_s=420)
def tcp_server_tls(ctx):
    dev = ctx.dev
    tcp_port = int(dev.get("tcpServerPort"))
    ctx.set_temp("systemMessageDeviceOnConnect", 1)
    ctx.set_temp("tcpServerUseTls", 0)
    unit_ip = wait_station_ip(ctx, start_station(ctx))
    try:
        # Plain TCP first: $PSPNDEV once, at the start of the connection
        time.sleep(5)
        with socket.create_connection((unit_ip, tcp_port), timeout=15) as s:
            raw, _ = read_stream(s, 8)
        good, dev_idx = device_sentences(raw)
        ctx.check(len(good) >= 10, f"plain: NMEA streams ({len(good)} good sentences in 8 s)")
        ctx.check(len(dev_idx) == 1, f"plain: one $PSPNDEV ({len(dev_idx)}, at sentence {dev_idx})")
        if dev_idx:
            ctx.note(f"plain: {good[dev_idx[0]]}")
            ctx.check(dev_idx[0] < 5, f"plain: $PSPNDEV near the start (sentence {dev_idx[0]})")

        # Pair over USB: the reply carries the token and the certificate fingerprint, and TLS turns on
        since = dev.mark()
        reply = dev.command("SPEXE,TCPPAIR", timeout=30)
        dev.in_cli = dev.in_menu = False  # Pairing leaves command mode so the server restarts with TLS
        fields = reply.raw.split("*")[0].split(",")
        ctx.require(len(fields) == 5 and fields[4] == "OK" and fields[2].startswith("rtk_"),
                    f"TCPPAIR reply has a token and a fingerprint ({reply.raw[:40]}...)")
        token, fingerprint = fields[2], fields[3].upper()
        ctx.check(len(token) == 4 + 64, f"token is rtk_ + 64 hex digits ({len(token)} characters)")
        ctx.check(dev.get("tcpServerUseTls") in ("1", "true"), "pairing turned TLS on")
        ctx.check(dev.get("tcpServerPaired") == "1", "tcpServerPaired reads 1")
        dev.exit_cli()
        time.sleep(5)

        # The paired client over TLS: the fingerprint matches, NMEA streams, $PSPNDEV once at the start
        got_fp, raw, closed = tls_client(unit_ip, tcp_port, token, 10)
        good, dev_idx = device_sentences(raw)
        ctx.check(got_fp == fingerprint, "TLS: the certificate matches the paired fingerprint")
        ctx.check(len(good) >= 10, f"TLS: NMEA streams ({len(good)} good sentences in 10 s, closed early: {closed})")
        ctx.check(len(dev_idx) == 1, f"TLS: one $PSPNDEV ({len(dev_idx)}, at sentence {dev_idx})")
        if dev_idx:
            ctx.check(dev_idx[0] < 5, f"TLS: $PSPNDEV near the start (sentence {dev_idx[0]})")

        # A wrong token: closed with nothing sent
        wrong = "rtk_" + ("0" * 64)
        _, raw, closed = tls_client(unit_ip, tcp_port, wrong, 10)
        ctx.check(closed and not raw, f"wrong token: closed without data ({len(raw)} bytes, closed {closed})")

        # A plain client with TLS on: no NMEA in the clear
        with socket.create_connection((unit_ip, tcp_port), timeout=15) as s:
            raw, closed = read_stream(s, 12)
        good, _ = device_sentences(raw)
        ctx.check(not good, f"plain client with TLS on: no NMEA ({len(good)} sentences, closed {closed})")

        # Unpair: the old token no longer works
        reply = dev.command("SPEXE,TCPUNPAIR", timeout=10)
        dev.in_cli = dev.in_menu = False
        ctx.check(reply.raw.startswith("$SPEXE,TCPUNPAIR,OK"), f"TCPUNPAIR answers OK ({reply.raw[:30]})")
        dev.exit_cli()
        time.sleep(3)
        _, raw, closed = tls_client(unit_ip, tcp_port, token, 10)
        ctx.check(closed and not raw, f"after TCPUNPAIR the old token is refused ({len(raw)} bytes, closed {closed})")
        ctx.check(dev.get("tcpServerPaired") == "0", "tcpServerPaired reads 0")
    finally:
        try:
            if dev.get("tcpServerPaired") == "1":
                dev.command("SPEXE,TCPUNPAIR", timeout=10)
                dev.in_cli = dev.in_menu = False
        except Exception as e:
            ctx.note(f"cleanup: {e!r}")


SYSTEM_MESSAGE_TEST_RATES = {"PSPNBAT": 1.0, "PSPNCOR": 1.0, "PSPNSYS": 0.1, "PSPNTLT": 1.0, "PSPNATT": 0.2}


@test("Q-SYS-01", "System messages: each $PSPN message the platform has arrives at its rate, and no others",
      needs="wifi", timeout_s=300)
def system_messages(ctx):
    dev = ctx.dev
    tcp_port = int(dev.get("tcpServerPort"))
    # A message the platform doesn't have has no rate setting
    present = {}
    for name, rate in SYSTEM_MESSAGE_TEST_RATES.items():
        try:
            dev.get(f"systemMessageRate_{name}")
        except Exception:
            continue
        present[name] = rate
    # Facet FP units have the tilt settings whether or not an IMU is fitted: only a tilt sensor sends TLT and ATT
    try:
        tilt = dev.get("tiltState") not in (None, "0")
    except Exception:
        tilt = False
    if not tilt:
        for name in ("PSPNTLT", "PSPNATT"):
            if present.pop(name, None) is not None:
                ctx.set_temp(f"systemMessageRate_{name}", 1.0)  # Set anyway: nothing may be sent
    ctx.note(f"rate settings on this platform: {sorted(present)} (tilt sensor online: {tilt})")
    ctx.require("PSPNSYS" in present and "PSPNCOR" in present, "SYS and COR rate settings exist")
    for name, rate in present.items():
        ctx.set_temp(f"systemMessageRate_{name}", rate)
    unit_ip = wait_station_ip(ctx, start_station(ctx))
    time.sleep(5)
    seconds = 12
    with socket.create_connection((unit_ip, tcp_port), timeout=15) as s:
        raw, _ = read_stream(s, seconds)
    lines = raw.decode(errors="replace").splitlines()
    pspn = [l for l in lines if l.startswith("$PSPN")]
    bad = [l for l in pspn if not nmea_ok(l)]
    ctx.check(not bad, f"every $PSPN sentence has a good checksum ({len(bad)} bad{': ' + bad[0] if bad else ''})")
    counts = {}
    for l in pspn:
        counts[l[1:8]] = counts.get(l[1:8], 0) + 1
    ctx.metric("pspn_counts", counts)
    for name, rate in present.items():
        expected = seconds / rate
        got = counts.get(name, 0)
        ctx.check(0.6 * expected <= got <= 1.3 * expected,
                  f"{name} every {rate} s: {got} in {seconds} s (expected about {expected:.0f})")
        sample = next((l for l in pspn if l.startswith("$" + name)), None)
        if sample:
            ctx.note(sample)
    others = {k: v for k, v in counts.items() if k not in present and k != "PSPNDEV"}
    ctx.check(not others, f"no messages without a rate setting on this platform ({others})")


@test("Q-WEB-01", "Web Config page loads over the WiFi station", needs="wifi", timeout_s=240)
def web_config(ctx):
    dev = ctx.dev
    # Bring the station up first: Web Config then serves on the station as well as on its soft AP, and this
    # computer can reach it. This also works on firmware where wifiConfigOverAP isn't on the CLI (F-024).
    unit_ip = wait_station_ip(ctx, start_station(ctx))
    since = dev.mark()
    try:
        dev.set_state(5)
        ctx.check(wait_state(ctx, r"--> STATE_WEB_CONFIG\b", 60, since) is not None, "reached STATE_WEB_CONFIG")
        url = f"http://{unit_ip}/"
        page, status, t0 = b"", None, time.time()
        for _ in range(15):  # the web server starts a moment after the state change
            try:
                with urllib.request.urlopen(url, timeout=10) as r:
                    status, page = r.status, r.read()
                break
            except OSError:
                time.sleep(2)
        ctx.metric("page_bytes", len(page))
        ctx.metric("load_s", round(time.time() - t0, 1))
        ctx.require(status == 200, f"GET {url} answers 200 ({status})")
        ctx.check(len(page) > 1000, f"page has content ({len(page)} bytes)")
    finally:
        # Leaving Web Config reboots the unit to restart Bluetooth
        if dev.get("setState") == "5":
            mark = dev.mark()
            dev.set_state(0)
            ctx.expected_reboots += 1
            dev.wait_for_boot(mark, 60)
            time.sleep(3)
        return_to_rover(ctx)


@test("Q-RTCM-01", "RTK fix from corrections (from the NTRIP client with --have wifi)", needs="rtcm",
      timeout_s=480)
def rtk_fix(ctx):
    dev = ctx.dev
    # The rover accuracy line ends with the fix type every 2 s. It's on by default; builds that have it on the
    # CLI get it turned on by the runner.
    since = dev.mark()
    if "wifi" in ctx.args.have:
        start_ntrip_client(ctx)
    elif dev.get("setState") != "0":
        dev.set_state(0)
    dev.exit_cli()
    idx, _ = dev.wait_for(r"GNSS State: RTK Fix", 300, since, raise_on_timeout=False)
    states = sorted({l.split("GNSS State: ")[1] for l in dev.lines_since(since) if "GNSS State: " in l})
    ctx.note(f"fix states seen: {states}")
    ctx.require(idx is not None, "RTK Fix within 300 s")
    ctx.metric("to_fix_s", round(dev.lines[idx].t - dev.lines[since].t, 1))
    m = re.search(r"Rover Accuracy \((\w+)\): ([0-9.]+)", dev.lines[idx].text)
    if m:
        ctx.metric("hpa", f"{m.group(2)} {m.group(1)}")
    time.sleep(10)
    later = [l.split("GNSS State: ")[1] for l in dev.lines_since(idx) if "GNSS State: " in l]
    ctx.check(later and all(s.startswith("RTK") for s in later), f"stays in RTK for 10 s ({later})")
