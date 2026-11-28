# Findings

These are bugs found by the hardware tests or while writing them. IDs match `KNOWN_ISSUES` in `testlib.py`. Remove an entry from `KNOWN_ISSUES` once it is fixed and verified with `--probe-known`.

Open findings come first: their table, then their details. When a finding is fixed, its row moves to the Fixed table and its details move below that table.

The firmware is very short of RAM: proposed fixes must use PSRAM (`rtkMalloc()`). A fix that needs internal RAM (stack, globals or internal heap) needs approval first.

## Open

| ID | Status | Found | Unit | Summary |
|---|---|---|---|---|
| F-003 | Confirmed | 2026-11-25 | EVK | After a panic the unit hangs instead of rebooting |
| F-013 | Confirmed (code review) | 2026-11-28 | all | Suffixed settings index their arrays with an unchecked number from the name (`wifiNetwork_99SSID`) |

### F-003: a panic leaves the unit hung

- **Reproduce:** trigger F-001.
- **Seen:** the backtrace and `ELF file SHA256` print, and then nothing for over 10 minutes. The unit needs a reset or power cycle.
- **Expected:** the ESP32 reboots, and the next boot reports `ESP_RST_PANIC` (Begin.ino handles this, and `haltOnPanic` exists for when halting is wanted).
- **Status:** cause not found yet. Check the build's panic settings (the board's `CONFIG_ESP_SYSTEM_PANIC_*`, debug level) and whether anything blocks after the backtrace. In the field, this turns any crash into a frozen unit.


### F-013: unchecked array index in suffixed settings

- `updateSettingWithValue()` and `getSettingValue()` read the index from the setting name with `sscanf(suffix, "%d", ...)` and use it directly: `settings.wifiNetworks[network]`, `ntripServer_*[server]`, `regionalCorrectionTopics[region]`, `espnowPeers[suffixNum]`.
- `$SPSET,wifiNetwork_99SSID,"x"` would write past the array. Not tried on hardware.
- **Fix idea:** check the index against the entry's `qualifier` (the array count) before using it.



## Fixed

| ID | Fix | Verified | Summary |
|---|---|---|---|
| F-001 | 22ea1385, 8313e310 | FPL d99.99-Nov 28 2026: Q-CLI-03 with `--probe-known`, BLE | `$SPGET,csvUrl` crashed (stack smashing) |
| F-002 | 42f81d6c | FPL: Q-CLI-01, BLE | Unknown `$SPEXE` got no reply over USB |
| F-004 | a55ec19c | FPL: BLE | LIST did not escape quotes in string values |
| F-005 | 53d56f8c | FPL: BLE (a value too long is refused) | A char setting set to its full length was not null terminated |
| F-006 | 7d918a78 | Not yet: `$SPEXE,CHECKFIRMWARE` needs WiFi | `$SPGET,espNewFirmwareVersion` had a side effect. The GET is kept as deprecated |
| F-007 | da4258e8 | FPL: BLE | `$SPGET,profileNumber` said Unknown setting |
| F-008 | 79cac81f, 8313e310 | FPL: BLE (117 character csvUrl) | A string reply over 99 characters overflowed `escapedValueBuffer[100]` |
| F-009 | 3e56a8d6 | FPL: D-CLI-01 | A command line of 199 characters or more got no reply |
| F-010 | de5aea05 | FPL: Q-SET-02, BLE | SPSET didn't validate numbers or bools |
| F-011 | de5aea05 (CLI only) | FPL: D-SET-01 | Fixed base coordinates and accuracy settings accepted `nan` |
| F-012 | a0ccd72f | FPL: BLE | An escaped backslash before the closing quote was parsed as an escaped quote. Send `\\` for a backslash |
| F-014 | LoRa firmware update to 3.0.1 (no code change) | FPL: `LoRa firmware: 3.0.1` at every boot | `LoRa Error: Unable to enter command mode` on every boot |
| F-015 | Closed: recovered by reprogramming the STM32 | FPL: the second update attempt succeeded | The STM32 (LoRa) update failed once at 73% on a flash write |
| F-016 | 8313e310 | FPL: ble_test.py, 1104 bytes free | A LIST over BLE left only 420 of the Bluetooth command task's 4000 byte stack |

