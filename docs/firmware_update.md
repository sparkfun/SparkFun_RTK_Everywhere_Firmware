# Updating RTK Device Firmware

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

An RTK device runs firmware on more than one chip: the ESP32 that runs the RTK Everywhere Firmware, the GNSS receiver, and on some devices a LoRa radio and a tilt sensor. Each of these is called a *subsystem*.

## Updating Over WiFi

For most users, every subsystem that can be updated over WiFi should be updated that way. The device downloads the firmware itself; no computer, cable, or vendor software is needed. Start an update from any of these:

- The [Firmware Update menu](menu_firmware.md) of the serial interface: `c` to check, then `u` to install.
- The **Firmware Update** section of the [Web Config](configure_with_browser.md) page: **Check for Updates**, then **Begin Update(s)**.
- The [command line interface](configure_with_cli.md#firmware-updates-over-the-internet): `$SPEXE,CHECKFIRMWARE` and `$SPEXE,UPDATEFIRMWARE`.

A WiFi network with internet access must be configured first in the [WiFi menu](menu_wifi.md). The subsystems are updated one at a time, with the ESP32 last, and the device restarts when the update is complete. Settings are kept.

These subsystems can be updated over WiFi:

| Product | ESP32 | GNSS receiver | LoRa | Tilt sensor |
|---|---|---|---|---|
| RTK EVK | Yes | No (ZED-F9P, see [u-blox](firmware_update_ublox.md)) | - | - |
| RTK Facet mosaic | Yes | Yes (mosaic-X5) | - | - |
| RTK Postcard | Yes | Yes (LG290P) | - | - |
| RTK Torch | Yes | No (UM980, see [UM980](firmware_update_um980.md)) | Yes (STM32WL) | Yes (IM19) |
| TX2 | Yes | Yes (LG290P) | - | - |

An update over WiFi only installs firmware that is newer than what is on the device. To install an older version, use the direct methods below or the [local firmware update](configure_with_cli.md#local-firmware-update).

## Updating Without Internet Access

A phone app can update any subsystem without the device having internet access: the app downloads the files, the device starts its own WiFi access point, and the app serves the files to it. Any version can be installed, newer or older. See [Local Firmware Update](configure_with_cli.md#local-firmware-update).

## Updating Directly

Each subsystem can also be programmed directly, over USB and with the vendor's tool. This is the recovery path when an update over WiFi fails, and the only path for the receivers that cannot be updated over WiFi.

### RTK EVK

- [Updating ESP32 Firmware](./firmware_update_esp32.md)
- [Updating u-blox Firmware](./firmware_update_ublox.md)

### RTK Facet mosaic

- [Updating ESP32 Firmware](./firmware_update_esp32.md)
- [Updating mosaic-X5 Firmware](./firmware_update_mosaicX5.md)

### RTK Postcard

- [Updating ESP32 Firmware](./firmware_update_esp32.md)
- [Updating LG290P Firmware](./firmware_update_lg290p.md)

### RTK Torch

- [Updating ESP32 Firmware](./firmware_update_esp32.md)
- [Updating UM980 Firmware](./firmware_update_um980.md)
- [Updating STM32 Firmware](./firmware_update_stm32.md)

### TX2

- [Updating ESP32 Firmware](./firmware_update_esp32.md)
- [Updating LG290P Firmware](./firmware_update_lg290p.md)
