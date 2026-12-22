# Configure with CLI

<!--
Compatibility Icons
====================================================================================

:material-radiobox-marked:{ .support-full title="Feature Supported" }
:material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
:material-radiobox-blank:{ .support-none title="Feature Not Supported" }
-->

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- TX2: :material-radiobox-marked:{ .support-full title="Feature Supported" }

</div>


<figure markdown>
![Entering Command line mode](./img/Terminal/SparkFun RTK Everywhere - Command Line Interface.png)
<figcaption markdown>
Entering Command line mode
</figcaption>
</figure>

For advanced applications, the RTK device can be queried and configured using a command line interface (CLI). The commands are used by apps and scripts to read and change settings, switch operating modes, pair radios, and update firmware.

The commands and their responses are implemented as an extension to the standard NMEA format. This allows the use of the same parser to parse NMEA sentences and the SparkFun commands/replies.

- Each command or response sentence begins with the talker ID `$SP`.
- Fields are separated by commas.
- The commands end with a `*` followed by a two hex character checksum, and then a `<CR><LF>` line terminator. The checksum is the XOR of all characters between the `$` and the `*`, in accordance with the NMEA-0183 standard.
- In the examples below, `*FF` stands for the checksum.

## Accessing the CLI

**Serial menu (USB, Bluetooth terminal, or TCP)** - Open the Main menu over [USB](configure_with_serial.md), a [Bluetooth terminal app](configure_with_bluetooth.md) (send `+++` first to enter Bluetooth Echo Mode), or a TCP connection, then send **+** (*Enter Command Line Mode*). The device replies `COMMAND MODE`. To leave, type `exit` (or `x`) to return to the Main menu, or send `$SPEXE,EXIT*77`, which also leaves the serial menu so the receiver carries on (and applies any changes) without further input.

**Bluetooth Low Energy** - The device provides a dedicated BLE service for commands, separate from the BLE service that carries the GNSS data. Commands sent to this service are processed directly, without entering a menu:

| BLE Command Service | UUID |
|---|---|
| Service | `7e400001-b5a3-f393-e0a9-e50e24dcca9e` |
| RX (commands to the device) | `7e400002-b5a3-f393-e0a9-e50e24dcca9e` |
| TX (responses from the device) | `7e400003-b5a3-f393-e0a9-e50e24dcca9e` |

A command must be shorter than 200 characters, and can have at most 10 fields. A longer command is answered with `$SP,,,ERROR,Command too long*FF`, and a command with too many fields with `$SP,,,ERROR,Too many arguments*FF`.

A command that cannot be parsed is answered with one of these errors:

| Error | Cause |
|---|---|
| `$SP,,,ERROR,Bad command structure or checksum*FF` | The sentence is not framed as `$...*FF`, or the checksum is wrong |
| `$SP,,,ERROR,Unclosed quote*FF` | A quoted value is missing its closing quote |
| `$SPGET,,,ERROR,Incorrect number of arguments*FF` | The command has too few or too many fields (also for `$SPSET` and `$SPEXE`) |
| `$SPxxx,,,ERROR,Unknown command*FF` | The command is not `$SPCMD`, `$SPGET`, `$SPSET`, or `$SPEXE` |

### Typing Commands by Hand

Working out a checksum by hand is slow, so in a terminal a command can be typed without the `$` and the checksum. These two lines do the same thing:

	$SPGET,minElev*29
	SPGET,minElev

The response is still a complete sentence with a checksum. A command that starts with `$` must have a correct checksum, or it is answered with `$SP,,,ERROR,Bad command structure or checksum*FF`.

These shortcuts are only for typing:

