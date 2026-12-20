######################################################################################
#
# testlib.py
#
# Test registry and context for hwtest.py.
#
#   @test("Q-CLI-01", "CLI rejects malformed commands", suite="quick", needs="bench")
#   def cli_errors(ctx):
#       r = ctx.dev.command("SPFOO")
#       ctx.check(r.is_error, "unknown command is an error")
#
# needs:    what the bench must provide: "bench" (nothing), "sky" (antenna with a sky view),
#           "rtcm" (sky + a corrections source), "wifi" (an access point in hwtest_config.json),
#           "ethernet" (a cable to a network this computer can reach), and the pairs "sky_wifi",
#           "sky_ethernet" and "sky_peer"
# requires: a function of ctx.caps returning None (ok) or a string (the skip reason)
# destructive: the test wipes user settings (factory reset); needs --allow-destructive
#
######################################################################################

import threading
import time
import traceback
from dataclasses import dataclass, field

TESTS = []

PASS, FAIL, SKIP, ERROR = "PASS", "FAIL", "SKIP", "ERROR"

# Firmware bugs the harness has found and that are not fixed yet. Tests report these as
# failures without triggering them again (a crash would cost a reset and hide later
# results). --probe-known triggers them anyway, to check whether a fix works.
# Details: FINDINGS.md
KNOWN_ISSUES = {
    "F-002": "SPEXE with an unknown command sends no reply over USB (only when BLE is connected)",
    "F-003": "After a panic the unit hangs instead of rebooting",
}


class Skip(Exception):
    pass


class Fail(Exception):
    pass


@dataclass
class TestDef:
    id: str
    title: str
    func: object
    suite: str
    needs: str
    requires: object
    destructive: bool
    timeout_s: int


def test(id, title, suite="quick", needs="bench", requires=None, destructive=False, timeout_s=300):
    def wrap(func):
        TESTS.append(TestDef(id, title, func, suite, needs, requires, destructive, timeout_s))
        return func

    return wrap


@dataclass
class Result:
    id: str
    title: str
    status: str
    seconds: float
    details: list = field(default_factory=list)
    checks_failed: list = field(default_factory=list)
    metrics: dict = field(default_factory=dict)


class Ctx:
    """Passed to every test: the device, capabilities, config, and result helpers."""

    def __init__(self, dev, caps, config, args):
        self.dev = dev
        self.caps = caps
        self.config = config
        self.args = args
        self._result = None
        self.restore = {}  # setting -> original value, restored after the test
        self.peer = None  # Ctx of a second unit (--peer), sharing this test's result

    # --- result helpers -------------------------------------------------------
    def check(self, condition, message):
        if condition:
            self._result.details.append(f"ok: {message}")
        else:
            self._result.checks_failed.append(message)
            self._result.details.append(f"FAILED: {message}")
        return bool(condition)

    def require(self, condition, message):
        """Like check(), but stops the test on failure."""
        if not self.check(condition, message):
            raise Fail(message)

    def note(self, message):
        self._result.details.append(message)

    def metric(self, name, value):
        self._result.metrics[name] = value

    def skip(self, reason):
        raise Skip(reason)

    def known(self, issue_id):
        """True when the test should avoid triggering a known bug: the bug is recorded as a
        failed check. False with --probe-known: go ahead and trigger it."""
        if getattr(self.args, "probe_known", False):
            return False
        self.check(False, f"known issue {issue_id}: {KNOWN_ISSUES[issue_id]} (not re-triggered)")
        return True

    # --- settings helpers -----------------------------------------------------
    def set_temp(self, name, value):
        """Set a setting for this test only; the original is restored afterwards."""
        if name not in self.restore:
            self.restore[name] = self.dev.get(name)
        self.dev.set(name, value)

    def restore_settings(self):
        for name, value in self.restore.items():
            try:
                self.dev.set(name, bool_to_cli(value))
            except Exception as e:  # keep restoring the rest
                self._result.details.append(f"restore {name} failed: {e}")
        if self.restore:
            self.dev.exe("SAVE")
        self.restore = {}


def bool_to_cli(value):
    """GET returns bools as true/false; SET wants 1/0."""
    if value == "true":
        return "1"
    if value == "false":
        return "0"
    return value


