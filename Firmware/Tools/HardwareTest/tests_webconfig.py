######################################################################################
#
# tests_webconfig.py
#
# Web Config end to end: the real page in a headless browser (Playwright + Chromium), served by the unit on its
# Wi-Fi station address, checked against the unit over USB.
# Suite "webconfig": python hwtest.py --port COM48 --suite webconfig --have wifi
#
# Setup once: python -m pip install playwright && python -m playwright install chromium
#
######################################################################################

import socket
import threading
import time
import urllib.request

from testlib import test
from tests_network import return_to_rover, start_station, wait_station_ip
from tests_quick import wait_state


class Relay:
    """127.0.0.1:80 -> unit:80. The browser can't choose its source address, and on a computer where another
    adapter (VPN) holds the route to the units' subnet its requests would go the wrong way. Connections from
    here use socket.create_connection, which tests_network makes send from the Wi-Fi address. The page opens its
    websocket on the same host and port, so that goes through the relay too."""

    def __init__(self, unit_ip, port=80):
        self.unit_ip, self.port = unit_ip, port
        self.server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.server.bind(("127.0.0.1", port))
        self.server.listen(16)
        self.running = True
        threading.Thread(target=self._accept, daemon=True).start()

    def _accept(self):
        while self.running:
            try:
                client, _ = self.server.accept()
            except OSError:
                return
            try:
                upstream = socket.create_connection((self.unit_ip, self.port), timeout=10)
            except OSError:
                client.close()
                continue
            for a, b in ((client, upstream), (upstream, client)):
                threading.Thread(target=self._pipe, args=(a, b), daemon=True).start()

    @staticmethod
    def _pipe(src, dst):
        try:
            src.settimeout(None)
            while True:
                data = src.recv(16384)
                if not data:
                    break
                dst.sendall(data)
        except OSError:
            pass
        finally:
            for s in (src, dst):
                try:
                    s.close()
                except OSError:
                    pass

    def close(self):
        self.running = False
        self.server.close()


class WebConfig:
    """The unit in Web Config mode with the page open in a headless browser."""

    def __init__(self, ctx):
        self.ctx = ctx
        self.dev = ctx.dev
        self.errors = []
        self.pw = self.browser = self.page = self.relay = None

    def __enter__(self):
        try:
            return self._open()
        except BaseException:
            self.__exit__(None, None, None)  # A failed start must not leave the browser or relay running
            raise

    def _open(self):
        try:
            from playwright.sync_api import sync_playwright
        except ImportError:
            self.ctx.skip("Playwright not installed (python -m pip install playwright; "
                          "python -m playwright install chromium)")
        ctx, dev = self.ctx, self.dev
        unit_ip = wait_station_ip(ctx, start_station(ctx))
        since = dev.mark()
        dev.set_state(5)
        ctx.require(wait_state(ctx, r"--> STATE_WEB_CONFIG\b", 60, since) is not None, "reached STATE_WEB_CONFIG")
        url = f"http://{unit_ip}/"
        for _ in range(20):  # The web server starts a moment after the state change
            try:
                urllib.request.urlopen(url, timeout=5).read(100)
                break
            except OSError:
                time.sleep(2)
        self.relay = Relay(unit_ip)
        self.pw = sync_playwright().start()
        self.browser = self.pw.chromium.launch()
        self.page = self.browser.new_page()
        self.page.on("pageerror", lambda e: self.errors.append(str(e)))
        self.page.goto("http://127.0.0.1/", timeout=60000)
        self.wait_loaded()
        return self

    def wait_loaded(self, timeout=60):
        """The settings arrive over the websocket after the page loads: wait for a field to fill in."""
        end = time.time() + timeout
        while time.time() < end:
            if self.value("minElev") not in ("", None):
                time.sleep(2)  # Let the rest of the settings arrive
                return True
            time.sleep(0.5)
        self.ctx.require(False, f"settings reached the page within {timeout} s")

    def value(self, id):
        return self.page.evaluate("id => { const e = document.getElementById(id); return e ? e.value : null; }", id)

    def checked(self, id):
        return self.page.evaluate("id => { const e = document.getElementById(id); return e ? e.checked : null; }", id)

    def text(self, id):
        return self.page.evaluate("id => { const e = document.getElementById(id); return e ? e.innerText : ''; }", id)

    def set(self, id, value):
        """Type a value the way a user's edit lands: set it and fire input and change."""
        self.page.evaluate("""([id, v]) => { const e = document.getElementById(id);
            e.value = v; e.dispatchEvent(new Event('input')); e.dispatchEvent(new Event('change')); }""", [id, value])

    def click(self, id):
        self.page.evaluate("id => document.getElementById(id).click()", id)

    def save(self, timeout=30):
        """Press Save; returns the success or error text under the button."""
        self.click("saveBtn")
        end = time.time() + timeout
        while time.time() < end:
            ok, err = self.text("saveBtnSuccess"), self.text("saveBtnError")
            if err:
                return "error", err
            if "All Saved" in ok or "No changes" in ok:
                return "ok", ok
            time.sleep(0.5)
        return "timeout", self.text("saveBtnSuccess")

    def __exit__(self, *exc):
        try:
            if self.browser:
                self.browser.close()
            if self.pw:
                self.pw.stop()
            if self.relay:
                self.relay.close()
        finally:
            dev, ctx = self.dev, self.ctx
            # Leaving Web Config reboots the unit to restart Bluetooth
            if dev.get("setState") == "5":
                mark = dev.mark()
                dev.set_state(0)
                ctx.expected_reboots += 1
                dev.wait_for_boot(mark, 60)
                time.sleep(3)
            return_to_rover(ctx)
        return False


