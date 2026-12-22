# Network Time Protocol Menu

<!--
Compatibility Icons
====================================================================================

:material-radiobox-marked:{ .support-full title="Feature Supported" }
:material-radiobox-indeterminate-variant:{ .support-partial title="Feature Partially Supported" }
:material-radiobox-blank:{ .support-none title="Feature Not Supported" }
-->

<div class="grid cards fill" markdown>

- EVK: :material-radiobox-marked:{ .support-full title="Feature Supported" }
- Facet mosaic: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Postcard: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- Torch: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }
- TX2: :material-radiobox-blank:{ .support-none title="Feature Not Supported" }

</div>

The RTK EVK can act as a Network Time Protocol (NTP) server on its Ethernet port. Computers and other devices on your network can then set their clocks from GNSS time, without reaching an internet time server.

Network Time Protocol has been around since 1985. It is a simple way for computers to synchronize their clocks with each other, allowing the network latency (delay) to be subtracted:

- A client sends an NTP request (packet) to the chosen or designated server
	- The request contains the client's current clock time - for identification
- The server logs the time the client's request arrived and then sends a reply containing:
	- The client's clock time - for identification
	- The server's clock time - when the request arrived at the server
	- The server's clock time - when the reply is sent
	- The time the server's clock was last synchronized - providing the age of the synchronization
- The client logs the time the reply is received - using its own clock

When the client receives the reply, it can deduce the total round-trip delay which is the sum of:

- How long the request took to reach the server
- How long the server took to construct the reply
- How long the reply took to reach the client

This exchange is repeated typically five times, before the client synchronizes its clock to the server's clock, subtracting the latency (delay) introduced by the network.

Having your own NTP server on your network allows tighter clock synchronization as the network latency is minimized.

## Starting NTP Mode

The EVK serves time only in NTP mode. There are three ways to start it:

