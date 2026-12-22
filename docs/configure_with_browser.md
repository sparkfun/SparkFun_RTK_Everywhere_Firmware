# Configure with Browser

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
![SparkFun RTK WiFi Configuration Interface](./img/WiFi Config/SparkFun RTK WiFi Config - Main Interface.png)
<figcaption markdown>
SparkFun RTK WiFi Configuration Interface
</figcaption>
</figure>

During browser configuration, the RTK device will present a webpage that is viewable from a desktop, laptop, or cell phone. This is available over WiFi for all devices and ethernet for some (RTK EVK only). For advanced configurations, a desktop is recommended. For quick in-field changes, a cell phone works great.

By default the device creates its own WiFi network, **RTK Config**, for your phone or computer to join. It can instead join a WiFi network you already use; see [Configuring over Your WiFi Network](#configuring-over-your-wifi-network).

Web Config can also be started from a computer connected to the USB port by sending `$SPSET,setState,5` (see [Changing Modes](configure_with_cli.md#changing-modes)).

<figure markdown>
![Desktop vs Phone display size configuration](./img/WiFi Config/SparkFun_RTK_Facet_-_Desktop_vs_Phone_Config.jpg)
<figcaption markdown>
Desktop vs Phone display size configuration
</figcaption>
</figure>

## RTK EVK

To get into browser configuration follow these steps:

1. Ensure that an ethernet cable is plugged in and/or the WiFi / Bluetooth antenna is attached, then connect the RTK EVK to a power source.

	<figure markdown>
	![SparkFun RTK EVK Mode Menu](./img/Displays/SparkFun_RTK_Postcard_Config.png)
	<figcaption markdown>
	SparkFun RTK Mode Menu
	</figcaption>
	</figure>

2. Once the device has started, put the RTK EVK into WiFi config mode by clicking the Mode button on the front panel. The first click opens the mode menu, successive clicks select the next menu option. Keep clicking until **Config** is highlighted, then do a quick double-click to select it.

3. The display will change, showing that the EVK is in configuration mode.

4. If connecting over ethernet, open a browser and connect to the IP address shown on the display.

	<figure markdown>
	![Browser with rtk.local address](./img/WiFi Config/SparkFun RTK WiFi Config - Browser rtk local.png)
	<figcaption markdown>
	Browser with rtk.local
	</figcaption>
	</figure>
	
5. If connecting over WiFi, then connect to WiFi network named ‘RTK Config’. You should be automatically re-directed to the config page but if you are not, open a browser (Chrome is preferred) and type **rtk.local** into the address bar.

!!! note
	Upon connecting, your phone may warn you that this WiFi network has no internet. That's ok. Stay connected to the network and open a browser. If you still have problems turn off Mobile Data so that the phone does not default to cellular for internet connectivity and instead connects to the RTK Device.

## RTK Facet mosaic

To get into browser configuration follow these steps:

1. Power on the RTK Facet mosaic.

2. Once the device has started, press the Power button once to open the mode menu. Each further press highlights the next menu option. Keep pressing until **Config** is highlighted, then press twice quickly (double tap) to select it.

3. The display will change, showing that the device is in configuration mode.

4. Connect to the WiFi network named ‘RTK Config’, then continue with [Connecting to WiFi Network](#connecting-to-wifi-network).

## RTK Postcard

To get into browser configuration follow these steps:

1. Connect the RTK Postcard to a power source.

	<figure markdown>
	![SparkFun RTK EVK Mode Menu](./img/Displays/SparkFun_RTK_Postcard_Config.png)
	<figcaption markdown>
	SparkFun RTK Mode Menu
	</figcaption>
	</figure>

2. Once the device has started, put the RTK Postcard into browser config mode by clicking down on the directional pad. The first click opens the mode menu, successive clicks select the next menu option. Keep clicking until **Config** is highlighted, then press the center of the directional pad to select it.

3. The display will change, showing that the device is in configuration mode.

4. Connect to the WiFi network named ‘RTK Config’.

!!! note
	Upon connecting, your phone may warn you that this WiFi network has no internet. That's ok. Stay connected to the network and open a browser. If you still have problems turn off Mobile Data so that the phone does not default to cellular for internet connectivity and instead connects to the RTK Device.

<figure markdown>
![Browser with rtk.local address](./img/WiFi Config/SparkFun RTK WiFi Config - Browser rtk local.png)
<figcaption markdown>
Browser with rtk.local
</figcaption>
</figure>

5. You should be automatically re-directed to the config page but if you are not, open a browser (Chrome is preferred) and type **rtk.local** into the address bar.

## RTK Torch and TX2

To get into browser configuration follow these steps:

1. Power on the RTK Torch or TX2
2. Once the device has started press the Power Button twice within 1 second (double tap).
3. The device will beep twice indicating it is waiting for incoming connections.

4. Connect to WiFi network named ‘RTK Config’.

!!! note
	Upon connecting, your phone may warn you that this WiFi network has no internet. That's ok. Stay connected to the network and open a browser. If you still have problems turn off Mobile Data so that the phone does not default to cellular for internet connectivity and instead connects to the RTK Device.

<figure markdown>
![Browser with rtk.local address](./img/WiFi Config/SparkFun RTK WiFi Config - Browser rtk local.png)
<figcaption markdown>
Browser with rtk.local
</figcaption>
</figure>

5. You should be automatically re-directed to the config page but if you are not, open a browser (Chrome is preferred) and type **rtk.local** into the address bar.

To leave Web Config from the device, double tap the Power Button again. The Torch returns to the mode it was in before.

Continue with [Connecting to WiFi network](#connecting-to-wifi-network).

## Connecting to WiFi Network

The network name ends with the device's Bluetooth ID (for example, **RTK Config 1A2B05**), so you can tell units apart. Only one phone or laptop can join the **RTK Config** network at a time. If a second device can't connect, disconnect the first one.

If the browser doesn't open the page on its own and **rtk.local** doesn't work, type **192.168.4.1**, the device's address on its own network.

<figure markdown>
![Discovered WiFi networks](./img/WiFi Config/RTK_Surveyor_-_WiFi_Config_-_Networks.jpg)
<figcaption markdown>
The WiFi network RTK Config as seen from a cellphone
</figcaption>
</figure>

!!! note
	Upon connecting, your phone may warn you that this WiFi network has no internet. That's ok. Stay connected to the network and open a browser. If you still have problems turn off Mobile Data so that the phone does not default to cellular for internet connectivity and instead connects to the RTK Device.

<figure markdown>
![Webpage showing the RTK Configuration options](./img/WiFi Config/SparkFun RTK WiFi Config - Main Interface.png)
<figcaption markdown>
Connected to the RTK WiFi Setup Page
</figcaption>
</figure>

Clicking on the category tab will open or close that section. Clicking on an ‘i’ will give you a brief description of the options within that section.

<figure markdown>
![Firmware highlighted](./img/WiFi Config/SparkFun RTK WiFi Config - Header Firmware Version.png)
<figcaption markdown>
This unit has firmware version 1.0 and a UM980 GNSS receiver
</figcaption>
</figure>

The firmware for the RTK device and the firmware for the GNSS receiver is shown at the top of the page. This can be helpful when troubleshooting or requesting new features.

## Entering WiFi Networks

The **WiFi** section holds up to four networks. Press **Scan** to list the networks the device can see, strongest first, then pick one: it goes into the first empty SSID. Enter its password and press *Save Configuration*. The device supports 2.4GHz WiFi only, so 5GHz networks are not listed.

## Configuring over Your WiFi Network

Instead of creating the **RTK Config** network, the device can join a WiFi network you already use. A computer on that network can then open the configuration page without leaving its own network, which is handy at a desk with a full-size keyboard and screen.

To use it, enter at least one WiFi network in the **WiFi** section, set **Configure Mode** to **WiFi**, and press *Save Configuration*. Over the serial menu this is option **a)** of the [WiFi menu](menu_wifi.md#configure-device-via-wifi-access-point-or-connect-to-wifi). The next time Web Config starts, the device joins one of its WiFi networks instead of creating **RTK Config**. Open a browser on a computer on the same network and go to the device's IP address:

- On a device with a display, the network name and IP address are shown on the display.
- On any device, the address is printed on the USB serial console when it joins, for example `WiFi: Station online (MyNetwork: 192.168.1.110)`. Your router's list of connected devices shows it as well.
- **rtk.local** works too, as long as no other device on the network answers to that name. When several RTK devices share a network, give each one its own name in the [MDNS](menu_tcp_udp.md#mdns) settings, or use the IP address.

The [time limits](#time-limits) below apply in this mode too.

!!! note
	Some networks, often guest or IoT networks, stop connected devices from reaching each other. If the page doesn't open, set **Configure Mode** back to **AP** (option **a)** of the serial WiFi menu) and use the **RTK Config** network.

## File Manager

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Postcard: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Torch: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- TX2: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }

</div>

<figure markdown>
![List of files in file manager](./img/WiFi Config/SparkFun%20RTK%20WiFi%20Config%20File%20Manager.png)
<figcaption markdown>
</figcaption>
</figure>

On devices that support an external SD card, a file manager is shown if an SD card is detected. This is a handy way to download files to a local device (cell phone or laptop) as well as delete any unneeded files. The SD size and free space are shown. Files may be uploaded to the SD card if needed.

Additionally, clicking on the top checkbox will select all files for easy removal of a large number of files.

On the RTK Facet mosaic, the SD card is connected directly to the mosaic-X5 GNSS and is not easily accessible from the ESP32. File transfer through the RTK Everywhere Firmware is not currenty supported.

## Firmware Update

<figure markdown>
![RTK EVK Web Config - Firmware Update](./img/WiFi Config/SparkFun RTK Web Config - Firmware Update.png)
<figcaption markdown>
The firmware update section of the Web Config page
</figcaption>
</figure>

The **Firmware Update** section of the System Configuration tab shows the firmware version of each part of the device - System (the ESP32), GNSS, and where present IMU and LoRa - and updates them over WiFi.

1. Enter a WiFi network with internet access in the **WiFi** section and press *Save Configuration*.
1. Press **Check for Updates**. The page reports *Firmware is up to date* or *New update available!*.
1. Press **Begin Update(s)**. A progress bar is shown for each part being updated, in turn: IMU, LoRa, GNSS, and System last. The device restarts when the update is complete.

Other options in this section:

- **Allow Beta Firmware** - Offers release candidate firmware, which contains the newest features but may not be stable. Not recommended for field work. Changing this discards the result of the previous check, so press *Check for Updates* again.
- **Enable Automatic Firmware Updates** and **Minutes between checks** - The device checks on its own and installs new released firmware. The default interval is 1440 minutes (one day).

If the check cannot be made, the page reports *No internet* (the device could not join WiFi), *Network or Server not available* (WiFi joined but the firmware server could not be reached), or *WiFi list is empty* (no WiFi network has been entered).

For the other update methods, including updating a device with no internet access, see [Updating Firmware](firmware_update.md).

## Pair Radios

The **Radios** section has a **Pair Radios** button that starts [ESP-NOW pairing](menu_radios.md#pairing). The page waits 30 seconds for another unit that is also in pairing mode, then reports *Paired!* or *No radio found within 30 seconds. Put the other unit into pairing mode too, then try again.* A maximum of 5 radios can be paired.

**Forget All Radios** erases every stored radio. The button stays disabled until the *Enable Forget All Radios* checkbox is checked.

## Saving and Exit

<figure markdown>
![Save and Exit buttons](./img/WiFi Config/SparkFun RTK WiFi Config - Save Steps.png)
<figcaption markdown>
</figcaption>
</figure>

Once settings are input, please press ‘Save Configuration’. This will validate any settings, show any errors that need adjustment, and send the settings to the unit. The page will remain active until the user presses ‘Exit and Reset’ at which point the unit will exit WiFi configuration and return to whichever mode was selected in the **System Configuration** tab **System Initial State** drop-down (Base, Rover or NTP).

### Time Limits

To keep the configuration network from being left open, WiFi configuration ends on its own, as if ‘Exit and Reset’ had been pressed:

- **2 minutes** after WiFi configuration starts if no browser connects. A phone or computer joining the configuration network restarts the 2 minutes, to allow time to open the page.
- **60 seconds** after the browser disconnects, for example when the page is closed or the phone leaves the network.
- **60 minutes** after WiFi configuration starts, even if a browser is still connected.

Settings that were saved with ‘Save Configuration’ are kept. Changes that were not saved are lost, so save often during a long session. A firmware update that is in progress is allowed to finish first. To continue configuring, start WiFi configuration again.

### Passwords

Passwords that are already stored (WiFi, NTRIP Client, and NTRIP Server) are shown as `********`. Leave the field as is to keep the stored password, type a new one to change it, or clear the field to remove it.
