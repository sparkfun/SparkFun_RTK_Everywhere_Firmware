/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
TcpServer.ino

  The TCP (position, velocity and time) server sits on top of the network layer
  and sends position data to one or more computers or cell phones for display.

                Satellite     ...    Satellite
                     |         |          |
                     |         |          |
                     |         V          |
                     |        RTK         |
                     '------> Base <------'
                            Station
                               |
                               | NTRIP Server sends correction data
                               V
                         NTRIP Caster
                               |
                               | NTRIP Client receives correction data
                               |
                               V
            Bluetooth         RTK                 Network: TCP Client
           .---------------- Rover ----------------------------------.
           |                   |                                     |
           |                   | Network: TCP Server                 |
           | TCP data          | Position, velocity & time data      | TCP data
           |                   V                                     |
           |              Computer or                                |
           '------------> Cell Phone <-------------------------------'
                          for display

  TCP Server Testing:

     Using Ethernet or WiFi station or AP on RTK Reference Station, starting
     the TCP Server and running Vespucci on the cell phone:

        Vespucci Setup:
            * Click on the gear icon
            * Scroll down and click on Advanced preferences
            * Click on Location settings
            * Click on GPS/GNSS source
            * Set to NMEA from TCP client
            * Click on NMEA network source
            * Set IP address to rtk-evk.local:2948 for Ethernet or WiFi station
            * Set IP address to 192.168.4.1 for WiFi soft AP
            * Uncheck Leave GPS/GNSS turned off
            * Check Fallback to network location
            * Click on Stale location after
            * Set the value 5 seconds
            * Exit the menus

        1. Verify connection to the Vespucci application on the cell phone.

        2. When the connection breaks, stop and restart Vespucci to create
           a new connection to the TCP server.
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#ifdef COMPILE_TCP_SERVER

//----------------------------------------
// Constants
//----------------------------------------

#define TCP_SERVER_MAX_CLIENTS 4
#define TCP_SERVER_CLIENT_DATA_TIMEOUT (15 * 1000)

// Define the TCP server states
enum tcpServerStates
{
    TCP_SERVER_STATE_OFF = 0,
    TCP_SERVER_STATE_WAIT_FOR_NETWORK,
    TCP_SERVER_STATE_RUNNING,
    // Insert new states here
    TCP_SERVER_STATE_MAX // Last entry in the state list
};

const char *const tcpServerStateName[] = {
    "TCP_SERVER_STATE_OFF",
    "TCP_SERVER_STATE_WAIT_FOR_NETWORK",
    "TCP_SERVER_STATE_RUNNING",
};
const int tcpServerStateNameEntries = sizeof(tcpServerStateName) / sizeof(tcpServerStateName[0]);

// Define the TCP server client states
enum tcpServerClientStates
{
    TCP_SERVER_CLIENT_OFF = 0,
    TCP_SERVER_CLIENT_TLS_HANDSHAKE,
    TCP_SERVER_CLIENT_TLS_TOKEN,
    TCP_SERVER_CLIENT_WAIT_REQUEST,
    TCP_SERVER_CLIENT_GET_REQUEST,
    TCP_SERVER_CLIENT_SENDING_DATA,
    // Insert new states here
    TCP_SERVER_CLIENT_MAX // Last entry in the state list
};

const char *const tcpServerClientStateName[] = {
    "TCP_SERVER_CLIENT_OFF",
    "TCP_SERVER_CLIENT_TLS_HANDSHAKE",
    "TCP_SERVER_CLIENT_TLS_TOKEN",
    "TCP_SERVER_CLIENT_WAIT_REQUEST",
    "TCP_SERVER_CLIENT_GET_REQUEST",
    "TCP_SERVER_CLIENT_SENDING_DATA",
};
const int tcpServerClientStateNameEntries = sizeof(tcpServerClientStateName) / sizeof(tcpServerClientStateName[0]);

const RtkMode_t baseCasterMode = RTK_MODE_BASE_FIXED;

const char *const tcpServerModeNames[] = {
    "TCP Server (Uninitialized)",
    "TCP Server",      // TCP server running in non-Caster Mode
    "Base Caster AP",  // Base Caster using WiFi Soft AP
    "Base Caster STN", // Base Caster using WiFi Station
};

enum tcpServerModeIds
{
    TCP_SERVER_MODE_UNINITIALIZED,
    TCP_SERVER_MODE_SERVER,
    TCP_SERVER_MODE_NTRIP_CASTER_AP,
    TCP_SERVER_MODE_NTRIP_CASTER_STN,
    // Insert new modes here
    TCP_SERVER_MODE_MAX // Last entry
};

const int tcpServerModesEntries = sizeof(tcpServerModeNames) / sizeof(tcpServerModeNames[0]);

//----------------------------------------
// Locals
//----------------------------------------

// TCP server
static NetworkServer *tcpServer = nullptr;
static uint16_t tcpServerPort;
static uint8_t tcpServerState;
static uint32_t tcpServerTimer;
static bool tcpServerWiFiSoftAp;
static bool tcpServerTls; // Clients of the running server use TLS
volatile bool tcpServerRestartRequested; // Set when pairing changes the client token: drop the clients and restart
static const char *tcpServerName = tcpServerModeNames[TCP_SERVER_MODE_UNINITIALIZED];

