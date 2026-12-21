# Ethernet Menu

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
- Postcard: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Torch: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- TX2: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }

</div>

An Ethernet-equipped RTK device sends and receives NTRIP correction data via Ethernet. It can also send NMEA and RTCM navigation messages to an external TCP Server via Ethernet, and serve its [configuration page](configure_with_browser.md) over Ethernet when **Config** is selected from the MODE button and OLED display.

By default, the RTK device will use DHCP to request an IP Address from the network Gateway. But you can optionally configure it with a fixed IP Address. Selecting *Fixed IP* adds the fixed IP address, DNS, gateway and subnet mask to the menu.

Ethernet and WiFi can both be configured. The firmware prefers Ethernet and falls back to WiFi on its own if Ethernet becomes unavailable, and returns to Ethernet once it is back. No setting is needed for this.

<figure markdown>
![RTK EVK in DHCP mode](./img/Terminal/Ethernet_DHCP.png)
<figcaption markdown>
The RTK EVK Ethernet menu - with DHCP selected
</figcaption>
</figure>

<figure markdown>
![RTK EVK in fixed IP address mode](./img/Terminal/Ethernet_Fixed_IP.png)
<figcaption markdown>
The RTK EVK Ethernet menu - with a fixed IP address selected
</figcaption>
</figure>

<figure markdown>
![RTK EVK Web Config - Ethernet Configuration](./img/WiFi Config/SparkFun RTK Web Config - Ethernet Configuration.png)
<figcaption markdown>
The RTK EVK Web Config page - Ethernet configuration with fixed IP address
</figcaption>
</figure>
