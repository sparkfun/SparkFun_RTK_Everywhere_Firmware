# Displays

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
- Torch: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- TX2: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }

</div>

A variety of RTK devices utilize a 0.96" or 1.3" high-contrast OLED display. See [Configure From Display](configure_from_display.md) for information about how the navigation works on each model. While small, the display packs various situational data that can be helpful in the field. This section describes each possible display state.

<figure markdown>
![RTK EVK - 1.3" OLED](<./img/Displays/SparkFun RTK Display - RTK Fix Ethernet 128x64.png>)
<figcaption markdown>
Rover mode on the RTK EVK's 1.3" OLED display
</figcaption>
</figure>

## Power On/Off

<figure markdown>
![Power On screen](<./img/Displays/SparkFun RTK Display - Power On 64x48.png>)
<figcaption markdown>
Power On screen on the RTK Facet mosaic
</figcaption>
</figure>

Press and hold the power button until the display illuminates to turn on the device. Similarly, press and hold the power button to turn off the device.

The Power On screen shows the brand, the device name and the firmware version. When the device is turned off, the display shows *Shutting Down...* before it goes dark.

### Force Power Off

In the event that a device becomes unresponsive, the device can be completely powered off by holding the power button for 10 seconds or more. The force-power-off method is hardware-based and will therefore work regardless of what firmware the device may be running.

<figure markdown>
![Multiple COM ports shown](./img/Serial/SparkFun_RTK_Facet_-_Multiple_COM_Ports.jpg)
<figcaption markdown>
</figcaption>
</figure>

If the power state of a device is not known (for example, because a display may be malfunctioning) the device can be connected to USB. If one or more COM ports enumerate, the device is on (shown above). If no COM ports are seen, the device is fully powered off.

## Rover Fix

<figure markdown>
![Rover with location fix](<./img/Displays/SparkFun RTK Display - Rover Fix 64x48.png>)
<figcaption markdown>
Rover with location fix
</figcaption>
</figure>

<figure markdown>
![RTK EVK with location fix and Ethernet connected](<./img/Displays/SparkFun RTK Display - Rover Fix 128x64.png>)
<figcaption markdown>
RTK EVK with location fix and Ethernet connected
</figcaption>
</figure>

Upon power up the device will enter either Rover mode or Base mode. Above, the Rover mode is displayed.

- **MAC:** The MAC address of the internal Bluetooth module. This is helpful knowledge when attempting to connect to the device from your phone. This will change to a Bluetooth symbol once connected. On the 0.96" display, when WiFi or ESP-NOW is also on, the MAC is shortened to its last two characters to make room for the WiFi or ESP-NOW icon.
- **HPA:** Horizontal positional accuracy is an estimate of how accurate the current positional readings are. This number will decrease rapidly after the first power-up and settle around 0.3m depending on your antenna and view of the sky. When RTK fix is achieved this icon will change to a double circle and the HPA number will decrease even further to as low as 0.014m.
- **SIV:** Satellites in view is the number of satellites used for the fix calculation. This symbol will blink before a location fix is generated and become solid when the device has a good location fix. SIV is a good indicator of how good of a view the antenna has. This number will vary but anything above 10 is adequate. We've seen as high as 31.
- **Model:** This icon will change depending on the selected dynamic model: Portable (default) Pedestrian, Sea, Bike, Stationary, etc.
- **Log:** This icon will remain animated while the log file is increasing. This is a good visual indication that you have an microSD card inserted and the device can successfully record to it. There are three logging icons ![Logging icons](img/Displays/SparkFun%20RTK%20Logging%20Types.png)
	- Standard (three lines) is shown when the standard 5 NMEA messages are being logged
	- PPP (capital P) is shown when the standard 5 NMEA + RAWX and SFRBX messages are recorded. This is most often used for post process positioning (PPP) and 12 to 24-hour logs for [fixed permanent bases](permanent_base.md).
	- Custom (capital C) is shown when a custom set of messages are being recorded (not standard, and not PPP).
- **IP Address:** On the RTK EVK 1.3" OLED, the full Ethernet or WiFi IP Address is shown at the bottom left of the display.

## Rover RTK Fix

<figure markdown>
![Rover with RTK Fix and Bluetooth connected](<./img/Displays/SparkFun RTK Display - RTK Fix Bluetooth 64x48.png>)
<figcaption markdown>
Rover with RTK Fix and Bluetooth connected
</figcaption>
</figure>

<figure markdown>
![RTK EVK with RTK Fix and Ethernet connected](<./img/Displays/SparkFun RTK Display - RTK Fix Ethernet 128x64.png>)
<figcaption markdown>
RTK EVK with RTK Fix and Ethernet connected
</figcaption>
</figure>

Once NTRIP is enabled on your phone or RTCM data is being streamed into the **Radio** port the device will gain an RTK Fix. You should see the HPA drop to 14mm with a double circle bulls-eye as shown above.

## Base Survey-In

<figure markdown>
![RTK device in Survey-In Mode](<./img/Displays/SparkFun RTK Display - Survey-In 64x48.png>)
<figcaption markdown>
RTK device in Survey-In Mode
</figcaption>
</figure>

Pressing the Setup button will change the device to Base mode. If the device is configured for *Survey-In* base mode, a flag icon will be shown and the survey will begin. The mean standard deviation will be shown as well as the time elapsed. For most Survey-In setups, the survey will complete when both 60 seconds have elapsed *and* a mean of 5m or less is obtained.

## Base Transmitting

<figure markdown>
![RTK device in Fixed Transmit Mode](<./img/Displays/SparkFun RTK Display - Fixed Base Xmitting 64x48.png>)
<figcaption markdown>
RTK device in Fixed Transmit Mode
</figcaption>
</figure>

Once the *survey-in* is complete the device enters RTCM Transmit mode. The number of RTCM transmissions is displayed. By default, this is one per second.

The *Fixed Base* mode is similar but uses a structure icon (shown above) to indicate a fixed base.

## Base Transmitting NTRIP

If the NTRIP server is enabled the device will first attempt to connect over WiFi. The WiFi icon will blink until a WiFi connection is obtained. If the WiFi icon continually blinks be sure to check your SSID and PW for the local WiFi.

<figure markdown>
![RTK device in Transmit Mode with NTRIP](<./img/Displays/SparkFun RTK Display - Fixed Base Casting 64x48.png>)
<figcaption markdown>
RTK device in Transmit Mode with NTRIP
</figcaption>
</figure>

Once WiFi connects the device will attempt to connect to the NTRIP mount point. Once successful the display will show 'Casting' along with a solid WiFi icon. The number of successful RTCM transmissions will increase every second.

In Base mode, an icon for each active way of sending corrections (ESP-NOW, LoRa, NTRIP Server, NTRIP Caster) is shown next to the logging icon. Above, the NTRIP Server icon is shown.

During NTRIP transmission, WiFi is turned on and Bluetooth is turned off. You should not need the location information of the base, so Bluetooth should not be needed. If necessary, connect to the USB port to view detailed location and GNSS receiver configuration information.

## Firmware Update

While the firmware is being updated, the display shows which subsystem is being programmed - *Updating / System / Firmware*, *Updating / GNSS / Firmware*, and so on - followed by a progress screen with the percentage complete. The subsystems are updated one at a time, with the ESP32 last, and the device restarts when the update is complete. See [Updating Firmware](firmware_update.md).

<figure markdown>
![Updating the GNSS firmware on a 64x48 display](<./img/Displays/SparkFun RTK Display - Firmware Update Start 64x48.png>)
![Firmware update progress on a 64x48 display](<./img/Displays/SparkFun RTK Display - Firmware Update Progress 64x48.png>)
<figcaption markdown>
The start of an update and its progress on the RTK Facet mosaic
</figcaption>
</figure>

<figure markdown>
![Firmware update progress on a 128x64 display](<./img/Displays/SparkFun RTK Display - Firmware Update Progress 128x64.png>)
<figcaption markdown>
Update progress on the RTK EVK and RTK Postcard
</figcaption>
</figure>

## Halt

If the firmware detects a condition it cannot safely continue from, the display shows **Halt**.

<figure markdown>
![Halt on a 64x48 display](<./img/Displays/SparkFun RTK Display - Halt 64x48.png>)
![Halt on a 128x64 display](<./img/Displays/SparkFun RTK Display - Halt 128x64.png>)
<figcaption markdown>
Halt on the RTK Facet mosaic (left) and the RTK EVK and RTK Postcard (right)
</figcaption>
</figure>

- **Heap corruption** - The device prints `HALTED:` and the reason over serial, then restarts after 5 seconds. Pressing any key over the serial connection pauses the countdown; pressing `f` then performs a [factory reset](menu_system.md), and any other key restarts the device immediately. If the device halts this way three times in a row without a successful boot in between, it factory resets itself: the cause is usually corrupt settings, and a reset clears them.
- **Other fatal errors** - The device prints `HALTED:` and the reason over serial every 15 seconds and waits. Sending a carriage return restarts it. These conditions should never happen on a production device; if one does, please [report it](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/issues) with the serial output.

## Antenna Detection

<!--
Compatibility Icons
====================================================================================

:material-radiobox-marked:{ .support-full title="Feature Supported" }
:material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
:material-radiobox-blank:{ .support-none title="Feature Not Supported" }
-->

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
- Postcard: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Torch: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- TX2: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }

