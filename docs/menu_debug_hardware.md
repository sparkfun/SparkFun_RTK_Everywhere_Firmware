# Hardware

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

The debug menus are meant for debugging and development, and not for regular configuration. The unit will not be damaged if these settings are modified, but support is limited. Most options turn on extra messages printed to the serial console.

<figure markdown>
![Hardware Debug Menu](./img/Terminal/SparkFun RTK Everywhere - System Menu Hardware Debug.png)
<figcaption markdown>
Hardware Debug Menu on an RTK Torch
</figcaption>
</figure>

From the System Menu, pressing 'h' will enter the Hardware Debug Menu. This menu controls various advanced settings, mostly used to enable the printing of verbose debugging messages.

- 1 - Turn on/off the regular battery status message over serial config.
- 3 - Turn on/off messages each time the real-time clock is resynchronized to GNSS time.
- 4 - Turn on/off the debug messages associated with log files, including the parsing results of NMEA and other messages.
- 5 - Turn on/off the regular logging size status message over serial config.
- 7 - Print the SD and UART buffer sizes, and the movement of bytes through the GNSS circular buffer to its consumers, including the SD logging buffer.
- 9 - Turn on/off verbose GNSS library messages.
- 10 - Turn on/off debug messages associated with the incoming correction sources.
- 11 - Turn on/off debug messages associated with the set up of the Tilt/IMU sensor.
- 12 - Turn on/off debug messages when NMEA messages are modified with Tilt information.
- 13 - Used for upgrading the GNSS receiver. The wording depends on the receiver: *UM980 direct connect for firmware upgrade*, *LG290P reset for firmware update*, or *GNSS direct connect for firmware update*. See [Updating RTK Device Firmware](firmware_update.md).
- 14 - Enable/disable the use of PSRAM.
- 15 - Turn on/off debug messages when the ESP-NOW radio is active.
- 16 - Turn on/off debug messages when the LoRa radio is active.
- 17 - Connect directly to the LoRa radio so [STM32CubeProgrammer](firmware_update_stm32.md) can program it.
- 18 - Display how many bytes are being used by littleFS.
- 19 - Display verbose messages while the CLI is being used.
- 20 - Set the amount of time between each LIST message being sent over the UART.
- 21 - Set the amount of time required between button presses to signify a double-tap.
- 22 - Turn on/off debug messages during the GNSS is configuration process.
- 23 - Erase the GNSS configuration to force a re-configuration.
- 24 - The External Accessory protocol name used by iOS apps. See [EA Protocol Name](menu_radios.md#ea-protocol-name).
- 25 - Turn on/off debug messages about the RTCM buffers.
- 26 - Connect directly to the LoRa radio for receive testing.
- 27 - Put the LoRa radio into a dedicated transmit test.
- 28 - Connect directly to the tilt sensor so it can be programmed.
- 29 - Play the beeper sounds the device uses, on devices with a beeper.
- c - Print the hardware the firmware detected on this device.
- e - Format the littleFS file system.
- p - Print the product identification resistor values.
- r - Reset the device.

Options 17, 26 and 27 are shown on devices with a LoRa radio, 28 on devices with a tilt sensor, and 29 on devices with a beeper.

Options 13, 17, 26, 27 and 28 put the device in a direct connect (passthrough) mode, which survives a power cycle. To leave it, press the power (or mode) button, or send `~RTKEXIT~` from a terminal connected to the USB console port at the baud rate the mode prints. Either way the device leaves the mode and restarts.
