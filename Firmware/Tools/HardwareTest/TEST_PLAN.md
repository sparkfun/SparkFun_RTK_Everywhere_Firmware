# RTK Everywhere hardware test plan

This plan covers every RTK Everywhere product and has two parts:

- **Quick test:** about 10-15 minutes per unit. Run it on every release candidate, on every product. It is mostly automated by `hwtest.py`.
- **Deep test:** run it once per major change. It hunts for bugs and odd behavior, and it is slow and aggressive. Tests that find bugs worth guarding against move into the quick test.

Results are recorded per unit and firmware version in `results/history.csv`. [test_matrix.csv](test_matrix.csv) shows which tests apply to which product, and what is implemented.

## Products

| Row | Product | GNSS | Product-specific code to cover |
|---|---|---|---|
| EVK | RTK EVK | ZED-F9P | Ethernet (W5500), NTP mode, OLED, microSD |
| Torch | RTK Torch | UM980 | Tilt (IM19), no logging, slow USB upload |
| Facet X5 | RTK Facet mosaic | mosaic-X5 | mosaic USB ports, mosaic internal microSD, L-Band |
| Postcard | RTK Postcard | LG290P | OLED |
| TX2 | Torch X2 | LG290P | No tilt |
| **FPL** | Facet FP | LG290P | e-paper 184x88, LoRa, tilt, FP-only branches in GNSS_LG290P |
| **FPM** | Facet FP | mosaic-X5 | e-paper, LoRa, FP blocking-mode mosaic path (`GNSS_Mosaic.ino` `_isBlocking`) |
| **FPX** | Facet FP | ZED-X20P | e-paper, LoRa, X20P detection (no MOD= string), slow VALSET when the I2C bus is busy (`GNSS_ZED.ino` ~1971, ~2368) |

The three FP variants are separate rows. The FP has the most product-specific branches in the firmware, and the FPX has had bugs that the EVK (ZED-F9P) never shows. The EVK and FPX share `GNSS_ZED.ino`, but the X20P path (MON-VER extensions, no MOD=, FP I2C timing) only runs on the FPX.

## How each test is described

Each test has three tags:

| Tag | Values | Meaning |
|---|---|---|
| suite | `quick`, `deep` | Which test it belongs to |
| needs | `bench`, `sky`, `rtcm`, `wifi` | What the bench must provide. `bench` is USB only, with no antenna. `sky` is an antenna with a sky view. `rtcm` is sky plus a corrections source. `wifi` is an access point and a caster in `hwtest_config.json`. |
| applies to | from the unit | The runner reads the product, GNSS, compiled features and available settings from the unit, and skips tests that don't apply |

Most of the quick test is `bench`. Run the `sky`/`rtcm` tests together whenever an antenna is free (`--have sky --have rtcm`). With a powered antenna splitter, one antenna can feed several units at once.

## Quick test

| ID | Test | Needs | What it checks |
|---|---|---|---|
| Q-ID-01 | Identity | bench | Product, GNSS and firmware match each other. The FP name suffix (L/M/X) matches the detected GNSS. The IDs are well formed. |
| Q-BOOT-01 | Clean boot | bench | Reset to a steady state in under 60 s. One reset. No error, failure or offline lines. The I2C device list is recorded. |
| Q-CLI-01 | CLI errors | bench | Malformed, unknown and out-of-range commands each get the right error, and the CLI keeps working |
| Q-CLI-02 | LIST | bench | The row count matches the announced count. Checksums are valid. No duplicates. Every value fits its type. |
| Q-CLI-03 | GET = LIST | bench | Every setting reads back the same through GET as through LIST |
| Q-SET-01 | Persistence | bench | int, float, bool, char and uint16 settings round trip, show in changedSettings, and survive SAVE plus a reboot |
| Q-SET-02 | Rejection | bench | Bad baud rates are rejected and the setting is left unchanged |
| Q-MODE-01 | Mode cycle | bench (+sky) | Rover → survey-in → fixed → rover through `setState`. Each mode is reached, GNSS configuration completes, and the times are recorded. With sky, the survey-in also starts. |
| Q-MODE-02 | Mode persistence | bench | Fixed base and rover each survive a reboot |
| Q-GNSS-01 | GNSS alive | bench | Rover keeps reporting GNSS updates (1 Hz or faster) |
| Q-SKY-01 | Fix | sky | 3D fix in under 180 s with SIV of 6 or more. TTFF is recorded. |
| Q-LOG-01 | microSD logging | bench | Logging starts when a card is present |
| Q-HEAP-01 | Heap | bench | The heap low point and largest block stay above their limits for the whole run |

Planned for the quick test (in [test_matrix.csv](test_matrix.csv)):

- **Bluetooth:** BLE commands from the laptop (`ble_cli.py`).
- **Network:** Wi-Fi connect, NTRIP client receiving RTCM, a fixed base pushing RTCM to `NTRIP_Sink.py`, TCP/UDP NMEA output, Web Config page load.
- **Corrections:** RTK fix from corrections (`rtcm`).
- **Hardware:** tilt sensor online, LoRa online, a golden e-paper frame through `DISPLAYTEST,DUMP`, Ethernet and NTP mode on the EVK, battery and charger readings.
- **Manual:** buttons and LEDs, as a short checklist.

## Deep test

| ID | Test | What it hunts for |
|---|---|---|
| D-CLI-01 | Overlong lines | Lines at and past the 200-byte command buffer, and values past the char[] length |
| D-CLI-02 | Quotes and escapes | Commas, quotes and backslashes round tripping through SET, GET and LIST |
| D-SET-01 | Settings fuzz | Every setting with boundary and invalid values. It checks for crashes, accepted garbage and overlong strings. |
| D-MODE-01 | Mode stress | 20 random rover/survey/fixed changes, some before the last one finished. The seed is recorded so a run can be repeated. |
| D-SOAK-01 | Heap soak | Free heap in rover across N rover/fixed cycles, to find leaks |

Planned for the deep test:

- **Interruptions:** power loss (RTS reset) during SAVE and during a GNSS configuration.
- **Profiles:** profile switching, and settings file import/export.
- **Web Config:** every Web Config field.
- **Reconnects:** network drop and reconnect (Wi-Fi AP off, caster down).
- **Firmware update:** a full over-the-air update cycle through `ble_cli.py update`.
- **Mixed interfaces:** USB and BLE commands interleaved.
- **Long soak:** a multi-hour run with everything on.
- **Code-guided:** edge cases suggested by reading each subsystem's state machine.

Findings go in [FINDINGS.md](FINDINGS.md), each with steps to reproduce.

## Running

See [README.md](README.md). In short:

```
python hwtest.py --port COM24                 # quick, bench only
python hwtest.py --port COM24 --have sky      # with an antenna
python hwtest.py --port COM24 --suite deep    # deep
```

Flash a full build (Bluetooth, Wi-Fi and TCP/UDP compiled) for release testing. Tests for features that aren't compiled are skipped and say so.

## Product rollout

1. EVK and Torch (on the bench now): the bench tests of the quick and deep suites.
2. Add `sky` runs when an antenna is free.
3. FPL, FPM, FPX, then Facet X5, Postcard, TX2: the quick test on each, plus the deep test on the FP variants.
