### Getting Access

Most correction services deliver RTCM over NTRIP and require a set of server, port, user name, password, and mount point credentials. For example, a [PointPerfect Flex subscription](https://www.sparkpnt.com/products/pointperfect) sends you these credentials by email (the screenshots below use PointPerfect). See [Correction Sources](correction_sources.md) for a list of commercial, public, and civilian providers, or [Creating a Local Base](local_base.md) to set up your own base station.

An *NTRIP Client* is a small app that connects to the corrections server to get the corrections. Most GIS apps have an NTRIP Client built in.

### Using NTRIP on a Phone

The easiest way to use a correction service is with a cell phone. For this example, we'll use an Android phone with SW Maps but any GIS app with a built-in NTRIP Client (most do) can be used.

<figure markdown>
![Corrections flowing over Bluetooth](<img/Corrections/SparkFun RTK Everywhere - Correction Data Flow NTRIP.png>)
</figure>

In the above image, the phone is running the NTRIP Client and the corrections are downloaded from the internet using the phone's cellular connection. Those corrections are sent over Bluetooth to the RTK device. The RTK device gets a high-precision solution and transmits the GPS location back to the phone over Bluetooth. The phone displays the location in an app allowing work to be done.

<figure markdown>
![NTRIP Client button in SW Maps](<img/Corrections/SparkFun RTK Everywhere - SW Maps NTRIP Client.png>)
</figure>

Above, in SW Maps select the NTRIP Client. This is the small cloud icon.

<figure markdown>
![Entering details into NTRIP Client](<img/Corrections/SparkFun RTK Everywhere - SW Maps NTRIP Client Details Entered.png>){ width="228" }
</figure>

In the NTRIP Client detail window, enter the following information:

    NTRIP Version: (provided by your correction service, usually V1)
    NTRIP Server: (provided by your correction service)
    NTRIP Port: (provided by your correction service, usually 2101)
    Mount Point: (provided by your correction service)
    Username: (provided by your correction service)
    Password: (provided by your correction service)
    Send NMEA GGA to Base Station: Check this option if your correction service requires it (most do)

The information can be copy/pasted from email or manually entered. Be careful to enter the data correctly. Once the credentials are entered, click Save and then Exit the NTRIP Client details window.

<figure markdown>
![Receiver connect button](<img/Corrections/SparkFun RTK Everywhere - SW Maps NTRIP Client Connect Receiver.png>)
</figure>

Next, turn on the RTK device and connect to it over Bluetooth by clicking on the receiver button (shown above).

<figure markdown>
![List of NTRIP Clients](<img/Corrections/SparkFun RTK Everywhere - SW Maps NTRIP Client Connect Button.png>){ width="230" }
</figure>

Once connected, tap the NTRIP Client (cloud) icon again to open the menu. A list of clients will be shown, select the one you just entered and click 'Connect'.

<figure markdown>
![NTRIP Client showing data rate more than zero](<img/Corrections/SparkFun RTK Everywhere - SW Maps NTRIP Client Data Rate.png>){ width="230" }
</figure>

Confirm that the Data Rate section shows more than 0 bytes per second over a few seconds. The number will bounce around, but every second a few hundred bytes of correction data should be downloaded and sent to the RTK device over Bluetooth. This indicates the NTRIP connection was successful.

<figure markdown>
![NTRIP Client with an RTK Fix](<img/Corrections/SparkFun RTK Everywhere - SW Maps NTRIP Client RTK Fix.png>)
</figure>

Close the NTRIP Client window returning to the main app screen and proceed outdoors and get a clear view of the sky. Above we see a successful high-precision RTK Fix with 16mm horizontal accuracy. Now you can proceed with GIS work.

<figure markdown>
![NTRIP with connection failed](<img/Corrections/SparkFun RTK Everywhere - SW Maps NTRIP Client Connection Failed.png>){ width="230" }
</figure>

Above, if you get a 'Connection Failed' error it is likely that username or password was incorrect. Double check your credentials and try again.

### No Cellular Coverage?

<figure markdown>
![A device getting corrections over WiFi](<img/Corrections/SparkFun RTK Everywhere - Correction Data Flow NTRIP over Starlink.png>)
</figure>

What if you don't have cellular connectivity? Corrections can be obtained over any internet connection. [Starlink Roam](https://www.starlink.com/us/roam) or [Eutelsat KONNECT](https://europe.konnect.com/en-DE) can provide internet over satellite. Once WiFi is available at the job site the RTK device can be configured to connect to WiFi and get the corrections over its built-in NTRIP Client. See the [NTRIP Client docs](menu_gnss.md#ntrip-client) for more information.
