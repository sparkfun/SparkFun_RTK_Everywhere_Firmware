# Output to an Embedded System

Many applications using the RTK products will use a 3rd party GIS application or mobile app like SW Maps and receive the data over Bluetooth. For an embedded system, a wired connection is often simpler: NMEA can be read over USB or the DATA port.

## USB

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

Most SparkFun RTK devices have a USB port for programming and status reports. This USB port can also be configured to output full NMEA/RTCM output that can be used to create a wired connection to an embedded system. See [Output GNSS Data over USB](menu_ports.md#output-gnss-data-over-usb) for more information.

## DATA Port

<!--
Compatibility Icons
====================================================================================

:material-radiobox-marked:{ .support-full title="Feature Supported" }
:material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
:material-radiobox-blank:{ .support-none title="Feature Not Supported" }
-->

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Facet mosaic: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }

</div>

The DATA port carries everything the GNSS receiver sends: NMEA, RTCM and binary messages. What the port is depends on the product; see [Data Port](menu_ports.md#data-port) in the Ports menu for the details. The RTK EVK and RTK Torch have no DATA port; use [USB](#usb) instead.

### RTK Facet mosaic

The **DATA** connector on the RTK Facet mosaic outputs NMEA by default. It is a 4-pin locking 1.25mm JST SMD connector (part#: SM04B-GHS-TB, mating connector part#: GHR-04V-S). Connect the [4-pin JST to breadboard cable](https://www.sparkfun.com/breadboard-to-jst-ghr-04v-cable-4-pin-x-1-25mm-pitch.html) to the **DATA** port. The cable has the following pinout:

- **Red** - 3.3V
- **Green** - TX (output from the RTK device)
- **Orange** - RX (input into the RTK device)
- **Black** - GND

For this example, the wires are connected to a [USB to Serial adapter](https://www.sparkfun.com/products/15096) so that we can view the serial data over a terminal connection.

<figure markdown>
![Wires connected to a SparkFun USB C to Serial adapter](./img/SparkFun_RTK_Facet_-_Data_Port_to_USB.jpg)
<figcaption markdown>
DATA port wired to a USB to Serial adapter
</figcaption>
</figure>

[Open a terminal](https://learn.sparkfun.com/tutorials/terminal-basics) at the DATA port's baud rate, 230400bps by default, and you should see NMEA sentences. The rate is shown and can be changed in the [Ports Menu](menu_ports.md#data-port). The DATA connector goes through a multiplexer, so it must be set to **GNSS TX Out/RX In** (the default); see [Mux Channel](menu_ports.md#mux-channel).

<figure markdown>
![NMEA output in a terminal](<./img/Terminal/SparkFun RTK Everywhere - Ports USB GNSS Output Example.png>)
<figcaption markdown>
NMEA output in a terminal
</figcaption>
</figure>

**3.3V** is provided by this connector to power a remote device if needed. While the port can source up to 600mA, we do not recommend more than 300mA. This port should not be connected to a power source, so if your embedded device has its own power, do not connect the red wire.

All data in and out of RTK products is **3.3V**. Exposing these pins to **5V** or higher voltage logic will damage the device.

### RTK Postcard

The DATA port on the RTK Postcard is its USB C connector. Plugged into a computer or a single-board computer, it creates two serial ports. **SERIAL-B** is connected directly to a UART on the LG290P and outputs NMEA at 460800bps. **SERIAL-A** is the ESP32 and carries the serial menus. See [Data Port](menu_ports.md#rtk-postcard) for more information.

### Parsing NMEA

The parsing of NMEA sentences is straightforward and left to the reader. There are ample NMEA parsing libraries available in C++, Arduino, Python, and many more languages.

## External Terminals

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

</div>

The RTK EVK has 3.5mm screw terminals on its rear panel. The **TX2** and **RX2** terminals are the ZED-F9P's UART2, which is the EVK's RADIO port:

<figure markdown>
![RTK EVK TX2 and RX2 screw terminals](https://docs.sparkfun.com/SparkFun_RTK_EVK/assets/img/24342-RTK-EVK-High-Precision-GNSS-Back_ZED-F9P_Correction_Port.jpg)
<figcaption markdown>
TX2 and RX2 on the rear of the RTK EVK
</figcaption>
</figure>

- **TX2** : ZED-F9P UART2 transmit: 3.3V OUTPUT
- **RX2** : ZED-F9P UART2 receive: 3.3V INPUT

The ZED-F9P's UART2 carries RTCM only, so these terminals can't output NMEA. They are used to send Base corrections to a radio, or to receive corrections from one. To send NMEA to an embedded system from the RTK EVK, use [USB](#usb).

Please see the [EVK Hookup Guide](https://docs.sparkfun.com/SparkFun_RTK_EVK/hardware_overview/#zed-f9p-secondary-uart-port) for more details.
