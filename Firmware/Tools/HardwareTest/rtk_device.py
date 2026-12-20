######################################################################################
#
# rtk_device.py
#
# Serial driver for an RTK Everywhere unit, used by hwtest.py.
#
# The unit's USB serial port carries two things at once: the debug log (boot banner,
# state changes, heap reports, ...) and, once the menu is open, the command line
# interface ($SPGET / $SPSET / $SPEXE). A background thread reads every line into a
# timestamped log, so tests can both send commands and assert on what the firmware
# printed (reboots, panics, state changes).
#
# Firmware behavior this driver depends on (see menuMain.ino, menuSupport.ino,
# support.ino, menuCommands.ino):
#   - Any byte on USB opens the main menu, unless GNSS data is being forwarded to USB,
#     in which case "+++" is needed.
#   - "+" in the main menu enters command mode ("COMMAND MODE").
#   - Each prompt calls clearBuffer() first, so commands must be sent one at a time,
#     waiting for each response. Lines end with \r.
#   - While a menu or command mode is open, the main loop is blocked: mode changes and
#     GNSS configuration happen only after leaving ("x" out of the main menu).
#   - Menus time out after 10 minutes of no input.
#
######################################################################################

import collections
import re
import threading
import time
from dataclasses import dataclass, field

import serial

# Lines in the log that mean the ESP32 crashed or rebooted
PANIC_PATTERNS = [
    re.compile(p)
    for p in (
        r"Guru Meditation Error",
        r"Backtrace:",
        r"abort\(\) was called",
        r"assert failed",
        r"Stack canary watchpoint",
        r"Stack smashing",
        r"CORRUPT HEAP",
        r"Task watchdog got triggered",
        r"\bpanic\b",
    )
]
REBOOT_PATTERN = re.compile(r"^rst:0x[0-9a-fA-F]+ \(")
# The first line the firmware prints on every boot. Some boards (Facet FP) don't pass the ROM's rst: lines
# through to the USB console, so this is the reboot marker there
APP_BOOT_PATTERN = re.compile(r"^[0-9A-F:]{17} - wifiMACAddress$")
BOOT_START_PATTERN = re.compile(REBOOT_PATTERN.pattern + "|" + APP_BOOT_PATTERN.pattern)
FORCED_EXIT_PATTERN = re.compile(r"^Command mode forced exit")
# Boot banner and menu header. Newer products are branded SparkPNT ("SparkPNT FP (ADC ID 2215 mV)")
BANNER_PATTERN = re.compile(r"^(?:SparkFun RTK|SparkPNT) (.+?)(?: \(ADC ID .*\))?\s*$")  # Torch, EVK: no ADC ID
MENU_HEADER_PATTERN = re.compile(r"^(?:SparkFun|SparkPNT) ")
HEAP_PATTERN = re.compile(
    r"FreeHeap: (\d+) / HeapLowestPoint: (\d+) / LargestBlock: (\d+)(?: / Used PSRAM: (\d+))?"
)
# Bad-structure errors come back as a bare "$SP,,,ERROR,..."
RESPONSE_PATTERN = re.compile(r"^\$(SP[A-Z]{0,3}),(.*)\*([0-9A-Fa-f]{2})\s*$")


def nmea_checksum(inner: str) -> int:
    value = 0
    for ch in inner.encode("latin-1"):
        value ^= ch
    return value


def frame(inner: str) -> str:
    """Wrap 'SPGET,elvMask' as '$SPGET,elvMask*XX'."""
    return f"${inner}*{nmea_checksum(inner):02X}"


def split_fields(body: str):
    """Split a response body on commas outside of quotes, keeping backslash escapes in mind."""
    fields, cur, in_quote, esc = [], [], False, False
    for ch in body:
        if esc:
            cur.append(ch)
            esc = False
        elif ch == "\\":
            cur.append(ch)
            esc = True
        elif ch == '"':
            in_quote = not in_quote
            cur.append(ch)
        elif ch == "," and not in_quote:
            fields.append("".join(cur))
            cur = []
        else:
            cur.append(ch)
    fields.append("".join(cur))
    return fields


def unquote(value: str) -> str:
    if len(value) >= 2 and value[0] == '"' and value[-1] == '"':
        value = value[1:-1]
    # A backslash escapes the next character: \" is a quote and \\ a backslash (F-012)
    return re.sub(r"\\(.)", r"\1", value)