| Type | Does the same as |
|---|---|
| `list` | `$SPEXE,LIST*75`: lists all settings (see [LIST Action](#list-action)) |
| `changed` | `$SPGET,changedSettings*3E`: lists the settings that differ from their defaults (see [Getting Changed Settings](#getting-changed-settings)) |
| `corrections` | `$SPGET,correctionsStatus*28`, printed as a table (see [Getting Correction Source Status](#getting-correction-source-status)) |
| `exit` or `x` | Leaves command mode and returns to the Main menu |

Programs should always send complete sentences with a checksum.

## Checking For an Active Command Interface

The client can check whether the command interface is active by sending the following command.

	$SPCMD*49<CR><LF>

If the command interface is active, the receiver will respond with the following within 2 seconds.

	$SPCMD,OK*61<CR><LF>

If the expected response is not received, the client may attempt to send the escape sequence again to enter the command interface.

## Getting Configuration Values

To get a setting value, the client sends the following.

	$SPGET,[setting name]*FF<CR><LF>

The receiver responds with

	$SPGET,[setting name],[setting value]*FF<CR><LF>

If there was an error in getting the setting value, such as the setting name being unavailable, the receiver responds with the following error message.

	$SPGET,[setting name],,ERROR,[Verbose error description]*FF<CR><LF>

Settings that `$SPEXE,LIST` does not report, such as the debug options, are not available over the command interface: `$SPGET` and `$SPSET` of one of them are answered with `Unknown setting`. The status values described below (for example `changedSettings` and `setState`) can still be read.

!!! example
	For example, to get the elevation mask:

	Send:

		$SPGET,minElev*29<CR><LF>

	Receive:

		$SPGET,minElev,10*04<CR><LF>

If a setting is a string, the setting will be surrounded in quotes. Any internal quotes will be escaped.

### Status Values

These values report the state of the device and can only be read. Trying to change one with `$SPSET` is answered with `Setting is read only`, or `Unknown setting` for the values that are not part of the settings table (`gnssConfigPending`, `correctionsSource`, `correctionsStatus`, `subsystemVersions`, `updateStatus`, and `tcpServerPaired`).

| Name | Value |
|---|---|
| `deviceName` | The product name |
| `bluetoothId` | The Bluetooth ID shown in the Bluetooth name |
| `deviceId` | The unique ID of the device |
| `profileNumber` | The active [profile](menu_userprofiles.md) |
| `espFirmwareVersion` | The ESP32 firmware version |
| `gnssModuleInfo` | The GNSS receiver model and firmware version |
| `batteryLevelPercent` | The battery level (0 to 100%) |
| `batteryVoltage` | The battery voltage |
| `batteryChargingPercentPerHour` | The charge (positive) or discharge (negative) rate |
| `tiltState` | The state of the tilt sensor (tilt models only), see [Getting Tilt State](#getting-tilt-state) |
| `tiltAngle` | The angle of the pole from vertical, in degrees (tilt models only) |
| `tiltCompensating` | 1 while tilt compensation is being applied to the position, otherwise 0 |
| `loggingState` | The microSD logging state, see [Getting Logging State](#getting-logging-state) |
| `gnssConfigPending` | 1 while a GNSS configuration is pending or in progress, 0 once it is complete |
| `correctionsSource` | The correction source supplying corrections, see [Getting Correction Source Status](#getting-correction-source-status) |
| `tcpServerPaired` | 1 when a [TCP Server client token](menu_tcp_udp.md#tcp-server-tls-encrypted-connections) exists, otherwise 0 |
| `subsystemVersions` | The firmware version of each subsystem, see [Local Firmware Update](#local-firmware-update) |
| `updateStatus` | The state of a local firmware update, see [Local Firmware Update](#local-firmware-update) |

`setState` reports the current operating mode, and can also be set to change it (see [Changing Modes](#changing-modes)).

## Getting Changed Settings

To retrieve only CLI settings that differ from their factory defaults, send:

	$SPGET,changedSettings*3E<CR><LF>

The receiver first sends device metadata (`deviceName`, `bluetoothId`, `deviceId`, `profileNumber`,
`espFirmwareVersion`, and `gnssModuleInfo`). It then sends one
`$SPLST,[setting name],[setting type],[setting value]` response for each changed setting, followed by:

	$SPGET,changedSettings,[number of $SPLST sentences],OK*FF<CR><LF>

The count includes the six device metadata sentences, so the number of changed settings is the count minus six.

The checksum in each response is calculated by the receiver. This query is intended for clients that already know the device model and setting definitions.

For direct serial testing, enter `changed` to list the changed settings without NMEA command framing.

## Getting Tilt State

To get the current tilt sensor state, send:

	$SPGET,tiltState*FF<CR><LF>

The receiver returns the numeric `TiltState` enum value. The response does not include the IM19 navigation-status bitfield.

## Getting Logging State

To get the current microSD logging state, send:

	$SPGET,loggingState*FF<CR><LF>

The receiver returns the numeric `LoggingState` enum value:

| State | Value |
|-------|-------|
| No microSD card present | 0 |
| microSD card present, not logging | 1 |
| Logging default messages | 2 |
| Logging PPP messages | 3 |
| Logging custom messages | 4 |
| Logging, message type not yet determined | 5 |

On platforms with a mosaic-X5, logging to the internal mosaic microSD card is also reported.

## Getting GNSS Configuration State

To learn whether the receiver has finished configuring its GNSS (after a power on, a mode change, or `$SPEXE,APPLY`), send:

	$SPGET,gnssConfigPending*FF<CR><LF>

The receiver returns 1 while a GNSS configuration is pending or in progress, and 0 once it is complete.

## Getting Correction Source Status

The receiver can get corrections from several sources (external radio, ESP-NOW, LoRa, Bluetooth, USB, NTRIP, PPP, L-Band). A source is active while it has sent corrections within the last `correctionsSourcesLifetime` seconds. Of the active sources, the one with the highest priority (lowest number) supplies corrections to the GNSS.

To get the name of the source supplying corrections, send:

	$SPGET,correctionsSource*FF<CR><LF>

The receiver returns the source name, or `None` when no source is active:

	$SPGET,correctionsSource,"TCP (NTRIP)"*FF<CR><LF>

To get the state of every correction source, send:

	$SPGET,correctionsStatus*FF<CR><LF>

The receiver sends one `$SPCOR` sentence per source, highest priority first, followed by the number of sources:

	$SPCOR,[priority],"[source name]",[active],[in use],[seconds since last seen]*FF<CR><LF>
	$SPGET,correctionsStatus,[number of sources],OK*FF<CR><LF>

| Field | Description |
|-------|-------------|
| priority | 0 is the highest priority. Change it with `$SPSET,correctionsPriority_[source name],[priority]` |
| source name | Name of the correction source |
| active | 1 if corrections arrived within `correctionsSourcesLifetime` seconds, otherwise 0 |
| in use | 1 for the source supplying corrections to the GNSS, otherwise 0. At most one source is in use |
| seconds since last seen | Time since corrections last arrived from this source, in seconds with three decimal places. Empty when the source is inactive |

For example:

	$SPCOR,0,"External Radio",0,0,*FF<CR><LF>
	$SPCOR,1,"ESP-NOW",0,0,*FF<CR><LF>
	$SPCOR,2,"LoRa Radio",0,0,*FF<CR><LF>
	$SPCOR,3,"Bluetooth",0,0,*FF<CR><LF>
	$SPCOR,4,"USB Serial",0,0,*FF<CR><LF>
	$SPCOR,5,"TCP (NTRIP)",1,1,0.412*FF<CR><LF>
	$SPCOR,6,"PPP HAS/B2b",1,0,3.207*FF<CR><LF>
	$SPCOR,7,"L-Band",0,0,*FF<CR><LF>
	$SPGET,correctionsStatus,8,OK*FF<CR><LF>

Here NTRIP is supplying corrections and PPP is active as a lower-priority backup. The number and names of the sources may grow in future firmware: use the count in the final sentence rather than assuming eight.

For direct serial testing, enter `corrections` to print the same information as a table without NMEA command framing.

## System Messages

Instead of polling, the device can report its battery, tilt, attitude, correction, and mode status periodically with `$PSPN` sentences in the GNSS data stream. Set the seconds between reports with `$SPSET,systemMessageRate_PSPNBAT,[seconds]` (and `_PSPNTLT`, `_PSPNANT`, `_PSPNATT`, `_PSPNCOR`, `_PSPNSYS`), 0 = off. `systemMessageDeviceOnConnect` controls the `$PSPNDEV` sentence sent when a client connects. See [System Messages](menu_messages.md#system-messages) for the sentence fields.

## Changing Modes

To switch the device between Rover, Base, and the other modes without a reset, send:

	$SPSET,setState,[mode]*FF<CR><LF>

| Mode | Value |
|------|-------|
| Rover | 0 |
| Base | 1 |
| NTP Server (devices with Ethernet only) | 2 |
| Base Caster | 3 |
| Base Assist (fixed base at the current position) | 4 |
| Web Config | 5 |

The device starts the new mode right away and uses it again at the next power on. Web Config is the exception: it is not remembered across a power cycle. An unknown mode, or NTP on a device without Ethernet, returns an error.

!!! note
	Web Config can only be started over the USB serial port (or from the device's buttons). Over Bluetooth or the TCP server, `$SPSET,setState,5` returns `ERROR,Web Config can only be started from the buttons or USB`. Web Config turns off Bluetooth to free memory for WiFi.

!!! example
	Switch to Base mode:

	Send:

		$SPSET,setState,1*45<CR><LF>

	Receive:

		$SPSET,setState,1,OK*6D<CR><LF>

	An unsupported mode:

	Send:

		$SPSET,setState,9*4D<CR><LF>

	Receive:

		$SPSET,setState,,ERROR,Unknown or unsupported state*5B<CR><LF>

To read the current mode, send `$SPGET,setState*4C`. The receiver returns one of the values above, or -1 while in another mode (for example, ESP-NOW pairing). For example, `$SPGET,setState,1*51` means Base. Base Assist is reported as 4 only briefly, and then as Base once the fixed base starts.

!!! note
	The `lastState` setting also selects Rover, Base, NTP, or Base Caster, but only takes effect after a reset. It is deprecated for changing modes; use `setState` instead.

## Setting the Configuration Values

To set a configuration value, the client sends the following.

	$SPSET,[setting name],[new value]*FF<CR><LF>

The receiver responds with

	$SPSET,[setting name],[new value],OK*FF<CR><LF>

If there was an error in setting the value, such as the setting name being unknown, the receiver responds with the following error message. The previous value is optional and will be blank in case the setting name is not found.

	$SPSET,[setting name],[optional: current value],ERROR,[Verbose error description]*FF<CR><LF>

The new value must fit the type of the setting, or the setting is left unchanged and an error is returned:

| Setting type | Accepted values | Error |
|---|---|---|
| bool | `true`, `false`, `1` or `0` | `Must be true, false, 1 or 0` |
| float, double | A number. `nan` and `inf` are refused | `Not a number` |
| Integer types (int, uint8_t, ...) | A whole number within the range of the type, or `true` / `false` | `Not a whole number`, `Out of range (0 to 255)` |
| char[n] | Up to n - 1 characters | `Too long (49 characters max)` |
| IPAddress | An IPv4 address | `Not an IP address` |
| MAC address (ESP-NOW peers) | Six hexadecimal bytes separated by colons | `Not a MAC address` |

### Value Ranges

Some settings are also limited to a range, the same range the serial menus enforce. A value outside the range is refused with `Out of range ([minimum] to [maximum])` and the setting is left unchanged:

| Setting | Range |
|---|---|
| `antennaHeight` | -15000 to 15000 mm |
| `antennaPhaseCenter` | -200 to 200 mm |
| `autoFirmwareCheckMinutes` | 1 to 999999 minutes |
| `correctionsSourcesLifetime` | 5 to 120 seconds |
| `customGeoidSeparation` | -200 to 200 m |
| `espnowPeerCount` | 0 to 5 |
| `ethernetNtpPort` | 1 to 65535 |
| `loraCoordinationFrequency` | 903 to 927 MHz |
| `loraTransmitGain` | 0 to 13 dB |
| `minCN0` | 0 to 60 dBHz |
| `minElev` | 0 to 90 degrees |
| `ntpPollExponent` | 3 to 17 (2^n seconds) |
| `ntpPrecision` | -30 to 0 (2^n seconds) |
| `ntpRootDelay` | 0 to 1000000 microseconds |
| `ntpRootDispersion` | 0 to 1000000 microseconds |
| `observationPositionAccuracy` | 1.0 to 10.0 m |
| `observationSeconds` | 60 to 600 seconds |
| `shutdownNoChargeTimeoutMinutes` | 0 to 10080 minutes |
| `surveyInStartingAccuracy` | 0.1 to 10.0 m |
| `systemMessageRate_PSPNxxx` | 0 to 3600 seconds, 0 = off |

The measurement rate settings (`measurementRateHz`, `measurementRateSec`, `measurementRateMs`) are also checked against the [tilt compensation](menu_tilt.md) requirement: while tilt is enabled, a rate slower than 5Hz is refused.

The baud rate settings are checked against the rates the port supports:

| Setting | Accepted values | Error |
|---|---|---|
| `usbSerialBaud` | 115200 or 921600 | `Must be 115200 or 921600` |
| `dataPortBaud`, `radioPortBaud` | A rate the GNSS receiver supports | `Unsupported baud rate ([minimum] to [maximum])`, or `GNSS not available` if the GNSS receiver is not running |

!!! example
	For example, to set the elevation mask:

	Send:

		$SPSET,minElev,15*15<CR><LF>

	Receive:

		$SPSET,minElev,15,OK*3D<CR><LF>

### Applying Changes

`$SPSET` changes the setting in memory. Settings that configure the GNSS receiver (for example the measurement rate, elevation mask, constellations, antenna height, fixed base coordinates, geoid separation, and port baud rates) are sent to the receiver:

- When the [`APPLY`](#receiver-actions) action is sent.
- Over Bluetooth, once the command interface has been idle for 60 seconds. This way a burst of `$SPSET` commands causes only one reconfiguration.
- Over USB, when command line mode is exited.

Use `$SPGET,gnssConfigPending*05` to learn when the configuration is complete, and the [`SAVE`](#receiver-actions) action to store the settings so they survive a restart.

A few settings take effect as soon as they are set. A new `usbSerialBaud` is saved and used immediately after the response has been sent at the previous rate, and a new WiFi network (`wifiNetwork_0SSID` and so on) is used without a restart.

### String Values

Settings containing strings must be surrounded by quotes:

Send:

	$SPSET,ntripClientCasterUserPW,"MyPass"*08

Receive:

	$SPSET,ntripClientCasterUserPW,"MyPass",OK*20

Below, quotes are allowed within the string but must be escaped. Response will also be escaped, but the device will store the setting with escape characters removed:

Send:

	$SPSET,ntripClientCasterUserPW,"pwWith\"quote"*2C

Receive:

	$SPSET,ntripClientCasterUserPW,"pwWith\"quote",OK*04

*ntripClientCasterUserPW* will be set to: `pwWith"quote`

Below, commas are allowed within the string but must be between two quotes:

Send:

	$SPSET,ntripClientCasterUserPW,"complex,password"*5E

Receive:

	$SPSET,ntripClientCasterUserPW,"complex,password",OK*76

*ntripClientCasterUserPW* will be set to: `complex,password`

Below is a combination of an internal escaped quote, and comma within a setting:

Send:

	$SPSET,ntripClientCasterUserPW,"a55G\"e,e#"*5A

Receive:

	$SPSET,ntripClientCasterUserPW,"a55G\"e,e#",OK*72

*ntripClientCasterUserPW* set to: `a55G"e,e#`

A backslash escapes the character after it, so a backslash within a string is sent as two backslashes. Responses escape backslashes the same way:

Send:

	$SPSET,ntripClientCasterUserPW,"back\\slash"*63

Receive:

	$SPSET,ntripClientCasterUserPW,"back\\slash",OK*4B

*ntripClientCasterUserPW* set to: `back\slash`

## Geoid Separation

The [geoid separation](menu_gnss.md#geoid-separation) used for mean sea level heights is set with two settings:

| Setting | Type | Description |
|---|---|---|
| `enableCustomGeoidSeparation` | bool | `true` to use `customGeoidSeparation`, `false` (the default) for the receiver's built-in geoid model |
| `customGeoidSeparation` | double | The geoid separation in meters, -200 to 200. Negative where the geoid is below the ellipsoid |

!!! example
	Use a geoid separation of -16.422m:

		$SPSET,customGeoidSeparation,-16.422*0A<CR><LF>
		$SPSET,enableCustomGeoidSeparation,true*0D<CR><LF>
		$SPEXE,APPLY*23<CR><LF>

Like other GNSS settings, the receiver is reconfigured when the changes are [applied](#applying-changes).

### Look Up the Geoid Separation in the Lookup Table

	$SPEXE,LOOKUPGEOIDINTERNAL*32<CR><LF>

Gets the geoid separation at the current position from the GEOID18 lookup table stored in the device (conterminous US, Puerto Rico and the US Virgin Islands). No internet connection is needed, and the device stays in the command interface. On success the device responds with `$SPEXE,LOOKUPGEOIDINTERNAL,OK*1A` followed immediately by the separation in meters:

	$SPGET,customGeoidSeparation,-16.3850*24<CR><LF>

The value is saved, `enableCustomGeoidSeparation` is set to `true`, and the receiver is reconfigured. Otherwise the device responds with an error:

- `$SPEXE,LOOKUPGEOIDINTERNAL,ERROR,No Fix*3C` when the GNSS receiver has no position.
- `$SPEXE,LOOKUPGEOIDINTERNAL,ERROR,Outside Coverage*31` when the position is outside the lookup table. Use the online lookup, or set `customGeoidSeparation` by hand.

### Look Up the Geoid Separation Online

	$SPEXE,LOOKUPGEOID*35<CR><LF>

Gets the exact geoid separation at the current position from the US National Geodetic Survey (NGS geoid API, US and territories only). The device needs a GNSS fix and a WiFi network with internet access. The device responds with `$SPEXE,LOOKUPGEOID,OK*1D` and leaves the command interface to connect to the internet. Once the lookup is complete, it reports the result:

- `$SPGET,customGeoidSeparation,-16.4220*2E` with the separation in meters. The value is saved, `enableCustomGeoidSeparation` is set to `true`, and the receiver is reconfigured.
- `$SPEXE,LOOKUPGEOID,ERROR,No Internet*57` when the device could not connect to WiFi.
- `$SPEXE,LOOKUPGEOID,ERROR,No Server*49` when the NGS server could not be reached.
- `$SPEXE,LOOKUPGEOID,ERROR,Outside Coverage*36` when no NGS geoid model covers the position.

If the lookup cannot start, the device responds with an error instead of `OK`:

- `$SPEXE,LOOKUPGEOID,ERROR,No Fix*3B` when the GNSS receiver has no position.
- `$SPEXE,LOOKUPGEOID,ERROR,No WiFi*7D` when no WiFi network is set.

## Firmware Updates Over the Internet

A WiFi network must be configured (for example with `$SPSET,wifiNetwork_0SSID` and `$SPSET,wifiNetwork_0Password`) before the firmware can be checked or updated. See [Updating Firmware](firmware_update.md) for the other update methods.

### Check for New Firmware

	$SPEXE,CHECKFIRMWARE*20<CR><LF>

The device responds with `OK` and leaves the command interface to connect to the internet. Once the check is complete, it reports the result:

- `$SPGET,newSubsystemFirmware,"CURRENT"*10` when everything is up to date.
- `$SPGET,newSubsystemFirmware,"[subsystems]"*FF` when new firmware is available. Each subsystem with new firmware is listed by its letter: `S` (ESP32), `G` (GNSS), `L` (LoRa), and `I` (IMU tilt sensor). For example, `"SG"` means the ESP32 and GNSS firmware can be updated.
- `$SPEXE,CHECKFIRMWARE,ERROR,No WiFi*FF` when no WiFi network has been entered.
- `$SPEXE,CHECKFIRMWARE,ERROR,WiFi Not Found*FF` when none of the entered WiFi networks was found (the device supports 2.4GHz WiFi only).
- `$SPEXE,CHECKFIRMWARE,ERROR,WiFi Connect Failed*FF` when a WiFi network was found but the device could not join it, usually a wrong password.
- `$SPEXE,CHECKFIRMWARE,ERROR,No Internet*FF` when the device joined WiFi but could not reach the internet.
- `$SPEXE,CHECKFIRMWARE,ERROR,No Server*FF` when the firmware server could not be reached.

### Install New Firmware

	$SPEXE,UPDATEFIRMWARE*77<CR><LF>

The device responds with `OK` and leaves the command interface. Before installing, it reports each subsystem to be updated, with its current and new version:

	$SPEXE,UPDATEFIRMWARE,INSTALLING,"S:3.5>3.6;G:2.1.0>2.1.1;"*60<CR><LF>

The subsystems are updated, the ESP32 last, and the device restarts once the update is complete. If the update cannot start, the device responds with `$SPEXE,UPDATEFIRMWARE,ERROR,` followed by the same reasons as the check: `No WiFi`, `WiFi Not Found`, `WiFi Connect Failed`, `No Internet` or `No Server`.

To include release candidates (beta firmware), send `$SPSET,enableRcFirmware,1*71` before the check (`0` excludes them). This is a write-only command: it is not in the `LIST` response, cannot be read with `$SPGET`, and lasts until the device restarts. Changing it discards the results of the previous check, so the next update checks again with the new choice.

## Local Firmware Update

A phone app can update the device's subsystems (ESP32, GNSS, LoRa, IMU) without the device having internet access. The app downloads the firmware files, the device starts a Wi-Fi access point for the phone to join, and the device then downloads the files from a small HTTP server run by the app. Any version can be installed, older or newer than the current one.

### 1. Read the current versions

	$SPGET,subsystemVersions*31<CR><LF>

The device replies with `subsystem:chip:version` for each subsystem it has, separated by semicolons:

	$SPGET,subsystemVersions,"SOC:ESP32:3.6.0.0;GNSS:LG290P:2.1.0.0;LoRa:STM32WL:3.0.4.0"*FF<CR><LF>

The subsystem names are `SOC`, `GNSS`, `LoRa`, and `IMU`. The chip names are `ESP32`, `LG290P`, `Mosaic-X5`, `UM980`, `ZED-F9P`, `ZED-X20P`, `STM32WL`, and `IM19`. A release candidate build adds `-rc` to the version, and `unknown` means the chip did not report a version. Use the chip name to pick the firmware file.

### 2. Start the access point

	$SPEXE,UPDATEAP*77<CR><LF>

The device creates a WPA2 access point with a new SSID and password for this session, and replies with both:

	$SPEXE,UPDATEAP,"RTK Update B4E706-9F3A","q7Hk2mPz8xLw4RtN",OK*36<CR><LF>

Sending `UPDATEAP` again returns the same SSID and password. Only one device (the phone) can join. The request is refused with `Soft AP in use` while another feature has an access point running (Web Config, the TCP or UDP server over the access point, or Base Caster mode); switch to Rover first.

### 3. Wait for the access point, then join it

Poll the status until it reports `AP_READY`, then join the network from the phone:

	$SPGET,updateStatus*5C<CR><LF>
	$SPGET,updateStatus,"AP_READY,,0,,-1"*59<CR><LF>

The status is `state,subsystem,percent,message,seconds left`. While updating, **seconds left** estimates the time to finish the current subsystem; it is `-1` when unknown or not updating. It is an estimate: show it rounded, such as "about 4 minutes left".

| State | Meaning |
|-------|---------|
| IDLE | No update access point. The message says why it stopped (`Canceled`, `Timed out`, ...) |
| AP_STARTING | The access point is starting |
| AP_READY | Ready for `UPDATEFILE` and `UPDATESTART` |
| UPDATING | Downloading and programming `subsystem`, `percent` complete |
| FAILED | The update of `subsystem` failed. The access point is still running, so the app can retry with `UPDATESTART` or send `UPDATECANCEL` |
| COMPLETE | Every file was programmed. The device reboots a moment later |

### 4. Queue the files

Serve each file over HTTP from the phone, then send one command per subsystem:

	$SPEXE,UPDATEFILE,[subsystem],[chip],[url],[file bytes],[CRC32]*FF<CR><LF>

!!! example
	Send:

		$SPEXE,UPDATEFILE,GNSS,LG290P,http://192.168.4.2:8080/LG290P.pkg,6291456,0x1A2B3C4D*7E<CR><LF>

	Receive:

		$SPEXE,UPDATEFILE,OK*48<CR><LF>

* **subsystem** and **chip** must match `subsystemVersions`. A mismatched chip is refused, for example `$SPEXE,UPDATEFILE,ERROR,Device has LG290P*1A`.
* **url** must be `http://` and use the phone's address on the device's access point.
* **file bytes** and **CRC32** (the CRC-32 of the whole file, in decimal or `0x` hex) are checked during the download. Both are listed in the firmware manifest in the binaries repository.
* **mosaic-X5 4.16 and later** need receiver failsafe 20.0.6 or newer. When the receiver has an older failsafe, the device first downloads the failsafe file from the same address with `-failsafe` added to the name (for `mosaic-X5-4.16.0.suf`, `mosaic-X5-4.16.0-failsafe.suf`), so serve both files. The failsafe adds about 4 minutes.

Files stay queued until the update finishes or is canceled; sending a subsystem again replaces its file.

### 5. Start the update

	$SPEXE,UPDATESTART*26<CR><LF>
	$SPEXE,UPDATESTART,OK*0E<CR><LF>

The phone must be connected to the access point. Keep polling `updateStatus`:

	$SPGET,updateStatus,"UPDATING,GNSS,47,,214"*59<CR><LF>

The ESP32 is always programmed last. When every file succeeds, the status shows `COMPLETE` and the device reboots, which drops the Bluetooth connection. Reconnect and check `subsystemVersions`. If a file fails, the status shows `FAILED` with the subsystem:

	$SPGET,updateStatus,"FAILED,GNSS,12,Update failed,-1"*77<CR><LF>

### Canceling

	$SPEXE,UPDATECANCEL*60<CR><LF>

This stops the access point and forgets the queued files. It is refused while an update is running. The access point also stops on its own after 5 minutes without any of these commands.

## Receiver Actions

The $SPEXE command can be used to execute various actions on the receiver.

	$SPEXE,[action name]*FF<CR><LF>

The receiver responds with the following.

	$SPEXE,[action name],OK*FF<CR><LF>

The response is sent before carrying out the action if it involves a reboot or exit. It is sent after carrying out the action if the receiver will remain in command mode.

If the receiver is unable to carry out the action, the following error message is returned.

	$SPEXE,[action name],ERROR,[Verbose error description]*FF<CR><LF>

An unknown action is answered with `$SPEXE,[action name],ERROR,Unknown command*FF`.

The actions marked with a dagger (&dagger;) also leave command line mode, and over USB the serial menu, so the receiver can carry them out. Send '**+**' from the Main menu to enter command line mode again.

| Action | Description |
|---|---|
| `APPLY` | Applies the changed settings to the GNSS receiver now. See [Applying Changes](#applying-changes). |
| `SAVE` | Saves the current settings to NVM, so they are kept after a restart. |
| `LIST` | Lists all settings. See [LIST Action](#list-action). |
| `EXIT` &dagger; | Exits the command interface. Over USB this also leaves the serial menu. |
| `REBOOT` | Restarts the receiver firmware, without applying the changed settings. |
| `FACTORYRESET` | Erases all settings, resets the GNSS receiver to its defaults, and restarts the device. |
| `PAIR` &dagger; | Starts [ESP-NOW pairing](menu_radios.md#pairing). Pairing stops once a radio is paired, or after 30 seconds. When a radio is paired, `$SPEXE,UPDATEPAIR,"SUCCESS",OK*2B` is sent; nothing is sent if pairing times out or is refused because 5 radios are already paired. |
| `PAIRSTOP` &dagger; | Stops ESP-NOW pairing. |
| `CHECKFIRMWARE` &dagger; | Checks online for new firmware. See [Check for New Firmware](#check-for-new-firmware). |
| `UPDATEFIRMWARE` &dagger; | Installs new firmware from the internet. See [Install New Firmware](#install-new-firmware). |
| `LOOKUPGEOID` &dagger; | Looks up the geoid separation online. See [Geoid Separation](#geoid-separation). |
| `LOOKUPGEOIDINTERNAL` | Looks up the geoid separation in the on-board table. See [Geoid Separation](#geoid-separation). |
| `UPDATEAP` | Starts the access point for a [local firmware update](#local-firmware-update). |
| `UPDATEFILE` | Queues a firmware file for a local firmware update. |
| `UPDATESTART` | Starts the local firmware update. |
| `UPDATECANCEL` | Stops the local firmware update access point and forgets the queued files. |
| `TCPPAIR` &dagger; | Creates a new TCP Server client token and turns on TCP Server TLS. The reply, sent only to the interface that sent the command, is the only time the token is shown: `$SPEXE,TCPPAIR,[token],[certificate SHA-256 fingerprint],OK*FF`. The receiver then disconnects its TCP Server clients. See [TCP Server TLS](menu_tcp_udp.md#tcp-server-tls-encrypted-connections). |
| `TCPUNPAIR` &dagger; | Deletes the TCP Server client token. With TLS on, every TCP Server client is refused until the next `TCPPAIR`. |

## LIST Action

Executing the list action will return a list of the configuration values.

Send:

	$SPEXE,LIST*75<CR><LF>

The response is in the form of multiple $SPLST sentences, followed by an acknowledgement of the $SPEXE command. The first sentence, `$SPLST,list,int,[count]`, gives the number of $SPLST sentences in the response, including itself. A `$SPCTY` sentence describing the setting types is also sent and is not included in the count.

The $SPLST sentences shall have the following structure:

	$SPLST,[setting name],[data type],[current value]*FF<CR><LF>

The data type contains whether the field is a char[n], int, bool, or float.

Passwords (WiFi, NTRIP Client, and NTRIP Server passwords) are not sent in the list. A password that is set is shown as `********`, and one that is not set is empty. To read the actual value, use `$SPGET` (for example, `$SPGET,wifiNetwork_0Password`) over the USB serial port. Over Bluetooth or the TCP server, `$SPGET` of a password or key returns `********` (or an empty value if none is set), and the `$SPSET` response shows `********` in place of the new value. Passwords can still be set over any interface. Responses to `$SPGET` and `$SPSET` for passwords and keys are sent only to the interface that sent the command, and are not copied to the other interfaces. Setting a password or key to `********` is acknowledged but leaves the stored value unchanged, so writing back a value read from the list does not overwrite it.

!!! example
	Example response:

		$SPLST,enableSD,bool,true*6A<CR><LF>
		$SPLST,enableDisplay,bool,true*27<CR><LF>
		$SPLST,maxLogTime_minutes,int,1*01<CR><LF>
		$SPLST,maxLogLength_minutes,int,10*38<CR><LF>
		$SPLST,observationSeconds,int,10*37<CR><LF>
		$SPLST,observationPositionAccuracy,float,0.5*59<CR><LF>
		.
		.
		.
		$SPEXE,LIST,OK*5D<CR><LF>

## Deprecated Commands

These commands still work, but new apps should use the replacements:

| Deprecated | Replacement |
|---|---|
| `$SPGET,espNewFirmwareVersion` (starts a firmware check; a GET should only read a value) | `$SPEXE,CHECKFIRMWARE` |
| `$SPSET,lastState,[mode]` (takes effect only after a restart) | `$SPSET,setState,[mode]` |

The LoRa radio's chip is now reported as `STM32WL`; it was previously `LoRa-STM32WL`.