def run_one(t: TestDef, ctx: Ctx) -> Result:
    res = Result(t.id, t.title, PASS, 0.0)
    ctx._result = res
    dev = ctx.dev
    start = time.time()
    reboots_before = len(dev.events.reboots)
    panics_before = len(dev.events.panics)
    ctx.expected_reboots = 0
    ctx.expected_panics_until = 0.0  # A test that crashes the unit on purpose sets the time its panic ends
    peer = ctx.peer
    if peer:
        peer._result = res
        peer.expected_reboots = 0
        peer_reboots_before = len(peer.dev.events.reboots)
        peer_panics_before = len(peer.dev.events.panics)
    # A test that blocks (a wedged USB serial port, a wait with no limit) is stopped well past its time limit
    limit = max(3 * t.timeout_s, t.timeout_s + 300)
    watchdog = threading.Timer(limit, dev.abort, (f"test stopped after {limit} s (time limit {t.timeout_s} s)",))
    watchdog.daemon = True
    watchdog.start()
    try:
        t.func(ctx)
    except Skip as e:
        res.status = SKIP
        res.details.append(str(e))
    except Fail:
        pass
    except Exception as e:
        res.status = ERROR
        res.details.append("".join(traceback.format_exception_only(type(e), e)).strip())
        tb = traceback.extract_tb(e.__traceback__)
        res.details.append("at " + " <- ".join(f"{f.filename.split(chr(92))[-1].split('/')[-1]}:{f.lineno}" for f in reversed(tb[-3:])))
    finally:
        watchdog.cancel()
        dev.clear_abort()
        try:
            ctx.restore_settings()
        except Exception as e:
            res.details.append(f"restore failed: {e}")
        try:
            dev.exit_cli()
        except Exception:
            pass
        if peer:
            try:
                peer.restore_settings()
                peer.dev.exit_cli()
            except Exception as e:
                res.details.append(f"peer restore failed: {e}")

    # Crashes and reboots the test didn't ask for fail any test
    new_panics = [p for p in dev.events.panics[panics_before:] if p.t > ctx.expected_panics_until]
    if new_panics:
        res.checks_failed.append("panic: " + new_panics[0].text)
    unexpected = len(dev.events.reboots) - reboots_before - ctx.expected_reboots
    if unexpected > 0:
        res.checks_failed.append(f"{unexpected} unexpected reboot(s)")
    if peer:
        peer_panics = peer.dev.events.panics[peer_panics_before:]
        if peer_panics:
            res.checks_failed.append("peer panic: " + peer_panics[0].text)
        unexpected = len(peer.dev.events.reboots) - peer_reboots_before - peer.expected_reboots
        if unexpected > 0:
            res.checks_failed.append(f"peer: {unexpected} unexpected reboot(s)")
        if peer_panics or unexpected > 0:
            recover(peer.dev, res)

    # After a crash, make sure the unit answers before the next test (F-003: it may hang)
    if new_panics or unexpected > 0 or res.status == ERROR:
        recover(dev, res)

    if res.status == PASS and res.checks_failed:
        res.status = FAIL
    res.seconds = round(time.time() - start, 1)
    return res


def recover(dev, res):
    """Get a crashed or hung unit back to a steady state."""
    from rtk_device import DeviceCrashed, DeviceTimeout

    dev.in_cli = dev.in_menu = False
    try:
        time.sleep(2)  # a rebooting unit needs a moment before it takes input
        r = dev.command("SPCMD", timeout=3)
        if r.is_ok:
            dev.exit_cli()
            return
    except (DeviceTimeout, DeviceCrashed):
        pass
    if dev.events.panics:
        # F-003 (watching): a panic that leaves the unit hung instead of rebooting
        res.checks_failed.append("possible F-003: no answer after a panic")
    res.details.append("unit did not answer after the failure: hardware reset")
    since = dev.mark()
    try:
        dev.hardware_reset(boot_timeout=10)
        dev.wait_for_boot(since, 60)
        time.sleep(3)
    except Exception as e:
        res.details.append(f"recovery reset failed: {e}")
