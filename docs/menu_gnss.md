# GNSS Menu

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

The SparkFun RTK product line is immensely configurable. The RTK device will, by default, put the GNSS receiver into the most common configuration for rover/base RTK for use with most GIS applications.

The GNSS Configuration menu allows a user to change the report rate, dynamic model, and select which constellations should be used for fix calculations.

<figure markdown>

![GNSS menu on an RTK Torch](<./img/Terminal/SparkFun RTK Everywhere - GNSS Receiver.png>)
<figcaption markdown>
The GNSS menu on an RTK Torch. The entries differ by GNSS receiver.
</figcaption>
</figure>

## Measurement Frequency

Measurement Frequency can be set by either Hz or by seconds between measurements. Some users need many measurements per second; RTK devices support up to 20Hz with RTK enabled. Some users are doing very long static surveys that require many seconds between measurements; the GNSS receiver supports up to 65 seconds between readings.

The default rate depends on the GNSS receiver:

| Product | Receiver | Default rate |
|---|---|---|
| RTK EVK | ZED-F9P | 4Hz |
| RTK Facet mosaic | mosaic-X5 | 4Hz |
| RTK Postcard | LG290P | 2Hz |
| RTK Torch | UM980 | 2Hz, raised to 5Hz by tilt compensation |
| TX2 | LG290P | 2Hz |

!!! note
	When in **Base** mode, the measurement frequency is set to 1Hz. This is because RTK transmission does not benefit from faster updates, nor does logging of RAWX for PPP.

!!! note
	While [tilt compensation](menu_tilt.md) is enabled, the tilt sensor needs measurements at 5Hz or faster. A slower rate is refused, from the serial menu, Web Config and the [command line interface](configure_with_cli.md), with the message *Tilt compensation needs a GNSS measurement rate of 5Hz or faster*. Turn tilt compensation off to use a slower rate.

	On a device that has a tilt sensor, this also raises the rate at power on: an RTK Torch with tilt compensation enabled runs at 5Hz rather than the UM980's 2Hz default.

## Dynamic Model

The Dynamic Model tells the receiver what sort of motion to expect. The models, and the default, come from the GNSS receiver, so they differ between products:

| Receiver | Models | Default |
|---|---|---|
| ZED-F9P, ZED-X20P | Portable, Stationary, Pedestrian, Automotive, Sea, Airborne 1g, Airborne 2g, Airborne 4g, Wrist | Portable |
| UM980 | Survey, UAV, Automotive | Survey |
| LG290P | Normal, Dynamic, Mower, Agriculture | Normal |

It is recommended to leave the model at its default. For more information, please see the list of [reference documents](reference_documents.md) for your platform.

## Min SV Elevation and C/N0

<figure markdown>

![Elevation and C/N0](<./img/Terminal/SparkFun RTK Everywhere - GNSS Receiver.png>)
<figcaption markdown>
GNSS menu showing Minimum SV Elevation and C/N0
</figcaption>
</figure>

A minimum elevation is set in degrees. If a satellite is detected that is below this elevation, it will be *excluded* from any GNSS position calculation.

A minimum C/N0 (carrier-to-noise density) is set in dBHz. If a satellite is detected that is below this signal strength, it will be *excluded* from any GNSS position calculation. The setting accepts 0 to 60dBHz. The default comes from the GNSS receiver: **6dBHz** on the ZED-F9P and the mosaic-X5, and **10dBHz** on the UM980 and the LG290P.

The minimum elevation accepts 0 to 90 degrees and defaults to 10.

## Constellations Menu

<figure markdown>

![Enable or disable the constellations used for fixes](<./img/Terminal/SparkFun RTK Everywhere - GNSS Menu Constellations.png>)
<figcaption markdown>
Enable or disable the constellations used for fixes
</figcaption>
</figure>

The GNSS receiver is capable of tracking multiple channels across several constellations, each producing their own GNSS signals (ie, L1C/A, L1C, L2P, L2C, L5, E1, E5a, E5b, E6, B1I, B2I, B3I, B1C, B2a, B2b, etc). By default, all constellations are used. Some users may want to study, log, or monitor a subset. Disabling a constellation will cause the GNSS receiver to ignore those signals when calculating a location fix.

Which constellations the menu offers depends on the GNSS receiver:

| Receiver | Constellations |
|---|---|
| ZED-F9P, ZED-X20P | GPS, GLONASS, Galileo, BeiDou, QZSS, SBAS |
| mosaic-X5 | GPS, GLONASS, Galileo, BeiDou, QZSS, NavIC, SBAS |
| UM980 | GPS, GLONASS, Galileo, BeiDou, QZSS, and [Galileo E6 Corrections](#galileo-e6-corrections) |
| LG290P | GPS, GLONASS, Galileo, BeiDou, QZSS, NavIC, and the [PPP settings](#ppp-settings) |

SBAS (satellite-based augmentation system) is offered on the ZED and mosaic-X5 receivers only.

Constellations and signals the GNSS receiver does not support cannot be turned on; they are shown but selecting them has no effect. A factory reset enables every constellation the receiver supports.

### PPP Settings

On the RTK Postcard and the TX2, with LG290P firmware v2.01 or newer, the Constellations menu also carries the settings for the free [PPP correction services](correction_sources.md#galileo-has):

- **PPP Mode** - *HAS* (Galileo High Accuracy Service, the default), *B2B* (the BeiDou B2b service), *Auto* (the receiver chooses), or *Disabled*.
- **PPP Datum** - The reference frame the PPP position is reported in: *WGS84* (the default), *PPP Original*, or *CGCS2000*.
- **PPP Timeout** - Seconds without PPP corrections before the receiver falls back to a standalone position. The default is 120.
- **PPP Horizontal Convergence Accuracy** and **PPP Vertical Convergence Accuracy** - The accuracy, in meters, the solution must reach before the receiver reports a PPP fix. The defaults are 0.10m and 0.15m.

The remaining options appear only once PPP Mode is set to something other than Disabled.

### Galileo E6 Corrections

If supported by hardware, Galileo E6 corrections are enabled by default to support High Accuracy Service. They can be disabled if desired. For detailed information see [High Accuracy Service corrections](correction_sources.md#galileo-has).

## NTRIP Client

The SparkFun RTK Everywhere devices can obtain their correction data over a few different methods.

- Bluetooth - This is the most common. An app running on a tablet or phone has an NTRIP client built into it. Once the phone is connected over Bluetooth SPP, the RTCM is pushed from the phone to the RTK device. No NTRIP Client needs to be setup on the RTK device.
- WiFi - The rover uses WiFi to be an NTRIP Client and connect to an NTRIP Caster. WiFi and Bluetooth can run simultaneously. This is helpful in situations where a GIS software does not have an NTRIP Client; a cellular hotspot can be used to provide WiFi to the RTK device setup to use NTRIP Client an obtain RTK Fix, while Bluetooth is used to connect to the GIS software for data mapping and collection.

Once the NTRIP Client is enabled you will need a handful of credentials:

- Local WiFi SSID and password (WPA2)
- A casting service and port such as [RTK2Go](http://rtk2go.com/) or [Emlid](https://emlid.com/ntrip-caster/) (the port is almost always 2101)
- A mount point (required) and password (optional)

With these credentials set, the RTK device will attempt to connect to WiFi, then connect to your caster of choice, and then begin downloading the RTCM data over WiFi. We tried to make it as easy as possible. Every second a few hundred bytes, up to ~2k, will be downloaded from the mount point you've entered. Remember, the rover must be in WiFi range to connect in this mode.

Once the device connects to WiFi, it will attempt to connect to the user's chosen NTRIP Caster. If WiFi or the NTRIP connection fails, the rover will return to normal operation.

The Caster User Password and Mountpoint PW are shown as `********`. To see them, select **18) Show NTRIP Client passwords** (shown when the NTRIP Client is enabled). The passwords are printed once, and only when the menu is used over the USB serial port; over Bluetooth or a TCP connection, the menu replies `Passwords can only be shown over the USB serial port`.

## Multipath Mitigation

<!--
Compatibility Icons
====================================================================================

:material-radiobox-marked:{ .support-full title="Feature Supported" }
:material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
:material-radiobox-blank:{ .support-none title="Feature Not Supported" }
-->

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Facet mosaic: :material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
- Postcard: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Torch: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- TX2: :material-radiobox-marked:{ .support-full title="Feature Supported" }

</div>

<figure markdown>

![Menu for controlling Multipath Mitigation](<./img/Terminal/SparkFun RTK Everywhere - GNSS Multipath Mitigation.png>)
<figcaption markdown>
Menu for controlling Multipath Mitigation
</figcaption>
</figure>

On devices that support it, *Multipath Mitigation* can be enabled (default) or disabled. Multipath Mitigation allows the GNSS receiver to filter signals more rigorously, which aids accuracy in urban or high multipath environments, but may increase processing times in an open environment.

On the RTK Facet mosaic, the mosaic-X5 supports multipath mitigation. However, this cannot yet be configured through the RTK Everywhere. Instead it will be necessary to configure the X5 through its own internal web page and save the configuration to its internal memory.

## GNSS-Specific Configuration

Some receivers have settings that no other receiver has. Where they exist, option **16) GNSS-Specific Configuration** opens a submenu for them.

- **LG290P** (RTK Postcard, TX2) - *RTK Differential Age* (the oldest corrections, in seconds, the receiver will use), *RTK Differential Source Type* (Auto, Normal or Wide Lane) and *RTK Reliability Level* (Very relaxed to Very strict). The LG290P needs firmware newer than v1.05 for these; on older firmware the menu says so instead. See [Updating LG290P Firmware](firmware_update_lg290p.md).
- **UM980** (RTK Torch) - *Subtract geoidal separation from Fixed Base LLH coords*. Turn this on when the altitude of a fixed base is entered as a height above mean sea level rather than above the ellipsoid.

## Geoid Separation

The device reports two heights:

- **Height above the ellipsoid (HAE)** - The height above the ellipsoid, a smooth mathematical model of the earth.
- **Height above mean sea level (MSL)** - Also called the orthometric height, and the height used on most maps and survey marks.

The difference between them is the geoid separation (also called the geoid height or undulation) at your location: MSL = HAE - geoid separation. The separation is negative where the geoid is below the ellipsoid, as it is across the conterminous United States.

By default the GNSS receiver takes the separation from its own built-in global geoid model. That model is low resolution and can differ from a national high resolution model by a meter or more. For example, in Boulder, Colorado, the built-in model gives -20.72m and the NGS GEOID18 model gives -16.42m: the reported MSL height differs by 4.3m.

Option **17) Geoid separation** opens a menu with three ways to set your own separation:

- **1) Look up the exact value online** - Gets the exact value at the current position from the [NGS geoid service](https://geodesy.noaa.gov/GEOID/). Needs a WiFi network with internet access. The lookup runs once the menus are closed, and the result is printed.
- **2) Look up the value in the lookup table** - Gets the separation at the current position from a copy of the NGS GEOID18 model stored in the device. No internet connection is needed, and the result is immediate.
- **3) Enter a custom geoid separation** - The separation for your location in meters, from -200 to 200. Use this outside the US, with the value from your national geoid model.

