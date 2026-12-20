######################################################################################
#
# tests_update.py
#
# Over-the-air firmware update, against a server on this computer instead of GitHub.
# Suite "update": python hwtest.py --suite update --have wifi --firmware path/to/RTK_Everywhere.ino.bin
#
# The tests point csvUrl at a local HTTP server whose firmware list offers only an ESP32
# image: the --firmware file, listed as version 100.0 so the unit takes it as newer. Use a
# build of the firmware already on the unit. No GNSS, LoRa or IMU image is listed, so the
# update never touches the other processors (the real list would update the mosaic-X5).
#
######################################################################################

import http.server
import os
import re
import socket
import threading
import time
import zlib

from rtk_device import BOOT_START_PATTERN
from testlib import test
from tests_network import local_ip_for, nmea_ok, start_station, wait_station_ip

CSV_HEADER = ("model,subsystem,chip,version_major,version_minor,version_patch,version_revision,release_candidate,"
              "file_name,file_bytes,file_crc32\n"
              "Placeholder,None,None,0,0,0,0,0,none,0,0x00000000\n")


class FirmwareServer:
    """Serves variants.csv and firmware.bin, and records what was fetched."""

    def __init__(self, firmware_path, crc_override=None):
        self.firmware = open(firmware_path, "rb").read() if firmware_path else b""
        self.crc = crc_override if crc_override is not None else zlib.crc32(self.firmware)
        self.requests = []  # (path, bytes sent)
        self.csv = ""
        server = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                if self.path.startswith("/variants.csv"):
                    body = server.csv.encode()
                elif self.path.startswith("/firmware.bin"):
                    body = server.firmware
                else:
                    self.send_error(404)
                    server.requests.append((self.path, 0))
                    return
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                sent = 0
                try:
                    for i in range(0, len(body), 16384):
                        self.wfile.write(body[i:i + 16384])
                        sent += len(body[i:i + 16384])
                except (ConnectionResetError, ConnectionAbortedError, BrokenPipeError):
                    pass  # The unit stops reading when it refuses an image
                finally:
                    server.requests.append((self.path, sent))

            def log_message(self, *args):
                pass

        self.httpd = http.server.ThreadingHTTPServer(("0.0.0.0", 0), Handler)
        self.port = self.httpd.server_address[1]
        threading.Thread(target=self.httpd.serve_forever, daemon=True).start()

    def offer(self, host, major=100, minor=0):
        self.csv = (CSV_HEADER +
                    f"*,SOC,ESP32,{major},{minor},0,0,0,http://{host}:{self.port}/firmware.bin,"
                    f"{len(self.firmware)},0x{self.crc:08x}\n")

    def close(self):
        self.httpd.shutdown()
        self.httpd.server_close()


def firmware_path(ctx):
    path = getattr(ctx.args, "firmware", None)
    if not path or not os.path.isfile(path):
        ctx.skip("needs --firmware: a .bin of the firmware already on the unit")
    return path


def prepare(ctx):
    """Station WiFi up; returns this computer's address on the unit's network."""
    dev = ctx.dev
    since = start_station(ctx)
    unit_ip = wait_station_ip(ctx, since)
    return local_ip_for(unit_ip)


FIRMWARE_REPLY = r"^\$(SPGET,newSubsystemFirmware|SPEXE,CHECKFIRMWARE|SPGET,espNewFirmwareVersion),(?!OK\*)(.*)\*[0-9A-F]{2}$"


@test("U-FW-01", "Firmware check against a server that isn't there: an error reply over USB", suite="update",
      needs="wifi", timeout_s=240)
def check_no_server(ctx):
    dev = ctx.dev
    host = prepare(ctx)
    server = FirmwareServer(None)
    try:
        # A server that answers 404 for the list
        ctx.set_temp("csvUrl", f'"http://{host}:{server.port}/missing.csv"')
        since = dev.mark()
        r = dev.exe("CHECKFIRMWARE")
        ctx.check(r.is_ok, f"CHECKFIRMWARE answers OK ({r.raw})")
        dev.in_cli = dev.in_menu = False
        idx, m = dev.wait_for(FIRMWARE_REPLY, 90, since, raise_on_timeout=False)
        ctx.require(idx is not None, "a reply to the check over USB")
        ctx.metric("reply", m.group(0))
        ctx.check(re.match(r"^\$SPEXE,CHECKFIRMWARE,,?ERROR,No Server\*", m.group(0)) is not None,
                  f"the reply is a CHECKFIRMWARE error: No Server ({m.group(0)})")
    finally:
        server.close()