// TCP server clients
static volatile uint8_t tcpServerClientConnected;
static volatile uint8_t tcpServerClientDataSent;
static volatile uint8_t tcpServerClientSendingData;
static volatile uint32_t tcpServerClientTimer[TCP_SERVER_MAX_CLIENTS];
static volatile uint8_t tcpServerClientWriteError;
static NetworkClient *tcpServerClient[TCP_SERVER_MAX_CLIENTS];
static IPAddress tcpServerClientIpAddress[TCP_SERVER_MAX_CLIENTS];
static uint8_t tcpServerClientState[TCP_SERVER_MAX_CLIENTS];
static volatile RING_BUFFER_OFFSET tcpServerClientTails[TCP_SERVER_MAX_CLIENTS];
static char tcpServerClientToken[TCP_SERVER_MAX_CLIENTS][TCP_SERVER_TLS_TOKEN_LINE_SIZE]; // Token line being received
static uint8_t tcpServerClientTokenLength[TCP_SERVER_MAX_CLIENTS];

#define TCP_SERVER_NO_CONFIG_CLIENT 255
uint8_t tcpServerRemoteClientIndex =
    TCP_SERVER_NO_CONFIG_CLIENT; // Set to the index of the TCP client when in the serial config menu system.

//----------------------------------------
// TCP Server handleGnssDataTask Support Routines
//----------------------------------------

//----------------------------------------
// Remove previous messages from the ring buffer
//----------------------------------------
void tcpServerDiscardBytes(RING_BUFFER_OFFSET previousTail, RING_BUFFER_OFFSET newTail)
{
    int index;
    uint16_t tail;

    // Update each of the clients
    for (index = 0; index < TCP_SERVER_MAX_CLIENTS; index++)
    {
        tail = tcpServerClientTails[index];
        if (previousTail < newTail)
        {
            // No buffer wrap occurred
            if ((tail >= previousTail) && (tail < newTail))
                tcpServerClientTails[index] = newTail;
        }
        else
        {
            // Buffer wrap occurred
            if ((tail >= previousTail) || (tail < newTail))
                tcpServerClientTails[index] = newTail;
        }
    }
}

//----------------------------------------
// Send data to the TCP clients
//----------------------------------------
int32_t tcpServerClientSendData(int index, uint8_t *data, uint16_t length)
{
    if (tcpServerClient[index])
    {
        length = tcpServerClient[index]->write(data, length);
        if (length > 0)
        {
            // Update the data sent flag and timer when data successfully sent
            if (length > 0)
            {
                tcpServerClientDataSent = tcpServerClientDataSent | (1 << index);
                tcpServerClientTimer[index] = millis();
            }
            if ((settings.debugTcpServer || PERIODIC_DISPLAY(PD_TCP_SERVER_CLIENT_DATA)) && (!inMainMenu))
                systemPrintf("%s wrote %d bytes to %s\r\n", tcpServerName, length,
                             tcpServerClientIpAddress[index].toString().c_str());
        }

        // Failed to write the data
        else
        {
            // Stop sending and let tcpServerClientUpdate in the main loop shut down the client. This runs in
            // the GNSS data task: stopping the client here races the main loop, which also stops a
            // disconnected client, and frees the client twice
            tcpServerClientWriteError = tcpServerClientWriteError | (1 << index);
            tcpServerClientSendingData = tcpServerClientSendingData & ~(1 << index);
            length = 0;
        }
    }
    return length;
}

//----------------------------------------
// Determine if the NTRIP Caster is actively serving RTCM to at least one connected client
// Used by Display.ino to show the outgoing corrections icon in Base mode
//----------------------------------------
bool tcpServerNtripCasterActive()
{
    return (settings.enableNtripCaster && online.tcpServer && (tcpServerClientConnected != 0));
}

