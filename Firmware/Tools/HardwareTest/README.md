# Hardware tests

These scripts test an RTK Everywhere unit over its USB serial port, using the firmware's own command interface (`$SPGET` / `$SPSET` / `$SPEXE`). See [TEST_PLAN.md](TEST_PLAN.md) for what is tested and why, [test_matrix.csv](test_matrix.csv) for which tests apply to which product, and [FINDINGS.md](FINDINGS.md) for the bugs found so far.

## Setup

```
pip install pyserial
```

Python 3.9 or newer. Optional: `bleak` for the Bluetooth tests.

Connect the unit's ESP32 USB port. On the FP and TX2 that is the SERIAL-B port; on the EVK it is the CH340 port. Close any terminal that has the port open.

## Running

```
python hwtest.py --list                         # list the tests
python hwtest.py --port COM24                   # quick suite, bench-only tests (~10 min)
python hwtest.py --port COM24 --have sky        # also tests that need a GNSS fix
python hwtest.py --port COM24 --suite deep      # the deep suite (long)
python hwtest.py --port COM24 --suite modes --have sky --spp COM12   # rover, base, caster and survey-in
python hwtest.py --port COM24 --suite config --have sky --spp COM12 --mosaic-usb COM54   # coordinates, GNSS settings, limits
python hwtest.py --port COM24 --suite radio --have sky --mosaic-usb COM54   # ESP-NOW and LoRa, one unit
python hwtest.py --port COM24 --suite radio --have sky --peer COM6 --only R-ESPNOW-1 --only R-LORA-1   # two units
python hwtest.py --port COM24 --suite update --have wifi --firmware RTK_Everywhere.ino.bin   # OTA update, local server
python hwtest.py --port COM24 --suite ntp --have ethernet --have sky --zed-usb COM25   # NTP server mode (EVK)
python hwtest.py --port COM24 --only Q-MODE     # tests whose ID starts with Q-MODE
node webconfig_coordinates_test.js              # Web Config coordinate formats (no unit needed)
python hwtest.py --port COM24 --echo            # also print the serial log live
```

`--have` says what the bench provides besides USB:

| Value | Meaning |
|---|---|
| `sky` | An antenna with a sky view |
| `rtcm` | A corrections source |
| `wifi` | An access point and caster, set in `hwtest_config.json` |
| `ethernet` | An Ethernet cable to a DHCP network this computer can reach (EVK) |

Tests whose needs aren't met are skipped. Some tests need two: Q-ETH-01 (NTP mode) needs `sky` and `ethernet`, because the NTP server answers only once GNSS time has set the clock, and Q-NTRIPS-01 needs `sky` and `wifi`, because a fixed base without a fix sends no RTCM.

`--spp` lets the mode tests read what the unit sends over Bluetooth: NMEA in rover, RTCM in base (including a check of the 1005 position). Give the outgoing COM port Windows created when the unit was paired (`COM12`), or `bt:<MAC>` (`bt:AA:BB:CC:DD:EE:FF`) to open an RFCOMM socket directly. The socket also works when the paired COM port has gone stale (`Element not found`), which happened after a firmware update changed the unit's name.

Before the first test each run prints an estimated run time, from each test's median time in `results/history.csv` (this product's runs first; tests that will skip count as zero, tests never run before are guessed from their timeout). Runs of 5 minutes or more also print the expected finish time. `compat.py` adds its install time per version.

A test still running at three times its timeout (at least its timeout plus 5 minutes) is stopped with an ERROR, and USB writes give up after 5 s, so a unit whose USB serial port stops responding can't hold up a gate run.

`--zed-usb` (EVK) is the ZED-F9P's own USB port. N-NTP-10 stops and restarts the receiver's GNSS through it (UBX-CFG-RST, configuration kept) to see what the NTP server does without GNSS time. It first reads the receiver's unique ID and skips unless it matches the unit's, so a wrong port can't stop another unit's receiver. The NTP suite also queries a public NTP server (`ntp_reference_servers` in `hwtest_config.json`) as a reference for this computer's clock; see TEST_PLAN.md.

`--mosaic-usb` (Facet mosaic and Facet FP) is one of the mosaic-X5's own USB serial ports (`Septentrio Virtual USB COM Port`). The config and radio tests send it read-only `get` commands to check that a setting reached the receiver: elevation and signal masks, tracked constellations, the NMEA streams on COM2.

`--firmware` is an ESP32 image of the firmware already on the unit. The update tests serve it from this computer, with `csvUrl` pointed at a local firmware list that offers only that image as version 100.0, then install it. Nothing else is listed, so the GNSS, LoRa and IMU firmware are never touched; GitHub's list would update the mosaic-X5.

