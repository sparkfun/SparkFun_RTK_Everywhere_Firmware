# Configure RTK Operation Menu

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
![RTK Operation Menu on an RTK Torch](<./img/Terminal/SparkFun RTK Everywhere - RTK Operation Menu.png>)
<figcaption markdown>
RTK Operation Menu on an RTK Torch
</figcaption>
</figure>

From the System Menu, pressing 'o' will enter the RTK Operation Menu. These settings tune buffers, timing and the placement of tasks on the ESP32's two cores. The defaults suit normal use; change them only when tracking down a data flow problem.

- 1 - Show the number of resets on the display at boot.
- 2 - The time, in milliseconds, without new data before the GNSS serial port reports the received data as available.
- 3 - The size, in bytes, of the buffer that holds GNSS data until it is sent to Bluetooth, TCP, the SD card and other consumers. Changing it restarts the device.
- 4 - The number of bytes in the GNSS UART receive FIFO that triggers an interrupt (up to about 128).
- 6 - The SPI clock frequency used for the microSD card, in MHz. 16 MHz by default.
- 7 - The Bluetooth SPP receive buffer size, in bytes.
- 8 - The Bluetooth SPP transmit buffer size, in bytes.
- 9 - The GNSS UART receive buffer size, in bytes. Changing it restarts the device.
- 10 - Detect the tilt sensor again and restart. Useful after a GNSS board is swapped for one with a tilt sensor.
- **Interrupts (30-32)** - The core (0 or 1) that the Bluetooth, GNSS UART and I2C interrupts run on. Only the GNSS UART core can be changed here: the Bluetooth option is not yet implemented, and the I2C core is needed before the settings are loaded.
- **Tasks (50-55)** - The core and priority of the Bluetooth read task, the GNSS data handler task and the GNSS read task. Priorities run from 0 (lowest) to 3 (highest).