@dataclass
class Response:
    command: str  # SPGET, SPSET, SPEXE, SPLST, ...
    fields: list  # body split on commas (quotes kept)
    raw: str
    checksum_ok: bool

    @property
    def is_error(self) -> bool:
        return "ERROR" in self.fields

    @property
    def is_ok(self) -> bool:
        return len(self.fields) > 0 and self.fields[-1] == "OK"

    @property
    def error_text(self) -> str:
        if "ERROR" in self.fields:
            i = self.fields.index("ERROR")
            return ",".join(self.fields[i + 1 :])
        return ""


class CommandError(Exception):
    pass


class DeviceTimeout(Exception):
    pass


WRITE_TIMEOUT_S = 5.0


class DeviceCrashed(Exception):
    """The unit panicked or rebooted while a command was outstanding."""

    pass


@dataclass
class LogLine:
    t: float
    text: str


@dataclass
class DeviceEvents:
    reboots: list = field(default_factory=list)  # LogLine
    panics: list = field(default_factory=list)  # LogLine
    heap: list = field(default_factory=list)  # (t, free, lowest, largest, psram)
    dropped: list = field(default_factory=list)  # commands that got no reply and were sent again (F-019)
    port_reopens: int = 0  # times the USB serial port went away and was reopened


class RtkDevice:
    def __init__(self, port: str, baud: int = 115200, log_file=None, echo: bool = False):
        self.port_name = port
        self.ser = serial.Serial()
        self.ser.port = port
        self.ser.baudrate = baud
        self.ser.timeout = 0.05
        # A wedged USB serial driver can leave a write pending forever: give up instead
        self.ser.write_timeout = WRITE_TIMEOUT_S
        # Don't touch EN/IO0 when opening (DTR/RTS drive the auto-reset circuit)
        self.ser.dtr = False
        self.ser.rts = False
        self.ser.open()

        self.lines = []  # every LogLine since open
        self.events = DeviceEvents()
        self._lock = threading.Lock()
        self._cond = threading.Condition(self._lock)
        self._partial = b""
        self._stop = False
        self._log_file = log_file
        self._echo = echo
        self.in_cli = False
        self.in_menu = False
        self._reopen_lock = threading.Lock()
        self._abort = None  # Set by abort(): waits and writes raise DeviceTimeout until clear_abort()
        self._reader = threading.Thread(target=self._read_loop, daemon=True)
        self._reader.start()

    # ------------------------------------------------------------------ log reader

    def _read_loop(self):
        while not self._stop:
            try:
                data = self.ser.read(4096)
            except serial.SerialException:
                # The USB serial port went away (some units drop off the hub for a moment early in boot):
                # reopen it so the boot output isn't lost until the next write
                time.sleep(0.2)
                if self._stop:
                    break
                try:
                    self.events.port_reopens += 1
                    self._reopen()
                except serial.SerialException:
                    pass
                continue
            if not data:
                continue
            self._partial += data
            while True:
                idx = self._partial.find(b"\n")
                if idx < 0:
                    # Prompts (ie, "Enter...") may not end in a newline: flush long idle partials
                    break
                raw = self._partial[:idx]
                self._partial = self._partial[idx + 1 :]
                # latin-1 keeps every byte (garbage included), so checksums can still be verified
                self._add_line(raw.rstrip(b"\r").decode("latin-1"))

    def _add_line(self, text: str):
        line = LogLine(time.time(), text)
        with self._cond:
            self.lines.append(line)
            rom = REBOOT_PATTERN.search(text)
            if rom:
                self._last_rom_reset = line.t
            # The app's boot line counts when the ROM's reset line didn't come just before it
            if rom or (APP_BOOT_PATTERN.search(text) and line.t - getattr(self, "_last_rom_reset", 0) > 5):
                self.events.reboots.append(line)
                self.in_cli = False
                self.in_menu = False
            elif FORCED_EXIT_PATTERN.search(text):
                # forceMenuExit (BT disconnect, firmware check, Web Config, ...) leaves every menu
                self.in_cli = False
                self.in_menu = False
            for p in PANIC_PATTERNS:
                if p.search(text):
                    self.events.panics.append(line)
                    break
            m = HEAP_PATTERN.search(text)
            if m:
                self.events.heap.append(
                    (line.t, int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4) or 0))
                )
            self._cond.notify_all()
        if self._log_file:
            self._log_file.write(f"{time.strftime('%H:%M:%S', time.localtime(line.t))}.{int(line.t*1000)%1000:03d} {text}\n")
            self._log_file.flush()
        if self._echo:
            print(f"  | {text}")

    def mark(self) -> int:
        """Index into self.lines, used as the 'since' for wait_for()."""
        with self._lock:
            return len(self.lines)

    def wait_for(self, pattern, timeout: float, since: int = None, raise_on_timeout=True):
        """Wait for a log line matching pattern (str regex or compiled). Returns (index, match)."""
        rx = re.compile(pattern) if isinstance(pattern, str) else pattern
        start = self.mark() if since is None else since
        deadline = time.time() + timeout
        idx = start
        with self._cond:
            while True:
                while idx < len(self.lines):
                    m = rx.search(self.lines[idx].text)
                    if m:
                        return idx, m
                    idx += 1
                if self._abort:
                    raise DeviceTimeout(self._abort)
                remaining = deadline - time.time()
                if remaining <= 0:
                    if raise_on_timeout:
                        raise DeviceTimeout(f"Timed out after {timeout}s waiting for /{rx.pattern}/")
                    return None, None
                self._cond.wait(min(remaining, 0.25))

    def lines_since(self, since: int):
        with self._lock:
            return [l.text for l in self.lines[since:]]

    def quiet_for(self, seconds: float, max_wait: float = 10.0) -> bool:
        """Wait until no new line arrives for 'seconds'."""
        deadline = time.time() + max_wait
        while time.time() < deadline:
            n = self.mark()
            time.sleep(seconds)
            if self.mark() == n:
                return True
        return False

    def write(self, text: str):
        if self._abort:
            raise DeviceTimeout(self._abort)
        try:
            self.ser.write(text.encode("latin-1"))
            self._drain()
        except serial.SerialException:
            # The USB serial port went away for a moment (a hub glitch, a unit resetting on a low battery):
            # reopen it and send again once. Counted, so the run reports it.
            self.events.port_reopens += 1
            self._reopen()
            self.ser.write(text.encode("latin-1"))
            self._drain()

    def _drain(self):
        # pyserial's flush() waits for the output queue with no limit: a wedged driver kept a run waiting for hours
        end = time.time() + WRITE_TIMEOUT_S
        while self.ser.out_waiting:
            if time.time() > end:
                raise serial.SerialTimeoutException("USB serial output did not drain")
            time.sleep(0.01)

    def abort(self, reason: str):
        """Make the waits and writes in progress raise DeviceTimeout (a test over its time limit)."""
        self._abort = reason
        for cancel in ("cancel_write", "cancel_read"):
            try:
                getattr(self.ser, cancel)()
            except Exception:
                pass
        with self._cond:
            self._cond.notify_all()

    def clear_abort(self):
        self._abort = None

    def _reopen(self, timeout: float = 30.0):
        with self._reopen_lock:
            if self.ser.is_open:
                try:
                    self.ser.in_waiting  # still usable: another thread already reopened it
                    return
                except serial.SerialException:
                    pass
            self._reopen_port(timeout)

    def _reopen_port(self, timeout: float):
        try:
            self.ser.close()
        except serial.SerialException:
            pass
        end = time.time() + timeout
        while True:
            try:
                self.ser.dtr = False
                self.ser.rts = False
                self.ser.open()
                return
            except serial.SerialException:
                if time.time() > end:
                    raise
                time.sleep(1)

    def close(self):
        self._stop = True
        try:
            self._reader.join(timeout=1)
        except RuntimeError:
            pass
        self.ser.close()

    # ------------------------------------------------------------------ reset

    def hardware_reset(self, boot_timeout: float = 30.0) -> int:
        """Pulse EN through RTS (works on CH340/CP210x auto-reset circuits). Returns the log index of the reboot."""
        since = self.mark()
        self.ser.dtr = False
        self.ser.rts = True
        time.sleep(0.15)
        self.ser.rts = False
        idx, _ = self.wait_for(BOOT_START_PATTERN, boot_timeout, since)
        self.in_cli = self.in_menu = False
        return idx

    def wait_for_boot(self, since: int, timeout: float = 45.0):
        """Wait for the unit to reach its first state after a reboot (ie, '--> STATE_ROVER_CONFIG_WAIT')."""
        return self.wait_for(r"STATE_\w+ --> STATE_\w+", timeout, since)

    # ------------------------------------------------------------------ menus / CLI

    def enter_menu(self, timeout: float = 5.0):
        if self.in_menu:
            return
        for attempt in range(5):
            since = self.mark()
            self.write("\r")
            idx, m = self.wait_for(r"^Menu: (.+)", timeout, since, raise_on_timeout=False)
            if idx is not None:
                self.wait_for(r"^x\) Exit", timeout, idx, raise_on_timeout=False)
                if m.group(1).strip() == "Main":
                    self.in_menu = True
                    time.sleep(0.15)  # the menu clears its input just after printing
                    return
                # Left in a sub-menu (ie, by an interrupted run): back out
                self.write("x\r")
                time.sleep(0.3)
                continue
            # Left in command mode (ie, by an interrupted run): each line gets a $SP... error reply
            idx, _ = self.wait_for(r"^\$[A-Z+]*,.*ERROR", 0.1, since, raise_on_timeout=False)
            if idx is not None:
                self.write(frame("SPEXE,EXIT") + "\r")
                time.sleep(0.5)
                continue
            # GNSS data may be forwarded to USB: the menu needs +++
            self.write("+++")
            idx, _ = self.wait_for(r"^x\) Exit", timeout, since, raise_on_timeout=False)
            if idx is not None:
                self.in_menu = True
                time.sleep(0.05)
                return
        raise DeviceTimeout("Could not open the main menu")

    def set_heap_report(self, enable: bool):
        """enableHeapReport is not exposed over the CLI, so toggle it in System > Debug Software.
        Returns the previous value, or None when the menu entry was not found."""
        return self.set_debug_software(1, "Heap Reporting", enable)

    def set_task_reports(self, enable: bool):
        """enableTaskReports (task stack high watermarks) is not exposed over the CLI either.
        Once enabled, every task prints its watermark on each pass, so keep it on only briefly."""
        return self.set_debug_software(50, "Task Highwater Reporting", enable)

    def set_debug_software(self, item: int, label: str, enable: bool, submenu: str = "d"):
        """Set an Enabled/Disabled item of a System debug menu (d: Debug Software, n: Debug Network,
        h: Debug Hardware), then save. Returns the previous value, or None when the entry was not found."""
        self.exit_cli()
        self.enter_menu()
        since = self.mark()
        self.write("s\r")
        self.wait_for(r"^x\) Exit", 5.0, since)
        since = self.mark()
        self.write(f"{submenu}\r")
        item_rx = rf"^{item}\) {re.escape(label)}: (Enabled|Disabled)"
        idx, m = self.wait_for(item_rx, 5.0, since, raise_on_timeout=False)
        previous = None
        if idx is not None:
            previous = m.group(1) == "Enabled"
            if previous != enable:
                # The menu discards input that arrives while it is still printing (clearBuffer()): wait for
                # the end of the menu, and send the item again if the menu doesn't reprint
                for attempt in range(3):
                    self.wait_for(r"^x\) Exit", 5.0, since, raise_on_timeout=False)
                    time.sleep(0.15)
                    since = self.mark()
                    self.write(f"{item}\r")
                    found, _ = self.wait_for(item_rx, 3.0, since, raise_on_timeout=False)
                    if found is not None:
                        break
                else:
                    raise DeviceTimeout(f"{label} did not change")
        time.sleep(0.3)  # Let the rest of the menu print

        # Back out of Debug Software and System to the main menu, then save from the CLI so the change
        # survives the resets the tests do
        for title in ("System", "Main"):
            since = self.mark()
            self.write("x\r")
            self.wait_for(rf"^Menu: {title}", 5.0, since)
            self.wait_for(r"^x\) Exit", 5.0, since)
        self.in_menu = True
        self.exe("SAVE")
        self.exit_cli()
        return previous

    def enter_cli(self):
        if self.in_cli:
            return
        for attempt in range(3):
            self.enter_menu()
            since = self.mark()
            self.write("+\r")
            idx, _ = self.wait_for(r"COMMAND MODE", 4.0, since, raise_on_timeout=False)
            if idx is not None:
                self.in_cli = True
                time.sleep(0.05)
                return
            # The menu discards input that arrives while it finishes printing (clearBuffer()), or may have been
            # closed (FINDINGS.md F-034): open the menu again and resend
            self.in_menu = False
        raise DeviceTimeout("Could not enter command mode")

    def exit_cli(self):
        """Leave command mode and the main menu, so the main loop runs again."""
        if self.in_cli:
            since = self.mark()
            self.command("SPEXE,EXIT", expect="SPEXE", timeout=5)
            self.in_cli = False
            # Older firmware returns to the main menu (F-035). Let it finish printing: it discards input that
            # arrives before then, and a lost 'x' leaves the main loop stopped until the menu times out (2 minutes).
            # Firmware with the F-035 fix leaves the menus as well.
            idx, _ = self.wait_for(r"^x\) Exit", 1.5, since, raise_on_timeout=False)
            if idx is None:
                self.in_menu = False
            time.sleep(0.15)
        if self.in_menu:
            for attempt in range(3):
                since = self.mark()
                self.write("x\r")
                # The menu echoes the key it accepts. No echo: the key was discarded, so send it again.
                idx, _ = self.wait_for(r"^x$", 1.5, since, raise_on_timeout=False)
                if idx is not None:
                    break
            self.in_menu = False
            time.sleep(0.5)  # recordSystemSettings() runs on menu exit

    def command(self, inner: str, expect: str = None, timeout: float = 5.0, collect_list=False):
        """Send one command and return its Response (or (rows, final) when collect_list)."""
        self.enter_cli()
        cmd_name = inner.split(",")[0]
        expect = expect or cmd_name
        setting = inner.split(",")[1] if "," in inner else ""
        since = self.mark()
        panics, reboots = len(self.events.panics), len(self.events.reboots)
        self.write(frame(inner) + "\r")

        rows = []
        idx = since
        deadline = time.time() + timeout
        resent = False
        while True:
            remaining = deadline - time.time()
            if remaining <= 0:
                # F-019: the CLI discards input that arrives just after a long reply. Send the
                # command once more, and record the drop so a test can report it.
                if not resent and not rows:
                    resent = True
                    self.events.dropped.append(inner)
                    self.write(frame(inner) + "\r")
                    deadline = time.time() + timeout
                    continue
                raise DeviceTimeout(f"No response to {inner}")
            # Wait in short slices so a crash is noticed straight away
            found, m = self.wait_for(RESPONSE_PATTERN, min(remaining, 0.5), idx, raise_on_timeout=False)
            if len(self.events.panics) > panics or len(self.events.reboots) > reboots:
                self.in_cli = self.in_menu = False
                what = (self.events.panics[panics:] or self.events.reboots[reboots:])[0].text
                raise DeviceCrashed(f"{inner}: {what}")
            if found is None:
                continue
            idx = found + 1
            resp = Response(
                command=m.group(1),
                fields=split_fields(m.group(2)),
                raw=self.lines[found].text,
                checksum_ok=(nmea_checksum(f"{m.group(1)},{m.group(2)}") == int(m.group(3), 16)),
            )
            if collect_list and resp.command == "SPLST":
                rows.append(resp)
                deadline = time.time() + timeout  # keep going while rows arrive
                continue
            # Structure errors (bad checksum, unclosed quote) come back as a bare "$SP"
            if resp.command == "SP" and resp.is_error:
                return (rows, resp) if collect_list else resp
            if resp.command != expect:
                continue
            # The response's first field is the setting/command name (empty for some errors)
            if setting and resp.fields and resp.fields[0] not in (setting, ""):
                continue
            return (rows, resp) if collect_list else resp

    # Convenience wrappers ---------------------------------------------------------

    def get(self, name: str) -> str:
        r = self.command(f"SPGET,{name}")
        if r.is_error:
            raise CommandError(f"SPGET {name}: {r.error_text}")
        return unquote(r.fields[1]) if len(r.fields) > 1 else ""

    def set(self, name: str, value) -> Response:
        if isinstance(value, bool):
            value = "1" if value else "0"
        r = self.command(f"SPSET,{name},{value}")
        if r.is_error:
            raise CommandError(f"SPSET {name}={value}: {r.error_text}")
        return r

    def try_set(self, name: str, value) -> Response:
        return self.command(f"SPSET,{name},{value}")

    def exe(self, name: str, timeout: float = 5.0) -> Response:
        r = self.command(f"SPEXE,{name}", timeout=timeout)
        if r.is_error:
            raise CommandError(f"SPEXE {name}: {r.error_text}")
        return r

    def list_settings(self, timeout: float = 10.0) -> dict:
        """$SPEXE,LIST -> {name: (type, value)}; also checks the announced row count."""
        rows, final = self.command("SPEXE,LIST", collect_list=True, timeout=timeout)
        result = collections.OrderedDict()
        announced = None
        self.last_list_raw = {}
        for r in rows:
            name = r.fields[0]
            self.last_list_raw[name] = r.raw
            typ = r.fields[1] if len(r.fields) > 1 else ""
            val = unquote(",".join(r.fields[2:])) if len(r.fields) > 2 else ""
            if name == "list":
                announced = int(val)
                continue
            result[name] = (typ, val)
        self.last_list_announced = announced
        self.last_list_rows = len(rows)
        self.last_list_bad_checksums = sum(1 for r in rows if not r.checksum_ok)
        return result

    def changed_settings(self, timeout: float = 10.0):
        rows, final = self.command("SPGET,changedSettings", collect_list=True, timeout=timeout)
        out = collections.OrderedDict()
        for r in rows:
            out[r.fields[0]] = unquote(",".join(r.fields[2:])) if len(r.fields) > 2 else ""
        count = int(final.fields[1]) if len(final.fields) > 1 and final.fields[1].isdigit() else None
        return out, count

    # ------------------------------------------------------------------ higher level

    def reboot(self, boot_timeout: float = 45.0) -> int:
        """$SPEXE,REBOOT and wait for the unit to come back. Returns the log index of the reboot."""
        since = self.mark()
        self.enter_cli()
        self.write(frame("SPEXE,REBOOT") + "\r")
        self.wait_for(BOOT_START_PATTERN, 15, since)
        self.in_cli = self.in_menu = False
        self.wait_for_boot(since, boot_timeout)
        return since

    def factory_reset(self, boot_timeout: float = 60.0) -> int:
        since = self.mark()
        self.enter_cli()
        self.write(frame("SPEXE,FACTORYRESET") + "\r")
        self.wait_for(BOOT_START_PATTERN, 30, since)
        self.in_cli = self.in_menu = False
        self.wait_for_boot(since, boot_timeout)
        self.silence_beeper()  # A factory reset turns the beeper back on
        return since

    def silence_beeper(self):
        """Turn the beeper off and save, so a test run stays quiet across reboots. A product without a
        beeper (Postcard) answers Unknown setting."""
        try:
            beeper = self.get("enableBeeper")
        except CommandError:
            return
        if beeper not in ("0", "false"):
            self.set("enableBeeper", 0)
            self.exe("SAVE")

    def set_state(self, mode: int):
        """$SPSET,setState: 0 rover, 1 base, 2 NTP, 3 base caster, 4 base assist, 5 web config.
        The change happens once command mode is left, so this exits the CLI."""
        self.set("setState", mode)
        if int(mode) == 5:
            # Web Config forces command mode to exit on its own
            self.in_cli = self.in_menu = False
            time.sleep(0.5)
        self.exit_cli()

    def wait_config_done(self, timeout: float = 60.0, poll: float = 2.0) -> float:
        """Poll gnssConfigPending until 0. Returns the seconds it took. Leaves the CLI between polls
        so the main loop can apply the configuration."""
        start = time.time()
        while time.time() - start < timeout:
            pending = self.get("gnssConfigPending")
            self.exit_cli()  # Command mode blocks the main loop, so callers can wait on states next
            if pending == "0":
                return time.time() - start
            time.sleep(poll)
        raise DeviceTimeout(f"gnssConfigPending still 1 after {timeout}s")

    def identity(self) -> dict:
        """Device metadata from the head of $SPGET,changedSettings."""
        changed, _ = self.changed_settings()
        keys = ("deviceName", "bluetoothId", "deviceId", "profileNumber", "espFirmwareVersion", "gnssModuleInfo")
        return {k: changed.get(k, "") for k in keys}
