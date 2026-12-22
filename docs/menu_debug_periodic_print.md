# Configure Periodic Print Menu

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
![Periodic Print Menu on an RTK Torch](<./img/Terminal/SparkFun RTK Everywhere - Periodic Print Menu.png>)
<figcaption markdown>
Periodic Print Menu on an RTK Torch
</figcaption>
</figure>

From the System Menu, pressing 'p' will enter the Periodic Print Menu. Each option prints a status line or data summary at a regular interval, which helps to see where data stops moving or which state a part of the system is stuck in.

- **Hardware (1-10)** - Bluetooth received and transmitted data, the Ethernet IP address and state, data written to the SD log, the WiFi state, and GNSS data and byte counts.
- **20) Periodic print** - All of the periodic print selections as one number (a bit mask), so a set of selections can be saved or restored in one step.
- **21) Interval** - The number of seconds between prints. 15 by default.
- **Software (22-28)** - CPU idle time, the network state, ring buffer consumer times, the RTK position, the RTK state (enabled by default), the active correction source, and the firmware mode.
- **Clients (40-60)** - The data and state of the NTP server, NTRIP Client and Server, TCP Client and Server, HTTP client, provisioning, UDP Server, web server and OTA firmware update.
- **Tasks (70-75)** - The state of each of the firmware's main tasks.