@test("U-FW-02", "Firmware check finds the newer ESP32 image on the local server", suite="update", needs="wifi",
      timeout_s=240)
def check_newer(ctx):
    dev = ctx.dev
    server = FirmwareServer(firmware_path(ctx))
    try:
        host = prepare(ctx)
        server.offer(host)
        ctx.set_temp("csvUrl", f'"http://{host}:{server.port}/variants.csv"')
        since = dev.mark()
        dev.exe("CHECKFIRMWARE")
        dev.in_cli = dev.in_menu = False
        idx, m = dev.wait_for(FIRMWARE_REPLY, 90, since, raise_on_timeout=False)
        ctx.require(idx is not None, "a reply to the check")
        ctx.metric("reply", m.group(0))
        ctx.check("ERROR" not in m.group(0) and "CURRENT" not in m.group(0),
                  f"an update is reported ({m.group(0)})")
        ctx.check(any(p.startswith("/variants.csv") for p, _ in server.requests), "the list was fetched")
        ctx.check(not any(p.startswith("/firmware.bin") and n for p, n in server.requests),
                  "the check does not download the image")
    finally:
        server.close()


@test("U-FW-03", "Firmware update with a wrong CRC is refused, twice, and the unit keeps running", suite="update",
      needs="wifi", timeout_s=900)
def update_bad_crc(ctx):
    dev = ctx.dev
    path = firmware_path(ctx)
    server = FirmwareServer(path, crc_override=zlib.crc32(open(path, "rb").read()) ^ 0x1)
    try:
        host = prepare(ctx)
        server.offer(host)
        ctx.set_temp("csvUrl", f'"http://{host}:{server.port}/variants.csv"')
        # Check first: after a check the update uses the targets that check found, not the list again
        since = dev.mark()
        dev.exe("CHECKFIRMWARE")
        dev.in_cli = dev.in_menu = False
        ctx.require(dev.wait_for(FIRMWARE_REPLY, 90, since, raise_on_timeout=False)[0] is not None,
                    "the check against this server answers")
        reboots = len(dev.events.reboots)
        # Twice: a failed update must leave the updater free for the next attempt (F-043)
        for attempt in (1, 2):
            since = dev.mark()
            dev.exe("UPDATEFIRMWARE", timeout=10)
            dev.in_cli = dev.in_menu = False
            # Over this computer's WiFi the 4 MB download can take 5 minutes or more
            idx, m = dev.wait_for(r"firmware update failed|Firmware update failed|" + BOOT_START_PATTERN.pattern, 600, since,
                                  raise_on_timeout=False)
            lines = dev.lines_since(since)
            ctx.check(any("is in bootloader mode" in l for l in lines), f"attempt {attempt}: the update starts")
            ctx.check(any("CRC does not match" in l for l in lines),
                      f"attempt {attempt}: the CRC mismatch is found at the end of the image")
            ctx.check(idx is not None and not BOOT_START_PATTERN.search(m.group(0)),
                      f"attempt {attempt}: the update is refused ({m.group(0) if m else 'no result'})")
            ctx.note(" | ".join(l for l in lines if re.search(r"CRC|failed|ERROR", l))[:300])
            time.sleep(10)
        ctx.check(len(dev.events.reboots) == reboots, "no reboot")
        ctx.check(dev.get("observationSeconds") is not None, "the unit still answers")
        # The update stops the GNSS tasks; with no reboot to restart them, they must be started again
        count = nmea_over_tcp(ctx, 8)
        ctx.check(count >= 5, f"GNSS data flows after the refused update ({count} NMEA sentences in 8 s over TCP)")
    finally:
        server.close()


def nmea_over_tcp(ctx, seconds):
    """Good NMEA sentences read from the unit's TCP server (station WiFi) in 'seconds'."""
    dev = ctx.dev
    since = dev.mark()
    ctx.set_temp("tcpOverWiFiStation", 1)
    ctx.set_temp("enableTcpServer", 1)
    port = int(dev.get("tcpServerPort"))
    dev.exit_cli()
    unit_ip = wait_station_ip(ctx, since)
    conn, deadline = None, time.time() + 30
    while conn is None and time.time() < deadline:
        try:
            conn = socket.create_connection((unit_ip, port), timeout=5)
        except OSError:
            time.sleep(2)
    ctx.require(conn is not None, f"TCP server {unit_ip}:{port} accepts a connection")
    raw, end = b"", time.time() + seconds
    with conn:
        conn.settimeout(0.5)
        while time.time() < end:
            try:
                chunk = conn.recv(4096)
            except socket.timeout:
                continue
            if not chunk:
                break
            raw += chunk
    return len([l for l in raw.decode(errors="replace").splitlines() if nmea_ok(l)])


