# Findings

These are bugs found by the hardware tests or while writing them. IDs match `KNOWN_ISSUES` in `testlib.py`. Remove an entry from `KNOWN_ISSUES` once it is fixed and verified with `--probe-known`.

| ID | Status | Found | Unit | Summary |
|---|---|---|---|---|
| F-001 | Fixed, not yet verified (22ea1385) | 2026-11-25 Q-CLI-03 | EVK, d99.99-Nov 23 2026 | `$SPGET,csvUrl` crashes (stack smashing) |
| F-002 | Fixed, not yet verified (42f81d6c) | 2026-11-25 Q-CLI-01 | EVK, FPL | Unknown `$SPEXE` gets no reply over USB |
| F-003 | Confirmed | 2026-11-25 | EVK | After a panic the unit hangs instead of rebooting |
| F-004 | Fixed, not yet verified (a55ec19c) | 2026-11-26 D-CLI-02 | EVK | LIST does not escape quotes in string values |
| F-005 | Fixed, not yet verified (53d56f8c) | 2026-11-26 D-CLI-01, D-SET-01 | EVK | A char setting set to its full length is not null terminated |
| F-006 | Fixed, not yet verified (7d918a78) | 2026-11-25 Q-CLI-03 | all | `$SPGET,espNewFirmwareVersion` has a side effect: it answers `OK` and leaves command mode |
| F-007 | Fixed, not yet verified (da4258e8) | 2026-11-25 Q-CLI-03 | EVK, FPL | `profileNumber` is in LIST and changedSettings, but `$SPGET,profileNumber` says Unknown setting |
| F-008 | Fixed, not yet verified (79cac81f) | 2026-11-26 D-CLI-01 | EVK | A string reply over 99 characters overflows `escapedValueBuffer[100]` (garbled reply, stack overwrite) |
| F-009 | Fixed, not yet verified (3e56a8d6) | 2026-11-26 D-CLI-01 | EVK | A command line of 199 characters or more gets no reply |
| F-010 | Fixed, not yet verified (de5aea05) | 2026-11-26 D-SET-01 | EVK | SPSET doesn't validate numbers or bools (216 settings accept `abc`, `2`, `-1`) |
| F-011 | Fixed for the CLI by F-010 | 2026-11-26 D-SET-01 | EVK | Fixed base coordinates and accuracy settings accept `nan` |
| F-012 | Fixed, not yet verified (a0ccd72f) | 2026-11-26 D-CLI-02 | EVK | An escaped backslash before the closing quote (`"a\\"`) is parsed as an escaped quote |
| F-013 | Confirmed (code review) | 2026-11-28 | all | Suffixed settings index their arrays with an unchecked number from the name (`wifiNetwork_99SSID`) |
| F-014 | Confirmed | 2026-11-28 Q-BOOT-01 log | FPL, d3.5-Nov 16 2026 | `LoRa Error: Unable to enter command mode` on every boot |

## F-001: `$SPGET` of a long string setting smashes the stack

