# Radios Menu

Pressing `r` from the main menu opens the Radios menu. It configures the radios built into the device: ESP-NOW on every device, the LoRa radio on the RTK Torch, and Bluetooth. The same ESP-NOW and LoRa settings are in the **Radio Configuration** section of [Web Config](configure_with_browser.md).

On an RTK Torch with ESP-NOW and LoRa enabled, the menu looks like this:

```
Menu: Radios
LoRa firmware: 3.0.1
1) ESP-NOW Radio: Enabled - MAC 64:B7:08:3D:FD:AC
  No Paired Radios - Broadcast Enabled
2) Pairing: Not requested
10) LoRa Radio: Enabled
11) LoRa Coordination Frequency: 910.000
12) LoRa Transmit Gain: 10dB
13) LoRa Save Settings to Flash: Disabled
14) Seconds without user serial that must elapse before LoRa radio goes into dedicated listening mode: 30
20) Set default WiFi channel: 1
b) Set Bluetooth Mode: Dual
a) Accessory time offset: -1.000s
c) Clear BT pairings: No
x) Exit
```

Other devices have no LoRa lines. Options 2 and 3 appear only while ESP-NOW is enabled, and `3) Forget all paired radios` only while a radio is paired. Options `a` and `c` appear only in the Dual Bluetooth mode.

## ESP-NOW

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


All SparkFun RTK devices contain a radio capable of direct Rover-Base communication over 2.4GHz called ESP-NOW. The RTK Torch is currently the only RTK device with a built-in Long Range (LoRa) radio.

ESP-NOW is a 2.4GHz protocol that is built into the internal ESP32 microcontroller; the same microcontroller that provides Bluetooth and WiFi. ESP-NOW does not require WiFi or an Access Point. This is most useful for connecting a Base to Rover (or multiple Rovers) without the need for an external radio. Simply turn two SparkFun RTK products on, enable their radios, and data will be passed between units. Additionally, ESP-NOW supports point-to-multipoint transmissions. This means a Base can transmit to multiple Rovers simultaneously.

ESP-NOW is a free radio included in every RTK product and works well, but it has a few limitations:

<figure markdown>
![Max transmission range of about 250m](./img/Radios/SparkFun%20RTK%20ESP-Now%20Distance%20Testing.png)
<figcaption markdown>
</figcaption>
</figure>

