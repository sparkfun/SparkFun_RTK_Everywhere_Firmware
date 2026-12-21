# System Menu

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
![System Menu accessed over serial](./img/Terminal/SparkFun RTK Everywhere - System Menu.png)
<figcaption markdown>
System Menu accessed over serial
</figcaption>
</figure>

The System Menu shows a variety of system information including a full system check to verify what is and what is not online. For example, if an SD card is detected it will be shown as online. Not all RTK devices have all hardware options. For example, the RTK Torch does not have an SD slot so its status and configuration will not be shown.

This menu is helpful when reporting technical issues or requesting support as it displays helpful information about the current GNSS firmware version, and which parts of the unit are online.

## WiFi Interface

Because of the nature of these controls, the WiFi Config page shows different information than the Serial configuration.

<figure markdown>
![System Config Menu on WiFi Config Page](./img/WiFi Config/SparkFun%20RTK%20WiFi%20Config%20System.png)
<figcaption markdown>
System Config Menu on WiFi Config Page
</figcaption>
</figure>

## System Information

<figure markdown>
![System Menu Header Information](./img/Terminal/SparkFun RTK Everywhere - System Menu Header.png)
<figcaption markdown>
System Menu Header Information
</figcaption>
</figure>

The header of the system menu contains various system metrics.

In order of appearance:

- System Date/time
- Display status (if supported)
- Battery information (if supported)
- microSD status (if supported)
- Bluetooth MAC (ending) and radio status
- Network interfaces (Ethernet, WiFi, Cellular, Soft AP) with their status, addresses and MAC
- System Uptime
- NTRIP Client/Server status and uptime (if enabled)
- Parser statistics

The device mode is shown at the top of the menu, under *Mode Switch*.

## Mode Switch

<figure markdown>
![System Menu Options serial menu](./img/Terminal/SparkFun RTK Everywhere - System Menu Options.png)
<figcaption markdown>
System Menu Options serial menu
</figcaption>
</figure>

The current mode is shown at the top of the menu. The selected mode will be entered once the user exits the menu system. Only the modes the device supports are shown.

- Base <b><u>A</u></b>ssist - The device will start a fixed base at the position it is reporting now, without a survey-in. It waits for a fix first, then copies that position into the fixed base coordinates. The position is only as good as that fix, so this is meant for a rover that needs to hand corrections to another unit rather than for survey-grade work. Switching from Rover with an RTK Fix, or from a temporary base after its survey-in, gives the best result.
- <b><u>B</u></b>ase - The device will reconfigure for base mode. It will begin transmitting corrections over Bluetooth, WiFi (NTRIP Server, TCP, etc), or other (ESP-NOW, external radio if compatible, etc).
- Base<b><u>C</u></b>aster - The device will reconfigure for base caster mode. It will broadcast a WiFi access point, allow incoming NTRIP Client connections on port 2101. See [BaseCast Mode](menu_base.md#base-cast).
- <b><u>N</u></b>TP Server - On devices with Ethernet, the device will serve network time. See [NTP](menu_ntp.md).
- <b><u>R</u></b>over - This is the default mode. The device transmits its NMEA and other messages (if enabled) over Bluetooth. It can receive corrections over Bluetooth (or other transport methods such as NTRIP Client) to achieve RTK Fix.
- <b><u>W</u></b>eb Config - The device will shut down GNSS operations and serve a configuration web page over WiFi or ethernet.
- <b><u>S</u></b>hut Down - If supported, the device will immediately shut down.

The mode can also be changed without leaving the menu over the [command line interface](configure_with_cli.md#changing-modes), with `$SPSET,setState`.

## Settings

<figure markdown>
![System Menu Options serial menu](./img/Terminal/SparkFun RTK Everywhere - System Menu Options.png)
<figcaption markdown>
System Menu Options serial menu
</figcaption>
</figure>

- **a** - Automatically reboot the device after this number of minutes. Disabled by default. This can be helpful for an unattended station.
- **c** - On devices that support it, a device will continue to operate until the battery is exhausted. If desired, a timeout can be entered: If no charging is detected, the device will power off once this amount of time has expired. 0 to 10080 minutes (one week) is accepted.
- **d** - Enters the [Debug Software menu](menu_debug_software.md) that is for advanced users.
- **e** - Controls the printing of local characters (also known as 'echoing').
- **f** - On devices that support it, show any files on the microSD card (if present).
- **g** - On devices that support it, a beeper is used to indicate various system states (system power on/off, tilt compensation in use, etc). This can be disabled if desired.
- **h** - Enters the [Debug Hardware menu](menu_debug_hardware.md) that is for advanced users.
- **l** - Lists, dumps and CRC-checks the settings files held in the device's internal flash or on the microSD card. For advanced users.
- **n** - Enters the [Debug Network menu](menu_debug_network.md) that is for advanced users.
- **o** - Enters the [Configure RTK operation menu](menu_debug_rtk_operation.md) that is for advanced users.
- **p** - Enters the [Configure periodic print menu](menu_debug_periodic_print.md) that is for advanced users.
- **r** - Reset all settings to default including a factory reset of the GNSS receiver. This can be helpful if the unit has been configured into an unknown or problematic state. See [Factory Reset](menu_system.md#factory-reset).
- **u** - Change between metric and Imperial units. This only modifies the units shown on serial status messages and on the display (if available), it does not change NMEA output.
- **z** - A local timezone in hours, minutes and seconds may be set by pressing 'z'. The timezone values change the RTC clock setting and the file system's timestamps for new files.
- **~** - If desired, the external button(s) can be disabled to prevent accidental mode changes.

The Bluetooth protocol, the accessory time offset, and the clearing of Bluetooth pairings have moved to the [Radios menu](menu_radios.md#bluetooth-mode).

!!! note
	Bluetooth SPP cannot operate concurrently with ESP-NOW radio transmissions. Therefore, if you plan to use the ESP-NOW radio system to connect RTK products, the BLE protocol must be used to communicate over Bluetooth to data collectors. Alternatively, ESP-NOW works concurrently with WiFi so connecting to a data collector over WiFi can be used.

## Factory Reset

If a device gets into an unknown state it can be returned to default settings using the WiFi or Serial interfaces.

!!! note
	On devices that support an SD card, a factory reset can also be accomplished by editing the settings files. See [Force a Factory Reset](configure_with_settings_file.md#forcing-a-factory-reset) for more information. During a factory reset, log files and any other files on the SD card are *not* removed or modified.

<figure markdown>
![Issuing a factory reset](./img/Terminal/SparkFun RTK Everywhere - System Menu Factory Reset.png)
<figcaption markdown>
Issuing and confirming a Factory Reset
</figcaption>
</figure>

If a device gets into an unknown state it can be returned to default settings. Press 'r' then 'y' to confirm. Factory Default will erase any user settings and reset the internal receiver to stock settings. If SD is supported, any settings file and commonly used coordinate files on the SD card associated with the current profile will be removed.

A factory reset can also be started over the [command line interface](configure_with_cli.md#receiver-actions) with `$SPEXE,FACTORYRESET*76`. There is no confirmation step, and the device restarts when the reset is complete.

<figure markdown>
![Factory Default button](./img/WiFi Config/SparkFun%20RTK%20WiFi%20Factory%20Defaults.png)
<figcaption markdown>
Enabling and Starting a Factory Reset
</figcaption>
</figure>

Factory Defaults will erase any user settings and reset the internal receiver to stock settings. To prevent accidental reset the checkbox must first be checked before the button is pressed. Any logs on SD are maintained. Any settings file and commonly used coordinate files on the SD card associated with the current profile will be removed.