Both lookups need a GNSS fix, save the value, and turn the custom separation on. **4) Disable the geoid separation** returns to the receiver's built-in model. The value is kept through power cycles until it is changed or disabled, and is part of the [profile](menu_userprofiles.md); a factory reset disables it.

The custom separation changes every MSL height the device reports, including the altitude and geoid separation fields of the NMEA GGA sentence. Heights above the ellipsoid don't change. The LG290P, mosaic-X5 and UM980 are given the value directly; the ZED-F9P and ZED-X20P have no such setting, so the RTK Everywhere firmware replaces the separation in the GGA and GNS sentences, and adjusts their altitude to match, as the NMEA passes through. Other outputs (UBX, RTCM, SBF) are not changed.

The separation can also be set and looked up over the [command line interface](configure_with_cli.md#geoid-separation).

### Lookup Table or Online?

| | Lookup table | Online |
|---|---|---|
| Model | GEOID18 | GEOID18, or GEOID12 in Alaska, Hawaii and the Pacific territories |
| Coverage | Conterminous US, Puerto Rico, US Virgin Islands | Also Alaska, Hawaii, Guam, the Northern Mariana Islands and American Samoa |
| Accuracy compared with the full model | Within 5cm for 99% of locations, typically a few millimeters. At most 25cm, in steep mountain terrain | Exact |
| Needs | A GNSS fix | A GNSS fix and a WiFi network with internet access |
| Time | Immediate | A few seconds, up to the WiFi connect timeout |

The lookup table holds GEOID18 every 5 arc-minutes (about 9km). The device interpolates between the 16 surrounding points. GEOID18 itself is published every 1 arc-minute: the difference between the two is largest where the geoid changes quickly, in high mountains.

### Things to Know

- **One place, one value** - The separation is a single value for the place where it was looked up. It doesn't follow the device as it moves. It changes by up to tens of centimeters over 10km (6 miles) in mountainous areas, and by much less on flat ground. Look it up again, or enter a new value, at each new site.
- **Position quality** - Any GNSS fix is good enough for a lookup. The geoid changes by millimeters over the few meters of a standalone fix.
- **Outside the US** - Both lookups report that the position is not covered. Enter the separation from your national geoid model by hand.
- **Edges of the lookup table** - The table is a rectangle from 24 to 58 degrees North and 60 to 130 degrees West, so it also returns values in southern Canada, northern Mexico and offshore. GEOID18 is fit to US survey marks: these values don't match the Canadian or Mexican height systems, and at sea they are less reliable. Use your national model there.
- **Reference frame** - GEOID18 converts NAD83(2011) ellipsoidal heights to NAVD88. A position in another frame (a PPP or other ITRF / WGS84 solution) gives an MSL height that differs from NAVD88 by the difference between the frames, about 1 to 2m in the conterminous US.