- **Reproduce:** enter command mode on USB and send `$SPGET,csvUrl*XX` (any unit, since `csvUrl` is on every platform).
- **Seen:** the reply is garbled (`...RTK-EverywSPGET,csvUrl,"csv"*49`), then `Stack smashing protect failure!` and a backtrace. Then the unit hangs (F-003).
- **Cause:** `processCommand()` passes `char valueBuffer[100]` to `getSettingValue()`. The `tCharArry` case calls `writeToString(settingValueStr, ptr)`, which copies with no length limit ([menuCommands.ino:3184](../../RTK_Everywhere/menuCommands.ino#L3184)). `csvUrl` is `char[192]` (`OTA_FIRMWARE_CSV_URL_LENGTH`), and its default is 117 characters. A phone app that reads all settings with GET hits this.
- **Fix idea:**
  - Size `valueBuffer` for the largest setting, or pass the buffer size down and use `snprintf`.
  - The responses' `innerBuffer[200]` also needs checking: a 192-character value plus the command name doesn't fit.

## F-002: unknown `$SPEXE` has no reply on USB

- **Reproduce:** `$SPEXE,NOSUCHCOMMAND*XX` on USB. Nothing comes back, so a client waits for its timeout.
- **Cause:** `commandSendExecuteErrorResponse()` returns early unless `bluetoothCommandIsConnected()` ([menuCommands.ino:876](../../RTK_Everywhere/menuCommands.ino#L876)). The other error responses don't have this check.
- **Fix idea:** remove the check, like the other `commandSend*` functions.

## F-003: a panic leaves the unit hung

- **Reproduce:** trigger F-001.
- **Seen:** the backtrace and `ELF file SHA256` print, and then nothing for over 10 minutes. The unit needs a reset or power cycle.
- **Expected:** the ESP32 reboots, and the next boot reports `ESP_RST_PANIC` (Begin.ino handles this, and `haltOnPanic` exists for when halting is wanted).
- **Status:** cause not found yet. Check the build's panic settings (the board's `CONFIG_ESP_SYSTEM_PANIC_*`, debug level) and whether anything blocks after the backtrace. In the field, this turns any crash into a frozen unit.

## F-004: LIST doesn't escape quotes

- `commandSendExecuteListResponse()` builds `escapedSettingValue`, but then prints `settingValue` ([menuCommands.ino:977](../../RTK_Everywhere/menuCommands.ino#L977)). A string setting that contains `"` comes out unescaped in LIST, and an app parsing it splits the fields wrongly.
- `escapedSettingValue[100]` can also overflow when a long value contains many quotes, since each quote takes two bytes.
- **Seen:** after `$SPSET,ntripClientMountPoint,"he said \"hi\""`, LIST sends `$SPLST,ntripClientMountPoint,char[50],"he said "hi""*25`. GET and SET reply correctly with `\"hi\"`.
- **Test:** D-CLI-02 checks the raw LIST line.

## F-005: full-length char settings aren't terminated

- `updateSettingWithValue()` stores `tCharArry` values with `strncpy(ptr, value, qualifier)` ([menuCommands.ino:1388](../../RTK_Everywhere/menuCommands.ino#L1388)). A value of `qualifier` or more characters leaves no terminating NUL, so later reads run into the next setting.
- **Seen:**
  - After a 150-character `profileName` (char[50]), GET returns 50 `A`s followed by ` `, which are bytes from the next setting.
  - D-SET-01 found the same on `ntripServerMountPoint_3` (58 in char[50]), `pointPerfectDeviceProfileToken` (55 in char[40]) and `tcpClientHost` (52 in char[50]).
  - Other settings look fine only because their neighbour starts with a zero byte.
- **Effect:** the bad string is saved to flash and sent to the GNSS, to NTRIP and to apps.
- **Fix idea:** use `strlcpy(ptr, value, qualifier)`, or reject values that are too long with an error.
- **Test:** D-SET-01 sets each char setting to N and N+1 characters, then checks the stored length.

## F-006 (behavior): GET of `espNewFirmwareVersion` acts instead of reading

- `getSettingValue()` answers `OK`, sets `otaRequestFirmwareVersionCheck` and `forceMenuExit` ([menuCommands.ino:3389](../../RTK_Everywhere/menuCommands.ino#L3389)). Meanwhile LIST shows `NotYetRetrieved`.
- A client that reads every setting with GET (as a phone app or this harness might) starts a network check and is dropped out of command mode part way through. Commands sent after that go to the main menu instead.
- **Harness:** Q-CLI-03 skips it, and the driver now notices `Command mode forced exit`.
- **Question for the firmware:** should this be an `$SPEXE` command instead?

## F-007: `profileNumber` can't be read with GET

- It appears in the `$SPGET,changedSettings` header and in LIST, but `$SPGET,profileNumber` returns `Unknown setting`.
- **Reproduce:** `$SPGET,profileNumber*XX`.

## F-008: string replies overflow a 100-byte stack buffer

- `commandSendStringOkResponse()` and `commandSendStringResponse()` copy the value into `char escapedValueBuffer[100]` with no bounds check ([menuCommands.ino:896](../../RTK_Everywhere/menuCommands.ino#L896), [menuCommands.ino:920](../../RTK_Everywhere/menuCommands.ino#L920)). A quote takes two bytes, so 50 quotes are enough to overflow it.
- **Seen:** SET with a 150-character value replies `$SPSET,profileName,"AAAA…AAAASPSET,profileName,"AAAA…",OK*4B`. The buffer overran into `innerBuffer`. It didn't crash this time, but it overwrites the stack, the same kind of bug as F-001.
- F-001's `csvUrl` (117 characters) goes through this path too, so a fix for F-001 must cover both buffers.
- **Fix idea:** size by the escaped length and use `snprintf` everywhere in the `commandSend*` functions, or escape straight into `innerBuffer` with a bound.

## F-009: overlong command lines are dropped silently

- `menuCommands()` passes a 200-byte buffer to `getUserInputString()`. A line that reaches the limit returns `INPUT_RESPONSE_OVERFLOW`, and the loop `continue`s without a reply. The rest of the line is then cleared at the next prompt.
- **Seen:** lines of 199, 200, 201, 260 and 400 characters got no reply. The CLI kept working.
- **Effect:** the client waits for its timeout. An error reply such as `$SP,,,ERROR,Command too long` would let it fail fast.

## F-010: SPSET doesn't validate input

- Numbers are parsed atoi/atof style. `abc` is stored as 0, and bools take any number (2 and -1 become true, `x` becomes false). In D-SET-01, 216 settings accepted at least one such value.
- A typo in an app or script sets 0 without any error. Examples:
  - `dynamicModel=abc` becomes 0.
  - Constellations become 0.
  - `correctionsPriority_*` become 0.
- This is one design issue, so D-SET-01 reports it as a note and doesn't fail on it.

## F-011: `nan` accepted for coordinates

- `fixedEcefX/Y/Z`, `fixedLat`, `fixedLong`, `fixedAltitude`, `antennaPhaseCenter`, `observationPositionAccuracy` and `surveyInStartingAccuracy` all accept `nan`.
- **Not yet tested:** starting a fixed base with NaN coordinates. Planned for the deep suite; check what the GNSS and RTCM 1005 do.

## Fixes (2026-11-28)

The commits on `hardware_test` change the CLI as follows. Flash a build with them and rerun with `--probe-known` to verify, then remove the entries from `KNOWN_ISSUES`.

- F-001, F-008: string responses are escaped into a buffer sized for the value (on the heap when it doesn't fit the 200 byte stack buffer), and every response uses `snprintf`. The SPGET value buffer is `COMMAND_VALUE_LENGTH` (250), checked against `csvUrl` at compile time. The Bluetooth command task has a 4000 byte stack: check its high watermark (`enableTaskReports`) during a LIST over BLE.
- F-002: unknown or failed SPEXE commands reply on every interface.
- F-004: LIST escapes quotes (and backslashes, F-012) like GET and SET.
- F-005: string settings are copied with `commandCopyString()`, which truncates and terminates. SPSET now refuses an overlong value instead (F-010).
- F-006: `$SPEXE,CHECKFIRMWARE` starts the check. `$SPGET,espNewFirmwareVersion` still works for existing apps but is deprecated, so Q-CLI-03 still skips it.
- F-007: `$SPGET,profileNumber` returns the active profile. SPSET answers `Setting is read only`.
- F-009: `$SP,,,ERROR,Command too long`, after the rest of the line is dropped.
- F-010, F-011: SPSET checks the value against the setting type (`commandValidateValue()`): bools take true/false/1/0, floats must be finite, integers must be whole and in range (true/false also accepted), strings must fit. Web Config and the settings files are not checked. D-SET-01 should now see errors instead of notes.
- F-012: a backslash escapes exactly the next character. Responses escape `\` as `\\`. A lone backslash before the next character is now dropped (`"back\slash"` stores `backslash`), not an error. More than 10 arguments is refused (`Too many arguments`) rather than written past the token array.

## F-013: unchecked array index in suffixed settings

- `updateSettingWithValue()` and `getSettingValue()` read the index from the setting name with `sscanf(suffix, "%d", ...)` and use it directly: `settings.wifiNetworks[network]`, `ntripServer_*[server]`, `regionalCorrectionTopics[region]`, `espnowPeers[suffixNum]`.
- `$SPSET,wifiNetwork_99SSID,"x"` would write past the array. Not tried on hardware.
- **Fix idea:** check the index against the entry's `qualifier` (the array count) before using it.

## F-014: LoRa doesn't answer at boot (FPL)

- Every boot of the FPL logs `LoRa Error: Unable to enter command mode`, about 12 s after reset: `AT+V?` gets no answer, nor after `+++` ([LoRa.ino:1797](../../RTK_Everywhere/LoRa.ino#L1797)).
- Q-BOOT-01 doesn't catch it: it only scans the boot log up to the first steady state.
- The STM32_Update sketch (from-array update, option `a`) couldn't read a version either. The radio's bootloader still worked.
- 2026-11-28: updated the FPL radio to 3.0.1 with STM32_Update. The first attempt failed at 73% (`Write memory command failed, addr: 0x0800e900` three times). The second attempt completed in 10.6 s, and the radio then reported 3.0.1. Write failures in the updater look intermittent: an update in the field should retry the whole update, not just the block.
- **Next:** confirm the radio answers at boot with the main firmware, then Q-LORA-01 (planned).

## F-012: escaped backslash before a closing quote

- `$SPSET,ntripClientMountPoint,"back\slash"` is answered with `$SP,,,ERROR,Unclosed quote`.
- In `processCommand()`, a backslash with `inEscape` already set doesn't clear it, so the closing quote is treated as escaped.
- **Effect:** a value can't contain a backslash next to a quote, or a trailing backslash. Rare, but Wi-Fi passwords can contain backslashes.
