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

</div>

Do you have a RTK Facet mosaic? Skip to the dedicated [RTK Facet mosaic](#rtk-facet-mosaic) section below as the menu options are different.

<figure markdown>
![Message rate configuration](./img/Terminal/SparkFun RTK Everywhere - Messages Menu.png)
<figcaption markdown>
The messages configuration menu
</figcaption>
</figure>

From this menu you choose which messages the GNSS receiver puts out. Every enabled message is sent over Bluetooth and the other data connections, and recorded to microSD when logging is on. More messages mean more data to carry and bigger log files, so turn on what your software uses and leave the rest off. Most GIS and survey apps need only the five default NMEA sentences.

The menu depends on the GNSS receiver in your device:

| Product | GNSS receiver | Message groups | Presets |
| :--- | :--- | :--- | :--- |
| RTK EVK | ZED-F9P | NMEA, RTCM (Rover), RXM, NAV, NAV2, NMEA NAV2, MON, TIM, PUBX | Surveying Defaults, PPP Logging |
| RTK Facet mosaic | mosaic-X5 | NMEA, Rover RTCM, Base RTCM | Defaults, PPP Logging, High-rate PPP Logging |
| RTK Postcard | LG290P | NMEA, Rover RTCM, Base RTCM, PQTM | Defaults, PPP Logging, High-rate PPP Logging |
| RTK Torch | UM980 | NMEA, Rover RTCM, Base RTCM | Defaults, PPP Logging, High-rate PPP Logging |

On the RTK Torch the menu looks like this:

```
Menu: GNSS Messages
Active messages: 5
1) Set NMEA Messages
2) Set Rover RTCM Messages
3) Set Base RTCM Messages
10) Reset to Defaults
11) Reset to PPP Logging (NMEAx5 / RTCMx4 - 30 second decimation)
12) Reset to High-rate PPP Logging (NMEAx5 / RTCMx4 - 1Hz)
20) Set System Messages
x) Exit
```

*Active messages* is the number of messages currently turned on. The RTK Postcard adds `4) Set PQTM Messages` for Quectel's proprietary sentences, plus `13) MSM Selection` (MSM4 or MSM7) and `14) Minimum Elevation for RTCM`. `20) Set System Messages` opens the device's own [System Messages](#system-messages).

RTCM can be enabled in both Rover and Base modes. Rover RTCM is off by default: turn it on only when your software, or a post-processing service, needs the raw observations. The RTCM a base sends to its rovers is set separately; see [Base RTCM Messages](#base-rtcm-messages).

## Reset to Defaults

This puts the messages back to the device's defaults. Use it to undo a preset or a set of individual changes. What it turns on depends on the receiver:

| Product | Messages turned on | Also reset |
| :--- | :--- | :--- |
| RTK EVK | GGA, GSA, GST, GSV, RMC, on every fix. GSV is limited to 1Hz | Everything else off, including Rover RTCM and UBX. Base RTCM is not changed |
| RTK Facet mosaic | GGA, GSA, GST, RMC on Stream1 (every 500ms), GSV on Stream2 (every second) | Stream intervals, Rover RTCM off, Base RTCM to its defaults |
| RTK Postcard | RMC, GGA, GSV, GSA, VTG, GLL, GST, on every fix | Rover RTCM off, Base RTCM to its defaults, PQTM off |
| RTK Torch | GGA, GSA, GST, RMC every 0.5 seconds, GSV every second | Rover RTCM off, Base RTCM to its defaults |

These NMEA sentences are the ones SW Maps and most other GIS apps use for general surveying. On the RTK EVK this option is called `10) Reset to Surveying Defaults (NMEAx5)`.

## Reset to PPP Logging

This turns on the raw observations needed for [Post Processed Positioning](accuracy_verification.md), along with the default NMEA sentences. It is the setting for a multi-hour static log that will be sent to a processing service. Log to microSD, or capture the data with your own software, then upload the file to the service.

**Reset to High-rate PPP Logging** turns on the same messages more often. The files are much larger, so it is meant for short sessions and for troubleshooting.

| Product | Observations | PPP Logging | High-rate PPP Logging |
| :--- | :--- | :--- | :--- |
| RTK EVK | UBX RXM-RAWX and RXM-SFRBX | Every fix | Not available |
| RTK Facet mosaic | RTCM 1019, 1020, 1042, 1046 and MSM4 | All every 30 seconds | MSM4 every second, the others every 5 seconds |
| RTK Postcard | RTCM 1019 and MSM 107X, 108X, 109X (GPS, GLONASS, Galileo) | Every 30 fixes | Every fix |
| RTK Torch | RTCM 1019, 1077, 1087, 1097 | Every 30 seconds | Every second |

What else changes:

- **RTK Postcard:** the preset also sets the [measurement rate](menu_gnss.md#measurement-frequency) to 1Hz, the [minimum elevation](menu_gnss.md#min-sv-elevation-and-cn0) to 15°, the minimum C/N0 to 30dBHz, and the minimum elevation for RTCM to 15°, so low and weak satellites are left out of the log. At 1Hz, *every 30 fixes* is every 30 seconds. These settings stay after the log is done: **Reset to Defaults** does not put them back, so set them again in the [GNSS menu](menu_gnss.md) before returning to RTK work. The MSM type follows `13) MSM Selection` (MSM4 by default).
- **RTK Torch:** GSV is slowed to once every 5 seconds.
- **RTK Facet mosaic:** RTCM is not written to the microSD card on this product. For a post-processing log, turn on RINEX logging in the [Data Logging menu](menu_data_logging.md#rtk-facet-mosaic) instead.

## Base RTCM Messages

These are the RTCM messages the device sends to its rovers while it is in Base mode, over NTRIP, radio, or a serial connection. Open them with `3) Set Base RTCM Messages`, or with `8) Set RTCM Message Rates for Base Mode` in the [Base menu](menu_base.md). The Base menu also has two presets:

| Product | Reset to Defaults | Reset to Low Bandwidth Link |
| :--- | :--- | :--- |
| RTK EVK | 1005/1074/1084/1094/1124 1Hz & 1230 0.1Hz | 1074/1084/1094/1124 0.5Hz & 1005/1230 0.1Hz |
| RTK Facet mosaic | 1005/MSM4 1Hz & 1033 0.1Hz | MSM4 0.5Hz & 1005/1033 0.1Hz |
| RTK Postcard | 1005/107X/108X/109X/111X/112X/113X 1Hz | 107X/108X/109X/111X/112X/113X 0.5Hz & 1005 0.1Hz |
| RTK Torch | 1005/1074/1084/1094/1124 1Hz & 1033 0.1Hz | 1074/1084/1094/1124 0.5Hz & 1005/1033 0.1Hz |

The defaults are what most NTRIP casters and rovers expect. **Low Bandwidth Link** halves the observation rate and sends the base position (1005) every 10 seconds, for long-range radios that can't carry the full stream. The rover then receives a new set of corrections every two seconds instead of every second. On the RTK EVK, Base RTCM is set only from the Base menu.

## Individual Messages

<figure markdown>
![Configuring the NMEA messages](./img/Terminal/SparkFun RTK Everywhere - Messages Menu NMEA.png)
<figcaption markdown>
Configuring the NMEA messages
</figcaption>
</figure>

Each message group opens a submenu that lists its messages and their current rates. Enter a message's number, then its new rate.

A rate of 0 disables the message. What a non-zero rate means depends on the GNSS receiver, because each receiver counts differently:

| Receiver | Rate is | Range | Prompt |
|---|---|---|---|
| ZED-F9P, ZED-X20P | The number of fixes between reports | 0 to 250 | *Enter [message] message rate* |
| LG290P | The number of fixes between reports | 0 to 255 for NMEA and PQTM, 0 to 1200 for RTCM, 0 to 7200 for the ephemeris messages (1019, 1020, 1041, 1042, 1044, 1046) | *Enter number of fixes required before [message] is reported* |
| UM980 | The number of **seconds** between reports | 0 to 65 | *Enter number of seconds between [message] messages* |

Where the rate counts fixes, 1 reports the message on every fix and 5 on every fifth fix, so the interval depends on the [measurement rate](menu_gnss.md#measurement-frequency). On an RTK Postcard at its 2Hz default, GSV set to 4 produces a GSV message once every two seconds.

On the RTK Torch the rate is in seconds instead, so a GGA rate of 0.5 produces two GGA messages a second whatever the measurement rate. The menu shows these as fractions, for example `3) Message GPGGA: 0.5`.

The messages each receiver offers:

### RTK EVK (ZED-F9P)

| Group | Messages |
| :--- | :--- |
| NMEA | DTM, GBS, GGA, GLL, GNS, GRS, GSA, GST, GSV, RLM, RMC, VLW, VTG, ZDA |
| RTCM (Rover) | 1005, 1074, 1077, 1084, 1087, 1094, 1097, 1124, 1127, 1230, 4072.0, 4072.1 |
| RXM | COR, MEASX, RAWX, RLM, RTCM, SFRBX |
| NAV | CLOCK, COV, DOP, EOE, GEOFENCE, HPPOSECEF, HPPOSLLH, ODO, ORB, POSECEF, POSLLH, PVT, RELPOSNED, SAT, SBAS, SIG, SLAS, STATUS, SVIN, TIMEBDS, TIMEGAL, TIMEGLO, TIMEGPS, TIMELS, TIMEUTC, VELECEF, VELNED |
| NAV2 | The NAV2 versions of the NAV messages |
| NMEA NAV2 | GGA, GLL, GNS, GSA, RMC, VTG, ZDA from the secondary navigation engine |
| MON | COMMS, HW, HW2, HW3, IO, MSGPP, RF, RXBUF, RXR, SPAN, SYS, TXBUF |
| TIM | TM2, TP, VRFY |
| PUBX | POLYP, POLYS, POLYT |

The submenu shows only the messages the receiver's firmware supports.

### RTK Postcard (LG290P)

| Group | Messages |
| :--- | :--- |
| NMEA | RMC, GGA, GSV, GSA, VTG, GLL, GBS, GNS, GST, ZDA, HDT, THS |
| RTCM | 1005, 1006, 1033, MSM 107X, 108X, 109X, 111X, 112X, 113X, 1019, 1020, 1041, 1042, 1044, 1046, 1230 |
| PQTM | EPE, VEL, GEOFENCESTATUS, TXT, PVT, DOP, PL, ODO, NAV, EOE, ENV, RTCMIS, PPPNAV, JAMMINGSTATUS |

Messages that need newer LG290P firmware are hidden on older versions.

### RTK Torch (UM980)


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
| `$PSPNATT` | Tilt sensor roll, pitch, heading, and magnetic heading (degrees), compass calibrated (1 or 0) | Every `systemMessageRate_PSPNATT` seconds |
| `$PSPNCOR` | Correction source in use, seconds since it was last received, number of active sources | Every `systemMessageRate_PSPNCOR` seconds |
| `$PSPNSYS` | Mode, system state, logging state | Every `systemMessageRate_PSPNSYS` seconds |

Examples:

```
$PSPNDEV,E465B81A2B3C03,Torch,v3.6*02
$PSPNBAT,99,8.24,0.0*58
$PSPNTLT,5,1.800*43
$PSPNANT,213441.00,4005.41769994,N,10507.40740734,W,4,32,0.50,1602.348*5A
$PSPNATT,1.52,-0.87,247.31,239.6,1*58
$PSPNCOR,Bluetooth,0.959,1*23
$PSPNSYS,0,2,0*5A
```

- `$PSPNDEV` lets an app identify the device it is connected to. Turn it off with the last option of the System Messages menu (`systemMessageDeviceOnConnect`).
- `$PSPNTLT` tilt states: 0 = no tilt sensor, 1 = tilt compensation off, 3 = sensor started (waiting for an RTK fix), 4 = initialized (rock the pole to begin), 5 = compensating, 6 = stopping. These are the `tiltState` values.
- `$PSPNANT` is for users who need the uncompensated position of the receiver while tilt compensation is active. During tilt compensation the standard GNGGA reports the tilt-corrected location of the pole tip, so `$PSPNANT` gives the antenna position the receiver measured before that correction. It follows the GGA, so GGA must be enabled. Its rate uses the time of the fix: at a 5Hz measurement rate, a rate of 1 reports the fix on each whole second. It can't be reported more often than the GGA.
- `$PSPNATT` reports roll and pitch from power on, without a GNSS fix. On the Facet FP, the heading and magnetic heading are the direction the display faces, and pitch is positive when the display side tips up. The heading is empty until tilt compensation has started (RTK fix, then rock the pole). The magnetic heading comes from the tilt sensor's compass: it needs no fix or motion, is measured from magnetic north (add the local declination for true north), and is less accurate than the heading (a few degrees, and nearby metal or magnets throw it off). It is sent whether or not the compass is calibrated, but for the best results calibrate the compass once with `10) Calibrate Compass` in the [Instrument Setup menu](menu_tilt.md): before calibration the device's own magnetic field can throw the magnetic heading off by tens of degrees. The last field is 1 once the compass is calibrated, 0 before. The fields are all empty when the tilt sensor has no current reading. A `$PSPNATT` rate keeps the tilt sensor running when tilt compensation is turned off, for example on a vehicle where the position must stay at the antenna; roll, pitch and the magnetic heading are then reported, but not the heading.
- `$PSPNCOR` reports `$PSPNCOR,None,,0` when no correction source is active. The source names are those of the [correction source status](configure_with_cli.md#getting-correction-source-status) settings.
- `$PSPNSYS` mode is the `setState` value (0 = Rover, 1 = Base, 3 = Base Caster, 5 = Web Config, -1 = another state). The logging state is the `loggingState` value. The system state is an internal number for troubleshooting and may change between firmware versions.
- Fields may be added to the end of a sentence in later firmware, so read fields by position and ignore any extras.
- No system messages are sent while the TCP server is in NTRIP Caster mode: its clients receive only RTCM.
