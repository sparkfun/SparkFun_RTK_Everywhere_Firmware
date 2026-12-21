# Updating ESP32 Firmware

<!--
Compatibility Icons
====================================================================================

:material-radiobox-marked:{ .support-full title="Feature Supported" }
:material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
:material-radiobox-blank:{ .support-none title="Feature Not Supported" }
-->

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
- TX2: :material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }

</div>

The ESP32 firmware is the main firmware in all RTK devices. The firmware version number is displayed in a variety of places:

- Power On (if a display is supported)
- Serial Config Menu
- WiFi Config

<figure markdown>
![RTK Express with firmware v3.0](./img/Displays/SparkFun%20RTK%20Boot%20Screen%20Version%20Number.png)
<figcaption markdown>
RTK Express with firmware v3.0
</figcaption>
</figure>

During power-on, on devices that have a display, the firmware version will be shown.

<figure markdown>
![Main Menu showing RTK Everywhere Firmware v3.6](./img/Terminal/SparkFun RTK Everywhere - Main Menu.png)
<figcaption markdown>
Main Menu showing RTK Everywhere Firmware v3.6
</figcaption>
</figure>

The firmware is displayed when the main menu is opened over a serial connection.

<figure markdown>
![WiFi Config page showing device firmware v2.7](./img/WiFi Config/SparkFun%20RTK%20WiFi%20Config%20Screen%20Version%20Number.png)
<figcaption markdown>
WiFi Config page showing device firmware v2.7 and ZED-F9P firmware HPG 1.32
</figcaption>
</figure>

The firmware is shown at the top of the WiFi config page.

From time to time SparkFun will release new firmware for the RTK product line to add and improve functionality. For most users, firmware can be upgraded over WiFi using the OTA method.