- **Display:** tap the **MODE** button to open the mode menu, tap it until **NTP** is highlighted, then double-tap to select it. The menu closes on its own after 2 seconds without a tap.
- **Serial menu:** open the System menu (`s`) and select `N) Switch to NTP Server mode`.
- **Command line:** send `$SPSET,setState,2`. See [Changing Modes](configure_with_cli.md#changing-modes).

<figure markdown>
![The RTK EVK mode menu with NTP selected](<./img/Displays/SparkFun RTK EVK - NTP Mode Menu.png>)
<figcaption markdown>
The RTK EVK mode menu with NTP highlighted
</figcaption>
</figure>

The mode is remembered, so an EVK left in NTP mode starts in NTP mode at the next power on. To leave it, select another mode the same way.

## How the Time is Kept

When NTP mode starts, the EVK sets up the ZED-F9P's time pulse (Pulse-Per-Second) and the UBX-TIM-TP message that gives the time of each pulse. The time pulse is wired to the ESP32 as an interrupt. On the rising edge of the pulse the ESP32 sets its clock to Coordinated Universal Time (UTC) from TIM-TP, so the clock is set to the exact second the receiver marked. The clock is resynchronized about once a minute.

The EVK does not answer requests until its clock has been synchronized. Without GNSS time, for example when the antenna is disconnected, the clock runs free; once the last synchronization is more than three minutes old the EVK stops answering until the next good time pulse. This keeps clients from setting their clocks to a server that may have drifted.

Each request is answered within a few tens of milliseconds. Only client requests are answered: packets from other servers and NTP control messages are ignored.

While in NTP mode the display shows:

- A clock icon, followed by the time accuracy estimate (tAcc) from the GNSS receiver in nanoseconds, microseconds or milliseconds. The icon blinks until the clock is synchronized.
- The number of satellites in view.
- The Ethernet icon, which blinks until Ethernet has a connection, and the EVK's IP address.

tAcc is the receiver's time accuracy estimate for the navigation solution. The timing accuracy of the time pulse is significantly better than this. The display shows tAcc because it is more meaningful than the time pulse quantization error (qErr), which is generally zero.

Clients send their requests to the EVK's IP address. It helps to give the EVK a fixed IP address; see [Ethernet Menu](menu_ethernet.md).

## NTP Menu

Open the NTP menu with `n) Configure NTP` from the main menu. It appears only on devices with Ethernet. The same settings are in the **NTP Configuration** section of [Web Config](configure_with_browser.md).

```
Menu: NTP

1) Poll Exponent: 2^6
2) Precision: 2^-20
3) Root Delay (us): 0
4) Root Dispersion (us): 1000
5) Reference ID: GPS
6) NTP Port: 123
x) Exit
```

Options 1 to 5 are values the EVK puts in every reply. Clients use them to judge how good the server is. The defaults suit a GNSS-disciplined server and most users should leave them alone.

| Option | Range | Default | What it tells clients |
| :--- | :--- | :--- | :--- |
| Poll Exponent | 3 to 17 | 6 (2^6 = 64 seconds) | The longest interval the server suggests between requests |
| Precision | -30 to 0 | -20 (2^-20, about 1 microsecond) | The precision of the server's clock |
| Root Delay | 0 to 1,000,000 microseconds | 0 | The round-trip delay to the reference clock. The GNSS receiver is the reference clock, so 0 |
| Root Dispersion | 0 to 1,000,000 microseconds | 1000 | The largest error expected relative to the reference clock |
| Reference ID | 1 to 4 characters | GPS | Which reference clock the server uses |

**NTP Port** is the UDP port the EVK listens on. NTP clients use port 123, so change it only if your network needs a different port.

## NTP Diagnostics and Logging

To see each request as it is answered, open the System menu (`s`), then `n) Debug network`, and enable `20) Debug NTP`. The Periodic Print menu (`s`, then `p`) has `40) NTP server data` and `41) NTP server state` for the same information on demand. `3) Print RTC resyncs` in the Debug Hardware menu (`s`, then `h`) prints a line each time the clock is synchronized to the time pulse.

To keep a record of the requests, open the Logging menu (`5`) and enable `8) Write NTP requests to microSD`. The requests are written to a file for each day, named `NTP_Requests_YYYY_MM_DD.txt`, with the same information as the debug output. A microSD card must be inserted.

### Logged NTP Requests

Each request records the IP address and port of the client and four timestamps:

```
NTP request from:  Remote IP: 192.168.0.50  Remote Port: 123
Originate Timestamp (Client Transmit): 3894544088.120594
Received Timestamp:                    3894544088.121392
Reference Timestamp (Last Sync):       3894544053.000000
Transmit Timestamp:                    3894544088.131267
```

- **Originate:** the client's clock when it sent the request.
- **Received:** the EVK's clock when the request arrived.
- **Reference:** when the EVK's clock was last synchronized to the time pulse.
- **Transmit:** the EVK's clock when it sent the reply.

NTP uses its own epoch - midnight January 1st, 1900. This is different than the standard Unix epoch - midnight January 1st, 1970 - and the GPS epoch - midnight January 6th, 1980. The times shown in the log and diagnostic messages use the NTP epoch. You can use online calculators to convert between the different epochs:

- [https://weirdo.cloud/](https://weirdo.cloud/)
- [https://www.unixtimestamp.com/](https://www.unixtimestamp.com/)
- [https://www.labsat.co.uk/index.php/en/gps-time-calculator](https://www.labsat.co.uk/index.php/en/gps-time-calculator)

### NTP on Windows

If you want to synchronize your Windows PC to a RTK device running as an NTP Server, here's how to do it:

- Install [Meinberg NTP](https://www.meinbergglobal.com/english/sw/ntp.htm) - this replaces the Windows built-in Time Service

	<figure markdown>
	![Meinberg NTP initial configuration](./img/NTP/NTP_Install_1.png)
	<figcaption markdown>
	</figcaption>
	</figure>

- During the installation, select "Create an initial configuration file" and select the NTP Pool server for your location
- Select "Use fast initial sync mode" for faster first synchronization

	<figure markdown>
	![Meinberg NTP service settings](./img/NTP/NTP_Install_2.png)
	<figcaption markdown>
	</figcaption>
	</figure>

- The next step is to edit the NTP Configuration File
	- Editing the file requires Administrator privileges
	- Open the *Start* menu, navigate to *Meinberg*, right-click on *Edit NTP Configuration* and select *Run as administrator*

		[<figure markdown>
		![Meinberg NTP configuration](./img/NTP/NTP_Config_1_small.png)](./img/NTP/NTP_Config_1.png)
		<figcaption markdown>
		</figcaption>
		</figure>

- Comment the lines in *ntp.conf* which name the pool.ntp servers
- Add an extra *server* line and include the IP Address for your RTK device. It helps to give your RTK device a fixed IP Address first - see [Menu Ethernet](menu_ethernet.md)
- Save the file

	[<figure markdown>
	![Meinberg NTP configuration](./img/NTP/NTP_Config_2_small.png)](./img/NTP/NTP_Config_2.png)
	<figcaption markdown>
	</figcaption>
	</figure>

- Finally, restart the NTP Service
	- Again this needs to be performed with Administrator privileges
	- Open the *Start* menu, navigate to *Meinberg*, right-click on *Restart NTP Service* and select *Open file location*

		[<figure markdown>
		![Meinberg NTP configuration](./img/NTP/NTP_Config_3_small.png)](./img/NTP/NTP_Config_3.png)
		<figcaption markdown>
		</figcaption>
		</figure>

- Right-click on the *Restart NTP Service* and select *Run as administrator*

	<figure markdown>
	![Meinberg NTP configuration](./img/NTP/NTP_Config_4.png)
	<figcaption markdown>
	</figcaption>
	</figure>

- You can check if your PC clock synchronized successfully by opening a *Command Prompt (cmd)* and running *ntpq -pd*

	<figure markdown>
	![Meinberg NTP configuration](./img/NTP/NTP_Config_5.png)
	<figcaption markdown>
	</figcaption>
	</figure>

If enabled, your Windows PC NTP requests will be printed and logged by the RTK device. See [above](#logged-ntp-requests).
