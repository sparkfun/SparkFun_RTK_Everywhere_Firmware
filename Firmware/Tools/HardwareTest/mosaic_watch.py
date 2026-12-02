######################################################################################
#
# mosaic_watch.py
#
# Watch a mosaic-X5 unit (Facet mosaic, Facet FP) for the ESP32 losing track of the receiver: "No Fix" or
# SIV 0 while the receiver itself has a position. When it happens, read the receiver directly over one of its
# own USB serial ports and log both sides.
#
#   python mosaic_watch.py --port COM48 --mosaic-usb COM54 [--minutes 600] [--after 30]
#
# The ESP32 port is only read, never written, so the unit runs undisturbed. On the mosaic USB port only
# read-only get commands and exeNMEAOnce (a single GGA) are sent.
#
# What it records on each event:
#   - the ESP32's last rover accuracy lines and any "mosaic-X5:" SBF health lines (firmware prints these when
#     PVTGeodetic or ChannelStatus stop arriving; with debugGnss it prints the PVT mode and error every 10 s)
#   - the receiver's SBF and NMEA stream setup, COM1 data in/out and baud, PVT mode, and a GGA from the
#     receiver itself
#
# Reading the result:
#   - receiver GGA has a position, SBF streams on COM1 are set: the ESP32 is losing or rejecting the SBF blocks
#     (see "SBF blocks rejected" in the debugGnss line)
#   - receiver GGA has a position, SBF streams on COM1 are missing: the receiver lost its SBF output setup
#   - receiver GGA has no position: the receiver itself has no PVT (see the PVT error in the debugGnss line)
#
######################################################################################

import argparse
import datetime
import os
import re
import threading
import time

import serial

HERE = os.path.dirname(os.path.abspath(__file__))

ROVER_LINE = re.compile(r"SIV: (\d+) GNSS State: (.*)")
HEALTH_LINE = re.compile(r"mosaic-X5( SBF)?:")

MOSAIC_QUERIES = [
    "gso",                           # SBF output streams
    "gno",                           # NMEA output streams
    "gdio, COM1",                    # what COM1 carries to the ESP32
    "gcs, COM1",                     # COM1 baud
    "gpm",                           # PVT mode
    "exeNMEAOnce, USB1, GGA",        # the receiver's own position
]


def now():
    return datetime.datetime.now().strftime("%H:%M:%S.%f")[:-3]


class EspReader:
    """Read the ESP32 console without writing to it (DTR and RTS low so opening the port does not reset it)."""

    def __init__(self, port):
        self.ser = serial.Serial()
        self.ser.port = port
        self.ser.baudrate = 115200
        self.ser.timeout = 0.2
        self.ser.dtr = False
        self.ser.rts = False
        self.ser.open()
        self.lines = []  # (time, text)
        self.lock = threading.Lock()
        self.stop = False
        self.thread = threading.Thread(target=self._loop, daemon=True)
        self.thread.start()

    def _loop(self):
        buf = b""
        while not self.stop:
            data = self.ser.read(4096)
            if not data:
                continue
            buf += data
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                text = line.decode(errors="replace").strip()
                if text:
                    with self.lock:
                        self.lines.append((time.time(), text))
                        if len(self.lines) > 5000:
                            del self.lines[:1000]

    def recent(self, seconds):
        cutoff = time.time() - seconds
        with self.lock:
            return [l for l in self.lines if l[0] >= cutoff]

    def close(self):
        self.stop = True
        self.thread.join(1)
        self.ser.close()


def query_mosaic(port):
    out = []
    with serial.Serial(port, 115200, timeout=0.3) as s:
        for cmd in MOSAIC_QUERIES:
            s.reset_input_buffer()
            s.write((cmd + "\r").encode())
            time.sleep(1.2)
            text = s.read(20000).decode(errors="replace")
            out.append(f"> {cmd}")
            out.extend("  " + l.rstrip() for l in text.splitlines() if l.strip() and not l.startswith("USB"))
    return out


def gga_has_position(lines):
    for l in lines:
        m = re.search(r"\$G.GGA,[^,]*,([^,]*),[^,]*,[^,]*,[^,]*,(\d)", l)
        if m:
            return bool(m.group(1)) and m.group(2) != "0"
    return None


def main():
    ap = argparse.ArgumentParser(description="Watch a mosaic-X5 unit for No Fix / SIV 0 while the receiver is fine")
    ap.add_argument("--port", required=True, help="ESP32 console port (ie, COM48)")
    ap.add_argument("--mosaic-usb", required=True, help="a mosaic-X5 USB serial port (ie, COM54)")
    ap.add_argument("--minutes", type=float, default=600, help="how long to watch")
    ap.add_argument("--after", type=float, default=30, help="seconds of No Fix or SIV 0 before reading the receiver")
    ap.add_argument("--log", default=os.path.join(HERE, "results", "mosaic_watch.log"))
    args = ap.parse_args()

    os.makedirs(os.path.dirname(args.log), exist_ok=True)
    log = open(args.log, "a", encoding="utf-8")

    def out(text):
        line = f"{now()} {text}"
        print(line, flush=True)
        log.write(line + "\n")
        log.flush()

    esp = EspReader(args.port)
    out(f"watching {args.port} (receiver on {args.mosaic_usb}) for {args.minutes:g} min")
    bad_since = None
    last_event = 0
    last_status = 0
    events = 0
    seen = 0
    end = time.time() + args.minutes * 60
    try:
        while time.time() < end:
            time.sleep(1)
            recent = esp.recent(5)
            for t, text in recent:
                if t > seen and HEALTH_LINE.match(text):
                    out(f"ESP32: {text}")
            if recent:
                seen = recent[-1][0]
            rover = [ROVER_LINE.search(text) for _, text in recent]
            rover = [m for m in rover if m]
            if not rover:
                continue
            siv, state = int(rover[-1].group(1)), rover[-1].group(2).strip()
            bad = (siv == 0) or (state == "No Fix")
            if time.time() - last_status > 300:
                out(f"status: SIV {siv}, {state}")
                last_status = time.time()
            if not bad:
                if bad_since:
                    out(f"recovered after {time.time() - bad_since:.0f} s: SIV {siv}, {state}")
                bad_since = None
                continue
            if bad_since is None:
                bad_since = time.time()
            if (time.time() - bad_since >= args.after) and (time.time() - last_event > 120):
                events += 1
                last_event = time.time()
                out(f"EVENT {events}: ESP32 reports SIV {siv}, {state} for {time.time() - bad_since:.0f} s")
                for _, text in esp.recent(30):
                    if ROVER_LINE.search(text) or HEALTH_LINE.match(text):
                        out(f"  ESP32: {text}")
                lines = query_mosaic(args.mosaic_usb)
                for l in lines:
                    out(f"  receiver: {l}")
                has = gga_has_position(lines)
                verdict = {True: "the receiver HAS a position: the ESP32 is missing it",
                           False: "the receiver has no position either",
                           None: "no GGA from the receiver"}[has]
                out(f"EVENT {events}: {verdict}")
    except KeyboardInterrupt:
        pass
    finally:
        esp.close()
        out(f"done: {events} event(s)")
        log.close()


if __name__ == "__main__":
    main()