//----------------------------------------
// Determine if the TCP server may be enabled
//----------------------------------------
bool tcpServerEnabled(const char **line)
{
    bool casterMode;
    bool enabled;
    const char *name = tcpServerModeNames[TCP_SERVER_MODE_UNINITIALIZED];
    uint16_t port;
    bool softAP;
    bool tls;

    do
    {
        // Determine if the server is enabled
        enabled = false;
        if ((settings.enableTcpServer || settings.enableNtripCaster || settings.baseCasterOverride) == false)
        {
            if (line)
                *line = ", Not enabled!";
            break;
        }

        // Determine if the base caster should be running
        if (EQ_RTK_MODE(baseCasterMode) && (settings.enableNtripCaster || settings.baseCasterOverride))
        {
            // TCP server running in caster mode
            casterMode = true;

            // Select the base caster WiFi mode and port number
            if (settings.baseCasterOverride || (settings.tcpOverWiFiStation == false))
            {
                // Using soft AP
                name = tcpServerModeNames[TCP_SERVER_MODE_NTRIP_CASTER_AP];
                port = 2101;
                softAP = true;
            }
            else
            {
                name = tcpServerModeNames[TCP_SERVER_MODE_NTRIP_CASTER_STN];
                // Using WiFi station
                port = settings.tcpServerPort;
                softAP = false;
            }
        }

        // Else, determine if the vanilla TCP server should be running
        else if (settings.enableTcpServer)
        {
            // TCP server running in Rover mode
            name = tcpServerModeNames[TCP_SERVER_MODE_SERVER];
            casterMode = false;
            port = settings.tcpServerPort;
            softAP = !settings.tcpOverWiFiStation; // Use soft AP if not using WiFi station
        }

        // Wrong mode for TCP server or base caster operation
        else
        {
            if (line)
                *line = ", Wrong mode!";
            break;
        }

        // TLS is used only in TCP server mode, never by the NTRIP caster
        tls = (casterMode == false) && settings.tcpServerUseTls;

        // TLS needs PSRAM. Don't fall back to an unencrypted server.
        if (tls && (online.psram == false))
        {
            if (line)
                *line = ", TLS needs PSRAM!";
            break;
        }

        // Only change modes when in off state
        if (tcpServerState == TCP_SERVER_STATE_OFF)
        {
            // Update the TCP server configuration
            tcpServerName = name;
            tcpServerInCasterMode = casterMode;
            tcpServerPort = port;
            tcpServerWiFiSoftAp = softAP;
            tcpServerTls = tls;
        }

        // Shutdown and restart the TCP server when configuration changes
        else if ((name != tcpServerName) || (casterMode != tcpServerInCasterMode) || (port != tcpServerPort) ||
                 (softAP != tcpServerWiFiSoftAp) || (tls != tcpServerTls))
        {
            if (line)
                *line = ", Wrong state to switch configuration!";
            break;
        }

        // The server is enabled and in the correct mode
        if (line)
            *line = "";
        enabled = true;
    } while (0);
    return enabled;
}

//----------------------------------------
// Send TCP data to the clients
//----------------------------------------
int32_t tcpServerSendData(uint16_t dataHead)
{
    int32_t usedSpace = 0;

    int32_t bytesToSend;
    int index;
    uint16_t tail;

    // Update each of the clients
    for (index = 0; index < TCP_SERVER_MAX_CLIENTS; index++)
    {
        tail = tcpServerClientTails[index];

        // Determine if the client is connected
        if ((tcpServerClientSendingData & (1 << index)) == 0)
            tail = dataHead;
        else
        {
            // Determine the amount of TCP data in the buffer
            bytesToSend = dataHead - tail;
            if (bytesToSend < 0)
                bytesToSend += settings.gnssHandlerBufferSize;
            if (bytesToSend > 0)
            {
                // Reduce bytes to send if we have more to send then the end of the buffer
                // We'll wrap next loop
                if ((tail + bytesToSend) > settings.gnssHandlerBufferSize)
                    bytesToSend = settings.gnssHandlerBufferSize - tail;

                // Send the data to the TCP server clients
                bytesToSend = tcpServerClientSendData(index, &ringBuffer[tail], bytesToSend);

                // Assume all data was sent, wrap the buffer pointer
                tail += bytesToSend;
                if (tail >= settings.gnssHandlerBufferSize)
                    tail -= settings.gnssHandlerBufferSize;

                // Update space available for use in UART task
                bytesToSend = dataHead - tail;
                if (bytesToSend < 0)
                    bytesToSend += settings.gnssHandlerBufferSize;
                if (usedSpace < bytesToSend)
                    usedSpace = bytesToSend;
            }
        }
        tcpServerClientTails[index] = tail;
    }
    if (PERIODIC_DISPLAY(PD_TCP_SERVER_CLIENT_DATA))
        PERIODIC_CLEAR(PD_TCP_SERVER_CLIENT_DATA);

    // Return the amount of space that TCP server client is using in the buffer
    return usedSpace;
}

//----------------------------------------
// TCP Server Routines
//----------------------------------------

