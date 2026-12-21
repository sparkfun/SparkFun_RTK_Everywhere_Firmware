# Firmware Update Menu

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
![Firmware update menu](./img/Terminal/SparkFun RTK Everywhere - Firmware Update Menu.png)
<figcaption markdown>
Firmware Update menu
</figcaption>
</figure>

<figure markdown>
![RTK EVK Web Config - Firmware Update](./img/WiFi Config/SparkFun RTK Web Config - Firmware Update.png)
<figcaption markdown>
The RTK EVK Web Config page - firmware update
</figcaption>
</figure>

From time to time SparkFun will release new firmware for the RTK product line to add and improve functionality. For most users, firmware is upgraded over WiFi from this menu. On the RTK EVK, updates over Ethernet are also possible.

The menu updates every [subsystem](firmware_update.md#updating-over-wifi) the device can update over WiFi: the ESP32, and depending on the product the GNSS receiver, the LoRa radio, and the tilt sensor. A WiFi network with internet access must be set in the [WiFi menu](menu_wifi.md) first.

## Menu Options

The top of the menu shows the current ESP32 firmware version, and after a check, the subsystems that have new firmware.

A released version is shown with a `v`, for example `v3.6`. A release candidate or a locally built version is shown with a `d` and the build date, for example `d3.6-Dec 20 2026`.

- **a) Automatic firmware updates** - When enabled, the device checks for new firmware on its own and installs it. This is helpful for remote stations that cannot have manual intervention. Enabling it adds **i) Automatic firmware check minutes**, the number of minutes between checks (default 1440, once a day). Automatic updates only install the current SparkFun released firmware, over the top of any:

	- Older released version (continual upgrade)
	- Release candidate version (newer or older, restored to the released version)
	- Locally built version (newer or older, restored to the released version)

- **c) Check for product firmware updates** - Requests a check. The check runs once the menus are closed, and the result is reported over the serial connection. Firmware that is newer than what is installed is offered; the device will not move to an older version.
- **d) Enable developer options** - Shows the developer options listed below.
- **P) Update to latest product specific firmware** - Installs the current released firmware for every subsystem, without checking first. If everything is already up to date, the process exits.
- **q) Cancel check and update requests** - Clears any pending check or update.
- **u) Run system update** - Installs the firmware found by the last check. Once a check has found new firmware, this option reports how many subsystems will be updated, for example `u) Run 2 system updates`.
- **Load SD file** - Any `RTK_Everywhere_Firmware_vX_Y.bin` files found on the microSD card are listed as numbered options (`1`, `2`, and so on). Selecting one loads it onto the ESP32. See [Updating Firmware From the SD Card](firmware_update_esp32.md#updating-firmware-from-the-sd-card).

The device restarts when an update is complete. Settings are kept.

## Developer Options

Option **d** shows a second set of options, meant for testing. They are not needed for normal updates.

- **C) Check for newer firmware for all subsystems** - Checks for the latest version of every subsystem, rather than the version this product is released with.
- **D) Firmware debugging** - Prints the steps of the check and update. Adds **V) Verbose firmware debugging**.
- **E) ESP32**, **G) GNSS**, **I) IMU**, **L) LoRa** - Cycles the update choice for that subsystem: update to the product release, skip the update, check the version and select the latest version, use the release candidate, or always update. The choice is kept through a restart.
- **F) Force updates to all subsystems** - Installs firmware on every subsystem whether or not it is newer.
- **S) Change Firmware CSV URL** - The address of the list of available firmware. The default points at the [binaries repository](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries). Changing it lets a developer serve the list and the images from their own server.
- **T) Display file length and CRC32 for a file** - Reports the size and CRC of a file on the server, for building a firmware list.

## Release Candidate Firmware

Release candidate (beta) firmware is the latest firmware, which may have new features and is meant for testing. It is not recommended for units deployed in the field. Release candidates are offered when *Allow Beta Firmware* is turned on in [Web Config](configure_with_browser.md), or when `$SPSET,enableRcFirmware,1` has been sent over the [command line interface](configure_with_cli.md#install-new-firmware). A unit running released firmware can move to a release candidate, and back again.

For the other ways to update, including when the device has no internet access, see [Updating RTK Device Firmware](firmware_update.md).