### Fixes (2026-11-28)

The commits on `hardware_test` change the CLI as follows. Flash a build with them and rerun with `--probe-known` to verify, then remove the entries from `KNOWN_ISSUES`.

- F-001, F-008: string responses are escaped into a buffer sized for the value, and every response uses `snprintf`. The SPGET value buffer is `COMMAND_VALUE_LENGTH` (250), checked against `csvUrl` at compile time. Since 8313e310 the response, SPGET value and LIST value buffers come from `rtkMalloc()`, which is PSRAM on units with PSRAM (F-016).
- RAM impact of the fixes. Internal heap: none on units with PSRAM. Units without PSRAM fall back to `malloc()` for each response while it is built. Globals: one `bool` (`commandCheckFirmwareByExecute`, F-006). Stack: less than before on the GET, SET-reply and LIST paths. `commandValidateValue()` keeps its name buffers and its error text in PSRAM, so SPSET adds only a few locals (approved 2026-11-28, along with the `bool`).
- F-002: unknown or failed SPEXE commands reply on every interface.
- F-004: LIST escapes quotes (and backslashes, F-012) like GET and SET.
- F-005: string settings are copied with `commandCopyString()`, which truncates and terminates. SPSET now refuses an overlong value instead (F-010).
- F-006: `$SPEXE,CHECKFIRMWARE` starts the check. `$SPGET,espNewFirmwareVersion` still works for existing apps but is deprecated, so Q-CLI-03 still skips it.
- F-007: `$SPGET,profileNumber` returns the active profile. SPSET answers `Setting is read only`.
- F-009: `$SP,,,ERROR,Command too long`, after the rest of the line is dropped.
- F-010, F-011: SPSET checks the value against the setting type (`commandValidateValue()`): bools take true/false/1/0, floats must be finite, integers must be whole and in range (true/false also accepted), strings must fit. Web Config and the settings files are not checked. D-SET-01 should now see errors instead of notes.
- F-012: a backslash escapes exactly the next character. Responses escape `\` as `\\`. A lone backslash before the next character is now dropped (`"back\slash"` stores `backslash`), not an error. More than 10 arguments is refused (`Too many arguments`) rather than written past the token array.


### F-001: `$SPGET` of a long string setting smashes the stack

- **Reproduce:** enter command mode on USB and send `$SPGET,csvUrl*XX` (any unit, since `csvUrl` is on every platform).
- **Seen:** the reply is garbled (`...RTK-EverywSPGET,csvUrl,"csv"*49`), then `Stack smashing protect failure!` and a backtrace. Then the unit hangs (F-003).
- **Cause:** `processCommand()` passes `char valueBuffer[100]` to `getSettingValue()`. The `tCharArry` case calls `writeToString(settingValueStr, ptr)`, which copies with no length limit ([menuCommands.ino:3184](../../RTK_Everywhere/menuCommands.ino#L3184)). `csvUrl` is `char[192]` (`OTA_FIRMWARE_CSV_URL_LENGTH`), and its default is 117 characters. A phone app that reads all settings with GET hits this.
- **Fix idea:**
  - Size `valueBuffer` for the largest setting, or pass the buffer size down and use `snprintf`.
  - The responses' `innerBuffer[200]` also needs checking: a 192-character value plus the command name doesn't fit.


### F-002: unknown `$SPEXE` has no reply on USB

- **Reproduce:** `$SPEXE,NOSUCHCOMMAND*XX` on USB. Nothing comes back, so a client waits for its timeout.
- **Cause:** `commandSendExecuteErrorResponse()` returns early unless `bluetoothCommandIsConnected()` ([menuCommands.ino:876](../../RTK_Everywhere/menuCommands.ino#L876)). The other error responses don't have this check.
- **Fix idea:** remove the check, like the other `commandSend*` functions.


### F-004: LIST doesn't escape quotes

- `commandSendExecuteListResponse()` builds `escapedSettingValue`, but then prints `settingValue` ([menuCommands.ino:977](../../RTK_Everywhere/menuCommands.ino#L977)). A string setting that contains `"` comes out unescaped in LIST, and an app parsing it splits the fields wrongly.
- `escapedSettingValue[100]` can also overflow when a long value contains many quotes, since each quote takes two bytes.
- **Seen:** after `$SPSET,ntripClientMountPoint,"he said \"hi\""`, LIST sends `$SPLST,ntripClientMountPoint,char[50],"he said "hi""*25`. GET and SET reply correctly with `\"hi\"`.
- **Test:** D-CLI-02 checks the raw LIST line.