//----------------------------------------
// Update the TCP server client state
//----------------------------------------
void tcpServerClientUpdate(uint8_t index)
{
    bool clientConnected;
    bool dataSent;
    int spot;

    static unsigned long tcpLastByteReceived = 0; // Track when the last TCP byte was received.
    static uint8_t tcpEscapeCharsReceived = 0;    // Used to enter remote command mode
    const long tcpMinEscapeTime = 2000; // TCPserial traffic must stop this amount before an escape char is recognized
    const uint8_t tcpEscapeCharacter = '+';
    const uint8_t tcpMaxEscapeCharacters = 3; // Number of escape characters in a row to enter remote command mode

    // Determine if the client data structure is in use
    if (tcpServerClientConnected & (1 << index))
    {
        // The client data structure is in use
        // Check for a working TCP server client connection
        clientConnected =
            tcpServerClient[index]->connected() && (!(tcpServerClientWriteError & (1 << index)));
        dataSent = ((millis() - tcpServerClientTimer[index]) < TCP_SERVER_CLIENT_DATA_TIMEOUT) ||
                   (tcpServerClientDataSent & (1 << index));

        // Increase the dataSent timeout if there is a remote connection and in the menu system
        if (tcpServerInRemoteConfig() && inMainMenu)
        {
            dataSent = ((millis() - tcpServerClientTimer[index]) < (menuTimeout * 1000)) ||
                       (tcpServerClientDataSent & (1 << index));
        }

        if ((clientConnected && dataSent) == false)
        {
            // Broken connection, shutdown the TCP server client link
            tcpServerStopClient(index);
            return;
        }

        // Periodically display this client connection
        if (PERIODIC_DISPLAY(PD_TCP_SERVER_DATA) && (!inMainMenu))
            systemPrintf("%s client %d connected to %s\r\n", tcpServerName, index,
                         tcpServerClientIpAddress[index].toString().c_str());

        // Process the client state
        switch (tcpServerClientState[index])
        {
        default:
            systemPrintf("Unknown %s client state: %d\r\n", tcpServerName, tcpServerClientState[index]);
            delay(250);
            break;

        // Wait for the TLS handshake to finish. tcpServerClientTimer holds the connection
        // time: nothing updates it until data flows.
        case TCP_SERVER_CLIENT_TLS_HANDSHAKE: {
            TlsHandshakeResult result = tcpServerTlsHandshake(tcpServerClient[index], tcpServerClientTimer[index],
                                                              tcpServerName, tcpServerClientIpAddress[index]);
            if (result == TLS_HANDSHAKE_FAILED)
                tcpServerStopClient(index);
            else if (result == TLS_HANDSHAKE_DONE)
            {
                // The client must now send its token. The timer holds the handshake end time.
                tcpServerClientTimer[index] = millis();
                tcpServerClientDataSent = tcpServerClientDataSent | (1 << index);
                tcpServerClientTokenLength[index] = 0;
                tcpServerClientState[index] = TCP_SERVER_CLIENT_TLS_TOKEN;
            }
            break;
        }

        // Wait for the client token. Nothing is sent to the client, and '+++' is not
        // recognized, until the token is accepted.
        case TCP_SERVER_CLIENT_TLS_TOKEN: {
            TlsHandshakeResult result = tcpServerTlsReadToken(
                tcpServerClient[index], tcpServerClientToken[index], &tcpServerClientTokenLength[index],
                sizeof(tcpServerClientToken[index]), tcpServerClientTimer[index], tcpServerName,
                tcpServerClientIpAddress[index]);
            if (result == TLS_HANDSHAKE_FAILED)
                tcpServerStopClient(index);
            else if (result == TLS_HANDSHAKE_DONE)
            {
                tcpServerClientTimer[index] = millis();
                tcpServerClientDataSent = tcpServerClientDataSent | (1 << index);
                tcpServerClientStartData(index);
            }
            break;
        }

        // Wait until the request is received from the NTRIP client
        case TCP_SERVER_CLIENT_WAIT_REQUEST:
            if (tcpServerClient[index]->available())
            {
                // Indicate that data was received
                tcpServerClientDataSent = tcpServerClientDataSent | (1 << index);
                tcpServerClientTimer[index] = millis();
                tcpServerClientState[index] = TCP_SERVER_CLIENT_GET_REQUEST;
            }
            break;

        // Process the request from the NTRIP client
        case TCP_SERVER_CLIENT_GET_REQUEST: {
            const size_t responseSize = 512;
            char *response = (char *)rtkMalloc(responseSize, "tcpServerResponse");
            if (!response)
            {
                systemPrintln("ERROR: Failed to allocate tcpServerResponse");
                tcpServerStopClient(index);
                break;
            }
            // Read response from client
            spot = 0;
            while (tcpServerClient[index]->available())
            {
                response[spot++] = tcpServerClient[index]->read();
                if (spot == responseSize)
                    spot = 0; // Wrap
            }
            response[spot] = '\0'; // Terminate string

            // Handle the mount point table request
            if (strnstr(response, "GET / ", responseSize) != NULL) // No mount point in header
            {
                if (settings.debugTcpServer)
                    systemPrintln("Mount point table requested.");

                // Respond with a single mountpoint. NTRIP 1.0 ends the table with ENDSOURCETABLE, which some
                // clients wait for before showing the list.
                const char sourceTableBody[] =
                    "STR;SparkBase;none;RTCM 3.0;none;none;none;none;none;none;none;none;none;none;none;B;N;none;none\r\n"
                    "ENDSOURCETABLE\r\n";
                char sourceTableHeader[128];
                snprintf(sourceTableHeader, sizeof(sourceTableHeader),
                         "SOURCETABLE 200 OK\r\nServer: SparkPNT Caster/1.0\r\nContent-Type: text/plain\r\n"
                         "Content-Length: %d\r\n\r\n",
                         (int)strlen(sourceTableBody));

                tcpServerClient[index]->write(sourceTableHeader, strlen(sourceTableHeader));
                tcpServerClient[index]->write(sourceTableBody, strlen(sourceTableBody));

                // Disconnect from client
                tcpServerStopClient(index);
            }

            // Check for unknown request
            else if (strnstr(response, "GET /", responseSize) == NULL)
            {
                // Unknown response
                if (settings.debugTcpServer)
                    systemPrintf("Unknown response: %s\r\n", response);

                // Disconnect from client
                tcpServerStopClient(index);
            }

            // Handle the mount point request, ignore the mount point and start sending data
            else
            {
                // NTRIP Client is sending us their mount point. Begin sending RTCM.
                if (settings.debugTcpServer)
                    systemPrintln("NTRIP Client connected - Sending ICY 200 OK");

                // Successfully connected to the mount point
                char confirmConnection[] = "ICY 200 OK\r\n";
                tcpServerClient[index]->write(confirmConnection, strlen(confirmConnection));

                // Start sending RTCM
                tcpServerClientSendingData = tcpServerClientSendingData | (1 << index);
                tcpServerClientState[index] = TCP_SERVER_CLIENT_SENDING_DATA;
            }
            rtkFree(response, "tcpServerResponse");
            break;
        }

        case TCP_SERVER_CLIENT_SENDING_DATA: {
            // Outgoing data is sent to connected clients from within the handleGnssDataTask.
            // Here we monitor for incoming data: '+++' triggers remote entry into the menu system.

            // tcpServerRemoteClientIndex is set to the index of the TCP client. Once one client is in echo mode, all
            // other clients are blocked from entering.
            if (tcpServerRemoteClientIndex == TCP_SERVER_NO_CONFIG_CLIENT && (tcpServerClient[index]->available() > 0))
            {
                // Check stream for command characters
                byte incoming = tcpServerClient[index]->read();

                if (incoming == tcpEscapeCharacter)
                {
                    // Ignore escape characters received within 2 seconds of serial traffic
                    // Allow escape characters received within the first 2 seconds of power on
                    if (((millis() - tcpLastByteReceived) > tcpMinEscapeTime) || (millis() < tcpMinEscapeTime))
                    {
                        tcpEscapeCharsReceived++;
                        if (tcpEscapeCharsReceived == tcpMaxEscapeCharacters)
                        {
                            printEndpoint = PRINT_ENDPOINT_ALL;
                            readEndpoint = PRINT_ENDPOINT_TCP_SERVER;
                            systemPrintln("Echoing all serial to TCP device");
                            tcpServerRemoteClientIndex = index; // Mark this client as in TCP serial echo mode

                            tcpLastByteReceived = millis();
                            tcpEscapeCharsReceived = 0; // Update timeout check for escape char and partial frame
                        }
                    }
                    else
                    {
                        // This escape character was received outside of the timeout
                        tcpLastByteReceived = millis();
                        tcpEscapeCharsReceived = 0; // Update timeout check for escape char and partial frame
                    }
                }
                else // This character is not a command character
                {
                    tcpLastByteReceived = millis();
                    tcpEscapeCharsReceived = 0; // Update timeout check for escape char and partial frame
                } // End just a character in the stream

            } // End tcpServerRemoteClientIndex == TCP_SERVER_NO_CONFIG_CLIENT && tcpServerClient[index]->available()
        }
        break;
        } // End switch on client state
    } // End if(tcpServerClientConnected & (1 << index))

    // Determine if the client data structure is not in use
    if ((tcpServerClientConnected & (1 << index)) == 0)
    {
        // Check for another incoming TCP server client connection request
        NetworkClient acceptedClient = tcpServer->accept();

        // Exit if no TCP server client found
        if (!acceptedClient)
            return;

        // Allocate the client, which shares the accepted socket
        if (tcpServerTls)
            tcpServerClient[index] = tcpServerTlsNewClient(acceptedClient);
        else
            tcpServerClient[index] = new NetworkClient(acceptedClient);

        // Check for allocation failure
        if (tcpServerClient[index] == nullptr)
        {
            systemPrintf("ERROR: Failed to allocate %s client!\r\n", tcpServerName);
            acceptedClient.stop();
            return;
        }

        // Get the remote IP address
        tcpServerClientIpAddress[index] = tcpServerClient[index]->remoteIP();

        // Display the connection
        if (!inMainMenu)
            systemPrintf("%s client %d connected to %s\r\n", tcpServerName, index,
                         tcpServerClientIpAddress[index].toString().c_str());

        // Mark this client as connected
        tcpServerClientConnected = tcpServerClientConnected | (1 << index);

        // Start the data timer
        tcpServerClientTimer[index] = millis();
        tcpServerClientDataSent = tcpServerClientDataSent | (1 << index);

        // Set the client state
        if (tcpServerTls)
            tcpServerClientState[index] = TCP_SERVER_CLIENT_TLS_HANDSHAKE;
        else
            tcpServerClientStartData(index);
    }
}