</div>

On devices that support it, open circuit and short circuit detection is available on the GNSS antenna connection.

<figure markdown>
![RTK EVK indicating antenna open circuit](<./img/Displays/SparkFun RTK Display - Antenna Open 128x64.png>)
<figcaption markdown>
RTK EVK with the GNSS antenna disconnected (open circuit)
</figcaption>
</figure>

<figure markdown>
![RTK EVK indicating antenna short circuit](<./img/Displays/SparkFun RTK Display - Antenna Short 128x64.png>)
<figcaption markdown>
RTK EVK with a GNSS antenna cable fault (short circuit)
</figcaption>
</figure>

The RTK Facet mosaic hardware supports antenna detection, however, at the time of writing, the RTK Everywhere firmware does not. We plan to add this feature in the near future.

## Corrections Source Icons

The RTK Everywhere Firmware will display an additional icon to show which corrections source is currently providing RTK corrections. If multiple corrections sources are active, the icon shows which source has priority. Please see [Corrections Priorities](./menu_corrections_priorities.md) for more information on how to prioritise the corrections sources.

The corrections source icon will appear on the bottom row of the OLED display, just left of the logging icon.

In the 1.3" screenshot below, PPP services are enabled, and the PPP signal is detected over HAS E6:

<figure markdown>
![RTK Postcard receiving PPP signal](<./img/Displays/SparkFun RTK Postcard PPP Enabled Icon.png>)
<figcaption markdown>
PPP Corrections
</figcaption>
</figure>

In the 0.96" screenshot below, RTK corrections are being delivered by NTRIP (RTK2go / SNIP):

<figure markdown>
![RTK Everywhere corrections source icon](./img/Corrections/SparkFun%20RTK%20Corrections%20Source%20Icon%2064x48.png)
<figcaption markdown>
NTRIP (RTK2go / SNIP) corrections
</figcaption>
</figure>

Each corrections source has a unique icon:

<figure markdown>
![RTK Everywhere corrections source icons](./img/Corrections/SparkFun%20RTK%20Corrections%20Source%20Icons%201.png)
<figcaption markdown>
From left to right: External Radio; ESP-NOW; LoRa Radio; Bluetooth; PPP
</figcaption>
</figure>

<figure markdown>
![RTK Everywhere corrections source icons](./img/Corrections/SparkFun%20RTK%20Corrections%20Source%20Icons%202.png)
<figcaption markdown>
From left to right: USB Serial; TCP (NTRIP); L-Band
</figcaption>
</figure>


