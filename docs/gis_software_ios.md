# iOS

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

There are a variety of 3rd party apps available for GIS and surveying for [Android](gis_software_android.md), [iOS](gis_software_ios.md), and [Windows](gis_software_windows.md). We will cover a few examples below that should give you an idea of how to get the incoming NMEA data into the software of your choice. The screenshots were taken with several RTK products, so the device names in them vary; your device appears under the name described in [Bluetooth Name](connecting_bluetooth.md#bluetooth-name).

## ArcGIS Field Maps

Currently, ArcGIS Field Maps only works with MFi certified devices. None of the products in this manual are MFi certified. The SparkPNT TX2 is; see the [TX2 Product Manual](https://docs.sparkpnt.com/TX2/) if you need Field Maps.

ArcGIS Field Maps does not have a built-in NTRIP Client so to get corrections into the SparkPNT device we will use SW Maps over BLE. Install [SW Maps](https://apps.apple.com/us/app/sw-maps/id6444248083) from the app store.

<figure markdown>
![Connect to the device in SW Maps](./img/FieldMaps/SparkFun RTK iOS Field Maps - Connect SW Maps.png){ width="255" }
</figure>


Before opening Field Maps, open SW Maps. Shown above, click on the receiver icon to Connect to the receiver. 

<figure markdown>
![Scanning bluetooth devices](./img/FieldMaps/SparkFun RTK iOS Field Maps - Connect SW Maps Bluetooth Scan.png){ width="265" }
</figure>

Do a scan. Connect to the SparkPNT device. If multiple SparkPNT devices are detected, look at the device ID printed on the outside of the device. The last 6 characters of the device ID will be broadcast as part of the device name.

<figure markdown>
![Open NTRIP Client settings](./img/FieldMaps/SparkFun RTK iOS Field Maps - SW Maps NTRIP Client.png){ width="254" }
</figure>

Once connected, close the device settings and from the main window (shown above) click on the cloud icon to open the NTRIP Client settings.

<figure markdown>
![Enter credentials](./img/FieldMaps/SparkFun RTK iOS Field Maps - SW Maps NTRIP Credentials.png){ width="289" }
</figure>

Enter the credentials for the NTRIP Caster. Any correction service is compatible. See [Correction Sources](correction_sources.md) for a list of available providers.

<figure markdown>
![Data flowing through NTRIP Client](./img/FieldMaps/SparkFun RTK iOS Field Maps - SW Maps NTRIP Data Rate.png){ width="266" }
</figure>

Once the credentials are entered, click on 'Connect'. Confirm the data rate is more than 0 bytes per second, then close the settings to return to the main window.

<figure markdown>
![RTK Fix in SW Maps](./img/FieldMaps/SparkFun RTK iOS Field Maps - SW Maps RTK Fix.png){ width="257" }
</figure>

Above, we see the device has achieved an RTK Fix with 7mm horizontal accuracy.

<figure markdown>
![Two devices shown in Bluetooth listing](./img/FieldMaps/SparkFun RTK iOS Field Maps - Dual Bluetooth.png){ width="273" }
</figure>

Open Bluetooth settings and connect to the second SparkPNT device. The first listing represents the connection to SW Maps over BLE. The second listing is for connecting over Bluetooth Classic (completed over MFi).

<figure markdown>
![Opening the profile](./img/FieldMaps/SparkFun RTK iOS Field Maps - Main.png){ width="264" }
</figure>

Open Field Maps. Click on the Profile icon.

<figure markdown>
![Changing providers](./img/FieldMaps/SparkFun RTK iOS Field Maps - Provider.png)
</figure>

Change the Location Provider.

<figure markdown>
![Add a provider](./img/FieldMaps/SparkFun RTK iOS Field Maps - Add a Provider.png)
</figure>

Above, select Add a provider'.

<figure markdown>
![Select the SparkFun provider](./img/FieldMaps/SparkFun RTK iOS Field Maps - Add Provider.png)
</figure>

Above, select the SparkFun Electronics provider type.

<figure markdown>
![Entering antenna height](./img/FieldMaps/SparkFun RTK iOS Field Maps - Antenna Height.png){ width="260" }
</figure>

On this step, take your time entering the antenna height information. This value, in meters, is the combined value of the **pole length** that will be used (1.8m is common) plus the **antenna phase center** (APC) of the RTK device. Above, an RTK Torch is shown: 1.8m pole + 129mm APC = 1.929m. If your antenna height is entered incorrectly, the vertical component of your location recordings will be inaccurate. Click Done once complete.

<figure markdown>
![Select SparkFun as the provider](./img/FieldMaps/SparkFun RTK iOS Field Maps - Select Provider.png){ width="263" }
</figure>

Select the SparkFun provider.

<figure markdown>
![Field Maps showing RTK Fix](./img/FieldMaps/SparkFun RTK iOS Field Maps - Location Bubble.png){ width="257" }
</figure>

Return to the home screen and open 'World Imagery'. Confirm the device is reporting ~1 to 2cm GPS accuracy. You can now commence with work.

## ArcGIS QuickCapture

<figure markdown>
![ArcGIS QuickCapture splash screen](./img/QuickCapture/SparkFun RTK QuickCapture - Main Window.png){ width="229" }
<figcaption markdown>
</figcaption>
</figure>

[ArcGIS QuickCapture](https://apps.apple.com/us/app/arcgis-quickcapture/id1451433781) is a popular offering from Esri that works well with SparkFun RTK products.

ArcGIS QuickCapture connects to the RTK device over TCP. In other words, the RTK device needs to be connected to the same WiFi network as the device running QuickCapture. Generally, this is an iPhone or iPad operating as a hotspot.

The iOS hotspot defaults to 5GHz. This must be changed to 2.4GHz. Please see [Hotspot Settings](gis_software_ios.md#hotspot-settings).

<figure markdown>
![WiFi network setup via Web Config](./img/ArcGIS/SparkFun RTK - ArcGIS WiFi Hotspot Web Config.png)
<figcaption markdown>
</figcaption>
</figure>

<figure markdown>
![Adding WiFi network to settings](./img/ArcGIS/SparkFun RTK - ArcGIS WiFi Hotspot.png)
<figcaption markdown>
</figcaption>
</figure>

The RTK device must use WiFi to connect to the iPhone or iPad. In the above image, the device will attempt to connect to *iPhone* (a cell phone hotspot) when WiFi is needed.

<figure markdown>
![TCP Server Enabled on port 2948](./img/ArcGIS/SparkFun RTK - ArcGIS TCP Config.png)
<figcaption markdown>
</figcaption>
</figure>

Next, the RTK device must be configured as a *TCP Server*. The default port of 2948 works well. See [TCP/UDP Menu](menu_tcp_udp.md) for more information.

<figure markdown>
![RTK device showing IP address](./img/QuickCapture/iOS/SparkFun RTK QuickCapture iOS - IP Address.png)
<figcaption markdown>
</figcaption>
</figure>

Once the RTK device connects to the WiFi hotspot, its IP address can be found in the [System Menu](menu_system.md). This is the number that needs to be entered into QuickCapture. You can now proceed to the QuickCapture app to set up the software connection.

<figure markdown>
![Main screen](./img/QuickCapture/iOS/SparkFun RTK QuickCapture - Main Screen.png){ width="262" }
<figcaption markdown>
</figcaption>
</figure>

From the main screen, press the hamburger icon in the top left corner.

<figure markdown>
![Settings button](./img/QuickCapture/iOS/SparkFun RTK QuickCapture - Settings Menu.png){ width="270" }
<figcaption markdown>
</figcaption>
</figure>

Press the **Settings** button.

<figure markdown>
![Location Provider button](./img/QuickCapture/iOS/SparkFun RTK QuickCapture - Settings Menu Location Provider.png)
<figcaption markdown>
</figcaption>
</figure>

Select the **Location Provider** option.

Select **Via Network**.

<figure markdown>
![TCP Network Information](./img/QuickCapture/iOS/SparkFun RTK QuickCapture - TCP Settings.png)
<figcaption markdown>
</figcaption>
</figure>

Enter the IP address and port previously obtained from the RTK device and click **ADD**.

<figure markdown>
![List of providers showing TCP connection](./img/QuickCapture/iOS/SparkFun RTK QuickCapture - TCP Added.png)
<figcaption markdown>
</figcaption>
</figure>

That provider should now be shown connected.

<figure markdown>
![Browse project button](./img/QuickCapture/iOS/SparkFun RTK QuickCapture - Main Add Project.png){ width="255" }
<figcaption markdown>
</figcaption>
</figure>

From the main screen, click on the plus in the lower left corner and then **BROWSE PROJECTS**.

<figure markdown>
![List of projects](./img/QuickCapture/iOS/SparkFun RTK QuickCapture - Add Project.png){ width="283" }
<figcaption markdown>
</figcaption>
</figure>

For this example, add the BioBlitz project.

<figure markdown>
![GPS Accuracy and map in BioBlitz project](./img/QuickCapture/iOS/SparkFun RTK QuickCapture - BioBlitz Project.png){ width="257" }
<figcaption markdown>
</figcaption>
</figure>

Above, we can see the GPS accuracy is better than 1ft. Click on the map icon in the top right corner.

<figure markdown>
![QuickCapture map](./img/QuickCapture/iOS/SparkFun RTK QuickCapture - Map.png){ width="251" }
<figcaption markdown>
</figcaption>
</figure>

From the map view, we can see our location with very high accuracy. We can now begin gathering point information with millimeter accuracy.

## ArcGIS Survey123

<figure markdown>
![ArcGIS Survey123 Home Screen](./img/ArcGIS/SparkFun RTK - ArcGIS Main Screen.png){ width="255" }
<figcaption markdown>
ArcGIS Survey123 Home Screen
</figcaption>
</figure>

[ArcGIS Survey123](https://apps.apple.com/us/app/arcgis-survey123/id993015031) is a popular offering from Esri that works well with SparkFun RTK products.

ArcGIS Survey123 connects to the RTK device over TCP. In other words, the RTK device needs to be connected to the same WiFi network as the device running ArcGIS. Generally, this is an iPhone or iPad.

The iOS hotspot defaults to 5GHz. This must be changed to 2.4GHz. Please see [Hotspot Settings](gis_software_ios.md#hotspot-settings).

<figure markdown>
![WiFi network setup via Web Config](./img/ArcGIS/SparkFun RTK - ArcGIS WiFi Hotspot Web Config.png)
<figcaption markdown>
</figcaption>
</figure>

<figure markdown>
![Adding WiFi network to settings](./img/ArcGIS/SparkFun RTK - ArcGIS WiFi Hotspot.png)
<figcaption markdown>
Adding WiFi network to settings
</figcaption>
</figure>

The RTK device must use WiFi to connect to the data collector. Using a cellular hotspot or cellphone is recommended. In the above image, the device will attempt to connect to *iPhone* (a cell phone hotspot) when WiFi is needed.

<figure markdown>
![TCP Server Enabled on port 2948](./img/ArcGIS/SparkFun RTK - ArcGIS TCP Config.png)
<figcaption markdown>
TCP Server Enabled on port 2948
</figcaption>
</figure>

Next, the RTK device must be configured as a *TCP Server*. The default port of 2948 works well. See [TCP/UDP Menu](menu_tcp_udp.md) for more information.

<figure markdown>
![RTK device showing IP address](./img/ArcGIS/SparkFun RTK - ArcGIS WiFi IP Address.png)
<figcaption markdown>
RTK device showing IP address
</figcaption>
</figure>

Once the RTK device connects to the WiFi hotspot, its IP address can be found in the [System Menu](menu_system.md). This is the number that needs to be entered into ArcGIS Survey123. You can now proceed to the ArcGIS Survey123 app to set up the software connection.

<figure markdown>
![ArcGIS Survey123 Home Screen](./img/ArcGIS/SparkFun RTK - ArcGIS Main Screen.png){ width="255" }
<figcaption markdown>
ArcGIS Survey123 Home Screen
</figcaption>
</figure>

From the home screen, click on the 'hamburger' icon in the upper right corner.

<figure markdown>
![ArcGIS Survey123 Settings Menu](./img/ArcGIS/SparkFun RTK - ArcGIS Settings.png){ width="254" }
<figcaption markdown>
ArcGIS Survey123 Settings Menu
</figcaption>
</figure>

From the settings menu, click on the *Settings* gear.

<figure markdown>
![ArcGIS Survey123 Settings List](./img/ArcGIS/SparkFun RTK - ArcGIS Settings List.png)
<figcaption markdown>
ArcGIS Survey123 Settings List
</figcaption>
</figure>

From the settings list, click on *Location*.

<figure markdown>
![ArcGIS Survey123 List of Location Providers](./img/ArcGIS/SparkFun RTK - ArcGIS Location Providers.png)
<figcaption markdown>
ArcGIS Survey123 List of Location Providers
</figcaption>
</figure>

Click on the *Add location provider*.

<figure markdown>
![ArcGIS Survey123 Network Connection Type](./img/ArcGIS/SparkFun RTK - ArcGIS Location Network.png)
<figcaption markdown>
ArcGIS Survey123 Network Connection Type
</figcaption>
</figure>

Select *Network*.

<figure markdown>
![ArcGIS Survey123 TCP Connection Information](./img/ArcGIS/SparkFun RTK - ArcGIS Network Information.png)
<figcaption markdown>
ArcGIS Survey123 TCP Connection Information
</figcaption>
</figure>

Enter the IP address previously found along with the TCP port. Once complete, click *Add*.

<figure markdown>
![ArcGIS Survey123 Sensor Settings](./img/ArcGIS/SparkFun RTK - ArcGIS Sensor Settings.png)
<figcaption markdown>
ArcGIS Survey123 Sensor Settings
</figcaption>
</figure>

You may enter various sensor-specific settings including antenna height, if desired. To view real-time sensor information, click on the satellite icon in the upper right corner.

<figure markdown>
![ArcGIS Survey123 Sensor Data](./img/ArcGIS/SparkFun RTK - ArcGIS Sensor Data.png){ width="253" }
<figcaption markdown>
ArcGIS Survey123 Sensor Data
</figcaption>
</figure>

The SparkFun RTK device's data should now be seen. Click on the *Map* icon to return to the mapping interface.

<figure markdown>
![ArcGIS Survey123 Map Interface](./img/ArcGIS/SparkFun RTK - ArcGIS Map Interface.png){ width="253" }
<figcaption markdown>
ArcGIS Survey123 Map Interface
</figcaption>
</figure>

Returning to the map view, we can now begin gathering point information with millimeter accuracy.

## Diamond Maps

Diamond Maps is *very* easy to use and setup for RTK work. Once the app is installed, open a project.

<figure markdown>
![Diamond Maps Home Screen](<./img/DiamondMaps/SparkFun RTK Diamond Maps iOS - Map.PNG>){ width="248" }
</figure>

Above, select the hamburger icon to open the menu.

<figure markdown>
![Select GPS Status Button](<./img/DiamondMaps/SparkFun RTK Diamond Maps iOS - GPS Menu.PNG>){ width="248" }
</figure>

Press *GPS Status* to open the settings.

<figure markdown>
![Press the GPS Select Button](<./img/DiamondMaps/SparkFun RTK Diamond Maps iOS - GPS Select.PNG>){ width="248" }
</figure>

Press *Select* to open the GPS selection menu.

<figure markdown>
![Scan for Bluetooth devices button](<./img/DiamondMaps/SparkFun RTK Diamond Maps iOS - Scan Bluetooth.PNG>){ width="247" }
</figure>

Press the *Scan for Bluetooth Devices* button.

<figure markdown>
![Selecting a SparkPNT device](<./img/DiamondMaps/SparkFun RTK Diamond Maps iOS - Select Bluetooth.PNG>){ width="248" }
</figure>

Select the SparkPNT device to connect to.

<figure markdown>
![GPS output](<./img/DiamondMaps/SparkFun RTK Diamond Maps iOS - GPS Connected.PNG>){ width="248" }
</figure>

Above, we can see that we have satellites in view, with ~0.82ft accuracy. Click *Setup* for the NTRIP Client.

<figure markdown>
![NTRIP Client Credentials](<./img/DiamondMaps/SparkFun RTK Diamond Maps iOS - Setup NTRIP.PNG>){ width="248" }
</figure>

Enter the NTRIP Client Credentials for your RTK network. Do you need access to corrections? See [Correction Sources](correction_sources.md) for a list of available providers.

Double check that **Send GGA* is set correctly. Most services require GGA be sent every 10 to 30 seconds. Once the credentials are entered, press *Start*.

<figure markdown>
![RTK Fix in Diamond Maps](<./img/DiamondMaps/SparkFun RTK Diamond Maps iOS - Do Work with RTK.PNG>){ width="248" }
</figure>

Return to the home screen and view the location. Note the accuracy is excellent at 0.03ft.

## Hotspot Settings

Apple released an iOS update in mid 2024 that changed the default hotspot frequency to 5GHz. The RTK product line uses 2.4GHz for WiFi and will not be able to communicate at this frequency. This can be fixed by opening *Settings* then **Personal Hotspot**.

<figure markdown>
![iOS Hotspot settings](./img/iOS/SparkFun RTK iOS - Hotspot Settings.png){ width="257" }
<figcaption markdown>
</figcaption>
</figure>

Be sure to enable *Maximize Compatibility*. This will force the hotspot to use 2.4GHz.

## QField

<figure markdown>
![Opening page of QField](./img/QField/SparkFun RTK QField - Opening Page.png){ width="242" }
<figcaption markdown>
</figcaption>
</figure>

[QField](https://docs.qfield.org/get-started/) is a free iOS app that runs QGIS.

<figure markdown>
![Modified NMEA messages on RTK Torch](./img/QField/SparkFun RTK QField - NMEA Messages.png)
<figcaption markdown>
Modified NMEA messages on RTK Torch
</figcaption>
</figure>

First, configure the RTK device to output *only* the following NMEA messages:

- GPGGA
- GPGSA
- GPGST
- GPGSV

QField currently does not correctly parse other messages such as **GPRMC**, or **RTCM**. These messages will prevent communication if they are enabled.

These NMEA message settings can be found under the [Messages menu](menu_messages.md), using the [web config page](configure_with_wifi.md) or the [serial config interface](configure_with_serial.md).

<figure markdown>
![WiFi network setup via Web Config](./img/ArcGIS/SparkFun RTK - ArcGIS WiFi Hotspot Web Config.png)
<figcaption markdown>
</figcaption>
</figure>

<figure markdown>
![Adding WiFi network to settings](./img/ArcGIS/SparkFun RTK - ArcGIS WiFi Hotspot.png)
<figcaption markdown>
Adding WiFi network to settings
</figcaption>
</figure>

QField connects to the RTK device over TCP. In other words, the RTK device needs to be connected to the same WiFi network as the device running ArcGIS. Generally, this is an iPhone or iPad. In the above image, the device will attempt to connect to *iPhone* (a cell phone hotspot) when WiFi is needed.

The iOS hotspot defaults to 5GHz. This must be changed to 2.4GHz. Please see [Hotspot Settings](gis_software_ios.md#hotspot-settings).

<figure markdown>
![TCP Server Enabled on port 9000](./img/QField/SparkFun RTK QField - TCP Server.png)
<figcaption markdown>
TCP Server Enabled on port 9000
</figcaption>
</figure>

Next, the RTK device must be configured as a *TCP Server*. QField uses a default port of 9000 so that is what we recommend using. See [TCP/UDP Menu](menu_tcp_udp.md) for more information.

<figure markdown>
![RTK device showing IP address](./img/ArcGIS/SparkFun RTK - ArcGIS WiFi IP Address.png)
<figcaption markdown>
RTK device showing IP address
</figcaption>
</figure>

Once the RTK device connects to the WiFi hotspot, its IP address can be found in the [System Menu](menu_system.md). This is the number that needs to be entered into QField. You can now proceed to the QField app to set up the software connection.

<figure markdown>
![QField Opening Screen](./img/QField/SparkFun RTK QField - Opening Page.png){ width="242" }
<figcaption markdown>
QField Opening Screen
</figcaption>
</figure>

Click on *QFieldCloud projects* to open your project that was previously created on the [QField Cloud](https://app.qfield.cloud/) or skip this step by using one of the default projects (*Bee Farming*, *Wastewater*, etc).

<figure markdown>
![QField Main Map](./img/QField/SparkFun RTK QField - Main Map.png){ width="214" }
<figcaption markdown>
QField Main Map
</figcaption>
</figure>

From the main map, click on the 'hamburger' icon in the upper left corner.

<figure markdown>
![QField Settings Gear](./img/QField/SparkFun RTK QField - Settings Gear.png)
<figcaption markdown>
QField Settings Gear
</figcaption>
</figure>

Click on the gear to open settings.

<figure markdown>
![QField Settings Menu](./img/QField/SparkFun RTK QField - Settings Menu.png)
<figcaption markdown>
</figcaption>
</figure>

Click on the *Settings* menu.

<figure markdown>
![QField Positioning Menu](./img/QField/SparkFun RTK QField - Settings Positioning Menu.png)
<figcaption markdown>
QField Positioning Menu
</figcaption>
</figure>

From the *Positioning* menu, click Add.

<figure markdown>
![QField Entering TCP Information](./img/QField/SparkFun RTK QField - TCP Connection Type.png)
<figcaption markdown>
QField Entering TCP Information
</figcaption>
</figure>

Select TCP as the connection type. Enter the IP address of the RTK device and the port number. Finally, hit the small check box in the upper left corner (shown in pink above) to close the window.

Once this information is entered, QField will automatically attempt to connect to that IP and port.

<figure markdown>
![QField TCP Connected](./img/QField/SparkFun RTK QField - TCP Connected.png)
<figcaption markdown>
QField TCP Connected
</figcaption>
</figure>

Above, we see the port is successfully connected. Exit out of all menus.

<figure markdown>
![QField Connected via TCP with RTK Fix](./img/QField/SparkFun RTK QField - Connected with RTK Fix.png){ width="302" }
<figcaption markdown>
QField Connected via TCP with RTK Fix
</figcaption>
</figure>

Returning to the map view, we see an RTK Fix with 11mm positional accuracy.

## SW Maps

SWMaps is available for iOS [here](https://apps.apple.com/us/app/sw-maps/id6444248083).

Make sure your RTK device is switched on and operating in Rover mode.

Make sure Bluetooth is enabled on your iOS device Settings.

The RTK device will not appear in the _OTHER DEVICES_ list. That is OK.

<figure markdown>
![iOS Settings Bluetooth](./img/iOS/Screenshot1.PNG){ width="247" }
<figcaption markdown>
iOS Settings Bluetooth
</figcaption>
</figure>

Open SWMaps.

Open or continue a Project if desired.

SWMaps will show your approximate location based on your iOS device's location.

<figure markdown>
![iOS SWMaps Initial Location](./img/iOS/Screenshot2.PNG){ width="247" }
<figcaption markdown>
iOS SWMaps Initial Location
</figcaption>
</figure>

Press the 'SWMaps' icon at the top left of the screen to open the menu.

<figure markdown>
![iOS SWMaps Menu](./img/iOS/Screenshot3.PNG){ width="247" }
<figcaption markdown>
iOS SWMaps Menu
</figcaption>
</figure>

Select Bluetooth GNSS.

<figure markdown>
![iOS SWMaps Bluetooth Connection](./img/iOS/Screenshot4.PNG){ width="247" }
<figcaption markdown>
iOS SWMaps Bluetooth Connection
</figcaption>
</figure>

Set the **Instrument Model** to **Generic NMEA (Bluetooth LE)**.

<figure markdown>
![iOS SWMaps Instrument Model](./img/iOS/Screenshot5.PNG){ width="247" }
<figcaption markdown>
iOS SWMaps Instrument Model
</figcaption>
</figure>

Press 'Scan' and your RTK device should appear.

<figure markdown>
![iOS SWMaps Bluetooth Scan](./img/iOS/Screenshot6.PNG){ width="247" }
<figcaption markdown>
iOS SWMaps Bluetooth Scan
</figcaption>
</figure>

Select (tick) the RTK device and press 'Connect'.

<figure markdown>
![iOS SWMaps Bluetooth Connected](./img/iOS/Screenshot7.PNG){ width="247" }
<figcaption markdown>
iOS SWMaps Bluetooth Connected
</figcaption>
</figure>

Close the menu and your RTK location will be displayed on the map.

You can now use the other features of SWMaps, including the built-in NTRIP Client.

Re-open the menu and select 'NTRIP Client'.

Enter the details for your NTRIP Caster - as shown in the [SWMaps section above](#sw-maps).

<figure markdown>
![iOS SWMaps NTRIP Client](./img/iOS/Screenshot8.PNG){ width="247" }
<figcaption markdown>
iOS SWMaps NTRIP Client
</figcaption>
</figure>

Click 'Connect'

At this point, you should see a Bluetooth Pairing Request. Select 'Pair' to pair your RTK with your iOS device.

<figure markdown>
![iOS Bluetooth Pairing](./img/iOS/Screenshot9.PNG){ width="247" }
<figcaption markdown>
iOS Bluetooth Pairing
</figcaption>
</figure>

SWMaps will now receive NTRIP correction data from the caster and push it to your RTK over Bluetooth BLE.

From the SWMaps menu, open 'GNSS Status' to see your position, fix type and accuracy.

<figure markdown>
![iOS SWMaps GNSS Status](./img/iOS/Screenshot10.PNG){ width="247" }
<figcaption markdown>
</figcaption>
</figure>

*iOS SWMaps GNSS Status*

If you return to the iOS Bluetooth Settings, you will see that your iOS and RTK devices are now paired.

<figure markdown>
![iOS Settings Bluetooth Paired](./img/iOS/Screenshot11.PNG){ width="247" }
<figcaption markdown>
iOS Settings Bluetooth - Paired
</figcaption>
</figure>

## Other GIS Packages

Hopefully, these examples give you an idea of how to connect the RTK product line to most any GIS software. If there is other GIS software that you'd like to see configuration information about, please post on the [SparkFun Community forum](https://community.sparkfun.com/c/global-positioning-system-gps/enclosed-products/118) or open an issue on the [RTK Firmware repo](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/issues) and we'll add it.

## What's an NTRIP Caster?

In a nutshell, it's a server that is sending out correction data every second. There are thousands of sites around the globe that calculate the perturbations in the ionosphere and troposphere that decrease GNSS accuracy. Once the inaccuracies are known, correction values are encoded into data packets in the RTCM format. You, the user, don't need to know how to decode or deal with RTCM, you simply need to get RTCM from a source within 10km of your location into the RTK device. The NTRIP client logs into the server (also known as the NTRIP caster) and grabs that data, every second, and sends it over Bluetooth to the RTK device.

## Where do I get RTK Corrections?

Be sure to see [Correction Sources](correction_sources.md).

Don't have access to an NTRIP Caster or other RTCM correction source? There are a few options.

You can use a 2nd RTK product operating in Base mode to provide the correction data. Check out [Creating a Permanent Base](permanent_base.md).

If you're the DIY sort, you can create your own low-cost base station using an ESP32 and a ZED-F9P breakout board. Check out [How to Build a DIY GNSS Reference Station](https://learn.sparkfun.com/tutorials/how-to-build-a-diy-gnss-reference-station). To serve corrections from a remote site, see [How to Build a Remote GNSS CORS](https://learn.sparkfun.com/tutorials/how-to-build-a-remote-gnss-cors/all).

There are services available as well. See [Correction Sources](correction_sources.md#commercial-reference-networks) for a list of providers. A [PointPerfect Flex subscription](https://www.sparkpnt.com/products/pointperfect) ($20/month) emails you NTRIP credentials that can be entered into any of the apps on this page, and [Point One](https://app.pointonenav.com/trial?utm_source=sparkfun) offers RTK NTRIP service with a free 14 day trial.