//----------------------------------------
// Move a newly connected client to its first data state
//----------------------------------------
void tcpServerClientStartData(uint8_t index)
{
    if (tcpServerInCasterMode)
        tcpServerClientState[index] = TCP_SERVER_CLIENT_WAIT_REQUEST;
    else
    {
        // Make client online after any NTRIP injections so ring buffer can start outputting data to it
        tcpServerClientSendingData = tcpServerClientSendingData | (1 << index);
        tcpServerClientState[index] = TCP_SERVER_CLIENT_SENDING_DATA;

        // Identify the device to the new client
        systemMessagesRequestDevice();
    }
}

//----------------------------------------
// Update the state of the TCP server state machine
//----------------------------------------
void tcpServerSetState(uint8_t newState)
{
    if (settings.debugTcpServer && (!inMainMenu))
    {
        if (tcpServerState == newState)
            systemPrint("*");
        else
            systemPrintf("%s --> ", tcpServerStateName[tcpServerState]);
    }
    tcpServerState = newState;
    if (settings.debugTcpServer && (!inMainMenu))
    {
        if (newState >= TCP_SERVER_STATE_MAX)
        {
            systemPrintf("Unknown %s state: %d\r\n", tcpServerName, tcpServerState);
            reportFatalError("Unknown TCP Server state");
        }
        else
            systemPrintln(tcpServerStateName[tcpServerState]);
    }
}

