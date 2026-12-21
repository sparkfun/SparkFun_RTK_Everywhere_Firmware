# Messages Menu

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

!!! note
	Do you have a RTK Facet mosaic? Skip to the dedicated [RTK Facet mosaic](#rtk-facet-mosaic) section below as the menu options are different.

<figure markdown>
![Message rate configuration](./img/Terminal/SparkFun RTK Everywhere - Messages Menu.png)
<figcaption markdown>
The messages configuration menu
</figcaption>
</figure>

From this menu, a user can control the output of various NMEA, RTCM, and other messages. Any enabled message will be broadcast over Bluetooth *and* recorded to SD (if available).

Because of the large number of configurations possible, we provide a few common settings:

- Reset to Defaults
- Reset to PPP Logging
- Reset to High-rate PPP Logging

RTCM can also be enabled in both Rover and Base modes.

## Reset to Defaults

This will turn off all messages and enable the following messages:

- NMEA-GGA, NMEA-GSA, NMEA-GST, NMEA-GSV, NMEA-RMC

These five NMEA sentences are commonly used with SW Maps for general surveying.

## Reset to PPP Logging

This enables the five default NMEA sentences plus the RTCM observation messages needed for [Post Processed Positioning](accuracy_verification.md), decimated to one set every 30 seconds. This is the setting to use for a multi-hour static log that will be sent to a processing service. The exact message set depends on the GNSS receiver and is listed in the menu option.

**Reset to High-rate PPP Logging** enables the same messages at 1Hz instead of every 30 seconds. The log files are much larger, so this is meant for short sessions and for troubleshooting.

## Individual Messages

<figure markdown>
![Configuring the NMEA messages](./img/Terminal/SparkFun RTK Everywhere - Messages Menu NMEA.png)
<figcaption markdown>
Configuring the NMEA messages
</figcaption>
</figure>

There are a large number of messages supported (listed below). Each message sub-menu will present the user with the ability to set the message report rate.

A rate of 0 disables the message. What a non-zero rate means depends on the GNSS receiver, because each receiver counts differently:

| Receiver | Rate is | Range | Prompt |
|---|---|---|---|
| ZED-F9P, ZED-X20P | The number of fixes between reports | 0 to 250 | *Enter [message] message rate* |
| LG290P | The number of fixes between reports | 0 to 250 | *Enter number of fixes required before [message] is reported* |
| UM980 | The number of **seconds** between reports | 0 to 65 | *Enter number of seconds between [message] messages* |

!!! note
	Where the rate counts fixes, 1 reports the message on every fix and 5 on every fifth fix, so the interval depends on the [measurement rate](menu_gnss.md#measurement-frequency). On an RTK Postcard at its 2Hz default, GSV set to 4 produces a GSV message once every two seconds.

	On the RTK Torch the rate is in seconds instead, so a GGA rate of 0.5 produces two GGA messages a second whatever the measurement rate. The menu shows these as fractions, for example `3) Message GPGGA: 0.5`.

The following messages are supported for Bluetooth output and logging (if available):

<div class="grid" style="grid-template-columns: repeat(auto-fit,minmax(8rem,1fr));" markdown>

<div markdown>
- NMEA-DTM
- NMEA-GBS
- NMEA-GGA
- NMEA-GLL
- NMEA-GNS
- NMEA-GRS
- NMEA-GSA
- NMEA-GST
- NMEA-GSV
- NMEA-RMC
- NMEA-ROT
- NMEA-THS
- NMEA-VTG
- NMEA-ZDA
</div>

<div markdown>
- RTCM3x-1001
- RTCM3x-1002
- RTCM3x-1003
- RTCM3x-1004
- RTCM3x-1005
- RTCM3x-1006
- RTCM3x-1007
- RTCM3x-1009
- RTCM3x-1010
- RTCM3x-1011
- RTCM3x-1012
- RTCM3x-1013
- RTCM3x-1019
- RTCM3x-1020
- RTCM3x-1033
- RTCM3x-1042
- RTCM3x-1044
- RTCM3x-1045
- RTCM3x-1046
</div>

<div markdown>
- RTCM3x-1071
- RTCM3x-1072
- RTCM3x-1073
- RTCM3x-1074
- RTCM3x-1075
- RTCM3x-1076
- RTCM3x-1077
- RTCM3x-1081
- RTCM3x-1082
- RTCM3x-1083
- RTCM3x-1084
- RTCM3x-1085
- RTCM3x-1086
- RTCM3x-1087
- RTCM3x-1091
- RTCM3x-1092
- RTCM3x-1093
- RTCM3x-1094
</div>

<div markdown>
- RTCM3x-1095
- RTCM3x-1096
- RTCM3x-1097
- RTCM3x-1104
- RTCM3x-1111
- RTCM3x-1112
- RTCM3x-1113
- RTCM3x-1114
- RTCM3x-1115
- RTCM3x-1116
- RTCM3x-1117
- RTCM3x-1121
- RTCM3x-1122
- RTCM3x-1123
- RTCM3x-1124
- RTCM3x-1125
- RTCM3x-1126
- RTCM3x-1127
</div>

</div>

## RTK Facet mosaic

The GNSS Messages menu on the RTK Facet mosaic is different, due to the way message streams and itervals need to be configured.

### RTK Facet mosaic NMEA Messages

Opening the _Configure GNSS Messages / Set NMEA Messages_ menu produces:

<figure markdown>
![RTK Facet mosaic NMEA configuration](./img/Terminal/SparkFun_RTK_Everywhere_Facet_NMEA_Menu.png)
<figcaption markdown>
The NMEA messages configuration menu on RTK Facet mosaic
</figcaption>
</figure>

The available NMEA messages are:

<div markdown>
- NMEA-ALM (GPS Almanac Data)
- NMEA-AVR (Trimble Navigation proprietary sentence)
- NMEA-DTM (Datum Reference)
- NMEA-GBS (GNSS Satellite Fault Detection)
- NMEA-GFA (GNSS Fix Accuracy and Integrity)
- NMEA-GGA (GPS Fix Data)
- NMEA-GGK (Trimble Navigation proprietary sentence)
- NMEA-GGQ (Leica Real-Time Position with CQ)
- NMEA-GLL (Geographic Position - Latitude/Longitude)
- NMEA-GMP (GNSS Map Projection Fix Data)
- NMEA-GNS (GNSS Fix Data)
- NMEA-GRS (GNSS Range Residuals)
- NMEA-GSA (GNSS DOP and Active Satellites)
- NMEA-GST (GNSS Pseudorange Error Statistics)
- NMEA-GSV (GNSS Satellites in View)
- NMEA-HDT (Heading, True)
- NMEA-HRP (Heading, Roll, Pitch)
- NMEA-LLK (Leica Local Position and GDOP)
- NMEA-LLQ (Leica Local Position and Quality)
- NMEA-RBD (Rover-Base Direction)
- NMEA-RBP (Rover-Base Position)
- NMEA-RBV (Rover-Base Velocity)
- NMEA-RMC (Recommended Minimum Specific GNSS Data)
- NMEA-ROT (Rate of Turn)
- NMEA-SNC (NTRIP Client Status)
- NMEA-TFM (Used Coordinate Transformation Messages)
- NMEA-THS (True Heading and Status)
- NMEA-TXTbase (RTCM 1029 Text Transmission)
- NMEA-VTG (Course Over Ground and Ground Speed)
- NMEA-ZDA (Time and Date)
</div>

To output and log a message, set its stream to _Stream1_ or _Stream2_. To disable a message, set its stream to _Off_.

E.g. for the ALM message, select "1" to change the stream from _Off_ to _Stream1_. Select "1" again to select _Stream2_. Select "1" again to return to _Off_.

Menu options 31 and 32 can be used to set the interval of _Stream1_ and _Stream2_. The interval can be adjusted between 10 milliseconds and 60 seconds. Be careful when setting the interval to less than 200 milliseconds, the load on the X5 CPU and the SD card will increase significantly.

### RTK Facet mosaic RTCM Messages

Opening the _Configure GNSS Messages / Set Rover RTCM Messages_ menu produces:

<figure markdown>
![RTK Facet mosaic Rover RTCM configuration](./img/Terminal/SparkFun_RTK_Everywhere_Facet_RTCM_Menu.png)
<figcaption markdown>
The Rover RTCM messages configuration menu on RTK Facet mosaic
</figcaption>
</figure>

RTCM messages are configured differently compared to NMEA. It is necessary to first set the message interval for the message group, then enable / disable the individual message. Streams do not apply to RTCM messages, and RTCM messages can not be logged to SD card (DSK1).

E.g. to set the RTCM1230 message to an interval of 10 seconds:

- Use menu option 23 to set an interval of 10.0
- Use menu option 52 to toggle RTCM1230 to Enabled

The interval can be adjusted between 0.1 and 600.0 seconds.

Enabling the MSM7 message group causes the Multiple Signal Message - Type 7 to be output: RTCM1077 + RTCM1087 + RTCM1097 + RTCM1107 + RTCM1117 + RTCM1127 + RTCM1137

## System Messages

In addition to the GNSS messages, the device can report its own state with proprietary NMEA sentences that begin with `$PSPN`. They are sent with the GNSS data to every connection (Bluetooth, TCP, UDP, USB, and iPhone apps connected through the Apple accessory link) and recorded to SD, so an app can follow the battery, tilt, and correction status without sending commands. Apps that don't know these sentences ignore them.

Open them with option `20) Set System Messages` in the GNSS Messages menu. They can also be set in the **System Messages** section of the Message Rates in Web Config, or with the [command line interface](configure_with_cli.md) (`systemMessageRate_PSPNBAT` and so on).

Each rate is the number of seconds between reports, from 0.1 (10 times a second) to 3600. 0 turns the message off. All rates are 0 by default. Only the messages the device supports are shown: `$PSPNBAT` needs a battery, and `$PSPNTLT`, `$PSPNANT` and `$PSPNATT` need a tilt sensor.

| Sentence | Fields | Sent |
| :--- | :--- | :--- |
| `$PSPNDEV` | Device ID, platform, firmware version | Once when a Bluetooth or TCP client connects, or a log file is opened |
| `$PSPNBAT` | Battery level (%), voltage (V), charge (+) or discharge (-) rate (%/hour) | Every `systemMessageRate_PSPNBAT` seconds |
| `$PSPNTLT` | Tilt state, pole length (m) | Every `systemMessageRate_PSPNTLT` seconds |
| `$PSPNANT` | GGA fields 1 to 9 (UTC, latitude, N/S, longitude, E/W, fix quality, satellites, HDOP, altitude) for the antenna, before tilt compensation | After the GGA of the same fix, while tilt compensation is active, every `systemMessageRate_PSPNANT` seconds |
| `$PSPNATT` | Tilt sensor roll, pitch, and heading (degrees) | Every `systemMessageRate_PSPNATT` seconds |
| `$PSPNCOR` | Correction source in use, seconds since it was last received, number of active sources | Every `systemMessageRate_PSPNCOR` seconds |
| `$PSPNSYS` | Mode, system state, logging state | Every `systemMessageRate_PSPNSYS` seconds |

Examples:

```
$PSPNDEV,E465B81A2B3C03,Torch,v3.6*02
$PSPNBAT,99,8.24,0.0*58
$PSPNTLT,5,1.800*43
$PSPNANT,213441.00,4005.41769994,N,10507.40740734,W,4,32,0.50,1602.348*5A
$PSPNATT,1.52,-0.87,247.31*49
$PSPNCOR,Bluetooth,0.959,1*23
$PSPNSYS,0,2,0*5A
```

- `$PSPNDEV` lets an app identify the device it is connected to. Turn it off with the last option of the System Messages menu (`systemMessageDeviceOnConnect`).
- `$PSPNTLT` tilt states: 0 = no tilt sensor, 1 = tilt compensation off, 3 = sensor started (waiting for an RTK fix), 4 = initialized (rock the pole to begin), 5 = compensating, 6 = stopping. These are the `tiltState` values.
- `$PSPNANT` follows the GGA, so GGA must be enabled. Its rate uses the time of the fix: at a 5Hz measurement rate, a rate of 1 reports the fix on each whole second. It can't be reported more often than the GGA.
- `$PSPNATT` reports roll and pitch from power on, without a GNSS fix. The heading is empty until tilt compensation has started (RTK fix, then rock the pole). All three fields are empty when the tilt sensor has no current reading. A `$PSPNATT` rate keeps the tilt sensor running when tilt compensation is turned off, for example on a vehicle where the position must stay at the antenna; roll and pitch are then reported, but not the heading.
- `$PSPNCOR` reports `$PSPNCOR,None,,0` when no correction source is active. The source names are those of the [correction source status](configure_with_cli.md#getting-correction-source-status) settings.
- `$PSPNSYS` mode is the `setState` value (0 = Rover, 1 = Base, 3 = Base Caster, 5 = Web Config, -1 = another state). The logging state is the `loggingState` value. The system state is an internal number for troubleshooting and may change between firmware versions.
- Fields may be added to the end of a sentence in later firmware, so read fields by position and ignore any extras.
- No system messages are sent while the TCP server is in NTRIP Caster mode: its clients receive only RTCM.
