# Base Menu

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

In addition to providing accurate local location fixes, SparkFun RTK devices can also serve as a correction source, also called a *Base*. The Base doesn't move and 'knows' where it is so it can calculate the discrepancies between the signals it is receiving and what it should be receiving. Said differently, the Base is told where it is, and that it's not moving. If the GPS signals say otherwise, the Base knows there was a disturbance in the ~~Force~~ ionosphere. These differences are the correction values passed to the Rover so that the Rover can have millimeter-level accuracy.

There are two types of bases: *Surveyed* and *Fixed*. A Surveyed Base is often a temporary base set up in the field. Called a **Survey-In**, this is less accurate but requires only 60 seconds to complete. A Fixed Base is much more accurate but the precise location at which the antenna is located must be known. A Fixed Base is often a structure with an antenna bolted to the side. Raw satellite signals are gathered for a few hours and then processed using Precision Point Position. We have a variety of tutorials that go into depth on these subjects but all you need to know is that all our RTK devices support both Survey-In and Fixed Base techniques.

Please see the following tutorials for more information:

<div class="grid cards" style="grid-template-columns: repeat(auto-fit,minmax(8rem,1fr));" align="center" markdown>

-   <a href="https://learn.sparkfun.com/tutorials/813">
	<figure markdown>
	![Tutorial Thumbnail](https://cdn.sparkfun.com/c/178-100/assets/learn_tutorials/8/1/3/Location-Wandering-GPS-combined.jpg)
	</figure>

	---

	**What is GPS RTK?**</a>

-   <a href="https://learn.sparkfun.com/tutorials/1362">
	<figure markdown>
	![Tutorial Thumbnail](https://cdn.sparkfun.com/c/178-100/assets/learn_tutorials/1/3/6/2/GNSS_RTK_DIY_Surveying_Tutorial.jpg)
	</figure>

	---

	**Setting up a Rover Base RTK System**</a>

-   <a href="https://learn.sparkfun.com/tutorials/1363">
	<figure markdown>
	![Tutorial Thumbnail](https://cdn.sparkfun.com/c/178-100/assets/learn_tutorials/1/3/6/3/Roof_Enclosure.jpg)
	</figure>

	---

	**How to Build a DIY GNSS Reference Station**</a>

</div>

## Mode

The Base Menu allows the user to select between Survey-In or Fixed Base setups.

<figure markdown>
![Serial menu showing Base options](./img/Terminal/SparkFun RTK Everywhere - Base Menu Survey-In.png)
<figcaption markdown>
Base Menu showing Survey-In Mode
</figcaption>
</figure>

In **Survey-In** mode, the minimum observation time can be set. The default is 60 seconds, and 60 to 600 seconds is accepted. The survey completes when the observation time has elapsed *and* the mean 3D standard deviation is better than the required value (5.00m by default, 1.0 to 10.0m accepted). The UM980 in the RTK Torch does not support a required standard deviation, so on the Torch the survey completes when the observation time has elapsed. Before a Survey-In is started, the device waits for the position accuracy to be better than the required initial positional accuracy (0.1 to 10.0m accepted; the default comes from the GNSS receiver, **1.00m** on the ZED-F9P and mosaic-X5 and **2.00m** on the UM980 and LG290P). Don't be fooled; setting the observation time to 4 hours is not going to significantly improve the accuracy of the survey - use [PPP](https://learn.sparkfun.com/tutorials/how-to-build-a-diy-gnss-reference-station#gather-raw-gnss-data) instead.

<figure markdown>
![Survey-In settings in Web Config](./img/WiFi Config/SparkFun%20RTK%20Base%20Survey%20In.png)
<figcaption markdown>
Survey-In settings in Web Config
</figcaption>
</figure>

<figure markdown>
![Fixed Base Coordinate input](./img/Terminal/SparkFun RTK Everywhere - Base Menu Fixed ECEF.png)
<figcaption markdown>
Base Menu showing Fixed Base Mode with ECEF Coordinates
</figcaption>
</figure>

In **Fixed** mode, the coordinates of the antenna need to be set. These can be entered in ECEF or Geographic coordinates. The antenna height (the pole length) and the antenna phase center are set in this menu as well, and are added to the entered altitude to give the position of the antenna.

Coordinates are checked as they are entered. A latitude outside -90 to 90, a longitude outside -180 to 180, minutes or seconds outside their range, an antenna height outside -15000 to 15000mm, or an antenna phase center outside -200 to 200mm is refused and nothing is changed.

Coordinates, the antenna height and the antenna phase center can be changed while the device is already operating as a fixed base. The change is applied right away: the base restarts with the new position without a reboot.

Once the device has been configured, a user enters Base mode by changing the mode in the [System Menu](menu_system.md).

If the device is configured for *Survey-In* base mode, the survey will begin. The mean standard deviation will be printed as well as the time elapsed. For most Survey-In setups, the survey will complete in around 60 seconds.

In *Fixed Base* mode the GNSS receiver will go into Base mode with the defined coordinates and immediately begin outputting RTCM correction data.

On RTK Facet mosaic, the Survey-In starts as soon as Base mode is entered: the required initial positional accuracy does not apply. The minimum observation time and the required mean 3D standard deviation do apply, and the mean of the positions observed over that time becomes the base position.

If the GNSS receiver cannot be put into fixed base mode within **5 minutes**, the device prints *Failed to start fixed base within 300 seconds. Returning to Rover mode*, shows a failure on the display, and returns to Rover mode rather than retrying forever. The most common cause is a receiver that is waiting for a fix before it will accept geodetic coordinates, so check the antenna's view of the sky.

## Base Assist

Base Assist makes the position the device is reporting now the fixed base position, then starts a fixed base there. Use it when the device already has a precise position (RTK Fix or a converged PPP solution) and you want to send corrections from that spot without a Survey-In.

Base Assist can be started from:

- The display menu (**BaseAssist**, shown as BaseAsst on 64x48 displays)
- The System menu, option `A) Switch to Base mode using Base Assist`
- Web Config: select **Base Assist** in Base Configuration. The page shows the current solution type and horizontal accuracy. Select **Use Current Position as Fixed Base**, then **Confirm**. The device saves the position and resets into Base mode. Unsaved changes on the page are lost, so save other changes first.

The device needs a GNSS fix: without one, Web Config reports that the position was not captured and nothing changes. When the fixed base coordinates are geodetic, the antenna height and antenna phase center are subtracted from the altitude, so set them before starting Base Assist. In Web Config, a rover's NTRIP Client keeps running while the page is open, so an RTK Fix is kept up to the moment you confirm.

## NTRIP Server

**NTRIP** is where the real fun begins. The Base needs a method for getting the correction data to the Rover. This can be done using radios but that's limited to a few kilometers at best. If you've got WiFi reception, use the internet!

Enabling NTRIP will present a handful of new options seen below:

<figure markdown>
![NTRIP Server Settings](./img/Terminal/SparkFun RTK Everywhere - Base Menu Fixed Geodetic NTRIP Server.png)
<figcaption markdown>
Settings for the NTRIP Servers
</figcaption>
</figure>

This is a powerful feature of the RTK line of products. The RTK device can be configured to transmit its RTCM directly over WiFi to up to **4 Casters**. This eliminates the need for a radio link between one Base and one Rover. Providing more than one caster is a unique RTK Everywhere feature that allows a single base installation to push corrections to a public Caster (such as RTK2Go) as well as payment-generating casters (such as [Onocoy](https://www.onocoy.com/) or [Geodnet](https://geodnet.com/)).

Once the NTRIP server is enabled you will need a handful of credentials:

- Local WiFi SSID and password
- A casting service such as [RTK2Go](http://www.rtk2go.com) or [Emlid](http://caster.emlid.com) (the port is almost always 2101)
- A mount point (required) and password (required)

If the NTRIP server is enabled the device will first attempt to connect to WiFi. Once WiFi connects the device will attempt to connect to the NTRIP mount point. Once connected, every second a few hundred bytes, up to ~2k, will be transmitted to your mount point.

The RTK device will monitor each NTRIP Server connection and automatically attempt to restart it if WiFi or if the Caster is disconnected.

The Caster User PW and Mountpoint PW of each server are shown as `********`. To see them, select **39) Show NTRIP Server passwords** (shown when the NTRIP Server is enabled). The passwords are printed once, and only when the menu is used over the USB serial port; over Bluetooth or a TCP connection, the menu replies `Passwords can only be shown over the USB serial port`.

<a id="commonly-use-coordinates"></a>

## Commonly Used Coordinates

<figure markdown>
![List of common coordinates](./img/WiFi Config/SparkFun%20RTK%20Base%20Configure%20-%20Commonly%20Used%20Points%20Menu.png){ width="345" }
<figcaption markdown>
A list of common coordinates
</figcaption>
</figure>

For users who return to the same base position or monument, the coordinates can be saved to a 'Commonly Used Coordinates' list. A nickname and the X/Y/Z positions are saved to the list. Any record on the list can be loaded from the list into the X/Y/Z fields allowing quick switching without the need to hand record or re-enter coordinates from day-to-day repositioning of the base.

## RTCM Message Rates

When the device is in Base mode, the fix rate is set to 1Hz. This will override any Rover setting.

<figure markdown>
![The list of supported RTCM messages](./img/WiFi Config/SparkFun%20RTK%20-%20Base%20RTCM%20Rates%20Menu.png){ width="366" }
<figcaption markdown>
RTCM Rates in the Base Configuration section of Web Config
</figcaption>
</figure>

Additionally, RTCM messages are generated at a rate of 1Hz. If lower RTCM rates are desired the RTCM Rates menu can be used to modify the rates of any supported RTCM message. This can be helpful when using longer-range radios that have lower bandwidth.

## Supported Lat/Long Coordinate Formats

<figure markdown>
![Entering coordinates in alternate formats](./img/WiFi Config/SparkFun%20RTK%20-%20Alternate%20Coordinate%20Types%20for%20Fixed%20Base.png)
<figcaption markdown>
</figcaption>
</figure>

When entering coordinates for a fixed Base in Geodetic format, the following formats are supported:

- DD.ddddddddd (ie -105.184774720, 40.090335429)
- DDMM.mmmmmmm (ie -10511.0864832)
- DD MM.mmmmmmm (ie 40 05.42013)
- DD-MM.mmmmmmm (40-05.42013)
- DDMMSS.ssssss (-1051105.188992)
- DD MM SS.ssssss (-105 11 05.188992)
- DD-MM-SS.ssssss (40-05-25.2075)

<figure markdown>
![Coordinate formats in the Base serial menu](./img/Terminal/SparkFun RTK Everywhere - Base Menu Alternate Coordinate Format.png)
<figcaption markdown>
Coordinates shown in DD MM SS.ssssss format
</figcaption>
</figure>

These coordinate formats are automatically detected and converted as needed. The coordinates are displayed in the format they are entered. If a different format is desired, the coordinate display format can be changed via the serial Base menu.

For more information about coordinate formats, check out this [online converter](https://www.earthpoint.us/convert.aspx).

## Base Cast

<figure markdown>
![RTK Postcard display in Base Cast mode](./img/Displays/SparkFun_RTK_Postcard_BaseCasting.png)
<figcaption markdown>
Device in Base Cast Mode
</figcaption>
</figure>

Base Cast mode enables the following settings:

* Enables Base mode
* Enables NTRIP Caster mode
* Enables TCP on port 2101
* Enables WiFi AP mode on IP 192.168.4.1

This is helpful when using the RTK device in conjunction with a drone controller that expects connectivity to a near by Base over WiFi. All of these settings can be set manually; Base Cast mode just provides an easy and quick way to put the RTK device into the default mode compatible with most drone controllers.

<figure markdown>
![RTK Postcard mode menu with BaseCast highlighted](./img/Displays/SparkFun_RTK_Postcard_BaseCast.png)
<figcaption markdown>
BaseCast Menu Option
</figcaption>
</figure>

This mode can be entered from the [System Menu](menu_system.md), using the display menu (if a display is attached), or by setting the *System Initial State* to **BaseCast** via [Browser Config](configure_with_browser.md).

## Local Base Setup

For more information about different types of bases and how to set one up, please refer to the [Creating a Local Base](local_base.md) documentation.