//----------------------------------------
// Start the TCP server
//----------------------------------------
bool tcpServerStart()
{
    IPAddress localIp;

    if (settings.debugTcpServer && (!inMainMenu))
        systemPrintf("%s starting the server\r\n", tcpServerName);

    // Load the TLS certificate before accepting clients
    if (tcpServerTls && (tcpServerTlsStart() == false))
        return false;

    // Start the TCP server
    tcpServer = new NetworkServer(tcpServerPort, TCP_SERVER_MAX_CLIENTS);
    if (!tcpServer)
    {
        tcpServerTlsStop();
        return false;
    }

    tcpServer->begin();
    online.tcpServer = true;

    if (tcpServerWiFiSoftAp)
        localIp = wifiSoftApGetIpAddress();
    else
        localIp = networkGetIpAddress();
    systemPrintf("%s online, IP address %s:%d%s\r\n", tcpServerName, localIp.toString().c_str(), tcpServerPort,
                 tcpServerTls ? " (TLS)" : "");
    return true;
}

//----------------------------------------
// Stop the TCP server
//----------------------------------------
void tcpServerStop()
{
    int index;

    // Notify the rest of the system that the TCP server is shutting down
    if (online.tcpServer)
    {
        if (settings.debugTcpServer && (!inMainMenu))
            systemPrintf("%s: Notifying GNSS UART task to stop sending data\r\n", tcpServerName);

        // Notify the GNSS UART tasks of the TCP server shutdown
        online.tcpServer = false;
        delay(5);
    }

    // Determine if TCP server clients are active
    if (tcpServerClientConnected)
    {
        // Shutdown the TCP server client links. A client still being written to is left allocated by
        // tcpServerStopClient(): try again until the write ends (40 x 300 ms)
        for (index = 0; index < TCP_SERVER_MAX_CLIENTS; index++)
        {
            tcpServerStopClient(index);
            for (int retry = 0; (retry < 40) && tcpServerClient[index]; retry++)
                tcpServerStopClient(index);
        }
    }

    // Shutdown the TCP server
    if (tcpServer != nullptr)
    {
        // Stop the TCP server
        if (settings.debugTcpServer && (!inMainMenu))
            systemPrintf("%s: Stopping the server\r\n", tcpServerName);
        tcpServer->stop();
        delete tcpServer;
        tcpServer = nullptr;
    }

    // Release the TLS configuration now that its clients are gone
    tcpServerTlsStop();

    // Stop using the network
    if (settings.debugTcpServer && (!inMainMenu))
        systemPrintf("%s: Stopping network consumers\r\n", tcpServerName);
    networkConsumerOffline(NETCONSUMER_TCP_SERVER);
    if (tcpServerState != TCP_SERVER_STATE_OFF)
    {
        networkSoftApConsumerRemove(NETCONSUMER_TCP_SERVER, __FILE__, __LINE__);
        networkConsumerRemove(NETCONSUMER_TCP_SERVER, NETWORK_ANY, __FILE__, __LINE__);

        // The TCP server is now off
        tcpServerSetState(TCP_SERVER_STATE_OFF);
        tcpServerTimer = millis();
    }

    // Leave caster mode. Otherwise processUart1Message() keeps removing everything but RTCM (ie, NMEA)
    // after the unit returns to Rover. tcpServerEnabled() sets this again when the server restarts.
    tcpServerInCasterMode = false;

    tcpServerDisableEndpoint(); // Remove the TCP Server print endpoint
}

