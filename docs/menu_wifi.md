# WiFi Menu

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

<figure markdown>
![WiFi Network Entry](./img/Terminal/SparkFun RTK Everywhere - WiFi Menu.png)
<figcaption markdown>
WiFi Menu containing two networks, on an RTK Torch
</figcaption>
</figure>

Open the WiFi menu with `6) Configure WiFi` from the main menu. The top of the menu shows the WiFi station status, host name and MAC address. Options 1 to 8 set the SSID and password of each network.

The WiFi menu allows a user to input credentials of up to four WiFi networks. WiFi is used for a variety of features on the RTK device. When WiFi is needed, the RTK device will attempt to connect to any network on the list of WiFi networks. For example, if you enter your home WiFi, work WiFi, and the WiFi for a mobile hotspot, the RTK device will automatically detect and connect to the network with the strongest signal.

Additionally, the device will continue to try to connect to WiFi if a connection is not made. The delay between attempts starts at 15 seconds and grows with each failed attempt, up to 15 minutes. Once a successful connection is made, the delay is reset.

WiFi is used for the following features:

- NTRIP Client or Server
- TCP Client or Server
- Firmware Updates
- Device Configuration (WiFi mode only)

## Passwords

Stored WiFi passwords are shown as `********`. To see them, select **p) Show passwords**. The passwords are printed once, and only when the menu is used over the USB serial port; over Bluetooth or a TCP connection, the menu replies `Passwords can only be shown over the USB serial port`. A password can be changed over any connection.

## Configure device via WiFi Access Point or connect to WiFi

Option **a** selects how Web Config is reached. By default, when a user enters the WiFi config mode (either by using the external button or with the [System Mode Switch](https://docs.sparkfun.com/SparkFun_RTK_Everywhere_Firmware/menu_system/#mode-switch)), the device will stop what it is doing and enter WiFi Config mode. If this setting is set to `AP` then the RTK device will broadcast an open access point named *RTK Config*. If this setting is set to `WiFi`, then the device will attempt to connect to that WiFi network. The `AP` setting is best for in-field configuration, and the `WiFi` setting is handy for configuration from a laptop or desktop on the same WiFi network.

<figure markdown>
![Configuring RTK device over local WiFi](./img/WiFi%20Config/SparkFun%20RTK%20AP%20Main%20Page%20over%20Local%20WiFi.png)
<figcaption markdown>
Web Config reached over the local WiFi network by IP address
</figcaption>
</figure>

Configuring over WiFi allows the device to be configured from any desktop computer that has access to the same WiFi network. This method allows for greater control from a full-size keyboard and mouse.

<figure markdown>
![RTK display showing local IP and SSID](./img/Displays/SparkFun%20RTK%20WiFi%20Config%20IP.png)
<figcaption markdown>
The display showing the WiFi network and IP address
</figcaption>
</figure>

On devices that have a display, when the device enters WiFi config mode it will display the WiFi network it is connected to as well as its assigned IP address.

## WiFi Channel and Timeout

**d) Set default WiFi channel** is the channel the device uses when it creates its own access point, and the channel [ESP-NOW](menu_radios.md#setting-the-wifi-channel) uses. All units in an ESP-NOW network must be on the same channel. This is the same setting as option `20` of the [Radios menu](menu_radios.md).

**t) Set WiFi timeout** is how long, in milliseconds, the device waits for a WiFi network to connect before giving up and trying the next one. The default is 30000 (30 seconds). Raise it on a slow network; a firmware check can report *No internet* when a network takes longer than this to join.

## Captive Portal

If **c) Captive Portal** is enabled, when a user connects to the Access Point the user will automatically be directed towards the correct page. This works with most, but not all phones.

## MDNS

<figure markdown>
![Access using rtk.local](./img/WiFi Config/SparkFun RTK WiFi MDNS.png)
<figcaption markdown>
Web Config reached at rtk.local
</figcaption>
</figure>

Multicast DNS or MDNS allows the RTK device to be discovered over wireless networks without needing to know the IP. For example, when MDNS is enabled, simply type 'rtk.local' into a browser to connect to the RTK Config page. This feature works both for 'WiFi Access Point' or direct WiFi config. MDNS and its host name are set in the [TCP/UDP menu](menu_tcp_udp.md#mdns) (options **m** and **n**).

When using WiFi config, you must be on the same subdomain (in other words, the same WiFi or Ethernet network) as the RTK device.
