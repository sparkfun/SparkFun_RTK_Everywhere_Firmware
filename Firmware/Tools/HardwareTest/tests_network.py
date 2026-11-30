######################################################################################
#
# tests_network.py
#
# Network tests over WiFi. They need an access point with internet access in
# hwtest_config.json (wifi_ssid, wifi_password) and --have wifi. The NTRIP client test
# uses the caster in the unit's settings unless hwtest_config.json names one.
#
######################################################################################

import re
import time

from testlib import test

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


@test("Q-NTRIPC-01", "NTRIP client connects over WiFi and receives RTCM", needs="wifi", timeout_s=240)
def ntrip_client(ctx):
    dev = ctx.dev
    # rtk2go sandboxes or bans a client without a valid email as its user name, so don't connect without one
    host = ctx.config.get("caster_host") or dev.get("ntripClientCasterHost")
    if "rtk2go" in host.lower() and "@" not in ctx.config.get("caster_user", ""):
        ctx.skip("rtk2go needs a valid email: set caster_user in hwtest_config.json")
    wifi_ready(ctx)
    for key, setting in (("caster_host", "ntripClientCasterHost"), ("caster_port", "ntripClientCasterPort"),
                         ("caster_mountpoint", "ntripClientMountPoint"), ("caster_user", "ntripClientCasterUser")):
        if ctx.config.get(key):
            value = ctx.config[key]
            ctx.set_temp(setting, value if isinstance(value, int) else f'"{value}"')
    if dev.get("setState") != "0":
        dev.set_state(0)
    since = dev.mark()
    ctx.set_temp("enableNtripClient", 1)
    dev.exe("SAVE")
    dev.exit_cli()

    idx, m = dev.wait_for(r"^NTRIP Client connected to (.+)", 120.0, since, raise_on_timeout=False)
    ctx.require(idx is not None, "NTRIP client reaches the caster within 120 s")
    ctx.metric("connect_s", round(dev.lines[idx].t - dev.lines[since].t, 1))
    # rtk2go answers a missing or bad email user name with a sandbox or banned error
    ctx.require("responded with" not in m.group(1), f"caster accepts the client: {m.group(0)}")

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