After U-FW-04 the unit boots from the second app partition (app1), which now holds the `--firmware` image. A later app-only flash at 0x10000 writes app0, which the bootloader ignores: the unit keeps running the old image. Write a blank otadata with it (8 KB of 0xFF at 0xE000), for example `esptool.py write_flash -z 0x10000 new.bin 0xE000 otadata_blank.bin`, then check the version the unit reports.

The radio tests check what one unit can show: the peer list, pairing timing out, RTCM going out over ESP-NOW, the LoRa radio configured to receive or transmit. Checking that corrections arrive needs a second unit: any RTK unit for ESP-NOW, a Torch or a second Facet FP for LoRa.

`--peer` is the USB port of that second unit's ESP32. R-ESPNOW-10 pairs the two units. R-ESPNOW-11/12 and R-LORA-10/11 make each unit a fixed base in turn and check that the other receives the corrections and reaches RTK. Both units need a GNSS antenna with sky view: a unit without a fix can't start a base, and on the Facet FP LoRa reception shows only as RTK, because the radio feeds the GNSS directly. Without a fix the ESP-NOW tests still check that the RTCM arrives, and the LoRa tests skip. Each unit's peer list and settings are restored afterwards. The second unit's log is `serial_peer.log` in the results folder.

With `wifi`, the NTRIP server, TCP/UDP and Web Config tests also connect from this computer to the unit, so this computer must be on the access point's LAN. They run a local caster (port `local_caster_port`, default 2102) and listen for the UDP broadcast, so the firewall must let Python accept connections. With `rtcm` and `wifi` together, the RTK fix test uses the NTRIP client for its corrections.

Two units can be tested at once from one computer (each run keeps its own serial log), except for the NTRIP server and TCP/UDP tests: they share the local caster port and the UDP port. Run those on one unit at a time.

After a chip erase, remove the unit from Windows' Bluetooth devices before running the BLE tests. Windows keeps the old pairing, and every BLE connection then drops after about 0.1 s.

The runner turns the beeper off (and saves) at the start of a run and after a factory reset.

Two flags change what the run is allowed to do:
- **`--allow-destructive`** allows tests that factory reset the unit. Without it they are skipped.
- **`--probe-known`** triggers the known bugs in FINDINGS.md instead of only reporting them. Use it to check a fix.

The runner changes these settings for the run and restores them afterwards: `enablePrintStates`, `enableHeapReport`, `enablePrintRoverAccuracy`, and any setting a test changes. It also returns the unit to the mode it started in.

## Results

Each run writes `results/<date>_<device>_<id>_<firmware>/` containing:
- `serial.log`: everything the unit printed, with timestamps.
- `results.csv`: one row per test.
- `summary.md`: a table and the details of each check.

It also appends every test row to `results/history.csv`, which is the record across units and firmware versions.

## Files

| File | Purpose |
|---|---|
| `hwtest.py` | Runner: discovers the unit, picks the tests, writes the results |
| `rtk_device.py` | Serial driver: menu and command mode, commands, log capture, crash and reboot detection |
| `testlib.py` | Test registry, checks, restoring settings, known issues, crash recovery |
| `tests_quick.py` | Quick suite |
| `tests_deep.py` | Deep suite |
| `tests_modes.py` | Modes suite: rover, base, base caster, transitions, changes during a survey-in |
| `tests_network.py` | Network tests (WiFi) |
| `tests_config.py` | Config suite: fixed base coordinates in every format, elevation and signal masks, constellations, setting limits |
| `tests_radio.py` | Radio suite: ESP-NOW and LoRa, with one unit or two (`--peer`) |
| `tests_update.py` | Update suite: firmware check and OTA update against a local server |
| `compat.py` | Deep, attended: installs each older LoRa, IM19 or GNSS image from the binaries repo with the unit's own updater, runs that subsystem's tests, then restores the starting version (see below) |
| `gate.py` | Release gate: every applicable suite on every unit on the bench, one report with regressions (see below) |
| `tests_ntp.py` | NTP suite (EVK): NTP mode, reply fields, accuracy against a public NTP server, load, settings, malformed packets, holdover |
| `tests_webconfig.py` | Webconfig suite: the real Web Config page in headless Chromium (Playwright), checked over USB |
| `mosaic_watch.py` | Watches a mosaic-X5 unit for No Fix or SIV 0 and reads the receiver directly when it happens (F-047) |
| `webconfig_coordinates_test.js` | Web Config coordinate formats, run with node against `main.js` |
| `tests_hardware.py` | Tilt, LoRa, display, Ethernet and battery tests |
| `hwtest_config.json` | Local Wi-Fi and caster details (not committed) |

