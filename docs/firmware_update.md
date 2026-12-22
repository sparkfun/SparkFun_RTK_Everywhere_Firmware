# Updating Firmware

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

<a id="firmware-updates"></a>
A device runs firmware on more than one chip. Each of these is called a *subsystem*:

- System-On-a-Chip (SOC) - the Espressif ESP32 that runs the RTK Everywhere Firmware
- GNSS - the GNSS receiver (LG290P, mosaic-X5, UM980, ZED-F9P or ZED-X20P)
- IMU - the tilt sensor (IM19), on devices with tilt compensation
- LoRa - the LoRa radio (STM32WL), on devices with LoRa

## Updating Over WiFi

The easiest way to update is over WiFi, from Web Config. The device downloads the firmware itself; no computer, cable, or vendor software is needed, and settings are kept.

<figure markdown>
![Checking for and installing firmware updates in Web Config](<./img/WiFi Config/SparkFun RTK Web Config Firmware Update.gif>)
<figcaption markdown>
Checking for and installing updates in Web Config on an RTK Torch
</figcaption>
</figure>

1. Add a WiFi network with internet access in the [WiFi menu](menu_wifi.md), or in the **WiFi Configuration** section of Web Config.
2. Open [Web Config](configure_with_browser.md) and expand **System Configuration**.
3. Press **Check for Updates**. The device connects to the internet and lists each subsystem that has newer firmware, with the version it will update from and to.
4. Press **Begin Updates**. The subsystems are updated one at a time, with the ESP32 last. Each subsystem has its own progress bar showing the percent complete and the time left.
5. When every subsystem is done, the device restarts on the new firmware.

Keep the device powered until it restarts.

**Allow Beta Firmware** includes beta firmware in the check. Beta firmware has the newest features but may not be stable, so it isn't recommended for field work. Changing the option discards the result of the previous check, so the next check runs again with the new choice. A device running released firmware can move to beta firmware, and back again.

**Enable Automatic Firmware Updates** has the device check periodically (once a day by default, set in minutes in the [Firmware Update menu](menu_firmware.md)) and install the current released firmware automatically. It replaces older released firmware, and also any beta or locally built firmware, newer or older.

If the check fails, it reports why:

- *WiFi list is empty*: no WiFi network has been entered.
- *WiFi network not found*: none of the entered networks was found. Check the SSID, and that the network is 2.4GHz: the device does not support 5GHz WiFi.
- *Could not join the WiFi network*: a network was found but the device could not join it, usually because of a wrong password.
- *Could not reach the internet*: the device joined the network but could not reach the internet.
- *Firmware server not available*: the internet works but the firmware server did not answer. Try again later.

The same update can be started without Web Config:

