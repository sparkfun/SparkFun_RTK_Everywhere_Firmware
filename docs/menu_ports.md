# Ports Menu

<!--
Compatibility Icons
====================================================================================

:material-radiobox-marked:{ .support-full title="Feature Supported" }
:material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
:material-radiobox-blank:{ .support-none title="Feature Not Supported" }
-->

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
- Facet mosaic: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }

</div>

The Ports menu sets the serial connections between the GNSS receiver and the outside world: the RADIO and DATA connectors, the receiver's USB serial port, and the USB serial port used for the menus. Open it with `4) Configure Ports` from the main menu. The same settings are in the **Ports Configuration** section of [Web Config](configure_with_browser.md).

The ports vary between RTK devices:

| Product | RADIO | DATA | GNSS data over USB |
| :--- | :--- | :--- | :--- |
| RTK EVK | GNSS UART2, on the TX2 / RX2 screw terminals (RTCM only) | None. GNSS UART1 is the internal link to the ESP32 | Yes, on the USB serial port |
| RTK Facet mosaic | RADIO connector | DATA connector, with a [multiplexer](#mux-channel) | Yes, on the mosaic-X5's own USB serial port (USB1) |
| RTK Postcard | RADIO connector | The USB C connector, second serial channel | Yes, on the USB serial port |
| RTK Torch | None | None | Yes, on the USB serial port |

<figure markdown>
![Ports Configuration in Web Config](<./img/WiFi Config/SparkFun RTK Ports Config.png>)
<figcaption markdown>
Ports Configuration in Web Config on an RTK Postcard
</figcaption>
</figure>

## Menus by Product

The RTK Postcard:

```
Menu: Ports
1) Set serial baud rate for RADIO port: 57600 bps
2) Set serial baud rate for DATA port (GNSS USB serial): 460800 bps
3) Output GNSS data to USB serial: Disabled
4) Allow incoming corrections on RADIO port: Enabled
5) Limit RADIO port output to RTCM: Disabled
6) Set USB serial baud rate: 115200 bps
x) Exit
```

The RTK Torch, which has only USB:

```
Menu: Ports
1) Output GNSS data to USB serial: Disabled
2) Set USB serial baud rate: 115200 bps
x) Exit
```

The RTK EVK, which names the ZED-F9P's UARTs:

```
Menu: Ports
1) Set serial baud rate for GNSS UART2: 57600 bps
2) Set serial baud rate for GNSS UART1: 230400 bps
3) Output GNSS data to USB serial: Disabled
4) Allow incoming corrections on GNSS UART2: Enabled
6) Set USB serial baud rate: 115200 bps
x) Exit
```

The RTK Facet mosaic, which adds the DATA port multiplexer:

```
Menu: Ports
1) Set Radio port serial baud rate: 57600 bps
2) Set Data port connections: GNSS TX Out/RX In
3) Set Data port serial baud rate: 230400 bps
4) Allow Incoming Corrections on COM2: Enabled
5) Output GNSS data to USB1 serial: Disabled
6) Limit RADIO port output to RTCM: Disabled
7) Set USB serial baud rate: 115200 bps
x) Exit
```

## Radio Port

The **RADIO** port is connected directly to a UART on the GNSS receiver. It is meant for a telemetry radio: a Base sends its RTCM out of the port, and a Rover receives RTCM corrections on it. The default rate is 57600bps, to match the [Serial Telemetry Radios](https://www.sparkfun.com/products/19032), which makes them plug-and-play.

The rates the port accepts depend on the GNSS receiver:

| GNSS receiver | Accepted rates (bps) |
| :--- | :--- |
| ZED-F9P (RTK EVK), mosaic-X5 (RTK Facet mosaic) | 4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600 |
| LG290P (RTK Postcard) | 9600, 57600, 115200, 230400, 460800, 921600 |

Set the radio to the same rate. Any other rate is refused with *Error: Baud rate out of range*.

On the RTK EVK this port is GNSS UART2, on the TX2 and RX2 screw terminals. The ZED-F9P's UART2 carries RTCM only, so it can't output NMEA.

## Data Port

The DATA port carries everything the GNSS receiver sends: NMEA, RTCM and binary messages. Most users get their position data over Bluetooth and never use it; it is useful for sending position data to a microcontroller, a single-board computer or a PC over a cable. What the port is depends on the product. The RTK Torch has no DATA port; use [Output GNSS Data over USB](#output-gnss-data-over-usb) instead.

### RTK Facet mosaic

The DATA connector is a 4-pin locking JST connector (use the [4-pin JST to breadboard cable](https://www.sparkfun.com/breadboard-to-jst-ghr-04v-cable-4-pin-x-1-25mm-pitch.html)) carrying 3.3V-level serial: 3.3V / TX / RX / GND. Connect it to a 3.3V serial device or a USB-to-serial adapter. It defaults to 230400bps and accepts the same rates as the RADIO port; set it with `3) Set Data port serial baud rate`. The connector goes through a multiplexer, so it can also be used for the pulse-per-second output and event input; see [Mux Channel](#mux-channel).

**3.3V** is provided by this connector to power a remote device if needed. While the port can source up to 600mA, we do not recommend more than 300mA. This port should not be connected to a power source.

### RTK Postcard

<figure markdown>

![RADIO and DATA ports on the RTK Postcard](<./img/Postcard/SparkFun RTK PostCard Ports.png>)
<figcaption markdown>
RADIO and DATA ports on the RTK Postcard
</figcaption>
</figure>

The DATA port on the RTK Postcard is the USB C connector. Plugged into a computer, it creates two serial ports:

<figure markdown>

![The RTK Postcard's two serial ports in Device Manager](<./img/Postcard/SparkFun RTK PostCard USB Channels.png>)
<figcaption markdown>
The RTK Postcard's two serial ports in Windows Device Manager
</figcaption>
</figure>

- **SERIAL-A** is the ESP32, used for the serial menus and [Serial Configuration](configure_with_serial.md).
- **SERIAL-B** is connected to a UART on the LG290P, so NMEA and other data can be read directly from the receiver. Its rate is option 2, `DATA port (GNSS USB serial)`, 460800bps on our units. This port is also used for [updating the firmware](firmware_update_lg290p.md) on the LG290P.

### RTK EVK

The RTK EVK has no DATA connector. Option 2 sets GNSS UART1, the internal link between the ZED-F9P and the ESP32. It carries all the messages that go to Bluetooth and the microSD card, so leave it at 230400bps. At lower rates, a large number of messages or a high measurement rate will overrun the port: if you lower it, check in u-center that UART1 usage in the MON-COMM message stays below 90%. A rate of 115200bps with the NMEA+RXM messages at 4Hz *will* cause buffer overruns.

<figure markdown>

![Monitoring the COM ports on the ZED-F9P](<./img/SparkFun_RTK_Express_-_Ports_Menu_MON-COMM_Overrun.jpg>)
<figcaption markdown>
UART1 overrun shown in u-center's MON-COMM view
</figcaption>
</figure>

## Output GNSS Data over USB

Enabling **Output GNSS data to USB serial** sends all GNSS output (generally NMEA, but also RTCM) to the USB serial connection. This gives a wired connection on devices, such as the RTK Torch, that have only one external port (USB).

While this is on, the menus and status messages share the port with the GNSS data. To get back to the menus, type **+++** to open the configuration menu, then turn the option off.

On the RTK Facet mosaic the data goes to the mosaic-X5's own USB serial port (*USB1*), and the status messages stay on the main USB serial port.

Corrections may also be *sent* to the device over USB. RTCM corrections received over USB follow the [Corrections Priority table](menu_corrections_priorities.md).

<figure markdown>

![Example NMEA output over USB](<./img/Terminal/SparkFun RTK Everywhere - Ports USB GNSS Output Example.png>)
<figcaption markdown>
Example NMEA output over USB
</figcaption>
</figure>

## USB Serial Baud Rate

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }

</div>

| Product | USB serial rates |
| --- | --- |
| RTK EVK | 115200 or 921600bps |
| RTK Facet mosaic | 115200 or 921600bps |
| RTK Postcard | 115200 or 921600bps |
| RTK Torch | 115200bps only |

On the RTK Torch the hardware path from the ESP32 to the USB-to-serial chip is not reliable at 921600bps, so the Torch stays at 115200bps. Older firmware shows the option on the Torch, but 921600bps should not be used there.

The USB serial port runs at **115200bps** by default. On the other products it can be set to **921600bps**, which is useful when GNSS data is output over USB at a high measurement rate, or when a large number of messages is enabled. Only these two rates are accepted; a second rate means a user who loses track of the setting has only one other rate to try.

The rate is changed from this menu, or with `usbSerialBaud` over the [command line interface](configure_with_cli.md). It is not in Web Config. The new rate is saved and used as soon as the menu is left, so the terminal program has to be reopened at the new rate to see any further output.

The boot messages are always printed at 115200bps, whatever the setting. A device whose rate is unknown can be identified by opening a terminal at 115200bps and power cycling it.

## Limit RADIO Port Output to RTCM

Available on the RTK Facet mosaic and RTK Postcard. Enabling this option will turn off all data output to the RADIO port except for the RTCM messages needed for RTK work. This is helpful in situations where a telemetry radio is used for connecting a Rover to a Base. Extra NMEA and binary data can tax a radio link and may cause the link to become intermittent or fail.

## Allow Incoming Corrections on COM/UART

Disable this option to ignore RTCM corrections arriving on the RADIO port. It is on by default.

This option is often misunderstood. It does not turn the RADIO port on or off, and it does not change what the device sends out of that port. It only decides whether RTCM arriving on the RADIO port is allowed to compete as a corrections source. Leave it on when a radio or other device on the RADIO port is how the Rover gets its corrections. Turn it off when the RADIO port is used for something else (for example, a data logger or a radio that is only meant to transmit Base corrections) but RTCM may still arrive on it, so that this stray RTCM can't win out over the source you want, such as NTRIP or PointPerfect.

If a GNSS receiver gets corrections from multiple sources (WiFi, Bluetooth, serial, etc) it can lead to unpredictable outcomes. To avoid this, RTK Everywhere firmware includes a sophisticated 'corrections controller' to give priority to the various sources, discarding any lower priority corrections sources that are detected. See the [Corrections Priority](menu_corrections_priorities.md) section for more information. Because the RTK Everywhere firmware cannot tell which device at the far end of a serial connection sent a given correction, this option lets a user turn off a correction source that would otherwise compete with the one they want.

## Mux Channel

Available on the RTK Facet mosaic.

Internally the **DATA** connector is connected to a digital mux allowing one of four software-selectable setups. By default, the port is connected to the GNSS UART and outputs any messages via serial. Select the setup with `2) Set Data port connections`, or with **DATA Port Connection** in Web Config:

- **GNSS TX Out/RX In** - The TX pin outputs any enabled messages (NMEA, RTCM and binary). The RX pin can receive RTCM for RTK and can also receive configuration commands.
- **PPS OUT/Event Trigger In** - The TX pin outputs the pulse-per-second signal. The RX pin is connected to the EVENTA pin on the mosaic-X5, allowing events to be timed with nanosecond resolution. See [Pulse Per Second and External Trigger](#pulse-per-second-and-external-trigger) below.
- **I2C SDA/SCL** - The TX pin operates as SCL, RX pin as SDA on the I2C bus. This allows additional sensors to be connected to the I2C bus. This is useful for custom applications where you are using your own firmware.
- **ESP32 DAC Out/ADC In** - The TX pin operates as a DAC-capable GPIO on the ESP32. The RX pin operates as an ADC-capable input on the ESP32. This is useful for custom applications where you are using your own firmware. These pins have no function with the standard RTK Everywhere firmware.

### Pulse Per Second and External Trigger

<figure markdown>

![Configuring the External Pulse and External Events](<./img/WiFi Config/SparkFun RTK Ports PPS Config.png>)
<figcaption markdown>
Configuring the External Pulse and External Events in Web Config on an RTK Facet mosaic
</figcaption>
</figure>

When **PPS OUT/Event Trigger In** is selected, option 3 of the Ports menu becomes `3) Configure External Triggers`:

```
Menu: Port Hardware Trigger
1) Enable External Pulse: Enabled
2) Set time between pulses: 1000ms
3) Set pulse length: 200ms
4) Set pulse polarity: Rising
5) Log External Events: Disabled
x) Exit
```

The Pulse-Per-Second output from the GNSS is sent out of the TX pin of the DATA port. Once the device has GNSS reception, this can be used as a *very* accurate time base. By default it is a 200ms pulse, rising, once a second.

- **Time between pulses** is one of the mosaic-X5's fixed intervals: 10ms, 20ms, 50ms, 100ms, 200ms, 250ms, 500ms, 1s, 2s, 4s, 5s, 10s, 30s or 60s. Choose it from the list the menu shows.
- **Pulse length** is in milliseconds and must be shorter than the time between pulses.
- **Pulse polarity** sets whether the pulse goes high (Rising) or low (Falling) for its length.

The DATA port RX pin is routed to the mosaic-X5's EVENTA pin, so external events and triggers can be captured precisely. With **Log External Events** enabled, the ExtEvent and ExtEventPVTCartesian SBF messages record the time and position of each event in the microSD log, and `6) External Event Polarity` selects whether an event is a low-to-high or high-to-low edge.

These wire colors are those of the [4-pin locking JST to breadboard cable](https://www.sparkfun.com/breadboard-to-jst-ghr-04v-cable-4-pin-x-1-25mm-pitch.html) that plugs into the DATA port. For PPS, only the Black and Green wires are needed. For external events / triggers, only the Black and Orange wires are needed.

If you need to provide 3.3V to your system, the red wire can supply up to 600mA but we do not recommend sourcing more than 300mA.

- **Red** - 3.3V
- **Green** - TX (3.3V PPS output from the RTK device)
- **Orange** - RX (3.3V external trigger input into the RTK device)
- **Black** - GND