@test("U-FW-04", "Firmware update installs the image from the local server and the unit restarts on it",
      suite="update", needs="wifi", timeout_s=600)
def update_install(ctx):
    dev = ctx.dev
    path = firmware_path(ctx)
    server = FirmwareServer(path)
    try:
        host = prepare(ctx)
        server.offer(host)
        ctx.set_temp("csvUrl", f'"http://{host}:{server.port}/variants.csv"')
        since = dev.mark()
        dev.exe("CHECKFIRMWARE")  # The update then uses what this check found
        dev.in_cli = dev.in_menu = False
        ctx.require(dev.wait_for(FIRMWARE_REPLY, 90, since, raise_on_timeout=False)[0] is not None,
                    "the check against this server answers")
        sentinel = dev.get("observationSeconds")
        version = dev.get("espFirmwareVersion")
        since = dev.mark()
        ctx.expected_reboots += 1
        dev.exe("UPDATEFIRMWARE", timeout=10)
        dev.in_cli = dev.in_menu = False
        idx, _ = dev.wait_for(BOOT_START_PATTERN, 400, since, raise_on_timeout=False)
        # Before installing, the CLI is told what will be installed: subsystem, current > new version
        inst = [l for l in dev.lines_since(since) if l.startswith("$SPEXE,UPDATEFIRMWARE,INSTALLING")]
        ctx.metric("installing_reply", inst[0] if inst else None)
        ctx.check(inst and re.search(r'"S:[^>"]+>v?100\.0[^"]*;"', inst[0]),
                  f"UPDATEFIRMWARE reports what it installs ({inst[0] if inst else 'no INSTALLING reply'})")
        sent = sum(n for p, n in server.requests if p.startswith("/firmware.bin"))
        ctx.metric("image_bytes_sent", sent)
        ctx.require(idx is not None, "the unit restarts after the update")
        ctx.check(sent >= len(server.firmware), f"the whole image was downloaded ({sent} of {len(server.firmware)})")
        ctx.metric("update_s", round(dev.lines[idx].t - dev.lines[since].t, 1))
        dev.wait_for_boot(idx, 60)
        time.sleep(3)
        ctx.check(dev.get("espFirmwareVersion") == version, "same firmware version after the update")
        ctx.check(dev.get("observationSeconds") == sentinel, "settings kept over the update")
    finally:
        server.close()


@test("U-FW-05", "Changing the release candidate choice makes the next update check again", suite="update",
      needs="wifi", timeout_s=300)
def rc_change_rechecks(ctx):
    dev = ctx.dev
    path = firmware_path(ctx)
    server = FirmwareServer(path)
    rc_set = False
    try:
        host = prepare(ctx)
        server.offer(host)
        ctx.set_temp("csvUrl", f'"http://{host}:{server.port}/variants.csv"')
        since = dev.mark()
        dev.exe("CHECKFIRMWARE")
        dev.in_cli = dev.in_menu = False
        idx, m = dev.wait_for(FIRMWARE_REPLY, 90, since, raise_on_timeout=False)
        ctx.require(idx is not None and "ERROR" not in m.group(0), "the check finds the update")
        # Web Config's 'Allow Beta Firmware' (session only)
        r = dev.try_set("enableRCFirmware", 1)
        if r.is_error:
            ctx.skip(f"enableRCFirmware not settable over the CLI ({r.raw})")
        rc_set = True
        # Take the server away: an update that checks again fails with No Server instead of installing
        server.close()
        server = None
        since = dev.mark()
        dev.exe("UPDATEFIRMWARE", timeout=10)
        dev.in_cli = dev.in_menu = False
        idx, m = dev.wait_for(r"^\$SPEXE,UPDATEFIRMWARE,(ERROR|INSTALLING).*|" + BOOT_START_PATTERN.pattern, 120, since,
                              raise_on_timeout=False)
        ctx.metric("reply", m.group(0) if m else None)
        ctx.check(m is not None and "ERROR" in m.group(0),
                  f"the update checks again and finds no server ({m.group(0) if m else 'no reply'})")
        ctx.check(not any("is in bootloader mode" in l for l in dev.lines_since(since)),
                  "nothing from the earlier check is installed")
    finally:
        if rc_set:
            dev.try_set("enableRCFirmware", 0)
            dev.exit_cli()
        if server:
            server.close()