//----------------------------------------
// Stop the TCP server client
//----------------------------------------
void tcpServerStopClient(int index)
{
    bool connected;
    bool dataSent;

    // Stop sending data
    tcpServerClientSendingData = tcpServerClientSendingData & ~(1 << index);

    // Determine if a client was allocated
    if (tcpServerClient[index])
    {
        // Done with this client connection
        if ((settings.debugTcpServer || PERIODIC_DISPLAY(PD_TCP_SERVER_DATA)) && (!inMainMenu))
        {
            // Determine the shutdown reason
            connected = tcpServerClient[index]->connected() && (!(tcpServerClientWriteError & (1 << index)));
            dataSent = ((millis() - tcpServerClientTimer[index]) < TCP_SERVER_CLIENT_DATA_TIMEOUT) ||
                       (tcpServerClientDataSent & (1 << index));
            if (!dataSent)
                systemPrintf("%s: No data sent over %d seconds\r\n", tcpServerName,
                             TCP_SERVER_CLIENT_DATA_TIMEOUT / 1000);
            if (!connected)
                systemPrintf("%s: Link to client broken\r\n", tcpServerName);
        }

        if (!inMainMenu)
            systemPrintf("%s client %d disconnected from %s\r\n", tcpServerName, index,
                         tcpServerClientIpAddress[index].toString().c_str());

        // Shutdown the TCP server client link. handleGnssDataTask holds ringBufferSemaphore while it writes
        // to the clients, and a write to a broken connection can block for seconds. Free the client only
        // while holding the semaphore. Otherwise leave it for the next pass: tcpServerClientUpdate() calls
        // this again, and the GNSS data task doesn't start a new write while the client's
        // tcpServerClientSendingData bit is clear
        if ((ringBufferSemaphore != nullptr) &&
            (xSemaphoreTake(ringBufferSemaphore, ringBuffer_longWait_ms) != pdPASS))
            return;
        tcpServerClient[index]->stop();
        delete tcpServerClient[index];
        tcpServerClient[index] = nullptr;
        if (ringBufferSemaphore != nullptr)
            xSemaphoreGive(ringBufferSemaphore);
    }
    memset(tcpServerClientToken[index], 0, sizeof(tcpServerClientToken[index])); // Any partial token
    tcpServerClientTokenLength[index] = 0;
    tcpServerClientConnected = tcpServerClientConnected & (~(1 << index));
    tcpServerClientWriteError = tcpServerClientWriteError & (~(1 << index));

    // Leave the menus only when this client was running them (TCP serial echo mode). A USB or Bluetooth
    // user stays in theirs when some other client, such as an NTRIP client, disconnects.
    if (tcpServerRemoteClientIndex == index)
    {
        forceMenuExit = true; // Force exit all config menus and/or command modes
        printEndpoint = PRINT_ENDPOINT_SERIAL;
        readEndpoint = PRINT_ENDPOINT_SERIAL;
        tcpServerRemoteClientIndex = TCP_SERVER_NO_CONFIG_CLIENT; // No client is in TCP serial echo mode now
    }
}

//----------------------------------------
// Update the TCP server state
//----------------------------------------
void tcpServerUpdate()
{
    bool connected;
    bool enabled;
    int index;
    IPAddress ipAddress;
    const char *line = "";

    // Pair for the Bluetooth command channel, whose task can't. The reply goes only to that channel.
    commandTcpPairService();

    // Pairing changed the client token: drop the clients that used the old one. Switch a running server to
    // TLS in place, so the network (ie, the soft AP that the client may be using) stays up.
    if (tcpServerRestartRequested)
    {
        tcpServerRestartRequested = false;
        if (tcpServerState == TCP_SERVER_STATE_RUNNING)
        {
            bool tls = (tcpServerInCasterMode == false) && settings.tcpServerUseTls;

            if (!inMainMenu)
                systemPrintf("%s dropping its clients for the new client token\r\n", tcpServerName);
            for (index = 0; index < TCP_SERVER_MAX_CLIENTS; index++)
                tcpServerStopClient(index);

            if (tls != tcpServerTls)
            {
                if (tls && (tcpServerTlsStart() == false))
                    tcpServerStop(); // Leave tcpServerEnabled() to report the problem
                else
                {
                    if (tls == false)
                        tcpServerTlsStop();
                    tcpServerTls = tls;
                    if (!inMainMenu)
                        systemPrintf("%s now uses %s\r\n", tcpServerName, tls ? "TLS" : "plain TCP");
                }
            }
        }
        else if (tcpServerState > TCP_SERVER_STATE_OFF)
            tcpServerStop(); // Not running yet: start over with the new settings
    }

    // Shutdown the TCP server when the mode or setting changes
    DMW_st(tcpServerSetState, tcpServerState);
    connected = networkConsumerIsConnected(NETCONSUMER_TCP_SERVER) || (tcpServerWiFiSoftAp && wifiSoftApOnline);
    enabled = tcpServerEnabled(&line);
    if ((tcpServerState > TCP_SERVER_STATE_OFF) && !enabled)
        tcpServerStop();

    /*
        TCP Server state machine

                .---------------->TCP_SERVER_STATE_OFF
                |                           |
                | tcpServerStop             | settings.enableTcpServer
                |                           |
                |                           V
                +<----------TCP_SERVER_STATE_WAIT_FOR_NETWORK
                ^                           |
                |                           | networkUserConnected
                |                           |
                |                           V
                +<--------------TCP_SERVER_STATE_RUNNING
                ^                           |
                |                           | network failure
                |                           |
                |                           V
                '-----------TCP_SERVER_STATE_WAIT_NO_CLIENTS
    */

    switch (tcpServerState)
    {
    default:
        break;

    // Wait until the TCP server is enabled
    case TCP_SERVER_STATE_OFF:
        // Determine if the TCP server should be running
        if (enabled)
        {
            if (settings.debugTcpServer && (!inMainMenu))
                systemPrintf("%s start\r\n", tcpServerName);
            if (tcpServerWiFiSoftAp)
                networkSoftApConsumerAdd(NETCONSUMER_TCP_SERVER, __FILE__, __LINE__);
            else
                networkConsumerAdd(NETCONSUMER_TCP_SERVER, NETWORK_ANY, __FILE__, __LINE__);
            tcpServerSetState(TCP_SERVER_STATE_WAIT_FOR_NETWORK);
        }
        break;

    // Wait until the network is connected
    case TCP_SERVER_STATE_WAIT_FOR_NETWORK:
        // Wait until the network is connected to the media
        if (connected)
        {
            // Delay before starting the TCP server
            if ((millis() - tcpServerTimer) >= (1 * 1000))
            {
                // The network type and host provide a valid configuration
                tcpServerTimer = millis();

                // Start the TCP server
                if (tcpServerStart())
                {
                    networkUserAdd(NETCONSUMER_TCP_SERVER, __FILE__, __LINE__);
                    for (index = 0; index < TCP_SERVER_MAX_CLIENTS; index++)
                        tcpServerClientState[index] = TCP_SERVER_CLIENT_OFF;
                    tcpServerSetState(TCP_SERVER_STATE_RUNNING);
                }
            }
        }
        break;

    // Handle client connections and link failures
    case TCP_SERVER_STATE_RUNNING:
        // Determine if the network has failed
        if (connected == false)
        {
            if ((settings.debugTcpServer || PERIODIC_DISPLAY(PD_TCP_SERVER_DATA)) && (!inMainMenu))
                systemPrintf("%s initiating shutdown\r\n", tcpServerName);

            // Network connection failed, attempt to restart the network
            tcpServerStop();
            if (PERIODIC_DISPLAY(PD_TCP_SERVER_DATA))
                PERIODIC_CLEAR(PD_TCP_SERVER_DATA);
            break;
        }

        // Walk the list of TCP server clients
        for (index = 0; index < TCP_SERVER_MAX_CLIENTS; index++)
            tcpServerClientUpdate(index);
        PERIODIC_CLEAR(PD_TCP_SERVER_DATA);

        // Check for data moving across the connections
        if ((millis() - tcpServerTimer) >= TCP_SERVER_CLIENT_DATA_TIMEOUT)
        {
            // Restart the data verification
            tcpServerTimer = millis();
            tcpServerClientDataSent = 0;
        }
        break;
    }

    // Periodically display the TCP state
    if (PERIODIC_DISPLAY(PD_TCP_SERVER_STATE) && (!inMainMenu))
    {
        systemPrintf("%s state: %s%s\r\n", tcpServerName, tcpServerStateName[tcpServerState], line);
        PERIODIC_CLEAR(PD_TCP_SERVER_STATE);
    }
}

