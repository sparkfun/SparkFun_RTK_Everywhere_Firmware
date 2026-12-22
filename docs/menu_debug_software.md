# Debug Software Menu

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

The debug menus are meant for debugging and development, and not for regular configuration. The unit will not be damaged if these settings are modified, but support is limited. Most options turn on extra messages printed to the serial console.

<figure markdown>
![Software Debug Menu on an RTK Torch](<./img/Terminal/SparkFun RTK Everywhere - System Menu Software Debug.png>)
<figcaption markdown>
Software Debug Menu on an RTK Torch
</figcaption>
</figure>

From the System Menu, pressing 'd' will enter the Software Debug Menu. This menu controls various advanced settings, mostly used to enable the printing of verbose debugging messages.

- 1 - Turn on/off the regular report of free heap memory.
- 2 - Memory allocations of at least this many bytes are placed in PSRAM, on devices with PSRAM. The default (40 bytes) pushes as much as possible to PSRAM, which is needed to run secure WiFi and Bluetooth together.
- 3 - How long, in milliseconds, to wait for a WiFi network to connect. The same setting as `t) Set WiFi timeout` in the [WiFi menu](menu_wifi.md#wifi-channel-and-timeout).
- 4 - Turn on/off messages for each memory allocation and release.
- 10 - Turn on/off the printing of the GNSS ring buffer offsets.
- 11 - Turn on/off messages when the GNSS ring buffer overruns (data is lost because a consumer can't keep up).
- 12 - Check that incoming RTCM is valid before sending it to the NTRIP Server.
- 20 - Turn on/off the regular Rover accuracy message (horizontal accuracy, satellites in view and fix type).
- 30 - Turn on/off messages when the system state changes.
- 31 - Turn on/off messages when the system state is set to the state it is already in.
- 33 - Turn on/off the printing of times during boot.
- 34 - Turn on/off the printing of the flash partition table during boot.
- 40 - Turn on/off messages from the LittleFS file system and settings management.
- 41 - After a crash (ESP_RST_PANIC), stop during boot so the crash can be investigated.
- 50 - Turn on/off the regular report of each task's stack high water mark.
- 51 - Turn on/off messages when tasks start and stop.
- 60 - Turn on/off messages for the firmware update states.
- 70 - Turn on/off messages for PointPerfect certificate management.
- e - Format the LittleFS file system.
- r - Reset the device.
- t - Display the list of running tasks.