- [OTA Method](#updating-firmware-over-the-air): Connect over WiFi to SparkFun to download the latest firmware *over-the-air*. This can be done from the serial menu, from Web Config, or over the command line interface. Requires a local WiFi network with internet access.
- [Local Update Method](configure_with_cli.md#local-firmware-update): A phone app serves the firmware files to the device over the device's own WiFi access point. No internet access is needed, and any version can be installed.
- [GUI Method](#updating-firmware-using-the-uploader-gui): Use the [Windows, Linux, MacOS or Python GUI](https://github.com/sparkfun/SparkFun_RTK_Firmware_Uploader) and a USB cable. (The Python package has been tested on Raspberry Pi)
- [SD Method](#updating-firmware-from-the-sd-card): Load the firmware on an SD card, then use a serial terminal with the *Firmware Update* menu
- [CLI Method](#updating-firmware-from-cli): Use esptool over a USB cable

The OTA method is generally recommended. For more information see [here](#updating-firmware-over-the-air).

Remember, all SparkFun RTK devices are open source hardware meaning you have total access to the [firmware](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware) and [hardware](https://github.com/sparkfun/SparkFun_RTK_Facet). Be sure to check out each repo for the latest firmware and hardware information.

## Updating Firmware Over-The-Air

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- TX2: :material-radiobox-marked:{ .support-full title="Feature Supported" }

</div>

<figure markdown>
![Updating Firmware from WiFi config page](./img/WiFi Config/SparkFun RTK Everywhere - Firmware Update System Menu.gif)
<figcaption markdown>
Updating the firmware via WiFi config page
</figcaption>
</figure>

<figure markdown>
![Updating the firmware via Firmware serial menu](./img/Terminal/SparkFun RTK Everywhere - Firmware Update Menu.png)
<figcaption markdown>
Updating the firmware via Firmware serial menu
</figcaption>
</figure>

Firmware can be updated from the **Firmware Update** section of the [Web Config](configure_with_browser.md) page, from the [Firmware Update menu](menu_firmware.md) of the serial interface, or over the [command line interface](configure_with_cli.md#firmware-updates-over-the-internet). This makes checking and upgrading a unit very easy.

An over-the-air update is not limited to the ESP32. Every [subsystem](firmware_update.md#updating-over-wifi) the device can update over WiFi - the GNSS receiver, the LoRa radio and the tilt sensor, depending on the product - is updated in the same pass, with the ESP32 last. The device restarts when the update is complete, and the settings are kept.

In Web Config, press **Check for Updates**. The page reports *Firmware is up to date* or *New update available!*, and lists the version of each subsystem. Pressing **Begin Update(s)** starts the update and shows a progress bar for each subsystem in turn.

Additionally, users may opt to check for Beta firmware with the *Allow Beta Firmware* option. This is the latest firmware that may have new features and is meant for testing. Beta firmware is not recommended for units deployed into the field as it may not be stable. Changing the option discards the result of the previous check, so the next check runs again with the new choice. A unit running released firmware can move to a release candidate, and back again.

Automatic release firmware update is supported over WiFi. Enabling this feature is done using the serial firmware menu. The polling period is specified in minutes and defaults to once a day. The automatic firmware update only checks for and installs the current SparkFun released firmware versions over top of any:

- Older released versions (continual upgrade)
- Beta firmware versions (newer or older, restore to released version)
- Locally built versions (newer or older, restore to released version)

An over-the-air update will not install firmware that is older than what the device is running. To move a device to an older version, use the [local firmware update](configure_with_cli.md#local-firmware-update) or one of the direct methods below.

If the device cannot reach WiFi, the check reports *No internet*. If WiFi connects but the firmware server cannot be reached, it reports *No Server* (*Network or Server not available* in Web Config). *WiFi list is empty* means no WiFi network has been entered in the [WiFi menu](menu_wifi.md).

## Updating Firmware Using The Uploader GUI

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- TX2: :material-radiobox-marked:{ .support-full title="Feature Supported" }

</div>

<figure markdown>
![RTK Firmware GUI](./img/RTK_Uploader_Windows.png)
<figcaption markdown>
RTK Firmware GUI
</figcaption>
</figure>

This GUI makes it easy to point and click your way through a firmware update. There are versions for Windows, Linux, MacOS and a Python package installer.

The latest GUI release can be downloaded [here](https://github.com/sparkfun/SparkFun_RTK_Firmware_Uploader/releases).

Download the latest RTK firmware binary file located on the [releases page](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/releases) or from the [binaries repo](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries).

**To Use**

- Attach the RTK device to your computer using a USB cable.
- Turn the RTK device on.
- On Windows, open the Device Manager to confirm which COM port the device is operating on. On other platforms, check ```/dev```.

	<figure markdown>
	![Device Manager showing USB-Serial CH340 port on COM27](./img/Serial/SparkFun%20RTK%20Firmware%20Uploader%20COM%20Port.jpg)
	<figcaption markdown>
	Device Manager showing 'USB-Serial CH340' port on COM27
	</figcaption>
	</figure>

- Get the latest binary file located on the [releases page](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/releases) or from the [binaries repo](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries).
- Run *RTKUploader.exe* (it takes a few seconds to start)
- Click *Browse* and select the binary file to upload
- Select the COM port previously seen in the Device Manager
- Click *Upload Firmware*

Once complete, the device will reset and power down.

If your RTK 'freezes' after the update, press ```Reset ESP32``` to get it going again.

## Updating Firmware From the SD Card

<!--
Compatibility Icons
====================================================================================

:material-radiobox-marked:{ .support-full title="Feature Supported" }
:material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
:material-radiobox-blank:{ .support-none title="Feature Not Supported" }
-->

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- TX2: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }

</div>

On devices that support it, the firmware can be loaded from an SD card.

<figure markdown>
![Firmware update menu](./img/Terminal/SparkFun_RTK_Firmware_Update-ProgressBar.jpg)
<figcaption markdown>
Firmware update taking place
</figcaption>
</figure>

Download the latest binary file located on the [releases page](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/releases) or from the [binaries repo](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries).

The firmware update menu will only display files that have the `RTK_Everywhere_Firmware*.bin` file name format so don't change the file names once loaded onto the SD card. They are listed as numbered *Load SD file* options. Select the firmware you'd like to load and the system will proceed to load the new firmware, then reboot.

!!! note
	The firmware is called `RTK_Everywhere_Firmware_vX_Y.bin` even though there are various RTK products (EVK, Facet mosaic, Postcard, Torch, TX2). We united the different platforms into one. The [RTK Everywhere Firmware](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware) runs on all of them.

A file can be copied to the microSD card with a card reader, or over WiFi with the [File Manager](configure_with_browser.md#file-manager) in Web Config.

### Force Firmware Loading

In the rare event that a unit is not staying on long enough for new firmware to be loaded into a COM port, the firmware has an override function. If a file named `RTK_Everywhere_Firmware_Force.bin` is detected on the SD card at boot that file will be used to overwrite the current firmware, and then be deleted. This update path is generally not recommended. Use the [GUI](#updating-firmware-using-the-uploader-gui) or [OTA](#updating-firmware-over-the-air) methods as the first resort.

## Updating Firmware From WiFi

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Facet mosaic: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Postcard: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Torch: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- TX2: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }

</div>

!!! note
	The *Upload BIN* button has been removed from Web Config. A binary file can no longer be sent to the device from the configuration page.

To load a binary file onto a device, use one of these instead:

- [Updating Firmware Over-The-Air](#updating-firmware-over-the-air), which downloads the firmware itself.
- The [local firmware update](configure_with_cli.md#local-firmware-update), where a phone app serves the file to the device over the device's own access point. Any version can be installed, newer or older.
- On devices with a microSD card, copy the file to the card - with a card reader, or over WiFi with the [File Manager](configure_with_browser.md#file-manager) - and load it from the [Firmware Update menu](menu_firmware.md). See [Updating Firmware From the SD Card](#updating-firmware-from-the-sd-card).
- Over a USB cable with the [Uploader GUI](#updating-firmware-using-the-uploader-gui).

## Updating Firmware From CLI

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- TX2: :material-radiobox-marked:{ .support-full title="Feature Supported" }

</div>

The command-line interface is also available. The firmware images are in the `soc/esp32` folder of the [RTK Everywhere Firmware Binaries](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries) repo, named `RTK_Everywhere_Firmware_vX_Y.bin`.

!!! note
	The binaries repo no longer carries `esptool.exe`, `batch_program.bat`, or the three supporting images (bootloader, partitions and app0) that a full erase-and-program needs. The commands below write all four images and are kept for reference; the [Uploader GUI](#updating-firmware-using-the-uploader-gui) is the supported way to program a device over USB.

### Windows

Connect a USB A to C cable from your computer to the ESP32 port on the RTK device. Turn the unit on. Now identify the COM port the RTK enumerated at. The easiest way to do this is to open the Device Manager:

<figure markdown>
![CH340 is on COM6 as shown in Device Manager](./img/Serial/RTK_Surveyor_-_Firmware_Update_COM_Port.jpg)
<figcaption markdown>
CH340 is on COM6 as shown in Device Manager
</figcaption>
</figure>

!!! tip
	If the COM port is not showing be sure the unit is turned **On**. If an unknown device is appearing, you’ll need to [install drivers for the CH340](https://learn.sparkfun.com/tutorials/how-to-install-ch340-drivers/all). Once you know the COM port, open a command prompt (Windows button + r then type ‘cmd’).

<figure markdown>
![batch_program.bat running esptool](./img/Terminal/SparkFun%20RTK%20Firmware%20Update%20CLI.png)
<figcaption markdown>
batch_program.bat running esptool
</figcaption>
</figure>

Once the correct COM is identified, run 'batch_program.bat' along with the binary file name and COM port. For example *batch_program.bat RTK_Surveyor_Firmware_v2_0.bin COM6*. COM6 should be replaced by the COM port you identified earlier.

The batch file runs the following commands:

```
esptool.exe --chip esp32 --port COM6 --baud 921600 --before default_reset --after hard_reset write_flash -z --flash_mode dio --flash_freq 80m --flash_size detect 0x1000 ./bin/RTK_Surveyor.ino.bootloader.bin 0x8000 ./bin/RTK_Surveyor_Partitions_16MB.bin 0xe000 ./bin/boot_app0.bin 0x10000 ./RTK_Surveyor_Firmware_vxx.bin
```

Where *COM6* is replaced with the COM port that the RTK product enumerated at and *RTK_Surveyor_Firmware_vxx.bin* is the firmware you would like to load.

!!! note
	Some users have reported the 921600bps baud rate does not work. Decrease this to 115200 as needed.

Upon completion, your RTK device will reset and power down.

### macOS / Linux

Get [esptool.py](https://github.com/espressif/esptool). Connect a USB A to C cable from your computer to the ESP32 port on the RTK device. Turn the unit on. Now identify the COM port the RTK enumerated at.

!!! tip
	If the COM port is not showing be sure the unit is turned **On**. If an unknown device is appearing, you’ll need to [install drivers for the CH340](https://learn.sparkfun.com/tutorials/how-to-install-ch340-drivers/all). Once you know the COM port, run the following command:

```
py esptool.py --chip esp32 --port /dev/ttyUSB0 --baud 921600 --before default_reset --after hard_reset write_flash -z --flash_mode dio --flash_freq 80m --flash_size detect 0x1000 ./bin/RTK_Surveyor.ino.bootloader.bin 0x8000 ./bin/RTK_Surveyor_Partitions_16MB.bin 0xe000 ./bin/boot_app0.bin 0x10000 ./RTK_Surveyor_Firmware_vxx.bin
```

Where */dev/ttyUSB0* is replaced with the port that the RTK product enumerated at and *RTK_Surveyor_Firmware_vxx.bin* is the firmware you would like to load.

!!! note
	Some users have reported the 921600bps baud rate does not work. Decrease this to 115200 as needed.

Upon completion, your RTK device will reset.