- The [Firmware Update menu](menu_firmware.md) of the serial interface: `c` to check, then `u` to install.
- The [command line interface](configure_with_cli.md#firmware-updates-over-the-internet): `$SPEXE,CHECKFIRMWARE` and `$SPEXE,UPDATEFIRMWARE`.

These subsystems can be updated over WiFi:

| Product | ESP32 | GNSS receiver | LoRa | Tilt sensor |
|---|---|---|---|---|
| RTK EVK | Yes | No (ZED-F9P, see [u-blox](firmware_update_ublox.md)) | - | - |
| RTK Facet mosaic | Yes | Yes (mosaic-X5) | - | - |
| RTK Postcard | Yes | Yes (LG290P) | - | - |
| RTK Torch | Yes | No (UM980, see [UM980](firmware_update_um980.md)) | Yes (STM32WL) | Yes (IM19) |

The GNSS receivers of the RTK EVK and RTK Torch are updated with a [wired update](#wired-update).

An update over WiFi only installs firmware that is newer than what is on the device. To install an older version, use a [wired update](#wired-update) or the [local firmware update](configure_with_cli.md#local-firmware-update).

## Updating Without Internet Access

A phone app can update any subsystem without the device having internet access: the app downloads the files, the device starts its own WiFi access point, and the app serves the files to it. Any version can be installed, newer or older. See [Local Firmware Update](configure_with_cli.md#local-firmware-update).

## Wired Update

<a id="updating-directly"></a>

Each subsystem can also be programmed over a USB cable, with a computer and the vendor's tool. This is the recovery path when an update over WiFi fails, and the only path for the GNSS receivers that can't be updated over WiFi.

### Main System Firmware Updates

The ESP32 on every device: [Updating ESP32 Firmware](firmware_update_esp32.md).

### GNSS Receiver Firmware Updates

- [LG290P](firmware_update_lg290p.md) - RTK Postcard
- [mosaic-X5](firmware_update_mosaicX5.md) - RTK Facet mosaic
- [UM980](firmware_update_um980.md) - RTK Torch
- [ZED-F9P](firmware_update_ublox.md) - RTK EVK

### IMU Firmware Updates

The tilt sensor of the RTK Torch is updated [over WiFi](#updating-over-wifi), or with the [local firmware update](configure_with_cli.md#local-firmware-update).

### LoRa Firmware Updates

The LoRa radio of the RTK Torch is updated [over WiFi](#updating-over-wifi), or over USB with STM32CubeProgrammer: [Updating STM32 Firmware](firmware_update_stm32.md).

### Updates by Product

<a id="rtk-evk"></a><a id="rtk-facet-mosaic"></a><a id="rtk-postcard"></a><a id="rtk-torch"></a>

| Product | Wired updates |
|---|---|
| RTK EVK | [ESP32](firmware_update_esp32.md), [ZED-F9P](firmware_update_ublox.md) |
| RTK Facet mosaic | [ESP32](firmware_update_esp32.md), [mosaic-X5](firmware_update_mosaicX5.md) |
| RTK Postcard | [ESP32](firmware_update_esp32.md), [LG290P](firmware_update_lg290p.md) |
| RTK Torch | [ESP32](firmware_update_esp32.md), [UM980](firmware_update_um980.md), [STM32 LoRa](firmware_update_stm32.md) |

## Over-The-Air (OTA) Firmware Updates

This section is for advanced users and for customers who manage a fleet of devices. An update over WiFi or Ethernet reads a configuration file that lists the firmware for every product and subsystem, selects the files that match the product (model), and installs them.

### Configuration File Fields

The following fields exist in the RTK-Everywhere-Variants.csv file:

- model - Specifies the product for the firmware update
- subsystem - Specifies the subsystem for the firmware update
- chip - Specifies the chip for the firmware update
- version_major - Major version number associated with this file
- version_minor - Minor version number associated with this file
- version_patch - Patch number associated with this file
- version_revision - Revision number associated with this file
- release_candidate - 0 (Not an RC build), 1 (Is an RC build)
- file_name - file name on SparkFun's GitHub site or full path and file name on a customer's site
- file_bytes - Size of the file in bytes, verified during firmware update
- file_crc32 - CRC32 compute over the entire file, verified during firmware update

Model (Product) field values:

- `*` - Wildcard to match all systems
- `EVK`
- `Facet X5`
- `Torch`
- `Postcard`
- `TX2`
- `FP`
- `FPL`
- `FPL-T`
- `FPM`
- `FPM-T`
- `FPX`
- `FPX-T`

Subsystem field values:

- `SOC`
- `GNSS`
- `IMU`
- `LORA`

Chip field values:

- `ESP32`
- `IM19`
- `LG290P`
- `Mosaic-X5`
- `STM32WL`
- `UM980`
- `ZED-F9P`
- `ZED-X20P`

The File_CRC32 program in the Firmware/Tools subdirectory of the [source repository](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/tree/main/Firmware/Tools) displays the file size and CRC for the specified file.  These are the last two values on each of the lines in the .CSV file.

### Firmware Update Menu

Each of the requests below determine how the system processes the data
within the
[configuration file](https://raw.githubusercontent.com/sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries/main/RTK-Everywhere-Variants.csv)
when multiple entries specify the same model, subsystem and chip.

#### Requests

1. **Product release** - Use the first file found for the specified product, subsystem and chip
2. **Skip update** - No firmware update done for the specified subsystem on the specified product
3. **Check version** - Use the last (non-RC) entry found for the specified product, subsystem and chip
4. **Use RC version** - Use the release candidate (RC) entry for the specified product, subsystem and chip; if none is listed then use the last (non-RC) entry found for the specified product, subsystem and chip
5. **Always update** - Use the last (non-RC) entry found for the specified product, subsystem and chip

#### Firmware Menu Shortcuts

- **`c`) Check for product firmware updates** - Updates any subsystem that is below the current product release, uses first entry found and version number comparisons to eliminate duplicate firmware loads
- **`P`) Update to latest product specific firmware** - Always updates all firmware, skipping version checks, for the product subsystems even if the same firmware is already loaded

#### Developer Specific Option Shortcuts

- **`C`) Check for newer firmware for all subsystems** - Uses the last entry found with version number comparisons for all subsystems on the specified product
- **`F`) Force updates** - Uses the last entry found for all subsystems on the specified product, updates all subsystems skipping version checks

### Customer Configuration - Restricting OTA Firmware Updates

Customers may have the need to use specific firmware versions for an entire project to ensure consistent results across all project devices.  Example: Project ABC utilizes some FPL-T and FPX-T products but the firmware needs to be frozen for the length of the project to ensure consistent results.

To support this, customers may make a copy of the [configuration file](https://raw.githubusercontent.com/sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries/main/RTK-Everywhere-Variants.csv) and place it on their own web server renaming it as needed.  The 'S' command under the firmware developer options specifies the link to this file. Note that http or https may be used with the CSV path specified with the 'S' command or with the file name path specified in the CSV file.

Customers should replace the original contents of the configuration file with just the lines that they need to support their devices.  For the example above, each of the devices should be configured with the 'S' command to point to

```
http://your.company/project-directory/ABC.csv
```

which contains lines similar to the following:

```
*,SOC,ESP32,3,4,0,0,0,RTK_Everywhere_Firmware_v3_4.bin,3347248,0x1beb293e
*,GNSS,LG290P,2,1,0,0,0,LG290P03AANR02A01S.pkg,2688712,0xb852abe9
*,GNSS,ZED-X20P,2,10,0,0,0,UBX_20_HPG_210_ZED_X20P-01B.512369040097ce18fd3475e71e7c627f.bin,1161860,0x87d9de3f
*,IMU,IM19,11,4,1,0,0,20260522185649_VH2_B2.2_A11.4.1_131b44ecee0bdad5670c7.enc,260128,0x30ad8ea6
*,LoRa,STM32WL,3,0,1,0,0,SparkPNT_LoRa_3.0.1.bin,81424,0xaa992f57
```

The FPL-T contains the following subsystems and chips:

- SOC, ESP32
- GNSS, LG290P
- IMU, IM19
- LoRa, STM32WL

The FPX-T contains the following subsystems and chips:

- SOC, ESP32
- GNSS, ZED-X20P
- IMU, IM19
- LoRa, STM32WL

The file_name, file_bytes and file_crc32 fields contain the data describing the file.  By default, the file is found in the subdirectories of the SparkFun [binary repository](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries).  Customers may replace the file name with a full path and file name such as:

```
https://your.company/project-directory/subsystem/chip/firmware_file.extension
```

## Building the Firmware

These products use open source firmware for the ESP32 (SOC).  [Contributions](contribute.md) to the source and documentation are welcome.

Starting points:

- [Source repository](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware)
- [Binary repository](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries)
- [Compiling the firmware](firmware_compile.md)