def remember(ctx, *names):
    """Record the current values so the test's changes are undone afterwards."""
    for n in names:
        if n not in ctx.restore:
            ctx.restore[n] = ctx.dev.get(n)


@test("W-WEB-01", "Web Config: the page loads in a browser with no script errors and shows the unit's settings",
      suite="webconfig", needs="wifi", timeout_s=300)
def web_loads(ctx):
    dev = ctx.dev
    expected = {n: dev.get(n) for n in ("minElev", "minCN0", "observationSeconds")}
    with WebConfig(ctx) as w:
        for n, v in expected.items():
            shown = w.value(n)
            ctx.check(shown is not None and float(shown) == float(v), f"{n} shows {v} ({shown})")
        ctx.check(not w.errors, f"no script errors ({w.errors[:2]})")


@test("W-WEB-02", "Web Config: edited settings are saved to the unit", suite="webconfig", needs="wifi",
      timeout_s=300)
def web_save(ctx):
    dev = ctx.dev
    remember(ctx, "minElev", "minCN0", "observationSeconds")
    new = {"minElev": (int(dev.get("minElev")) % 80) + 1,
           "minCN0": (int(dev.get("minCN0")) % 50) + 1,
           "observationSeconds": 60 + ((int(dev.get("observationSeconds")) + 5) % 500)}
    with WebConfig(ctx) as w:
        for n, v in new.items():
            w.set(n, str(v))
        result, text = w.save()
        ctx.check(result == "ok" and "All Saved" in text, f"the page confirms the save ({result}: {text})")
        time.sleep(2)
        for n, v in new.items():
            got = dev.get(n)
            ctx.check(float(got) == float(v), f"{n} is {v} on the unit ({got})")
        dev.exit_cli()
        ctx.check(not w.errors, f"no script errors ({w.errors[:2]})")


@test("W-WEB-03", "Web Config: an out-of-range value is refused by the page and not sent", suite="webconfig",
      needs="wifi", timeout_s=300)
def web_validation(ctx):
    dev = ctx.dev
    before = dev.get("minElev")
    with WebConfig(ctx) as w:
        w.set("minElev", "95")
        result, text = w.save()
        ctx.check(result == "error" and "clear" in text, f"save refused ({result}: {text})")
        ctx.check("between 0 and 90" in w.text("minElevError"), f"field error shown ({w.text('minElevError')})")
        time.sleep(2)
        ctx.check(dev.get("minElev") == before, "minElev unchanged on the unit")
        dev.exit_cli()


@test("W-WEB-04", "Web Config: with tilt compensation on, a measurement rate slower than 5Hz is refused",
      suite="webconfig", needs="wifi", timeout_s=300)
def web_tilt_rate(ctx):
    dev = ctx.dev
    state = dev.get("tiltState")
    if state in (None, "0"):
        ctx.skip("no tilt sensor online")
    ctx.set_temp("enableTiltCompensation", 1)
    ctx.set_temp("measurementRateMs", 200)
    dev.exit_cli()
    with WebConfig(ctx) as w:
        ctx.check(w.checked("enableTiltCompensation") is True, "tilt compensation shown as enabled")
        w.set("measurementRateHz", "1")
        result, text = w.save()
        ctx.check(result == "error", f"save refused ({result}: {text})")
        err = w.text("measurementRateHzError")
        ctx.check("Tilt compensation" in err, f"tilt message under the rate field ({err})")
        time.sleep(2)
        ctx.check(dev.get("measurementRateMs") == "200", "measurementRateMs stays 200")
        dev.exit_cli()


@test("W-WEB-05", "Web Config: fixed base coordinates typed as DD MM SS are stored as decimal degrees",
      suite="webconfig", needs="wifi", timeout_s=300)