### F-005: full-length char settings aren't terminated

- `updateSettingWithValue()` stores `tCharArry` values with `strncpy(ptr, value, qualifier)` ([menuCommands.ino:1388](../../RTK_Everywhere/menuCommands.ino#L1388)). A value of `qualifier` or more characters leaves no terminating NUL, so later reads run into the next setting.
- **Seen:**
  - After a 150-character `profileName` (char[50]), GET returns 50 `A`s followed by ` `, which are bytes from the next setting.
  - D-SET-01 found the same on `ntripServerMountPoint_3` (58 in char[50]), `pointPerfectDeviceProfileToken` (55 in char[40]) and `tcpClientHost` (52 in char[50]).
  - Other settings look fine only because their neighbour starts with a zero byte.
- **Effect:** the bad string is saved to flash and sent to the GNSS, to NTRIP and to apps.
- **Fix idea:** use `strlcpy(ptr, value, qualifier)`, or reject values that are too long with an error.
- **Test:** D-SET-01 sets each char setting to N and N+1 characters, then checks the stored length.


### F-006 (behavior): GET of `espNewFirmwareVersion` acts instead of reading

- `getSettingValue()` answers `OK`, sets `otaRequestFirmwareVersionCheck` and `forceMenuExit` ([menuCommands.ino:3389](../../RTK_Everywhere/menuCommands.ino#L3389)). Meanwhile LIST shows `NotYetRetrieved`.
- A client that reads every setting with GET (as a phone app or this harness might) starts a network check and is dropped out of command mode part way through. Commands sent after that go to the main menu instead.
- **Harness:** Q-CLI-03 skips it, and the driver now notices `Command mode forced exit`.
- **Question for the firmware:** should this be an `$SPEXE` command instead?


### F-007: `profileNumber` can't be read with GET

- It appears in the `$SPGET,changedSettings` header and in LIST, but `$SPGET,profileNumber` returns `Unknown setting`.
- **Reproduce:** `$SPGET,profileNumber*XX`.


### F-008: string replies overflow a 100-byte stack buffer

- `commandSendStringOkResponse()` and `commandSendStringResponse()` copy the value into `char escapedValueBuffer[100]` with no bounds check ([menuCommands.ino:896](../../RTK_Everywhere/menuCommands.ino#L896), [menuCommands.ino:920](../../RTK_Everywhere/menuCommands.ino#L920)). A quote takes two bytes, so 50 quotes are enough to overflow it.
- **Seen:** SET with a 150-character value replies `$SPSET,profileName,"AAAA…AAAASPSET,profileName,"AAAA…",OK*4B`. The buffer overran into `innerBuffer`. It didn't crash this time, but it overwrites the stack, the same kind of bug as F-001.
- F-001's `csvUrl` (117 characters) goes through this path too, so a fix for F-001 must cover both buffers.
- **Fix idea:** size by the escaped length and use `snprintf` everywhere in the `commandSend*` functions, or escape straight into `innerBuffer` with a bound.


### F-009: overlong command lines are dropped silently

- `menuCommands()` passes a 200-byte buffer to `getUserInputString()`. A line that reaches the limit returns `INPUT_RESPONSE_OVERFLOW`, and the loop `continue`s without a reply. The rest of the line is then cleared at the next prompt.
- **Seen:** lines of 199, 200, 201, 260 and 400 characters got no reply. The CLI kept working.
- **Effect:** the client waits for its timeout. An error reply such as `$SP,,,ERROR,Command too long` would let it fail fast.


### F-010: SPSET doesn't validate input

- Numbers are parsed atoi/atof style. `abc` is stored as 0, and bools take any number (2 and -1 become true, `x` becomes false). In D-SET-01, 216 settings accepted at least one such value.
- A typo in an app or script sets 0 without any error. Examples:
  - `dynamicModel=abc` becomes 0.
  - Constellations become 0.
  - `correctionsPriority_*` become 0.
- This is one design issue, so D-SET-01 reports it as a note and doesn't fail on it.


### F-011: `nan` accepted for coordinates

- `fixedEcefX/Y/Z`, `fixedLat`, `fixedLong`, `fixedAltitude`, `antennaPhaseCenter`, `observationPositionAccuracy` and `surveyInStartingAccuracy` all accept `nan`.
- **Not yet tested:** starting a fixed base with NaN coordinates. Planned for the deep suite; check what the GNSS and RTCM 1005 do.


### F-012: escaped backslash before a closing quote

- `$SPSET,ntripClientMountPoint,"back\slash"` is answered with `$SP,,,ERROR,Unclosed quote`.
- In `processCommand()`, a backslash with `inEscape` already set doesn't clear it, so the closing quote is treated as escaped.
- **Effect:** a value can't contain a backslash next to a quote, or a trailing backslash. Rare, but Wi-Fi passwords can contain backslashes.

### F-014: LoRa doesn't answer at boot (FPL)

- Every boot of the FPL logs `LoRa Error: Unable to enter command mode`, about 12 s after reset: `AT+V?` gets no answer, nor after `+++` ([LoRa.ino:1797](../../RTK_Everywhere/LoRa.ino#L1797)).
- Q-BOOT-01 doesn't catch it: it only scans the boot log up to the first steady state.
- The STM32_Update sketch (from-array update, option `a`) couldn't read a version either. The radio's bootloader still worked.
- 2026-11-28: updated the FPL radio to 3.0.1 with STM32_Update. The first attempt failed at 73% (`Write memory command failed, addr: 0x0800e900` three times). The second attempt completed in 10.6 s, and the radio then reported 3.0.1. Write failures in the updater look intermittent: an update in the field should retry the whole update, not just the block.
- **Next:** confirm the radio answers at boot with the main firmware, then Q-LORA-01 (planned).


### F-015: STM32 (LoRa) update write failure

- The STM32_Update sketch's from-array update (option `a`) on the FPL stopped at 73%. `Write memory command failed, addr: 0x0800e900, len: 0x0100` repeated three times (the per-block retries), then `ERROR: Failed during write`. The radio was left without firmware.
- The next attempt, run straight after, completed in 10.6 s.
- **Closed:** the STM32 bootloader is in ROM, so a failed update is always recovered by programming the STM32 again. Seen once; the cause of the write error is not known.
- **Possible improvement, not a bug:** when a block still fails after its retries, restart the whole update automatically, or have the app tell the user to run the update again. Without that, LoRa stays unusable until the user retries.

### F-016: Bluetooth command task stack margin

- The Bluetooth command task (Bluetooth.ino) has a 4000 byte stack, and it runs `processCommand()`.
- With the F-008 buffers on the stack, a LIST over BLE left 420 bytes at the deepest point (ble_test.py). The old firmware wasn't measured; from the code it was about 600.
- 8313e310 moved the response, SPGET value and LIST value buffers to `rtkMalloc()` (PSRAM): 1104 bytes are now free at the deepest point.
- ble_test.py checks that more than 512 bytes are left.

