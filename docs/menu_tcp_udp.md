# TCP/UDP Menu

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

NMEA data is generally consumed by a GIS application or Data Collector. These messages can be transmitted over a variety of transport methods. This section focuses on the delivery of NMEA messages via TCP and UDP.

<figure markdown>

![TCP/UDP Menu showing various Client and Server options](<./img/Terminal/SparkFun RTK Everywhere - TCP-UDP Menu.png>)
<figcaption markdown>
TCP/UDP Menu with the TCP Client, TCP Server and UDP Server enabled
</figcaption>
</figure>

Open it with `7) Configure TCP/UDP` from the main menu. The menu only shows the options for the clients and servers that are enabled: for example, the TCP Server port, TLS and NTRIP Caster options appear once the TCP Server is enabled.

<figure markdown>

![TCP/UDP settings using Web Config](<./img/WiFi Config/SparkFun RTK Config - TCP Port.png>)
<figcaption markdown>
TCP/UDP settings in Web Config on an RTK Torch
</figcaption>
</figure>

## TCP Client and Server

The RTK device supports connection over TCP. The TCP Client sits on top of the network layer (WiFi in general, and Ethernet/Cellular on the EVK) and sends position data to one or more computers or cell phones for display. Some Data Collector software (such as [Vespucci](gis_software_android.md#vespucci)) requires that the SparkFun RTK device connect as a TCP Client. Other software (such as [QGIS](gis_software_windows.md#qgis)) requires that the SparkFun RTK device acts as a TCP Server. Both are supported.

If either Client or Server is enabled, a port can be designated. By default, the port is 2948 (registered as [*GPS Daemon request/response*](https://tcp-udp-ports.com/port-2948.htm)) but any port 0 to 65535 is supported.

<figure markdown>

![Ethernet TCP Client connection](<./img/Terminal/TCP_Client.gif>)
<figcaption markdown>
Ethernet TCP Client connection
</figcaption>
</figure>


The above animation was generated using [TCP_Server.py](https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/blob/main/Firmware/Tools/TCP_Server.py) and demonstrates connecting to an RTK device over TCP from a desktop.

## TCP Server TLS (Encrypted Connections)

By default, the TCP Server sends data unencrypted, and any device on the network can connect to it. When TLS is enabled, the TCP Server encrypts every connection and accepts only clients that know the device's **client token**. TLS applies to the TCP Server only: the TCP Client, the UDP Server and the NTRIP Caster are unchanged.

Security works in two directions:

* **The client checks the device.** The device has its own self-signed certificate, created the first time TLS is used. The client checks the certificate's SHA-256 fingerprint, so it knows it is talking to this device and not an impostor.
* **The device checks the client.** The client sends the client token, a 68-character secret unique to the device. Clients without the token are disconnected.

The token is shown only once, when it is created. The device stores only a one-way hash of the token, so the token can't be read back from the device later. A lost token can't be recovered: create a new one by pairing again.

### Pairing

Pairing creates the client token and turns on TLS. Pair from any interface that can reach the [command line interface](configure_with_cli.md): USB, Bluetooth, or the unencrypted TCP Server connection (send `+++`, press Enter to open the main menu, then `+` to enter the command interface). Send:

	$SPEXE,TCPPAIR*3A<CR><LF>

The device replies with the token and the certificate fingerprint:

	$SPEXE,TCPPAIR,rtk_3f9c1e07a2b84d65c0e1f2a3b4c5d6e7f8091a2b3c4d5e6f708192a3b4c5d6e7,9B:41:0C:7E:22:D5:6A:13:F0:88:4B:C2:19:E6:57:A0:3D:71:CE:05:94:B8:2F:6C:E1:47:0A:93:D8:25:BF:6E,OK*1B<CR><LF>

Store both in the client. The reply goes only to the interface that sent the command.

After pairing, the TCP Server disconnects its clients, including the one that paired, and accepts only TLS connections. The network stays up: a client on the device's access point keeps its WiFi connection and reconnects with TLS.

Pairing over the unencrypted TCP Server connection sends the token across the network unencrypted, once. Pair over USB or Bluetooth when possible. Otherwise pair on a network you trust.

Pairing again creates a new token. The old token stops working immediately, and connected clients are disconnected.

The TCP/UDP serial menu can also pair: **s** turns TLS on or off, **p** creates a new token and displays it once. **d** deletes the token. The menu shows whether a token exists and when it was last used, never the token itself.

### Connecting

To connect, a client must:

1. Open a TCP connection to the TCP Server port (default 2948).
2. Complete a TLS 1.2 handshake. The device offers ECDHE-ECDSA with AES-GCM.
3. Compute the SHA-256 fingerprint of the certificate the device presents, and disconnect if it does not match the fingerprint from pairing.
4. Within 5 seconds, send the client token followed by a line feed (`\n`). A carriage return before the line feed is fine.

The device does not reply to the token. If the token is correct, data starts to flow. Otherwise the device closes the connection: for a wrong token, a missing token, a token sent too late, or when no token has been paired. The device's serial console shows the reason.

After the token is accepted, the connection works like an unencrypted TCP Server connection, including `+++` to enter the serial menu.

This Python 3 example connects, checks the fingerprint, sends the token and prints the incoming NMEA:

```python
import hashlib, socket, ssl

HOST = "192.168.4.1"        # The device's IP address
PORT = 2948                 # TCP Server port
TOKEN = "rtk_..."           # From the pairing reply
FINGERPRINT = "9B:41:..."   # From the pairing reply

context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
context.check_hostname = False
context.verify_mode = ssl.CERT_NONE  # The certificate is checked by its fingerprint below

sock = context.wrap_socket(socket.create_connection((HOST, PORT)))
digest = hashlib.sha256(sock.getpeercert(binary_form=True)).hexdigest().upper()
if ":".join(digest[i:i + 2] for i in range(0, 64, 2)) != FINGERPRINT:
    raise SystemExit("Wrong device: certificate fingerprint does not match")

sock.sendall(TOKEN.encode() + b"\n")
while data := sock.recv(4096):
    print(data.decode(errors="replace"), end="")
```

Clients that can't check a fingerprint can instead trust the certificate itself: menu option **c** prints it. Save the lines from BEGIN to END in a `.pem` file and load that as the trusted (CA) certificate. To test from a desktop with OpenSSL:

	openssl s_client -connect 192.168.4.1:2948 -CAfile rtk.pem

Look for `Verify return code: 0 (ok)`, then paste the token and press Enter within 5 seconds.

The certificate and its fingerprint are not secret: the device sends its certificate to every client during the handshake. What matters is where the client got the fingerprint. Trust a fingerprint only if it came from pairing over USB or Bluetooth, or from the menu over USB. A fingerprint read over the same network connection it is meant to check proves nothing, because an impostor would simply report its own.

### Recovering a Connection

**After a firmware update**, the device keeps its settings, certificate and token. Clients are disconnected while the device restarts, then reconnect as before. A client only needs to retry the connection for a minute or so.

**After a factory reset**, the device erases its certificate, its token and all of its settings, including the WiFi networks and the TCP Server setting. The device no longer joins the network, so clients can't reach it over TCP at all. Bluetooth is still on after a factory reset, under the same Bluetooth name, so the device can be set up again over Bluetooth.

A client should tell these failures apart rather than show a single error:

| What the client sees | Likely cause | What to do |
|---|---|---|
| Connection refused or timed out | The device is restarting, out of range, or was factory reset | Retry with increasing delays. If the device stays unreachable, set it up again over Bluetooth (below). |
| The TLS handshake fails (OpenSSL reports a wrong version number) | The TCP Server is not using TLS: TLS was turned off, or the device was set up again without pairing | Pair again |
| The certificate fingerprint does not match | The device made a new certificate (factory reset or menu option **r**), or this is a different device | Stop, and do not send the token. Ask the user to pair again. Never accept a new fingerprint automatically. |
| The device closes the connection right after the token | The token was replaced or deleted (paired again or `TCPUNPAIR`) | Pair again |

To set the device up again, and to set it up the first time, use the [command line interface](configure_with_cli.md) over Bluetooth:

1. Check whether a token exists:

		$SPGET,tcpServerPaired*10<CR><LF>

	The reply `$SPGET,tcpServerPaired,0*0C` means the device was factory reset or unpaired.

2. Give the device the WiFi network, and turn on the TCP Server over WiFi:

		$SPSET,wifiNetwork_0SSID,"ShopWiFi"*59<CR><LF>
		$SPSET,wifiNetwork_0Password,"shop-password"*68<CR><LF>
		$SPSET,enableTcpServer,true*34<CR><LF>
		$SPSET,tcpOverWiFiStation,true*55<CR><LF>
		$SPEXE,SAVE*76<CR><LF>

	To have the device host its own WiFi access point instead, set `tcpOverWiFiStation` to `false` and skip the WiFi network settings.

	The Bluetooth connection may drop when WiFi starts. Reconnect over Bluetooth and continue with the next step.

3. Pair, and store the new token and fingerprint:

		$SPEXE,TCPPAIR*3A<CR><LF>

4. Connect with TLS as described above.

Pairing over Bluetooth keeps the token off the network, and Bluetooth's short range means whoever pairs is near the device. Identify the device by its Bluetooth name (for example `SparkPNT FPX-T-9EDE06`), which does not change after a factory reset. Don't identify it by its IP address, which can change.

### Other Commands and Options

* `$SPEXE,TCPUNPAIR*21` deletes the token. With TLS on, every client is refused until the next pairing.
* `$SPGET,tcpServerPaired*10` returns `1` if a token exists, `0` otherwise.
* `tcpServerUseTls` turns TLS on or off without changing the token. Turning TLS off and on again keeps the same token.
* Menu option **r** creates a new certificate. Clients must then be given the new fingerprint, but the token is unchanged.
* A factory reset deletes the certificate and the token.

## UDP Server

NMEA messages can also be broadcast via UDP rather than TCP. If enabled, the UDP Server will begin broadcasting NMEA data over the specific port (default 10110).

## NTRIP Caster

If enabled, incoming TCP connections will be answered as if the device is an NTRIP Caster and return a mount table with only one mount point. In this mode NTRIP Clients can connect directly to the RTK device without the need for a 3rd party NTRIP Caster such as RTK2Go or Emlid. This is most often used when a base RTK device is in AP or WiFi Station mode, and a rover is connected to a cell phone that is on the same WiFi network. A GIS app can then use its built in NTRIP Client to connect to the base's NTRIP Caster.

**Enable base Caster override** is the setting [Base Cast mode](menu_base.md#base-cast) turns on. While it is set, the device runs as a base with the NTRIP Caster and the access point enabled, whatever the other TCP settings say. Switching to Rover, or to Base without the caster, clears it.

## MDNS

Multicast DNS allows other devices on the same network to discover this device by name. The host name is set with **n** and defaults to `rtk`, so the device is found at `rtk.local`. When MDNS is enabled, typing `rtk.local` into a browser connects it to the RTK device without having to know or type in the full IP address. When several RTK devices are on the same network, give each a different host name.

## TCP and UDP Server Network

The TCP Server and UDP Server can each run over a local WiFi network, or on an Access Point the device hosts (its own WiFi network) that client devices connect to.

- **t) TCP Server network** selects WiFi or Access Point for the TCP Server and the NTRIP Caster. In Web Config this is **TCP Server Connection**.
- **u) UDP Server network** selects WiFi or Access Point for the UDP Server. In Web Config this is **UDP Server Connection**.

The two can differ. For example, a phone can join the device's Access Point for the TCP Server while the UDP Server broadcasts on the office WiFi. The device then runs its Access Point and its WiFi connection at the same time. Changes take effect right away: the server restarts on the new network, and clients have to reconnect.

- On the Access Point, the device's address is 192.168.4.1.
- A TCP Server set to Access Point also accepts connections over WiFi while the device is connected to a WiFi network for another reason (for example, the UDP Server set to WiFi).
- While the device searches for or reconnects to its WiFi network, the Access Point follows the WiFi radio's channel, so devices connected to the Access Point may drop briefly.