def web_coordinates(ctx):
    dev = ctx.dev
    # The unit records the format typed in as coordinateInputType
    remember(ctx, "fixedBase", "fixedBaseCoordinateType", "fixedLat", "fixedLong", "fixedAltitude",
             "coordinateInputType")
    lat, lon = "40 05 25.06124", "-105 11 06.20740"  # 40.090294789, -105.185057611
    with WebConfig(ctx) as w:
        w.click("baseTypeFixed")
        w.click("fixedBaseCoordinateTypeGeo")
        w.set("fixedLatText", lat)
        w.set("fixedLongText", lon)
        w.set("fixedAltitude", "1560.089")
        result, text = w.save()
        ctx.check(result == "ok", f"the page saves ({result}: {text})")
        time.sleep(2)
        got_lat, got_lon = float(dev.get("fixedLat")), float(dev.get("fixedLong"))
        ctx.check(abs(got_lat - 40.090294789) < 1e-7, f"fixedLat {got_lat:.9f}")
        ctx.check(abs(got_lon - -105.185057611) < 1e-7, f"fixedLong {got_lon:.9f}")
        ctx.check(dev.get("fixedBase") == "true", "fixed base selected")
        dev.exit_cli()
        ctx.check(not w.errors, f"no script errors ({w.errors[:2]})")



@test("W-WEB-06", "Web Config: geoid separation lookup button fills in and saves the separation",
      suite="webconfig", needs="sky_wifi",
      requires=lambda caps: None if "customGeoidSeparation" in caps["settings"] else "no geoid separation setting",
      timeout_s=400)
def web_geoid_lookup(ctx):
    dev = ctx.dev
    remember(ctx, "enableCustomGeoidSeparation", "customGeoidSeparation")
    with WebConfig(ctx) as w:
        # The GNSS section may be collapsed, so check the div's own display style
        shown = w.page.evaluate("() => document.getElementById('geoidSettings').style.display != 'none'")
        ctx.require(shown, "geoid settings shown")
        if not w.checked("enableCustomGeoidSeparation"):
            w.click("enableCustomGeoidSeparation")
        w.click("btnGeoidLookup")
        end = time.time() + 90
        message = ""
        while time.time() < end:
            message = w.text("geoidLookupMsg")
            if "Saved" in message or (message and not w.page.is_disabled("#btnGeoidLookup")):
                break
            time.sleep(1)
        ctx.note(f"page message: {message}")
        ctx.check("Saved" in message, "the page reports the separation")
        shown = w.value("customGeoidSeparation")
        stored = dev.get("customGeoidSeparation")
        ctx.check(shown not in ("", None) and abs(float(shown) - float(stored)) < 0.00005,
                  f"the page shows the stored value ({shown}, {stored})")
        ctx.check(dev.get("enableCustomGeoidSeparation") == "true", "custom separation enabled")
        dev.exit_cli()
        ctx.check(not w.errors, f"no script errors ({w.errors[:2]})")


@test("W-WEB-07", "Web Config: lookup table geoid button fills in and saves the separation",
      suite="webconfig",
      requires=lambda caps: None if "customGeoidSeparation" in caps["settings"] else "no geoid separation setting",
      timeout_s=300)
def web_geoid_lookup_internal(ctx):
    dev = ctx.dev
    remember(ctx, "enableCustomGeoidSeparation", "customGeoidSeparation")
    with WebConfig(ctx) as w:
        shown = w.page.evaluate("() => document.getElementById('geoidSettings').style.display != 'none'")
        ctx.require(shown, "geoid settings shown")
        if not w.checked("enableCustomGeoidSeparation"):
            w.click("enableCustomGeoidSeparation")
        w.click("btnGeoidLookupInternal")
        end = time.time() + 15
        message = ""
        while time.time() < end:
            message = w.text("geoidLookupMsg")
            if "Saved" in message or (message and not w.page.is_disabled("#btnGeoidLookupInternal")):
                break
            time.sleep(0.5)
        ctx.note(f"page message: {message}")
        if "No GNSS fix" in message:
            ctx.skip("no GNSS fix")
        ctx.check("Saved" in message, "the page reports the separation")
        shown = w.value("customGeoidSeparation")
        stored = dev.get("customGeoidSeparation")
        ctx.check(shown not in ("", None) and abs(float(shown) - float(stored)) < 0.00005,
                  f"the page shows the stored value ({shown}, {stored})")
        ctx.check(dev.get("enableCustomGeoidSeparation") == "true", "custom separation enabled")
        dev.exit_cli()
        ctx.check(not w.errors, f"no script errors ({w.errors[:2]})")
