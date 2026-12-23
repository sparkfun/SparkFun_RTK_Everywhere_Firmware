# Configure with Serial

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

Any serial menu that is shown below can also be accessed over Bluetooth. This makes any configuration of a device much easier in the field. Please see [Configure With Bluetooth](configure_with_bluetooth.md) for more information.

## USB Connection

<figure markdown>

![Terminal showing the main menu](<./img/Terminal/SparkFun RTK Everywhere - Main Menu.png>)
<figcaption markdown>
The Main Menu
</figcaption>
</figure>

To configure an RTK device using serial attach a [USB C cable](https://www.sparkfun.com/products/25630) to the device. Any USB C cable should work. Connect your device to a computer and you should see a Serial port appear. Open this port at 115200bps using your favorite terminal program and press any key to open the Main Menu.

The USB serial port runs at 115200bps by default and can be set to 921600bps from the [Ports menu](menu_ports.md#usb-serial-baud-rate). The boot messages are always printed at 115200bps, so a device whose rate is unknown can be identified by opening a terminal at 115200bps and power cycling it.

### RTK EVK

<figure markdown>

![SparkFun RTK EVK connectors](<./img/EVK/SparkFun RTK EVK Front.png>)
<figcaption markdown>
SparkFun RTK EVK connectors
</figcaption>
</figure>

The connector labeled **CONFIG ESP32** is used for Serial Configuration. For an in depth review of the EVK hardware, please see the [SparkFun RTK EVK Hookup Guide](https://docs.sparkfun.com/SparkFun_RTK_EVK/hardware_overview/).

### RTK Facet mosaic

<figure markdown>

![SparkFun RTK Facet mosaic connectors](<./img/Facet/SparkFun RTK Facet mosaic Connectors.png>)
<figcaption markdown>
SparkFun RTK Facet mosaic connectors
</figcaption>
</figure>

The connector labeled **USB** is used for Serial Configuration and charging.

### RTK Postcard

<figure markdown>

![SparkFun RTK Postcard connectors](<./img/Postcard/SparkFun RTK PostCard Ports.png>){ width="356" }
<figcaption markdown>
SparkFun RTK Postcard connectors
</figcaption>
</figure>

<figure markdown>

![SparkFun RTK Postcard connectors](<./img/Postcard/SparkFun RTK PostCard USB Channels.png>)
<figcaption markdown>
SparkFun RTK Postcard serial channels
</figcaption>
</figure>

The DATA port on the RTK Postcard is the USB C connector. This connection creates two serial ports. **SERIAL-A** is used for [Serial Configuration](configure_with_serial.md). **SERIAL-B** is connected to the DATA port of the LG290P to receive NMEA and other data directly. The DATA port is also used for [updating the firmware](firmware_update_lg290p.md) on the LG290P.

### RTK Torch and TX2

<figure markdown>

[![The USB Connector on the RTK Torch](./img/Torch_and_TX2-Buttons_Back-Small.png)](./img/Torch_and_TX2-Buttons_Back.png)
<figcaption markdown>
The USB Connector on the RTK Torch or TX2
</figcaption>
</figure>

Pull back the silicone cover and insert a USB C and power on the device. Once the device is powered on, open the `Device Manager` in Windows and look under the Ports branch to see what COM port the device is assigned to.

<figure markdown>

![SparkFun RTK Torch Two Enumerated Ports](./img/Torch/RTK-Torch_Two-COM-Ports.png)
<figcaption markdown>
SparkFun RTK Torch Two Enumerated Ports
</figcaption>
</figure>

Configuring the RTK device is done over the *USB-Enhanced-SERIAL-B CH342* COM port via the serial text menu. Various debug messages are printed to this port at 115200bps and a serial menu can be opened to configure advanced settings.

**Don't See 'USB-Enhanced-SERIAL-B CH342'?**

If you've never connected a CH34x device to your computer before, you may need to install drivers for the USB-to-serial converter. Check out our section on <a href="https://learn.sparkfun.com/tutorials/sparkfun-serial-basic-ch340c-hookup-guide#drivers-if-you-need-them">"How to Install CH340 Drivers"</a> for help with the installation.

## Terminal Window

Open a terminal window at 115200bps (or 921600bps if the [USB serial baud rate](menu_ports.md#usb-serial-baud-rate) has been changed); you should see various status messages every second. Press any key to open the configuration menu. Not sure how to use a terminal? Check out our [Serial Terminal Basics](https://learn.sparkfun.com/tutorials/terminal-basics) tutorial.

While *Output GNSS data to USB serial* is enabled, a single key press no longer opens the menu: the port is carrying GNSS data. Send `+++` instead. See [Output GNSS Data over USB](menu_ports.md#output-gnss-data-over-usb).

Note that some Windows terminal programs (e.g. Tera Term) may reboot the RTK device when the terminal connection is closed. You can disconnect the USB cable first to prevent this from happening.

<figure markdown>

![Terminal showing the main menu](<./img/Terminal/SparkFun RTK Everywhere - Main Menu.png>)
<figcaption markdown>
The Main Menu
</figcaption>
</figure>

Pressing any button will display the Main menu. The Main menu will display the current firmware version and the Bluetooth broadcast name.

 When powered on, the RTK device broadcasts as *&lt;brand&gt; &lt;model&gt;-&lt;device ID&gt;*, for example *SparkFun EVK-3AF100*. See [Bluetooth Name](connecting_bluetooth.md#bluetooth-name).

Pressing '1' or 's' for example, will open those submenus.

The menus will timeout after 10 minutes of inactivity, so if you do not press a key the device will exit the menu and return to reporting status messages.

## Main Menu

Each Main menu option opens a submenu, described on its own page. The menus are tailored to each device, so not every option appears on every device, and a menu grows as features are enabled.

[`1) Configure GNSS Receiver`](menu_gnss.md)<br>
[`2) Configure GNSS Messages`](menu_messages.md)<br>
[`3) Configure Base`](menu_base.md)<br>
[`4) Configure Ports`](menu_ports.md)<br>
[`5) Configure Logging`](menu_data_logging.md) (devices with a microSD card)<br>
[`6) Configure WiFi`](menu_wifi.md)<br>
[`7) Configure TCP/UDP`](menu_tcp_udp.md)<br>
[`e) Configure Ethernet`](menu_ethernet.md) (RTK EVK)<br>
[`f) Firmware Update`](menu_firmware.md)<br>
[`i) Configure Corrections Priorities`](menu_corrections_priorities.md)<br>
[`n) Configure NTP`](menu_ntp.md) (RTK EVK)<br>
[`r) Configure Radios`](menu_radios.md)<br>
[`s) Configure System`](menu_system.md)<br>
[`t) Configure Instrument Setup`](menu_tilt.md) (devices with a tilt sensor)<br>
[`u) Configure User Profiles`](menu_userprofiles.md)<br>
[`+) Enter Command Line Mode`](configure_with_cli.md)<br>
`x) Exit`<br>

`b) Exit Remote Echo mode` is also shown when the menu is open over Bluetooth or a TCP connection.

<figure markdown>

![Configuration menu open over Bluetooth](<./img/Bluetooth/SparkFun%20RTK%20BEM%20-%20Exit%20BEM.png>)
<figcaption markdown>
Configuration menu via Bluetooth
</figcaption>
</figure>

Bluetooth-based configuration is supported. Please see [Configure With Bluetooth](configure_with_bluetooth.md) for more information.

## System Report

Sending the `~` character to the device over the serial port will trigger a system status report. This is a custom NMEA-style sentence, complete with CRC.

<figure markdown>
![System status NMEA outputted to terminal](./img/Terminal/SparkFun RTK System Status Trigger.png)
<figcaption markdown>
Terminal showing System Status
</figcaption>
</figure>

Below is an example system status report sentence:

> $GNTXT,01,01,05,163012.00,221226,0.031,29,40.090355193,-105.184764700,1560.560,3,2,98*7D

- $GNTXT : Start of custom NMEA sentence	
- 01 : Number of sentences	
- 01 : Sentence number	
- 05 : Sentence type ID (5 is for System Status messages)	
- 163012.00 : Current hour, minute, second, hundredths of a second	
- 221226 : Current day, month, year	
- 0.031 : Current horizontal positional accuracy (m)	
- 29 : Satellites in view	
- 40.090355193 : Latitude	
- -105.184764700 : Longitude	
- 1560.560 : Altitude	
- 3 : Fix type (0 = no fix, 2 = 2D fix, 3 = 3D fix, 4 = 3D + Dead Reckoning, 5 = Time)	
- 2 : Carrier solution (0 = No RTK, 1 = RTK Float, 2 = RTK Fix)
- 98 : Battery level (% remaining)
- *7D : The completion of the sentence and a [CRC](http://engineeringnotes.blogspot.com/2015/02/generate-crc-for-nmea-strings-arduino.html)

This is a custom NMEA sentence, can vary in length, and may exceed the [maximum permitted sentence length](https://www.nmea.org/Assets/20160520%20txt%20amendment.pdf) of 61 characters.
