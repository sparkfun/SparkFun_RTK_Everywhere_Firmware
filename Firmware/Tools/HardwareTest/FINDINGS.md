# Findings

These are bugs found by the hardware tests or while writing them. IDs match `KNOWN_ISSUES` in `testlib.py`. Remove an entry from `KNOWN_ISSUES` once it is fixed and verified with `--probe-known`.

| ID | Status | Found | Unit | Summary |
|---|---|---|---|---|
| F-001 | Confirmed | 2026-11-25 Q-CLI-03 | EVK, d99.99-Nov 23 2026 | `$SPGET,csvUrl` crashes (stack smashing) |
| F-002 | Confirmed | 2026-11-25 Q-CLI-01 | EVK | Unknown `$SPEXE` gets no reply over USB |
| F-003 | Confirmed | 2026-11-25 | EVK | After a panic the unit hangs instead of rebooting |
| F-004 | Confirmed | 2026-11-26 D-CLI-02 | EVK | LIST does not escape quotes in string values |
| F-005 | Confirmed | 2026-11-26 D-CLI-01, D-SET-01 | EVK | A char setting set to its full length is not null terminated |
| F-006 | Behavior (note) | 2026-11-25 Q-CLI-03 | all | `$SPGET,espNewFirmwareVersion` has a side effect: it answers `OK` and leaves command mode |
| F-007 | Confirmed | 2026-11-25 Q-CLI-03 | EVK | `profileNumber` is in LIST and changedSettings, but `$SPGET,profileNumber` says Unknown setting |
| F-008 | Confirmed | 2026-11-26 D-CLI-01 | EVK | A string reply over 99 characters overflows `escapedValueBuffer[100]` (garbled reply, stack overwrite) |
| F-009 | Confirmed | 2026-11-26 D-CLI-01 | EVK | A command line of 199 characters or more gets no reply |
| F-010 | Confirmed | 2026-11-26 D-SET-01 | EVK | SPSET doesn't validate numbers or bools (216 settings accept `abc`, `2`, `-1`) |
| F-011 | Confirmed | 2026-11-26 D-SET-01 | EVK | Fixed base coordinates and accuracy settings accept `nan` |
| F-012 | Confirmed | 2026-11-26 D-CLI-02 | EVK | An escaped backslash before the closing quote (`"a\\"`) is parsed as an escaped quote |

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

## F-012: escaped backslash before a closing quote

- `$SPSET,ntripClientMountPoint,"back\slash"` is answered with `$SP,,,ERROR,Unclosed quote`.
- In `processCommand()`, a backslash with `inEscape` already set doesn't clear it, so the closing quote is treated as escaped.
- **Effect:** a value can't contain a backslash next to a quote, or a trailing backslash. Rare, but Wi-Fi passwords can contain backslashes.