1. Limited range. You can expect two RTK devices to be able to communicate approximately 250m (845 ft) line of sight but any trees, buildings, or objects between the Base and Rover will degrade reception. This range is useful for many applications but may not be acceptable for some applications. We recommend using ESP-NOW as a quick, free, and easy way to get started with Base/Rover setups. If your application needs longer RF distances consider cellular NTRIP, WiFi NTRIP, or an external serial telemetry radio plugged into the **RADIO** port.
2. ESP-NOW can co-exist with WiFi, but both the receiver and transmitter must be on the same [WiFi channel](https://docs.sparkfun.com/SparkFun_RTK_Everywhere_Firmware/menu_radios/#setting-the-wifi-channel).

### Pairing

For most setups, pairing is not needed. By default, any device that has ESP-NOW enabled will receive communication from any other device that has ESP-NOW enabled. This allows a Base to broadcast to any number of Rovers without further configuration, simply enable ESP-NOW and enter Base mode. However, if you are in an environment where other Base units may be setup and broadcasting using the ESP-NOW radios, then devices can be paired to each other to limit communication to only paired devices.

A Base can be paired with up to **5** Rovers. A sixth attempt is refused with *ESP-NOW pairing failed: 5 radios are already paired. Forget the paired radios to pair another.* Use *Forget all paired radios* to clear the list and start again, or leave the base unpaired to broadcast to any number of Rovers.

Pairing can be started in any of these ways. In each case the unit listens for **30 seconds**, and stops as soon as a radio is paired. Both units must be in pairing mode at the same time; they exchange MAC addresses and pair with each other.

- **Display** - On devices that have a display, tap the MODE button to open the mode menu, tap until **E-Pair** is highlighted, then double-tap to select it. Pairing started by any other method is shown on the display as well.
- **Serial menu** - Option `2) Pairing` of the Radios menu. Pairing begins once the menus are closed.
- **Web Config** - The **Pair Radios** button in the Radios section. The page waits 30 seconds and reports *Paired!*, or *No radio found within 30 seconds. Put the other unit into pairing mode too, then try again.*
- **Command line interface** - `$SPEXE,PAIR*7D` starts pairing and `$SPEXE,PAIRSTOP*65` stops it. See [Receiver Actions](configure_with_cli.md#receiver-actions).

A change in fix type does not cancel pairing.

<figure markdown>
![The mode menu with E-Pair selected](<./img/Displays/SparkFun RTK Radio E-Pair.png>)
<figcaption markdown>
The mode menu with E-Pair highlighted (RTK EVK)
</figcaption>
</figure>

<figure markdown>
![Radio menu during AP-Config](./img/WiFi Config/SparkFun%20RTK%20Radio%20Config.png)
<figcaption markdown>
Radio Configuration in Web Config on an RTK Torch
</figcaption>
</figure>

In Web Config, ESP-NOW is off by default. Checking **ESP-NOW** shows the unit's radio MAC, the paired radios and the **Pair Radios** button. Once a radio is paired, a **Forget All Radios** button appears. This button is disabled until the *Enable Forget All Radios* checkbox is checked. Forgetting the radios erases every stored MAC address, and the unit returns to broadcasting to, and listening to, any device with ESP-NOW enabled. If a Base device has no paired radios, it will broadcast its correction data to any listening Rover by default.

In the serial menu, the same is done with option `3) Forget all paired radios`, which is only shown while at least one radio is paired.

### Setting the WiFi Channel

All devices must be on the same WiFi channel to communicate over ESP-NOW. Option **20) Set default WiFi channel** shows the current channel and allows a user to select a new one. Allowable channel numbers are 1 to 14. By default, devices will communicate on Channel 1. A user may select any channel they prefer. The same setting is shown as `d) Set default WiFi channel` in the [WiFi menu](menu_wifi.md).

The menu shows the channel the radio is **using**, not the stored setting, so it reads `0` while both WiFi and ESP-NOW are off. Turn on ESP-NOW or connect to WiFi and it shows the channel in use.

ESP-NOW can operate at the same time as WiFi but the user should be aware of the channel numbers of the devices. When a device connects to a WiFi network, the ESP-NOW channel number may be altered by the WiFi radio so that the RTK device can communicate with the WiFi Access Point.

Using a single device to communicate corrections to multiple devices (no WiFi involved) is the most common use case for ESP-NOW.

Using WiFi on one of the devices in an ESP-NOW network is possible. Take the example of a Base that needs to communicate corrections over ESP-NOW and will also be pushing the corrections to a Caster over NTRIP using WiFi: The Base is started, WiFi is activated, and the channel is overwritten to 9 (for example) when the device connects to the Access Point. All Rovers in the area who wish to obtain corrections over ESP-NOW also need to have their channels set to 9.

Using multiple devices on *different* WiFi networks, while attempting to use them in an ESP-NOW network, is likely impossible because the device's channel numbers will be modified to match the different channels of the Access Points.

## LoRa

<!--
Compatibility Icons
====================================================================================

:material-radiobox-marked:{ .support-full title="Feature Supported" }
:material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
:material-radiobox-blank:{ .support-none title="Feature Not Supported" }
-->

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Facet mosaic: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Postcard: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Torch: :material-radiobox-marked:{ .support-full title="Feature Supported" }

</div>


The RTK Torch X2 does not have a LoRa radio.


<figure markdown>
![RTK Torch's combination GNSS, 2.4GHz, and 915MHz antenna](./img/SparkFun_RTK_Torch_Open_Antenna.png)
<figcaption markdown>
RTK Torch's combination GNSS, 2.4GHz, and 915MHz antenna
</figcaption>
</figure>

The RTK Torch has a built-in 1W LoRa radio that allows Base to Rover communication. This radio is based on the STM32WLE5CC which contains a microcontroller and a LoRa radio. Attached to this radio is a 1W power amplifier. The radio transmits in the ISM band from 902 to 928MHz and is legal to use in North America and South America. The radio implements frequency hopping spread spectrum (FHSS) techniques as well as LoRa modulation to maximize transmission distance while switching frequencies to abide by FCC requirements. Additionally, the LoRa system supports multipoint allowing one Base to communicate with dozens of Rovers.

The RTK Torch LoRa radio uses a different frequency hopping algorithm from other radios that SparkFun sells. Therefore, RTK Torches are currently only compatible with each other and cannot be used interoperably with other LoRa or 915MHz radios.

<figure markdown>
![1500ft (450m) range between Base and Rover using LoRa radios](./img/Radios/SparkFun RTK LoRa Non-Line-Of-Sight Distance Test.png)
<figcaption markdown>
1500ft (450m) range between Base and Rover using LoRa radios
</figcaption>
</figure>

The RTK Torch has an internal planar 915MHz antenna allowing good reception in harsh environments. Above is shown a non-line-of-sight test between a Base setup on a tripod on the ground transmitting to a Rover that was able to achieve RTK Fix using corrections over the LoRa radio. This test included multiple large commercial buildings blocking or partially blocking the transmission as well as multiple trees and berms.

<figure markdown>
![1.83 mile (2.95km) range between Base and Rover using LoRa radios](./img/Radios/SparkFun RTK LoRa Line-Of-Sight Distance Test.png)
<figcaption markdown>
1.83 mile (2.95km) range between Base and Rover using LoRa radios
</figcaption>
</figure>

The 1 Watt power output of the radio allows for long range transmissions when obstacles are fewer. Above is a line-of-sight test using a Base unit with line-of-sight to a near by hill-top measuring approximately (ok, with great accuracy) 1.83 miles (2.95km) away.

### Configuration

Enable the LoRa radio with `10) LoRa Radio` in the Radios menu, or the **LoRa** checkbox in Web Config. The other LoRa options appear once it is enabled.

If you don't see the LoRa options, upgrade the [ESP32 firmware](firmware_update_esp32.md) on your device. The radio's own firmware version is shown at the top of the Radios menu; if it reads *LoRa firmware: Unknown*, update the [LoRa radio firmware](firmware_update_stm32.md).

The LoRa radio firmware is updated over WiFi along with the ESP32 firmware. See [Updating RTK Device Firmware](firmware_update.md#updating-over-wifi). If an update over WiFi stops partway, run it again.

The *LoRa Coordination Frequency* must be the same between all Base and Rovers. It accepts 903 to 927MHz. The default is usually sufficient but if other RTK Torches are operating LoRa radios in the area, switching frequencies will allow multiple networks to operate simultaneously.

The *LoRa Transmit Gain* sets the output power of the radio, from 0 to 13dB; the default is 10dB. Lowering it shortens the range and saves power. It is set from the serial menu or the [command line](configure_with_cli.md) (`loraTransmitGain`), not Web Config.

*LoRa Save Settings to Flash* stores the frequency and gain in the radio itself, so they survive a radio restart. It is off by default and needs LoRa radio firmware 3.0.1 or later.

The *Seconds without user serial that must elapse before LoRa radio goes into dedicated listening mode* is our longest user setting name to date! Because of hardware limitations, the device cannot communicate over USB at the same time it communicates with the LoRa radio. For normal Rover operation in the field where a device is usually connected over Bluetooth or other wireless protocols, LoRa operation happens seamlessly and this setting can be ignored. But if a device is connected over USB, and no serial input is received over USB for 30 seconds (default; 10 to 600 seconds), the USB connection will be severed and LoRa communication will be prioritized. A user may want to increase this timeout if a system is communicating with the device over USB, or decrease it if a device is connected to USB (ie, for charging) and LoRa communication should initiate as quickly as possible.

If a timeout has occurred, USB communication can be restored by unplugging and plugging the cable back in.

While an RTK Torch is a Base transmitting corrections over LoRa, it switches the shared serial port to the LoRa radio for every correction message it sends. Characters sent over USB while the port is switched are lost, so commands sent over USB can be ignored or arrive garbled, sometimes for 30 seconds or more. To configure an RTK Torch while it is a LoRa Base, connect over Bluetooth. Over USB, a command may need to be sent more than once.

## Bluetooth Mode

The device can operate in a variety of Bluetooth modes. Use this menu to select between the following:

* **Dual (Default)** - Broadcast over Classic Bluetooth (SPP) and Bluetooth Low Energy (BLE)
* **Classic** - Broadcast over Classic Bluetooth (SPP) only
* **BLE** - Broadcast over Bluetooth Low Energy (BLE) only
* **Off** - Disable the Bluetooth radio

## Accessory Time Offset

Shown only in the Dual Bluetooth mode. This setting applies only to devices that are connecting to iOS phones and tablets. GNSS has extremely accurate time, sometimes more accurate than cellular based time. On some version of iOS, the phone's time is behind GNSS causing the GIS app to discard GNSS updates because they appear to be from the future. This is most prevalent in ArcGIS apps. By delaying the GNSS reports by this amount of time (-1 second is default) the GIS app will use all incoming GNSS reports.

## Clear BT Pairings

Shown only in the Dual Bluetooth mode. Issuing this command will cause the Bluetooth module to erase the MAC addresses of all previously paired devices (tablets, phones, computers, etc). This is rarely needed, but can be helpful when diagnosing a pairing problem.

## EA Protocol Name

This setting is in the Debug Hardware menu (`s`, then `h`, option `24) EA Protocol name`), not the Radios menu. It applies only to devices that are connecting to iOS phones and tablets. To get the GNSS data from the device into a GIS app on iOS, the app needs to be aware of the External Accessory's protocol name. The protocol name can be modified here to allow the RTK device to work with apps that may not be aware of the SparkPNT/SparkFun device.