//----------------------------------------
// Verify the TCP server tables
//----------------------------------------
void tcpServerValidateTables()
{
    char line[128];

    // Verify TCP_SERVER_MAX_CLIENTS
    if ((sizeof(tcpServerClientConnected) * 8) < TCP_SERVER_MAX_CLIENTS)
    {
        snprintf(line, sizeof(line),
                 "Please set TCP_SERVER_MAX_CLIENTS <= %d or increase size of tcpServerClientConnected",
                 sizeof(tcpServerClientConnected) * 8);
        reportFatalError(line);
    }

    // Verify the state name tables
    if (tcpServerStateNameEntries != TCP_SERVER_STATE_MAX)
        reportFatalError("Fix tcpServerStateNameEntries to match tcpServerStates");
    if (tcpServerClientStateNameEntries != TCP_SERVER_CLIENT_MAX)
        reportFatalError("Fix tcpServerClientStateNameEntries to match tcpServerClientStates");
    if (tcpServerModesEntries != TCP_SERVER_MODE_MAX)
        reportFatalError("Fix tcpServerModesEntries to match tcpServerModeIds");
}

//----------------------------------------
// Zero the TCP server client tails
//----------------------------------------
void tcpServerZeroTail()
{
    int index;

    for (index = 0; index < TCP_SERVER_MAX_CLIENTS; index++)
        tcpServerClientTails[index] = 0;
}

//----------------------------------------
// Functions for the TCP server client in remote config mode
//----------------------------------------

// Return the available byte count from the active client that is in remote config mode
uint8_t tcpServerDataAvailable()
{
    if (tcpServerInRemoteConfig() == false)
        return 0; // No client in remote config mode

    return (tcpServerClient[tcpServerRemoteClientIndex]->available());
}

// Read data from the TCP client that is in remote config mode
uint8_t tcpServerRead()
{
    if (tcpServerInRemoteConfig() == false)
        return 0; // No client in remote config mode

    return (tcpServerClient[tcpServerRemoteClientIndex]->read());
}

// Write data to the TCP server client
int tcpServerWrite(const uint8_t *buffer, int length)
{
    if (tcpServerInRemoteConfig() == false)
        return 0; // No client in remote config mode

    // Update the data sent flag and timer when data successfully sent
    tcpServerClientDataSent = tcpServerClientDataSent | (1 << tcpServerRemoteClientIndex);
    tcpServerClientTimer[tcpServerRemoteClientIndex] = millis();

    return (tcpServerClient[tcpServerRemoteClientIndex]->write(buffer, length));
}

// Returns true if a remote client is in remote config mode
bool tcpServerInRemoteConfig()
{
    if (tcpServerRemoteClientIndex == TCP_SERVER_NO_CONFIG_CLIENT)
        return false; // No client in remote config mode
    return true;
}

// Remove the TCP Server print endpoint
void tcpServerDisableEndpoint()
{
    tcpServerRemoteClientIndex = TCP_SERVER_NO_CONFIG_CLIENT; // Mark all clients as not in TCP serial echo mode
}

#endif // COMPILE_TCP_SERVER