## Writing a test

```python
@test("Q-FOO-01", "What it checks", needs="bench",
      requires=lambda caps: None if caps["has_lora"] else "no LoRa")
def foo(ctx):
    ctx.set_temp("someSetting", 5)       # restored after the test
    ctx.check(ctx.dev.get("someSetting") == "5", "reads back 5")
```

These firmware rules affect tests:
- While the menu or command mode is open, the main loop is blocked. Mode changes and GNSS configuration happen only after `dev.exit_cli()`, which `dev.set_state()` and `dev.wait_config_done()` do for you.
- Send one command at a time and wait for its reply, because each prompt clears the input buffer. `dev.command()` does this.
- A panic or reboot during a command raises `DeviceCrashed`. The runner fails the test and recovers the unit.

## Subsystem firmware compatibility (compat.py)

Run rarely, attended: does the ESP32 firmware under test still work with the older subsystem firmware customers may have? One unit per subsystem is enough (a LoRa result on an FPM holds for an FPL).

```
python compat.py --port COM6 --subsystem lora --list            # the plan; changes nothing
python compat.py --port COM6 --subsystem lora --have sky --peer COM48
python compat.py --port COM48 --subsystem imu --have sky
python compat.py --port COM6 --subsystem gnss --have sky        # LG290P or ZED-X20P
```

- Each older image in the binaries repo is served from this computer and installed by the unit's own updater (firmware menu: developer options, request type "Always update"; then `$SPEXE,UPDATEFIRMWARE`). The local list offers only that one image, so the ESP32 and the other subsystems are never updated.
- After each install the subsystem must report the new version; then the subsystem's tests run (`--tests` to change: LoRa Q-LORA-01, R-LORA-01/02/10/11; IMU Q-TILT-01/02/03; GNSS Q-ID-01, Q-GNSS-01, Q-SKY-01, M-ROVER-01, M-FIXED-01, C-GNSS-01/03).
- It refuses to start unless the starting version is in the repo, and always ends by installing it again. The request type and csvUrl are put back.
- mosaic-X5 is never installed: firmware 4.16 locks out downgrades, and every repo image is newer than the units here. UM980 and ZED-F9P have no ESP32 update path (vendor tools by hand). For the ZED-X20P only X20P images are used.
- Needs station Wi-Fi in `hwtest_config.json`. Images are cached in `compat_cache/`. Time: about 30-45 minutes per version.

## Release gate (gate.py)

One command for a firmware build: every applicable suite on every unit, one unit at a time (so one unit's base or radios can't feed another's tests), and one report.

```
python gate.py --unit COM48 --unit COM80 --unit COM116:8M --firmware16 build16.bin --firmware8 build8.bin --list
python gate.py --unit COM48 --unit COM80 --unit COM116:8M --firmware16 build16.bin --firmware8 build8.bin
```

- Each unit is watched for up to 45 s: satellites mean `sky`; a network in `hwtest_config.json` means `wifi`. Or list units in a local `gate.json` (not committed) with their `have`.
- Suites: quick, config, radio, update (needs the unit's .bin; 8MB units take `--firmware8`), modes (sky), webconfig (wifi).
- Prints the estimated run time and finish time first.
- `results/<date>_gate/report.md`: per unit and suite pass/fail/error/skip; regressions (tests that passed on that unit's previous run and fail now, from `history.csv`); failures; newly passing tests; first runs. `report.csv` has every test. Exit code 1 if anything failed.

## Web Config (webconfig suite)

`python -m pip install playwright` and `python -m playwright install chromium` once. The unit joins the Wi-Fi in `hwtest_config.json` and enters Web Config; the page is opened in headless Chromium through a relay on 127.0.0.1:80 and checked against the unit over USB:

- W-WEB-01 the page loads with no script errors and shows the unit's values
- W-WEB-02 edits are saved to the unit ("Success: All Saved")
- W-WEB-03 an out-of-range value is refused by the page and not sent
- W-WEB-04 with tilt compensation on, a rate slower than 5Hz is refused (tilt units)
- W-WEB-05 fixed base coordinates typed as DD MM SS are stored as decimal degrees

Connections from this computer to a unit are sent from this computer's address on the unit's subnet (tests_network.py). A VPN adapter with a more specific route to that subnet otherwise sends them the wrong way.
