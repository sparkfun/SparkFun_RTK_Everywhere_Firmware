# Serial Menu Overview

Below is an outline of the serial menu system.  The menus are tailored to
each system so not all menus are found on all systems.  The menus will
expand as items are enabled.  As an example enabling NTRIP from the
'Configure GNSS Receiver' menu adds NTRIP specific entries to that menu.

The values shown below were read from an RTK Torch at its factory settings.
Your device will show its own values, and several defaults come from the GNSS
receiver rather than the firmware, so they differ between products. Where that
matters it is called out on the page for that menu.

# Main Menu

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
`t) Configure Instrument Setup`<br>
[`u) Configure User Profiles`](menu_userprofiles.md)<br>
[`+) Enter Command Line Mode`](configure_with_cli.md)<br>
`x) Exit`<br>

`b) Exit Remote Echo mode` is also shown when the menu is open over Bluetooth
or a TCP connection.

## Configure GNSS Receiver Menu

`GNSS Version: UM980 firmware: 17548`<br>
`Module ID: ff3be0960b90197e`<br>
`1) Set measurement rate in Hz: 5.00000`<br>
`2) Set measurement rate in seconds between measurements: 0.20000`<br>
`       Note: The measurement rate is overridden to 1Hz when in Base mode.`<br>
`3) Set dynamic model: Survey`<br>
`4) Set Constellations`<br>
`5) Minimum elevation for a GNSS satellite to be used in fix (degrees): 10`<br>
`6) Minimum satellite signal level for navigation (dBHz): 10`<br>
`7) Toggle NTRIP Client: Disabled`<br>
`15) Multipath Mitigation: Enabled`<br>
`16) GNSS-Specific Configuration`<br>
`17) Geoid separation: Disabled`<br>
`x) Exit`<br>

Enabling the NTRIP Client adds options `8` to `14` (caster address, port, user
name, password, mountpoint, mountpoint password, and sending GGA to the
caster) and `18) Show NTRIP Client passwords`.

## Configure GNSS Messages

