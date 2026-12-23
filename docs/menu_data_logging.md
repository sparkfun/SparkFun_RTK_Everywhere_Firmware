# Data Logging Menu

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

Not all devices have a microSD card slot (for example, the RTK Torch). This page applies only to devices that have one, with a card inserted.

On an RTK Facet mosaic the menu options are different: see the [RTK Facet mosaic](#rtk-facet-mosaic) section below.

<figure markdown>
![RTK Data Logging Configuration Menu](./img//Terminal/SparkFun%20RTK%20Logging%20Menu.png)
<figcaption markdown>
RTK Data Logging Configuration Menu
</figcaption>
</figure>

From the Main Menu, pressing 5 will enter the Logging Menu. This menu will report the status of the microSD card. While you can enable logging, you cannot begin logging until a microSD card is inserted. Any FAT16 or FAT32 formatted microSD card up to 128GB will work. We regularly use [1GB microSD cards](https://www.sparkfun.com/products/15107) but note that these log files can get very large (>500MB) so plan accordingly.

- Option 1 will enable/disable logging. If logging is enabled, all messages from the GNSS receiver will be recorded to microSD. A log file is created at power on, named from the current GNSS date and time: *SFE_[DeviceName]_YYMMDD_HHMMSS.ubx* on devices with a u-blox receiver (the RTK EVK) and *.txt* on the others. The `[DeviceName]` is EVK, Postcard and so on.
- Option 2 allows a user to set the max logging time. This is convenient to determine the location of a fixed antenna or a receiver on a repeatable landmark. For example, log raw GNSS data for 10 hours, convert to RINEX, run through an observation processing station and you’ll get the corrected position with <10mm accuracy. Please see the [How to Build a DIY GNSS Reference Station](https://learn.sparkfun.com/tutorials/how-to-build-a-diy-gnss-reference-station) tutorial for more information.
- Option 3 allows a user to set the max logging length in minutes. Every 'max log length' amount of time the current log will be closed and a new log will be started. This is known as cyclic logging and is convenient on *very* long surveys (for example, months or years) to prevent logs from getting too unwieldy and helps limit the risk of log corruption. This will continue until the unit is powered down or the *max logging time* is reached.
- Option 4 will close the current log and start a new log.
- Option 5 will record the coordinates of the base antenna to a custom NMEA message within the log if the RTCM1005 or RTCM1006 message is received. This can be helpful when doing field work and the location of the base is needed; the log on the roving device will contain the location of the base preventing the user from needing to record the base location separately. The ARP is logged in a custom GNTXT,01,01,10 message as ECEF-X, ECEF-Y, ECEF-Z, Antenna Height. The Antenna Height will be zero if the data was extracted from RTCM1005.
- Option 6 appears when ARP logging is enabled and sets how often the ARP message is written to the log, in seconds.
- Option 7 will enable/disable the resetting of the system if an SD card is detected but fails to initialize. This can be helpful to harden a system that may be deployed for long periods of time. Without intervention, if an SD card is detected but fails to respond, the system will reset in an attempt to re-mount the faulty SD card interface.
- Option 8 appears on devices with Ethernet and records each [NTP](menu_ntp.md) request served by the device to microSD.
- Option 9 aligns the log file changes to the clock. With *max log length* set to a whole fraction of 24 hours (60 minutes, 30 minutes, 6 hours, and so on), a new log is started on the hour rather than at a time that depends on when the device was powered on. The alignment is skipped, and logs simply run for *max log length* from power on, if the length does not divide into 24 hours.

To log raw GNSS data (for example RAWX on the RTK EVK) to create RINEX files for post-processing the position of the receiver, see the [GNSS Messages menu](menu_messages.md). For more information on how to use a RAWX GNSS log to get a higher accuracy base location please see the [How to Build a DIY GNSS Reference Station](https://learn.sparkfun.com/tutorials/how-to-build-a-diy-gnss-reference-station#gather-raw-gnss-data) tutorial.

## RTK Facet mosaic

The Data Logging menu on the RTK Facet mosaic is much simpler:

<figure markdown>
![RTK Facet mosaic Data Logging Configuration Menu](./img//Terminal/SparkFun%20RTK%20Everywhere%20Facet%20Logging%20Menu.png)
<figcaption markdown>
RTK Facet mosaic Data Logging Configuration Menu
</figcaption>
</figure>

By default, only NMEA logging is enabled. The NMEA messages are those configured with the [Configure GNSS Messages](./menu_messages.md#rtk-facet-mosaic) menu.

Optionally, RINEX data can be logged. The file duration and logging interval can be configured:

<figure markdown>
![RTK Facet mosaic RINEX Logging Configuration Menu](./img//Terminal/SparkFun_RTK_Everywhere_Facet_RINEX_Menu.png)
<figcaption markdown>
RTK Facet mosaic RINEX Logging Configuration Menu
</figcaption>
</figure>

The defaults set the logging interval to 30 seconds and the file duration to 24 hours. Logging will be continuous - a new file will be opened every 24 hours (cyclic logging).

If you are familiar with our other RTK products, you may be wondering where the "Log Antenna Reference Position from RTCM 1005/1006" has gone. On RTK Facet mosaic, the mosaic-X5 can log the Rover-Base Position in North-East-Up format via the proprietary RBP ($PSSN,RBP) NMEA message. We believe this trumps the position extracted from RTCM 1005/1006 on ZED-F9P platforms.

It is not possible to log RTCM on the mosaic-X5. Only NMEA, RINEX and SBF (binary blocks) can be logged.

The RTK Everywhere Firmware does not currently provide a way of configuring the logging of additional SBF binary blocks. There are just so many, managing the menu choices alone would be quite a task. However, it is straightforward to define your own SBF Stream and point it at DSK1 for logging. Please see [Custom Configuration](./configure_with_ethernet_over_usb.md#custom-configuration) for more details.

[RxTools](./configure_with_rxtools.md) can read and analyze SBF log files, and convert the data into other formats.

