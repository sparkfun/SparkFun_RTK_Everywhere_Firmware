# Debug Network Menu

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
![Debug Network Menu on an RTK Torch](<./img/Terminal/SparkFun RTK Everywhere - Debug Network Menu.png>)
<figcaption markdown>
Debug Network Menu on an RTK Torch
</figcaption>
</figure>

From the System Menu, pressing 'n' will enter the Debug Network Menu. Each option turns on messages for one part of the networking:

- 1 - Turn on/off Ethernet diagnostics, on the RTK EVK.
- 3 - Turn on/off messages for the WiFi state.
- 4 - Turn on/off messages from the Web Config web server.
- 10 - Turn on/off messages from the network layer.
- 11 - Turn on/off messages for the network status: delays, failovers between interfaces, and IP addresses. Enabled by default.
- 12 - How long, in milliseconds, a network write may take before the connection is considered failed. 250ms by default.
- 13 - Turn on/off messages for the Apple accessory (iOS) connection.
- 20 - Turn on/off messages from the [NTP](menu_ntp.md) server, on the RTK EVK.
- 21 - Turn on/off messages for the NTRIP Client state.
- 22 - Turn on/off messages for the GGA sentences the NTRIP Client sends to the caster.
- 23 - Turn on/off messages for the NTRIP Server state.
- 24 - Turn on/off messages for the GNSS data the NTRIP Server sends to the caster.
- 25 - Turn on/off messages from the TCP Client.
- 26 - Turn on/off messages from the TCP Server.
- 27 - Turn on/off messages from the UDP Server.
- 30 - Turn on/off messages for the HTTP Client data.
- 31 - Turn on/off messages for the HTTP Client state.
- r - Reset the device.