`1) Set NMEA Messages`<br>
`2) Set Rover RTCM Messages`<br>
`3) Set Base RTCM Messages`<br>
`10) Reset to Defaults`<br>
`11) Reset to PPP Logging (NMEAx5 / RTCMx4 - 30 second decimation)`<br>
`12) Reset to High-rate PPP Logging (NMEAx5 / RTCMx4 - 1Hz)`<br>
[`20) Set System Messages`](menu_messages.md#system-messages)<br>
`x) Exit`<br>

The message groups vary by GNSS receiver. The LG290P adds `4) Set PQTM
Messages`, `13) MSM Selection` and `14) Minimum Elevation for RTCM`. The
ZED-F9P offers the u-blox message groups (RXM, NAV, NAV2, NMEA NAV2, MON, TIM,
PUBX) in place of the base RTCM group.

## Configure Base

`1) Toggle Base Mode: Use Survey-In`<br>
`2) Set minimum observation time: 60 seconds`<br>
`4) Set required initial positional accuracy before Survey-In: 2.00 meters`<br>
`7) Commonly Used Base Coordinates`<br>
`8) Set RTCM Message Rates for Base Mode`<br>
`9) Set RTCM 1033 Antenna Description`<br>
`10) Toggle NTRIP Server: Disabled`<br>
`x) Exit`<br>

The UM980 does not support a minimum deviation for Survey-In, so the Torch has no
option `3`. Devices with other GNSS receivers add
`3) Set required Mean 3D Standard Deviation: 5.00 meters`, and the mosaic-X5
starts the survey without option `4`.

Selecting *Fixed/Static Position* replaces options `2` to `4` with the coordinate
entry:

`2) Toggle Coordinate System: ECEF`<br>
`3) Set ECEF X/Y/Z coordinates: -1280206.5680m, -4716804.4030m, 4086665.4840m`<br>

In geodetic mode, option `3` sets the latitude, longitude and altitude, and
these options are added:

`4) Set coordinate display format`<br>
`5) Set Antenna Height: 1800mm`<br>
`6) Set Antenna Phase Center: 129.0mm`<br>

Enabling the NTRIP Server adds the settings of up to four casters, followed by
`Show NTRIP Server passwords`.

## Configure Ports

On the RTK Torch and TX2:

`1) Output GNSS data to USB serial: Disabled`<br>
`2) Set USB serial baud rate: 115200 bps`<br>
`x) Exit`<br>

On the RTK Postcard:

`1) Set serial baud rate for RADIO port: 57600 bps`<br>
`2) Set serial baud rate for DATA port (GNSS USB serial): 460800 bps`<br>
`3) Output GNSS data to USB serial: Disabled`<br>
`4) Allow incoming corrections on RADIO port: Enabled`<br>
`5) Limit RADIO port output to RTCM: Disabled`<br>
`6) Set USB serial baud rate: 115200 bps`<br>
`x) Exit`<br>

The other devices with external RADIO and DATA connectors show the same kind of
entries: the baud rate of each port, whether GNSS data is output on it, whether
incoming corrections are accepted, and whether the output is limited to RTCM.
See the [Ports Menu](menu_ports.md).

## Configure Logging

`1) Log to microSD: Enabled`<br>
`2) Set max logging time: 1440 minutes`<br>
`3) Set max log length: 1440 minutes`<br>
`4) Start new log`<br>
`5) Log Antenna Reference Position from RTCM 1005/1006: Disabled`<br>
`7) Reset system if the SD card is detected but fails to initialize: Disabled`<br>
`9) Log file length alignment: Disabled`<br>
`x) Exit`<br>

Option `6) Set ARP logging interval` appears when ARP logging is enabled, and
`8) Write NTP requests to microSD` on devices with Ethernet.
On the RTK Facet mosaic the menu is titled *Mosaic Logging* and offers NMEA and
RINEX logging: see [the Logging menu](menu_data_logging.md#rtk-facet-mosaic).

## Configure WiFi

`1) SSID 1:`<br>
`2) Password 1:`<br>
`3) SSID 2:`<br>
`4) Password 2:`<br>
`5) SSID 3:`<br>
`6) Password 3:`<br>
`7) SSID 4:`<br>
`8) Password 4:`<br>
`p) Show passwords`<br>
`a) Configure device via WiFi Access Point or connect to WiFi: AP`<br>
`c) Captive Portal: Enabled`<br>
`d) Set default WiFi channel: 0`<br>
`t) Set WiFi timeout: 30000 mSec`<br>
`x) Exit`<br>

## Configure TCP/UDP

`1) TCP Client: Disabled`<br>
`4) TCP Server: Disabled`<br>
`6) UDP Server: Disabled`<br>
`m) MDNS: Enabled`<br>
`n) MDNS host name: rtk`<br>
`t) Broadcast TCP/UDP Server packets over local WiFi or act as Access Point: WiFi`<br>
`u) Broadcast UDP Server packets over local WiFi or act as Access Point: WiFi`<br>
`x) Exit`<br>

Enabling the TCP Client adds `2) Host for TCP Client` and `3) TCP Client
Port`. Enabling the TCP Server adds `5) TCP Server Port`, `8) Enable NTRIP
Caster`, `9) Enable base Caster override`, and the
[TLS options](menu_tcp_udp.md#tcp-server-tls-encrypted-connections)
`s) TCP Server TLS`, `c) Show the TCP Server TLS certificate`, `r) Create a new
TCP Server TLS certificate`, `p) Pair: create a new TCP Server client token and
turn on TLS`, and `d) Delete the TCP Server client token`. Enabling the UDP
Server adds `7) UDP Server Port`.

## Firmware Update

`Current firmware: v3.6`<br>
`a) Automatic firmware updates: Disabled`<br>
`c) Check for product firmware updates: Not requested`<br>
`d) Enable developer options`<br>
`P) Update to latest product specific firmware`<br>
`q) Cancel check and update requests`<br>
`u) Run system update: Not Requested`<br>
`x) Exit`<br>

Once a check has found new firmware, option `u` reports how many subsystems
will be updated, for example `u) Run 2 system updates: Not Requested`. Turning
on automatic updates adds `i) Automatic firmware check minutes`. Any
`RTK_Everywhere_Firmware_vX.Y.bin` files found on the microSD card are listed as
numbered `Load SD file` entries. See the
[Firmware Update Menu](menu_firmware.md) for the developer options.

## Configure Corrections Priorities

`1) Correction source lifetime in seconds: 30`<br>
<br>
`These are the correction sources in order of decreasing priority`<br>
`Enter the uppercase letter to increase the correction priority`<br>
`Enter the lowercase letter to decrease the correction priority`<br>
<br>
`       Priority   Status     Last Seen     Source`<br>
`       --------  --------  -------------   ------`<br>
`A / a)     0     inactive                  External Radio`<br>
`B / b)     1     inactive                  ESP-NOW`<br>
`C / c)     2     inactive                  LoRa Radio`<br>
`D / d)     3     inactive                  Bluetooth`<br>
`E / e)     4     inactive                  USB Serial`<br>
`F / f)     5     inactive                  TCP (NTRIP)`<br>
`G / g)     6     inactive                  PPP HAS/B2b`<br>
`H / h)     7     inactive                  L-Band`<br>
<br>
`x) Exit`<br>

## Configure Radios

`LoRa firmware: 3.0.1`<br>
`1) ESP-NOW Radio: Disabled`<br>
`10) LoRa Radio: Disabled`<br>
`20) Set default WiFi channel: 0`<br>
`b) Set Bluetooth Mode: Dual`<br>
`a) Accessory time offset: -1.000s`<br>
`c) Clear BT pairings: No`<br>
`x) Exit`<br>

Enabling the ESP-NOW radio shows the device's own MAC address and the MAC
addresses of the paired radios, and adds `2) Pairing` and, once a radio is
paired, `3) Forget all paired radios`. Enabling the LoRa radio adds
`11) LoRa Coordination Frequency`, `12) LoRa Transmit Gain`, `13) LoRa Save
Settings to Flash` and, where the radio shares the USB serial port,
`14) Seconds without user serial that must elapse before LoRa radio goes into
dedicated listening mode`.

## Configure System

`-----  Mode Switch  -----`<br>
`Mode: Rover`<br>
`A) Switch to Base mode using Base Assist`<br>
`B) Switch to Base mode`<br>
`C) Switch to Base Caster mode`<br>
`R) Switch to Rover mode`<br>
`W) Switch to Web Config mode`<br>
`S) Shut down`<br>
`-----  Settings  -----`<br>
`a) Automatic device reboot in minutes: Disabled`<br>
`c) Shutdown if not charging: Disabled`<br>
[`d) Debug software`](menu_debug_software.md)<br>
`e) Echo User Input: On`<br>
`f) Display microSD Files`<br>
`g) Enable Beeper: Enabled`<br>
[`h) Debug hardware`](menu_debug_hardware.md)<br>
`l) Debug LFS and SD card files`<br>
[`n) Debug network`](menu_debug_network.md)<br>
[`o) Configure operation`](menu_debug_rtk_operation.md)<br>
[`p) Configure periodic print messages`](menu_debug_periodic_print.md)<br>
`r) Reset all settings to default`<br>
`u) Printed measurement units: meters`<br>
`z) Set time zone offset: 00:00:00`<br>
`~) Setup button: Enabled`<br>
`x) Exit`<br>

`N) Switch to NTP Server mode` is shown on devices with Ethernet. `S) Shut
down` and `f) Display microSD Files` are shown on the devices that support
them.

### Debug Software

`1) Heap Reporting: Disabled`<br>
`2) Set level to use PSRAM (bytes): 40`<br>
`3) WiFi Connect Timeout (ms): 30000`<br>
`4) Debug malloc/free and new/delete: Disabled`<br>
`10) Print ring buffer offsets: Disabled`<br>
`11) Print ring buffer overruns: Disabled`<br>
`12) Validate incoming RTCM before sending the NTRIP Server: Disabled`<br>
`20) Print Rover accuracy messages: Enabled`<br>
`30) Print states: Enabled`<br>
`31) Print duplicate states: Disabled`<br>
`33) Print boot times: Disabled`<br>
`34) Print partition table: Disabled`<br>
`40) Print LittleFS and settings management: Disabled`<br>
`41) Halt on ESP_RST_PANIC: Disabled`<br>
`50) Task Highwater Reporting: Disabled`<br>
`51) Print task start/stop: Disabled`<br>
`60) Print firmware update states: Disabled`<br>
`70) Point Perfect certificate management: Disabled`<br>
`e) Erase LittleFS`<br>
`r) Force system reset`<br>
`t) Display task list`<br>
`x) Exit`<br>

### Debug hardware

`1) Print battery status messages: Enabled`<br>
`3) Print RTC resyncs: Disabled`<br>
`4) Print log file messages: Disabled`<br>
`5) Print log file status: Enabled`<br>
`7) Print SD and UART buffer sizes: Disabled`<br>
`9) Print GNSS Debugging: Disabled`<br>
`10) Print Correction Debugging: Disabled`<br>
`11) Print Tilt/IMU Debugging: Disabled`<br>
`12) Print Tilt/IMU Compensation Debugging: Disabled`<br>
`13) UM980 direct connect for firmware upgrade`<br>
`14) PSRAM (online): Enabled`<br>
`15) Print ESP-NOW Debugging: Disabled`<br>
`16) Print LoRa Debugging: Disabled`<br>
`17) STM32 direct connect for LoRa firmware upgrade`<br>
`18) Display littleFS stats`<br>
`19) Print CLI Debugging: Disabled`<br>
`20) Delay between CLI LIST prints over BLE: 50ms`<br>
`21) Double-Tap Interval: 250ms`<br>
`22) Print GNSS Config Debugging: Disabled`<br>
`23) Reset GNSS Config`<br>
`24) EA Protocol name: com.sparkfun.rtk`<br>
`25) RTCM buffer debugging: Disabled`<br>
`26) STM32 direct connect for LoRa RX testing`<br>
`27) STM32 dedicated LoRa TX testing`<br>
`28) IM19 direct connect for firmware upgrade`<br>
`29) Play beeper sounds`<br>
`30) Tilt geometry calibration`<br>
`c) Display configuration`<br>
`e) Erase LittleFS`<br>
`p) Display product resistor table`<br>
`r) Force system reset`<br>
`x) Exit`<br>

Option `13` depends on the GNSS receiver: `UM980 direct connect for firmware
upgrade` on the RTK Torch, `LG290P reset for firmware update` on the RTK
Postcard and TX2, and `GNSS direct connect for firmware update` elsewhere.
Options `17`, `26` and `27` are shown on devices with a LoRa radio, `28` on
devices with a tilt sensor, and `29` on devices with a beeper.

### Debug LFS and SD card files

`0) Select NVM/SFE_Torch_Settings_0.txt <- Current`<br>
`8) Dump NVM/profileNumber.txt`<br>
`d) Dump file: NVM:/SFE_Torch_Settings_0.txt`<br>
`l) List NVM files`<br>
`t) Toggle between NVM and SD`<br>
`v) Verify NVM:/SFE_Torch_Settings_0.txt CRC`<br>
`x) Exit`<br>

### Debug network

`1) Print Ethernet diagnostics: Disabled`<br>
`3) Debug WiFi state: Disabled`<br>
`4) Debug Web Server: Disabled`<br>
`10) Debug network layer: Disabled`<br>
`11) Print network layer status: Enabled`<br>
`12) NetworkClient write timeout: 250ms`<br>
`13) Debug AppleAccessory: Disabled`<br>
`20) Debug NTP: Disabled`<br>
`21) Debug NTRIP client state: Disabled`<br>
`22) Debug NTRIP client --> caster GGA messages: Disabled`<br>
`23) Debug NTRIP server state: Disabled`<br>
`24) Debug caster --> NTRIP server GNSS messages: Disabled`<br>
`25) Debug TCP client: Disabled`<br>
`26) Debug TCP server: Disabled`<br>
`27) Debug UDP server: Disabled`<br>
`30) Debug HTTP client data: Disabled`<br>
`31) Debug HTTP client state: Disabled`<br>
`r) Force system reset`<br>
`x) Exit`<br>

### Configure operation

`1) Display Reset Counter: 0 - Disabled`<br>
`2) GNSS Serial Timeout: 1`<br>
`3) GNSS Handler Buffer Size: 4096`<br>
`4) GNSS Serial RX Full Threshold: 50`<br>
`6) SPI/SD Interface Frequency: 16 MHz`<br>
`7) SPP RX Buffer Size: 2048`<br>
`8) SPP TX Buffer Size: 32`<br>
`9) UART Receive Buffer Size: 2048`<br>
`10) Force Tilt detect`<br>
`----  Interrupts  ----`<br>
`30) Bluetooth Interrupts Core: 1`<br>
`31) GNSS UART Interrupts Core: 1`<br>
`32) I2C Interrupts Core: 1`<br>
`-------  Tasks  ------`<br>
`50) BT Read Task Core: 1`<br>
`51) BT Read Task Priority: 1`<br>
`52) GNSS Data Handler Core: 1`<br>
`53) GNSS Data Handler Task Priority: 1`<br>
`54) GNSS Read Task Core: 1`<br>
`55) GNSS Read Task Priority: 1`<br>
`x) Exit`<br>

### Configure periodic print messages

`-----  Hardware  -----`<br>
`1) Bluetooth RX: Disabled`<br>
`2) Bluetooth TX: Disabled`<br>
`3) Ethernet IP address: Disabled`<br>
`4) Ethernet state: Disabled`<br>
`5) SD log write data: Disabled`<br>
`7) WiFi state: Disabled`<br>
`8) GNSS RX data: Disabled`<br>
`9) GNSS TX data: Disabled`<br>
`10) GNSS RX byte count: Disabled`<br>
`-----  Software  -----`<br>
`20) Periodic print: 0 (0x0000000000000000)`<br>
`21) Interval (seconds): 15`<br>
`22) CPU idle time: Disabled`<br>
`23) Network state: Disabled`<br>
`24) Ring buffer consumer times: Disabled`<br>
`25) RTK position: Disabled`<br>
`26) RTK state: Enabled`<br>
`27) RTK correction source: Disabled`<br>
`28) Firmware mode: Disabled`<br>
`------  Clients  -----`<br>
`40) NTP server data: Disabled`<br>
`41) NTP server state: Disabled`<br>
`42) NTRIP client data: Disabled`<br>
`43) NTRIP client GGA writes: Disabled`<br>
`44) NTRIP client state: Disabled`<br>
`45) NTRIP server data: Disabled`<br>
`46) NTRIP server state: Disabled`<br>
`47) TCP client data: Disabled`<br>
`48) TCP client state: Disabled`<br>
`49) TCP server client data: Disabled`<br>
`50) TCP server data: Disabled`<br>
`51) TCP server state: Disabled`<br>
`54) HTTP client state: Disabled`<br>
`55) Provisioning state: Disabled`<br>
`56) UDP server state: Disabled`<br>
`57) UDP server data: Disabled`<br>
`58) UDP server broadcast data: Disabled`<br>
`59) WebServer state: Disabled`<br>
`60) OTA firmware update state: Disabled`<br>
`-------  Tasks  ------`<br>
`70) btReadTask state: Disabled`<br>
`71) ButtonCheckTask state: Disabled`<br>
`72) gnssReadTask state: Disabled`<br>
`73) handleGnssDataTask state: Disabled`<br>
`74) sdSizeCheckTask state: Disabled`<br>
`75) WebServerTask state: Disabled`<br>
`x) Exit`<br>

## Configure Instrument Setup

`Combined Height of Instrument: 1.929m`<br>
`1) Set Antenna Height (a.k.a. Pole Length): 1.800m`<br>
`2) Set Antenna Phase Center: 129.0mm`<br>
`3) Report Tip Altitude: Disabled`<br>
[`4) Tilt Compensation: Enabled`](menu_tilt.md)<br>
[`5) Tilt Compensation Minimum Fix: RTK Float or PPP`](menu_tilt.md)<br>
[`6) Base Motion Guard: Disabled`](menu_tilt.md)<br>
[`8) Tilt Outage Bridging: 5 seconds`](menu_tilt.md)<br>
[`9) Heading Output (HDT): Disabled`](menu_tilt.md)<br>
`x) Exit`<br>

Options `4` and up are shown only on devices with a tilt sensor. Enabling the
Base Motion Guard adds `7) Base Motion Threshold`.

## Configure User Profiles

`1) Select Profile1 <- Current`<br>
`2) Select (Empty)`<br>
`3) Select (Empty)`<br>
`4) Select (Empty)`<br>
`5) Select (Empty)`<br>
`6) Select (Empty)`<br>
`7) Select (Empty)`<br>
`8) Select (Empty)`<br>
`c) Copy current profile to next empty slot`<br>
`d) Delete profile 'Profile1'`<br>
`n) Edit profile name: Profile1`<br>
`p) Print profile`<br>
`r) Set profile 'Profile1' to factory defaults`<br>
`x) Exit`<br>
