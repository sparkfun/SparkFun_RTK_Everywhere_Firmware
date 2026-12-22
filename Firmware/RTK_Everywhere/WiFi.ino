/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
Wifi.ino

  WiFi layer, supports use by ESP-NOW, soft AP and WiFi station
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#ifdef COMPILE_WIFI

//****************************************
// Constants
//****************************************

#define WIFI_DEFAULT_CHANNEL 1

// Web Config WiFi scan running, see wifiWebScanStart(). Set before the scan starts and cleared
// by the main loop after it completes, so the event handler sees it for the scan done event.
static volatile bool wifiWebScanRunning;
#define WIFI_CONNECTION_STABLE_MSEC (15 * MILLISECONDS_IN_A_MINUTE)

static const char *wifiAuthorizationName[] = {
    "Open",
    "WEP",
    "WPA_PSK",
    "WPA2_PSK",
    "WPA_WPA2_PSK", //"ENTERPRISE",
    "WPA2_Enterprise",
    "WPA3_PSK",
    "WPA2_WPA3_PSK",
    "WAPI_PSK",
    "OWE",
    "WPA3_ENT_192",

    // Compatible with ESP32 core v3.2.1, 16 reported, 18 listed here:
    // https://github.com/espressif/esp-idf/blob/master/components/esp_wifi/include/esp_wifi_types_generic.h#L86
    //"WPA3_EXT_PSK",
    //"WPA3_EXT_PSK_MIXED_MODE",
    //"DPP",
    //"WPA3_ENTERPRISE",
    //"WPA2_WPA3_ENTERPRISE",
    //"WPA_ENTERPRISE",
};
static const int wifiAuthorizationNameEntries = sizeof(wifiAuthorizationName) / sizeof(wifiAuthorizationName[0]);

enum WIFI_STATION_STATES
{
    WIFI_STATION_STATE_OFF,
    WIFI_STATION_STATE_WAIT_NO_USERS,
    WIFI_STATION_STATE_RESTART_DELAY,
    WIFI_STATION_STATE_STARTING,
    WIFI_STATION_STATE_CONNECTING,
    WIFI_STATION_STATE_ONLINE,
    WIFI_STATION_STATE_STABLE,
    // The following line must be the last in the list
    WIFI_STATION_STATE_MAX
};
uint8_t wifiStationState;

const char *wifiStationStateName[] = {
    "WIFI_STATION_STATE_OFF",
    "WIFI_STATION_STATE_WAIT_NO_USERS",
    "WIFI_STATION_STATE_RESTART_DELAY",
    "WIFI_STATION_STATE_STARTING",
    "WIFI_STATION_STATE_CONNECTING",
    "WIFI_STATION_STATE_ONLINE",
    "WIFI_STATION_STATE_STABLE",
};
const int wifiStationStateNameEntries = sizeof(wifiStationStateName) / sizeof(wifiStationStateName[0]);

//----------------------------------------------------------------------
// ESP-NOW bringup from example 4_9_ESP_NOW
//   1. Set station mode
//   2. Create nowSerial as new ESP_NOW_Serial_Class
//   3. nowSerial.begin
// ESP-NOW bringup from RTK
//   1. Get WiFi mode
//   2. Set WiFi station mode if necessary
//   3. Get WiFi station protocols
//   4. Set WIFI_PROTOCOL_LR protocol
//   5. Call esp_now_init
//   6. Call esp_wifi_set_promiscuous(true)
//   7. Set promiscuous receive callback [esp_wifi_set_promiscuous_rx_cb(promiscuous_rx_cb)]
//      to get RSSI of action frames
//   8. Assign a channel if necessary, call RTK_WIFI::espNowSetChannel
//   9. Set receive callback [esp_now_register_recv_cb(espNowOnDataReceived)]
//  10. Add peers from settings
//      A. If no peers exist
//          i.   Determine if broadcast peer exists, call esp_now_is_peer_exist
//          ii.  Add broadcast peer if necessary, call espNowAddPeer
//          iii. Set ESP-NOW state, call espNowSetState(ESPNOW_BROADCASTING)
//      B. If peers exist,
//          i.  Set ESP-NOW state, call espNowSetState(ESPNOW_PAIRED)
//          ii. Loop through peers listed in settings, for each
//              a. Determine if peer exists, call esp_now_is_peer_exist
//              b. Add peer if necessary, call espNowAddPeer
//
// In espNowOnDataReceived
//  11. Save ESP-NOW RSSI
//  12. Set espNowLastRssiUpdate = millis()
//  13. If in ESPNOW_PAIRING state
//      A. Validate message CRC
//      B. If valid CRC
//          i.  Save peer MAC address
//          ii. espNowSetState(ESPNOW_MAC_RECEIVED)
//  14. Else if ESPNOW_MAC_RECEIVED state
//      A. If ESP-NOW is corrections source, correctionLastSeen(CORR_ESPNOW)
//          i.  gnss->pushRawData
//  15. Set espNowIncomingRTCM
//
// ESP-NOW shutdown from RTK
//   1. esp_wifi_set_promiscuous(false)
//   2. esp_wifi_set_promiscuous_rx_cb(nullptr)
//   3. esp_now_unregister_recv_cb()
//   4. Remove all peers by calling espNowRemovePeer
//   5. Get WiFi mode
//   6. Set WiFi station mode if necessary
//   7. esp_wifi_get_protocol
//   8. Turn off long range protocol if necessary, call esp_wifi_set_protocol
//   9. Turn off ESP-NOW. call esp_now_deinit
//  10. Set ESP-NOW state, call espNowSetState(ESPNOW_OFF)
//  11. Restart WiFi if necessary
//----------------------------------------------------------------------

//----------------------------------------------------------------------
// Soft AP startup from example 4_11
//  1. Get mode
//  2. Start WiFi event handler
//  3. Set SSID and password, call softApCreate
//  4. Set IP addresses, call softApConfiguration
//  5. esp_wifi_get_protocol
//  6. Set AP protocols, call esp_wifi_set_protocol(b, g, n)
//  7. Set AP mode
//  8. Set host name
//  9. Set mDNS
//
// Soft AP shutdown from example 4_11
//  1. Stop mDNS
//  2. Get mode
//  3. Disable AP mode
//  4. Stop WiFi event handler
//----------------------------------------------------------------------

//----------------------------------------------------------------------
// WiFi station startup from example 4_8
//  1. Get mode
//  2. Start WiFi event handler
//  3. Set WiFi station mode
//  4. Start Wifi scan
//
// In WiFi event handler for scan complete
//  5. Select AP and channel
//  6. Get mode
//  7. Start WiFi station mode
//  8. Set host name
//  9. Disable auto reconnect
// 10. Connect to AP
//
// In WiFi event handler for station connected
// 11. Set stationConnected
//
// In WiFi event handler for GOT_IP or GOT_IP6
// 12. Set stationHasIp
// 13. Save IP address
// 14. Save IP address type
// 15. Display IP address
// 16. Start mDNS
//
// In WiFi event handler for LOST_IP
//  1. Clear stationHasIp
//  2. Display IP address
//
// In WiFi event handler for all other WiFi station events except
// GOT_IP, GOT_IP6 or LOST_IP
//  1. Clear WiFi channel
//  2. Clear stationConnected
//  3. Clear stationHasIp
//  4. For STOP
//      A. Clear timer
//     Else for DISCONNECTED
//      A. Start timer (set to non-zero value)
//
// In wifiUpdate
//  5. When timer fires
//      A. Start scan
//
// WiFi station shutdown from example 4-8
//  1. Get mode
//  2. Exit if WiFi station is not running
//  3. Stop mDNS
//  4. Disconnect from remote AP
//  5. Stop WiFi station mode
//  6. Stop the event handler
//----------------------------------------------------------------------

//----------------------------------------------------------------------
// Combining Soft AP shutdown with WiFi shutdown
//  1. Stop mDNS
//  2. Get mode
//  3. Disconnect from remote AP
//  4. Stop necessary modes (AP and station)
//  5. Stop the event handler
//----------------------------------------------------------------------

//----------------------------------------------------------------------
// Combining soft AP starting with WiFi station starting, do the following
// synchronously:
//  1. Get mode
//  2. Start WiFi event handler
//  3. Set AP SSID and password, call softApCreate
//  4. Set AP IP addresses, call softApConfiguration
//  5. Get the AP protocols, call esp_wifi_get_protocol
//  6. Set AP protocols, call esp_wifi_set_protocol(b, g, n)
//  7. Set the necessary WiFi modes
//  8. Set AP host name
//  9. If starting AP
//          Start mDNS
// 10. If starting WiFi station
//          Start Wifi scan
//
// The rest of the startup is handled asynchronously by the WiFi
// event handler:
//
// For SCAN_COMPLETE
// 11. Select AP and channel
// 12. Set station host name
// 13. Disable auto reconnect
// 14. Connect to AP
//
// For STA_CONNECTED
// 15. Set stationConnected
//
// For GOT_IP or GOT_IP6
// 16. Set stationHasIp
// 17. Save IP address
// 18. Save IP address type
// 19. Display IP address
// 20. If AP mode not running
//      Start mDNS
//
// For LOST_IP
//  1. Clear stationHasIp
//  2. Display IP address
//
// In WiFi event handler for all other WiFi station events except
// STA_GOT_IP, STA_GOT_IP6 or STA_LOST_IP
//  1. If ESP-NOW and soft AP not running
//      Clear WiFi channel
//  2. Clear stationConnected
//  3. Clear stationHasIp
//  4. For STA_STOP
//      A. Clear timer
//     Else for STA_DISCONNECTED
//      A. Start timer (set to non-zero value)
//
// In wifiUpdate
//  5. When timer fires
//      A. Start scan
//----------------------------------------------------------------------

//****************************************
// Constants
//****************************************

// Radio operations
#define WIFI_AP_SET_MODE (1 << 0)
#define WIFI_EN_SET_MODE (1 << 1)
#define WIFI_STA_SET_MODE (1 << 2)
#define WIFI_AP_SET_PROTOCOLS (1 << 3)
#define WIFI_EN_SET_PROTOCOLS (1 << 4)
#define WIFI_STA_SET_PROTOCOLS (1 << 5)
#define WIFI_STA_START_SCAN (1 << 6)
#define WIFI_STA_SELECT_REMOTE_AP (1 << 7)
#define WIFI_AP_SELECT_CHANNEL (1 << 8)
#define WIFI_EN_SELECT_CHANNEL (1 << 9)
#define WIFI_STA_SELECT_CHANNEL (1 << 10)

// Soft AP
#define WIFI_AP_SET_SSID_PASSWORD (1 << 11)
#define WIFI_AP_SET_IP_ADDR (1 << 12)
#define WIFI_AP_SET_HOST_NAME (1 << 13)
#define WIFI_AP_START_DNS_SERVER (1 << 14)
#define WIFI_AP_ONLINE (1 << 15)

// WiFi station
#define WIFI_STA_SET_HOST_NAME (1 << 16)
#define WIFI_STA_DISABLE_AUTO_RECONNECT (1 << 17)
#define WIFI_STA_CONNECT_TO_REMOTE_AP (1 << 18)
#define WIFI_STA_ONLINE (1 << 19)

// ESP-NOW
#define WIFI_EN_SET_CHANNEL (1 << 20)
#define WIFI_EN_SET_PROMISCUOUS_MODE (1 << 21)
#define WIFI_EN_PROMISCUOUS_RX_CALLBACK (1 << 22)
#define WIFI_EN_START_ESP_NOW (1 << 23)
#define WIFI_EN_ESP_NOW_ONLINE (1 << 24)

// WIFI_MAX_START must be the last value in the define list
#define WIFI_MAX_START (1 << 25)

const char *const wifiStartNames[] = {
    "WIFI_AP_SET_MODE",
    "WIFI_EN_SET_MODE",
    "WIFI_STA_SET_MODE",
    "WIFI_AP_SET_PROTOCOLS",
    "WIFI_EN_SET_PROTOCOLS",
    "WIFI_STA_SET_PROTOCOLS",
    "WIFI_STA_START_SCAN",
    "WIFI_STA_SELECT_REMOTE_AP",
    "WIFI_AP_SELECT_CHANNEL",
    "WIFI_EN_SELECT_CHANNEL",
    "WIFI_STA_SELECT_CHANNEL",

    "WIFI_AP_SET_SSID_PASSWORD",
    "WIFI_AP_SET_IP_ADDR",
    "WIFI_AP_SET_HOST_NAME",
    "WIFI_AP_START_DNS_SERVER",
    "WIFI_AP_ONLINE",

    "WIFI_STA_SET_HOST_NAME",
    "WIFI_STA_DISABLE_AUTO_RECONNECT",
    "WIFI_STA_CONNECT_TO_REMOTE_AP",
    "WIFI_STA_ONLINE",

    "WIFI_EN_SET_CHANNEL",
    "WIFI_EN_SET_PROMISCUOUS_MODE",
    "WIFI_EN_PROMISCUOUS_RX_CALLBACK",
    "WIFI_EN_START_ESP_NOW",
    "WIFI_EN_ESP_NOW_ONLINE",
};
const int wifiStartNamesEntries = sizeof(wifiStartNames) / sizeof(wifiStartNames[0]);

#define WIFI_START_ESP_NOW                                                                     \
    (WIFI_EN_SET_MODE | WIFI_EN_SET_PROTOCOLS | WIFI_EN_SELECT_CHANNEL | WIFI_EN_SET_CHANNEL | \
     WIFI_EN_PROMISCUOUS_RX_CALLBACK | WIFI_EN_SET_PROMISCUOUS_MODE | WIFI_EN_START_ESP_NOW | WIFI_EN_ESP_NOW_ONLINE)

#define WIFI_START_SOFT_AP                                                                           \
    (WIFI_AP_SET_MODE | WIFI_AP_SET_PROTOCOLS | WIFI_AP_SELECT_CHANNEL | WIFI_AP_SET_SSID_PASSWORD | \
     WIFI_AP_SET_IP_ADDR | WIFI_AP_SET_HOST_NAME | WIFI_AP_START_DNS_SERVER | WIFI_AP_ONLINE)

#define WIFI_START_STATION                                                                        \
    (WIFI_STA_SET_MODE | WIFI_STA_SET_PROTOCOLS | WIFI_STA_START_SCAN | WIFI_STA_SELECT_CHANNEL | \
     WIFI_STA_SELECT_REMOTE_AP | WIFI_STA_SET_HOST_NAME | WIFI_STA_DISABLE_AUTO_RECONNECT |       \
     WIFI_STA_CONNECT_TO_REMOTE_AP | WIFI_STA_ONLINE)

#define WIFI_STA_RECONNECT                                                                                \
    (WIFI_STA_START_SCAN | WIFI_STA_SELECT_CHANNEL | WIFI_STA_SELECT_REMOTE_AP | WIFI_STA_SET_HOST_NAME | \
     WIFI_STA_DISABLE_AUTO_RECONNECT | WIFI_STA_CONNECT_TO_REMOTE_AP | WIFI_STA_ONLINE)

#define WIFI_SELECT_CHANNEL (WIFI_AP_SELECT_CHANNEL | WIFI_EN_SELECT_CHANNEL | WIFI_STA_SELECT_CHANNEL)

#define WIFI_STA_NO_REMOTE_AP                                                             \
    (WIFI_STA_SELECT_CHANNEL | WIFI_STA_SET_HOST_NAME | WIFI_STA_DISABLE_AUTO_RECONNECT | \
     WIFI_STA_CONNECT_TO_REMOTE_AP | WIFI_STA_ONLINE)

#define WIFI_STA_FAILED_SCAN (WIFI_STA_START_SCAN | WIFI_STA_SELECT_REMOTE_AP | WIFI_STA_NO_REMOTE_AP)

#define WIFI_MAX_TIMEOUT (15 * 60 * 1000) // Timeout in milliseconds
#define WIFI_SCAN_TIMEOUT_MSEC (20 * 1000) // Longest wait for a scan for remote APs
#define WIFI_MIN_TIMEOUT (15 * 1000)      // Timeout in milliseconds

//****************************************
// Locals
//****************************************

// DNS server for Captive Portal
static DNSServer dnsServer;

const char *wifiSoftApName = "Soft AP";
bool wifiSoftApSsidSet;  // Set when the WiFi soft AP SSID string exists
bool wifiStationRestart; // Restart Wifi station
bool wifiStationSsidSet; // Set when one or more SSID strings exist

static struct Settings *wifiPreviousSettings;

//*********************************************************************
// Set WiFi credentials
// Enable TCP connections

#ifdef COMPILE_MENU_WIFI

void menuWiFi()
{
    wifiSettingsClone(); // Create a copy of settings to detect if WiFi settings change

    while (1)
    {
        networkDisplayInterface(NETWORK_WIFI_STATION);

        systemPrintln();
        systemPrintln("Menu: WiFi Networks");

        for (int x = 0; x < MAX_WIFI_NETWORKS; x++)
        {
            systemPrintf("%d) SSID %d: %s\r\n", (x * 2) + 1, x + 1, settings.wifiNetworks[x].ssid);
            systemPrintf("%d) Password %d: %s\r\n", (x * 2) + 2, x + 1, secretMask(settings.wifiNetworks[x].password));
        }

        systemPrintln("p) Show passwords");

        systemPrint("a) Configure device via WiFi Access Point or connect to WiFi: ");
        systemPrintf("%s\r\n", settings.wifiConfigOverAP ? "AP" : "WiFi");

        systemPrint("c) Captive Portal: ");
        systemPrintf("%s\r\n", settings.enableCaptivePortal ? "Enabled" : "Disabled");

        systemPrintf("d) Set default WiFi channel: %d\r\n", wifiChannel);

        systemPrintf("t) Set WiFi timeout: %d mSec\r\n", settings.wifiConnectTimeoutMs);

        systemPrintln("x) Exit");

        byte incoming = getUserInputCharacterNumber();

        if (incoming >= 1 && incoming <= MAX_WIFI_NETWORKS * 2)
        {
            int arraySlot = ((incoming - 1) / 2); // Adjust incoming to array starting at 0

            if (incoming % 2 == 1)
            {
                systemPrintf("Enter SSID network %d: ", arraySlot + 1);
                getUserInputString(settings.wifiNetworks[arraySlot].ssid,
                                   sizeof(settings.wifiNetworks[arraySlot].ssid));
            }
            else
            {
                systemPrintf("Enter Password for %s: ", settings.wifiNetworks[arraySlot].ssid);
                getUserInputString(settings.wifiNetworks[arraySlot].password,
                                   sizeof(settings.wifiNetworks[arraySlot].password));
            }

            // If we are modifying the SSID table, force restart of WiFi
            wifiUpdateSettings();
        }
        else if (incoming == 'p')
        {
            // Print the passwords only when asked, and only over USB serial. The menu shows them masked.
            systemPrintln();
            if (secretsAllowedInMenu() == false)
                secretsNotAllowedMessage();
            else
            {
                for (int x = 0; x < MAX_WIFI_NETWORKS; x++)
                {
                    if (strlen(settings.wifiNetworks[x].ssid))
                        systemPrintf("Network %d: SSID: %s, Password: %s\r\n", x + 1, settings.wifiNetworks[x].ssid,
                                     settings.wifiNetworks[x].password);
                }
            }
        }
        else if (incoming == 'a')
        {
            settings.wifiConfigOverAP ^= 1;
            wifiUpdateSettings();
        }
        else if (incoming == 'c')
        {
            settings.enableCaptivePortal ^= 1;
        }

        // Set the default WiFi channel
        else if (incoming == 'd')
        {
            if (getNewSetting("Enter the default WiFi channel", 1, 14,
                              &settings.wifiChannel) == INPUT_RESPONSE_VALID)
            {
                if (settings.wifiChannel == wifiChannel)
                    systemPrintf("WiFi is already on channel %d.", settings.wifiChannel);
                else
                {
                    if (wifiSoftApRunning || wifiStationRunning)
                        systemPrintf("Restart WiFi to use channel %d.", settings.wifiChannel);
                    else if (wifiEspNowRunning)
                        systemPrintf("Restart ESP-NOW to use channel %d.", settings.wifiChannel);
                    else
                        systemPrintf("Please start ESP-NOW to use channel %d.", settings.wifiChannel);
                }
            }
        }

        // Set the WiFi timeout
        else if (incoming == 't')
        {
            systemPrintf("Enter timeout in mSec: ");
            uint32_t timeout = getUserInputNumber();
            if ((timeout != INPUT_RESPONSE_GETNUMBER_EXIT) && (timeout != INPUT_RESPONSE_GETNUMBER_TIMEOUT))
                settings.wifiConnectTimeoutMs = timeout;
        }

        else if (incoming == 'x')
            break;
        else if (incoming == INPUT_RESPONSE_GETCHARACTERNUMBER_EMPTY)
            break;
        else if (incoming == INPUT_RESPONSE_GETCHARACTERNUMBER_TIMEOUT)
            break;
        else
            printUnknown(incoming);
    }

    // Erase passwords from empty SSID entries
    for (int x = 0; x < MAX_WIFI_NETWORKS; x++)
    {
        if (strlen(settings.wifiNetworks[x].ssid) == 0)
            strcpy(settings.wifiNetworks[x].password, "");
    }

    clearBuffer(); // Empty buffer of any newline chars
}

#endif // COMPILE_MENU_WIFI

//----------------------------------------
// Check the settings and free the settings structure
//----------------------------------------
bool wifiSettingsChangedAndFree()
{
    bool changed;

    changed = false;
    if (wifiPreviousSettings)
    {
        changed = wifiSettingsChanged(wifiPreviousSettings);
        rtkFree(wifiPreviousSettings, "WiFi previous settings");
        wifiPreviousSettings = nullptr;
    }
    return changed;
}

//*********************************************************************
// Check for setting differences
bool wifiSettingsChanged(struct Settings *newSettings)
{
    bool changed;

    // Determine if any of the WiFi station SSID or password changes
    changed =
        (memcmp(newSettings->wifiNetworks[0].ssid, settings.wifiNetworks[0].ssid, SSID_LENGTH) != 0) ||
        (memcmp(newSettings->wifiNetworks[0].password, settings.wifiNetworks[0].password, PASSWORD_LENGTH) != 0) ||
        (memcmp(newSettings->wifiNetworks[1].ssid, settings.wifiNetworks[1].ssid, SSID_LENGTH) != 0) ||
        (memcmp(newSettings->wifiNetworks[1].password, settings.wifiNetworks[1].password, PASSWORD_LENGTH) != 0) ||
        (memcmp(newSettings->wifiNetworks[2].ssid, settings.wifiNetworks[2].ssid, SSID_LENGTH) != 0) ||
        (memcmp(newSettings->wifiNetworks[2].password, settings.wifiNetworks[2].password, PASSWORD_LENGTH) != 0) ||
        (memcmp(newSettings->wifiNetworks[3].ssid, settings.wifiNetworks[3].ssid, SSID_LENGTH) != 0) ||
        (memcmp(newSettings->wifiNetworks[3].password, settings.wifiNetworks[3].password, PASSWORD_LENGTH) != 0);
    return changed;
}

//----------------------------------------
// Allocate the settings structure and clone the settings
//----------------------------------------
void wifiSettingsClone()
{
    wifiPreviousSettings = (struct Settings *)rtkMalloc(sizeof(settings), "WiFi previous settings");
    if (wifiPreviousSettings == nullptr)
        systemPrintln("ERROR: WiFi failed to allocate previous settings!\r\n");
    else
        memcpy(wifiPreviousSettings, &settings, sizeof(settings));
}

//*********************************************************************
// Display the soft AP details
void wifiDisplayNetworkData()
{
    bool hasIP;
    const char *hostName;
    IPAddress ipAddress;
    NetworkInterface *netif;
    const char *status;

    netif = &WiFi.AP;
    ipAddress = WiFi.softAPIP();
    hasIP = ipAddress != "0.0.0.0";
    status = "Off";
    if (netif->started())
    {
        status = "Disconnected";
        if (netif->linkUp())
        {
            status = "Link Up - No IP address";
            if (hasIP)
                status = "Online";
        }
    }
    systemPrintf("%s: %s%s\r\n", wifiSoftApName, status, netif->isDefault() ? ", default" : "");
    systemPrintf("    Channel: %d\r\n", settings.wifiChannel);
    hostName = netif->getHostname();
    if (hostName)
        systemPrintf("    Host Name: %s\r\n", hostName);
    systemPrintf("    MAC Address: %s\r\n", netif->macAddress().c_str());
    if (hasIP)
    {
        systemPrintf("    IPv4 Address: %s (Static)\r\n", ipAddress.toString().c_str());
        systemPrintf("    Subnet Mask: %s\r\n", netif->subnetMask().toString().c_str());
    }
}

//*********************************************************************
// Display the soft AP consumers
void wifiDisplaySoftApStatus()
{
    const char *status;

    // Determine the soft AP status
    status = "Stopping";
    if (wifiSoftApOnline)
        status = "Online";
    else if (wifiSoftApRunning)
        status = "Starting";

    // Print the network interface status
    systemPrintf("    %-10s %s", wifiSoftApName, status);

    // Display the consumers
    networkSoftApConsumerPrint(", ");
    systemPrintln();
}

//*********************************************************************
// Display the WiFi state
void wifiDisplayState()
{
    systemPrintf("WiFi: %s\r\n", networkInterfaceHasInternet(NETWORK_WIFI_STATION) ? "Online" : "Offline");
    systemPrintf("    MAC Address: %02X:%02X:%02X:%02X:%02X:%02X\r\n", wifiMACAddress[0], wifiMACAddress[1],
                 wifiMACAddress[2], wifiMACAddress[3], wifiMACAddress[4], wifiMACAddress[5]);
    if (networkInterfaceHasInternet(NETWORK_WIFI_STATION))
    {
        // Get the DNS addresses
        IPAddress dns1 = WiFi.STA.dnsIP(0);
        IPAddress dns2 = WiFi.STA.dnsIP(1);
        IPAddress dns3 = WiFi.STA.dnsIP(2);

        // Get the WiFi status
        wl_status_t wifiStatus = WiFi.status();

        const char *wifiStatusString = wifiPrintState(wifiStatus);

        // Display the WiFi state
        systemPrintf("    SSID: %s\r\n", WiFi.STA.SSID());
        systemPrintf("    IP Address: %s\r\n", WiFi.STA.localIP().toString().c_str());
        systemPrintf("    Subnet Mask: %s\r\n", WiFi.STA.subnetMask().toString().c_str());
        systemPrintf("    Gateway Address: %s\r\n", WiFi.STA.gatewayIP().toString().c_str());
        if ((uint32_t)dns3)
            systemPrintf("    DNS Address: %s, %s, %s\r\n", dns1.toString().c_str(), dns2.toString().c_str(),
                         dns3.toString().c_str());
        else if ((uint32_t)dns3)
            systemPrintf("    DNS Address: %s, %s\r\n", dns1.toString().c_str(), dns2.toString().c_str());
        else
            systemPrintf("    DNS Address: %s\r\n", dns1.toString().c_str());
        systemPrintf("    WiFi Strength: %d dBm\r\n", WiFi.RSSI());
        systemPrintf("    WiFi Status: %d (%s)\r\n", wifiStatus, wifiStatusString);
    }
}

//*********************************************************************
// Determine the station request for an ESP-NOW or soft AP change: keep the station only while it is
// online or still starting. A station that failed to start (no remote AP found, no IP address) is
// started again by wifiStationUpdate() after its retry delay, not by an ESP-NOW or soft AP change.
// Outputs:
//   Returns true when the station should stay enabled
bool wifiStationKeep()
{
    return wifiStationRunning && (wifi.stationOnline() || wifi.startPending());
}

//*********************************************************************
// Stop ESP-NOW
// Inputs:
//   fileName: Name of file calling the enable routine
//   lineNumber: Line number in the file calling the enable routine
// Outputs:
//   Returns true if successful and false upon failure
bool wifiEspNowOff(const char *fileName, uint32_t lineNumber)
{
    // Display the call
    if (settings.debugEspNow || settings.debugWifiState)
        systemPrintf("wifiEspNowOff called in %s at line %d\r\n", fileName, lineNumber);

    // Turn off ESP-NOW when enabled
    if (wifiEspNowRunning)
        return wifi.enable(false, wifiSoftApRunning, wifiStationKeep(), __FILE__, __LINE__);
    return true;
}

//*********************************************************************
// Start ESP-NOW
// Inputs:
//   fileName: Name of file calling the enable routine
//   lineNumber: Line number in the file calling the enable routine
// Outputs:
//   Returns true if successful and false upon failure
bool wifiEspNowOn(const char *fileName, uint32_t lineNumber)
{
    // Display the call
    if (settings.debugEspNow || settings.debugWifiState)
        systemPrintf("wifiEspNowOn called in %s at line %d\r\n", fileName, lineNumber);

    // Turn on ESP-NOW when it is enabled
    if (settings.enableEspNow && !wifiEspNowRunning)
        return wifi.enable(true, wifiSoftApRunning, wifiStationKeep(), __FILE__, __LINE__);
    return settings.enableEspNow;
}

//*********************************************************************
// Counts the number of entered SSIDs
int wifiNetworkCount()
{
    // Count SSIDs
    int networkCount = 0;
    for (int x = 0; x < MAX_WIFI_NETWORKS; x++)
    {
        if (strlen(settings.wifiNetworks[x].ssid) > 0)
            networkCount++;
    }
    return networkCount;
}

//*********************************************************************
// Given a status, return the associated state or error
const char *wifiPrintState(wl_status_t wifiStatus)
{
    switch (wifiStatus)
    {
    case WL_NO_SHIELD: // 255
        return ("WL_NO_SHIELD");
    case WL_STOPPED: // 254
        return ("WL_STOPPED");
    case WL_IDLE_STATUS: // 0
        return ("WL_IDLE_STATUS");
    case WL_NO_SSID_AVAIL: // 1
        return ("WL_NO_SSID_AVAIL");
    case WL_SCAN_COMPLETED: // 2
        return ("WL_SCAN_COMPLETED");
    case WL_CONNECTED: // 3
        return ("WL_CONNECTED");
    case WL_CONNECT_FAILED: // 4
        return ("WL_CONNECT_FAILED");
    case WL_CONNECTION_LOST: // 5
        return ("WL_CONNECTION_LOST");
    case WL_DISCONNECTED: // 6
        return ("WL_DISCONNECTED");
    }
    return ("WiFi Status Unknown");
}

//*********************************************************************
// Callback for all WiFi RX Packets
// Get RSSI of all incoming management packets: https://esp32.com/viewtopic.php?t=13889
void wifiPromiscuousRxHandler(void *buf, wifi_promiscuous_pkt_type_t type)
{
    const wifi_promiscuous_pkt_t *ppkt; // Defined in esp_wifi_types_native.h

    // All espNow traffic uses action frames which are a subtype of the
    // mgmnt frames so filter out everything else.
    if (type != WIFI_PKT_MGMT)
        return;

    ppkt = (wifi_promiscuous_pkt_t *)buf;
    packetRSSI = ppkt->rx_ctrl.rssi;
}

//*********************************************************************
// Get the broadcast IP address being used for the software access point (AP)
// Outputs:
//   Returns an IPAddress object containing the IP address used by the
//   soft AP
IPAddress wifiSoftApGetBroadcastIpAddress()
{
    return wifi.softApOnline() ? WiFi.AP.broadcastIP() : IPAddress((uint32_t)0);
}

//*********************************************************************
// Get the IP address being used for the software access point (AP)
// Outputs:
//   Returns an IPAddress object containing the IP address used by the
//   soft AP
IPAddress wifiSoftApGetIpAddress()
{
    return wifi.softApOnline() ? WiFi.AP.localIP() : IPAddress((uint32_t)0);
}

//*********************************************************************
// Get the WiFi soft AP SSID
// Outputs:
//   Returns a zero terminated string containing the SSID begin broadcast
//   for the WiFi soft AP.  The return value of an empty string occurs
//   when the soft AP is not online.
const char *wifiSoftApGetSsid()
{
    const char *ssid;

    ssid = wifi.softApOnline() ? wifi._apSsid : "";
    return ssid;
}

//*********************************************************************
// Turn off WiFi soft AP mode
// Inputs:
//   fileName: Name of file calling the enable routine
//   lineNumber: Line number in the file calling the enable routine
// Outputs:
//   Returns the status of WiFi soft AP stop
bool wifiSoftApOff(const char *fileName, uint32_t lineNumber)
{
    // Disable mDNS
    networkMulticastDNSUpdate(false);

    // Display the call
    if (settings.debugWifiState)
        systemPrintf("wifiSoftApOff called in %s at line %d\r\n", fileName, lineNumber);

    return wifi.enable(wifiEspNowRunning, false, wifiStationKeep(), __FILE__, __LINE__);
}

//*********************************************************************
// Turn on WiFi soft AP mode
// Inputs:
//   fileName: Name of file calling the enable routine
//   lineNumber: Line number in the file calling the enable routine
// Outputs:
//   Returns the status of WiFi soft AP start
bool wifiSoftApOn(const char *fileName, uint32_t lineNumber)
{
    bool status;

    // Display the call
    if (settings.debugWifiState)
        systemPrintf("wifiSoftApOn called in %s at line %d\r\n", fileName, lineNumber);

    // Select the AP name and password
    if (otaLocalApActive)
    {
        // Local firmware update: full SSID (serial number included) and WPA2 password (OTA_Local.ino)
        wifiSoftApSsid = otaLocalApSsid;
        wifiSoftApPassword = otaLocalApPassword;
    }
    else
    {
        if (inWebConfigMode())
            wifiSoftApSsid = "RTK Config";
        else
            wifiSoftApSsid = "RTK";
        wifiSoftApPassword = nullptr; // Open network
    }

    status = wifi.enable(settings.enableEspNow, true, wifiStationKeep(), __FILE__, __LINE__);

    // Enable mDNS
    networkMulticastDNSUpdate(wifiSoftApOnline);
    return status;
}

//*********************************************************************
// Display additional Wifi data
void wifiStationDisplayData()
{
    // Display additional WiFi data
    if (WiFi.STA.linkUp())
    {
        String ssid = WiFi.STA.SSID();
        int32_t channel = WiFi.channel();
        int8_t rssi = WiFi.STA.RSSI();
        systemPrintf("    SSID: %s\r\n", ssid.c_str());
        systemPrintf("    Channel: %d\r\n", channel);
        systemPrintf("    RSSI: %4d\r\n", rssi);
    }
}

//*********************************************************************
// Determine if WiFi should be running
bool wifiStationEnabled(const char **reason)
{
    bool enabled = false;
    static char *reasonBuffer;

    do
    {
        // Verify that there is at least one consumer
        if (networkConsumerCount(NETWORK_WIFI_STATION) == 0)
        {
            *reason = ", No consumers";
            break;
        }

        // Verify that at least one SSID value is set
        if (wifiStationSsidSet == false)
        {
            *reason = ", SSID not available";
            break;
        }

        // Determine if WiFi is begin restarted
        if (wifiStationRestart)
        {
            wifiStationRestart = false;
            *reason = ", restart requested";
            break;
        }

        // Determine if WiFi should be running (is the highest priority)
        if (networkInterfaceRunning(NETWORK_WIFI_STATION) == false)
        {
            // Another network has higher priority
            // Allocate the reason buffer once
            if (reasonBuffer == nullptr)
                reasonBuffer = (char *)rtkMalloc(64, "WiFi reasonBuffer");

            // Build the reason
            if (reasonBuffer)
            {
                sprintf(reasonBuffer, ", is lower priority than %s", networkGetCurrentInterfaceName());
                *reason = reasonBuffer;
            }

            // Allocation failed
            else
                *reason = ", is lower priority";
            break;
        }

        // WiFi should start and continue running
        enabled = true;
        *reason = "";
    } while (0);
    return enabled;
}

//*********************************************************************
// Get the state name for WiFi station
const char *wifiStationGetStateName(uint8_t state)
{
    if (state < wifiStationStateNameEntries)
        return wifiStationStateName[state];
    return "Unknown WiFi Station state";
}

//*********************************************************************
// Determine if the WiFi station is trying to connect: running, without internet access yet, and not
// waiting between attempts. The display animates the WiFi icon while this is true.
bool wifiStationConnecting()
{
    return wifiStationRunning && (wifiStationState >= WIFI_STATION_STATE_STARTING) &&
           (networkInterfaceHasInternet(NETWORK_WIFI_STATION) == false);
}

//*********************************************************************
// Determine if at least one set of remote access point credentials
// (SSID, password) are available
bool wifiStationIsSsidSet()
{
    return wifiStationSsidSet;
}

//*********************************************************************
// Stop the WiFi station
// Inputs:
//   fileName: Name of file calling the enable routine
//   lineNumber: Line number in the file calling the enable routine
// Outputs:
//   Returns true if successful and false upon failure
bool wifiStationOff(const char *fileName, uint32_t lineNumber)
{
    // Display the call
    if (settings.debugWifiState)
        systemPrintf("wifiStationOff called in %s at line %d\r\n", fileName, lineNumber);

    return wifi.enable(wifiEspNowRunning, wifiSoftApRunning, false, __FILE__, __LINE__);
}

//*********************************************************************
// Start the WiFi station
// Inputs:
//   fileName: Name of file calling the enable routine
//   lineNumber: Line number in the file calling the enable routine
// Outputs:
//   Returns true if successful and false upon failure
bool wifiStationOn(const char *fileName, uint32_t lineNumber)
{
    // Display the call
    if (settings.debugWifiState)
        systemPrintf("wifiStationOn called in %s at line %d\r\n", fileName, lineNumber);

    return wifi.enable(wifiEspNowRunning, wifiSoftApRunning, true, __FILE__, __LINE__);
}

//*********************************************************************
// Set the WiFi station state
void wifiStationSetState(uint8_t newState)
{
    // Display the state transition
    if (settings.debugWifiState)
    {
        const char *asterisk;
        const char *stateNew;
        const char *stateOld;
        const char *transition;

        // Get the current state name
        stateOld = wifiStationGetStateName(wifiStationState);

        // Check for a transition
        if (newState != wifiStationState)
        {
            asterisk = "";
            transition = " --> ";
            stateNew = wifiStationGetStateName(newState);
        }
        else
        {
            // No transition
            asterisk = "*";
            transition = "";
            stateNew = "";
        }

        // Display the state transition
        systemPrintf("%s%s%s%s\r\n", asterisk, stateOld, transition, stateNew);
    }

    // Set the new state
    wifiStationState = newState;
}

//*********************************************************************
// Continue a WiFi start that is waiting for its scan or IP address. Starts nothing new, so it is
// also called while the menus are open, where networkUpdate() isn't.
void wifiStartUpdate()
{
    wifi.update();
}

//*********************************************************************
// Update the WiFi station state
void wifiStationUpdate()
{
    static int connectionAttempts;
    bool enabled;
    bool online;
    const char *reason;
    static uint32_t startTimeout;
    static uint32_t timer;
    int users;

    /*
            WiFi Station States:

                         WIFI_STATION_STATE_OFF <--------------+<---.
                                   |                           ^    |
                                   | enabled                   |    |
                                   |                           |    |
                                   V                  !enabled |    |
               .--> WIFI_STATION_STATE_RESTART_DELAY ----------'    |
               |                   |                                |
               |                   | Timeout                        |
               |                   | Complete                       |
               |                   V                  !enabled      |
               |      WIFI_STATION_STATE_STARTING -------------.    |
               |                   |                           |    |
               |                   | WiFi connected            |    |
               |                   V                  !enabled |    |
               |       WIFI_STATION_STATE_ONLINE ------------->+    |
               |                   |                           ^    |
               |                   | Long delay                |    |
               |                   V                           |    |
               |       WIFI_STATION_STATE_STABLE               |    |
               |                   |                           |    |
               |                   | !enabled                  |    |
               |                   V                           |    |
               | Display           +<--------------------------'    |
               | delay             |                                |
               |                   V                                |
               |    WIFI_STATION_STATE_WAIT_NO_USERS                |
               |                   |                                |
               |                   | No Users                       |
               |      enabled      V                 !enabled       |
               '-------------------+--------------------------------'

        Network Loss Handling:

                     ARDUINO_EVENT_WIFI_STA_LOST_IP
                                   |
                                   |
                                   V
                    networkInterfaceEventInternetLost
                                   |
                                   | Set internet lost event flag
                                   V
                             networkUpdate
                                   |
                                   | Clear internet lost event flag
                                   V
                                   +<------- Fake connection loss
                                   |
                                   V
                  networkInterfaceInternetConnectionLost
                                   |
                                   | Notify Interface of connection loss
                                   V
                  .----------------+----------------.
                  |                                 |
                  |                                 |
                  V                                 V
        networkInterfaceRunning          Interface stop sequence
         in wifiStationEnabled

    */

    // Continue a WiFi start that is waiting for its scan or IP address
    wifiStartUpdate();

    // Determine if WiFi station should start or stop
    enabled = wifiStationEnabled(&reason);
    online = wifiStationOnline;
    if ((enabled == false) && (wifiStationState >= WIFI_STATION_STATE_STARTING))
    {
        // Display the reason why WiFi is disabled
        if (settings.debugWifiState)
            systemPrintf("WiFi Station %s\r\n", reason);

        // Notify the consumers that WiFi is shutting down
        if (online)
        {
            // Notify the consumers that the network connection is broken
            networkConsumerReconnect(NETWORK_WIFI_STATION);

            // Tell the network layer that the network is offline
            // This prevents network consumers from reconnecting to this network
            networkInterfaceInternetConnectionLost(NETWORK_WIFI_STATION);

            // WiFi station is no longer online
            wifi.clearStarted(WIFI_STA_ONLINE);
            wifiStationOnline = false;
        }
        wifiStationSetState(WIFI_STATION_STATE_WAIT_NO_USERS);
    }

    // Update the WiFi station state
    switch (wifiStationState)
    {
    // Wait for WiFi station users to release resources before shutting
    // down WiFi station
    case WIFI_STATION_STATE_WAIT_NO_USERS:
        users = networkUserCount(NETWORK_WIFI_STATION);

        // When Web Config is running, if STA needs to restart because the settings have been changed by the user,
        // the user WEB_CONFIG will erroneously be seen as a network user. Proceed with STA restart.
        if (wifiSoftApRunning == true && users == 1)
        {
            users = 0;
        }

        if (users)
        {
            static uint32_t lastMsec;

            // Display the network users
            uint32_t currentMsec = millis();
            if (settings.debugWifiState && ((currentMsec - lastMsec) > (2 * 1000)))
            {
                lastMsec = currentMsec;
                systemPrintf("%s: Waiting for WiFi users to shutdown\r\n",
                             networkInterfaceTable[NETWORK_WIFI_STATION].name);
                networkUserDisplay(NETWORK_WIFI_STATION);
            }
        }

        // No more network users
        else
        {
            // Display the major state transition
            if (wifiStationRunning)
            {
                if (settings.debugWifiState)
                    systemPrintf("--------------- %s Stopping ---------------\r\n",
                                 networkInterfaceTable[NETWORK_WIFI_STATION].name);
                wifiStationOff(__FILE__, __LINE__);
            }

            // Stop WiFi station if necessary
            if (enabled == false)
                // Reset the start timeout
                wifiStationSetState(WIFI_STATION_STATE_OFF);

            // Restart WiFi after delay
            else
            {
                // Display the restart delay and then start WiFi station
                if (startTimeout && settings.debugWifiState)
                {
                    // Display the delay
                    systemPrintf("WiFi: Delaying %s before restarting WiFi\r\n", printMinuteSecondFromMilliseconds(startTimeout));
                }
                timer = millis();
                wifiStationSetState(WIFI_STATION_STATE_RESTART_DELAY);
            }
        }
        break;

    // There are no WiFi station consumers
    case WIFI_STATION_STATE_OFF:
        // Check for disabled
        if (!enabled)
            break;

        // Reset the restart timeout when off
        if (wifiStationState == WIFI_STATION_STATE_OFF)
        {
            connectionAttempts = 0;
            timer = millis();
            startTimeout = 0;
        }

        // Wait for the delay to complete
        wifiStationSetState(WIFI_STATION_STATE_RESTART_DELAY);

        //          |
        //          | Fall through
        //          V

    // Perform the restart delay
    case WIFI_STATION_STATE_RESTART_DELAY:
        // Stop WiFi station if necessary
        if (enabled == false)
        {
            wifiStationSetState(WIFI_STATION_STATE_OFF);
            break;
        }

        // Delay before starting WiFi
        if ((millis() - timer) < startTimeout)
            break;

        // Display the major state transition
        if (settings.debugWifiState)
            systemPrintf("--------------- %s Starting ---------------\r\n",
                         networkInterfaceTable[NETWORK_WIFI_STATION].name);

        // Timeout complete
        wifiStationSetState(WIFI_STATION_STATE_STARTING);

        //          |
        //          | Fall through
        //          V

    // At least one consumer is requesting a network
    case WIFI_STATION_STATE_STARTING:
        // Increase the timeout
        startTimeout <<= 1;
        if (!startTimeout)
            startTimeout = WIFI_MIN_TIMEOUT;
        else if (startTimeout > WIFI_MAX_TIMEOUT)
            startTimeout = WIFI_MAX_TIMEOUT;

        // Account for this connection attempt
        connectionAttempts++;

        // Attempt to start WiFi station. The scan and the wait for an IP address run in the background,
        // so the start completes in the connecting state.
        wifiStationOn(__FILE__, __LINE__);
        wifiStationSetState(WIFI_STATION_STATE_CONNECTING);

        //          |
        //          | Fall through
        //          V

    // Wait for the scan, the connection and the IP address, which run in the background
    case WIFI_STATION_STATE_CONNECTING:
        if (wifi.stationOnline())
        {
            if (settings.debugWifiState)
                systemPrintf("WiFi: WiFi station successfully started\r\n");
            timer = millis();
            wifiStationSetState(WIFI_STATION_STATE_ONLINE);
        }
        else if (wifi.startPending() == false)
        {
            // Failed to connect to a remote AP
            if (settings.debugWifiState)
                systemPrintf("WiFi: WiFi station failed to start!\r\n");
            systemPrintf("WiFi Retry in %s\r\n", printMinuteSecondFromMilliseconds(startTimeout));

            // Start the next network interface if necessary
            if (connectionAttempts >= 2)
                networkStartNextInterface(NETWORK_WIFI_STATION);

            // Perform the restart delay
            timer = millis();
            wifiStationSetState(WIFI_STATION_STATE_RESTART_DELAY);
        }
        break;

    // WiFi station consumers have internet access
    case WIFI_STATION_STATE_ONLINE:
        // Wait until the WiFi link is stable
        if ((millis() - timer) >= WIFI_CONNECTION_STABLE_MSEC)
        {
            // Reset restart timeout and the connection attempts
            connectionAttempts = 0;
            startTimeout = 0;
            wifiStationSetState(WIFI_STATION_STATE_STABLE);
        }

        // If WiFi connection is lost while online, restart
        if (networkInterfaceHasInternet(NETWORK_WIFI_STATION) == false)
        {
            if (settings.debugWifiState || settings.debugNetworkLayer)
            {
                // Display the delay
                systemPrintf("WiFi: WiFi station lost internet connection while online, restarting in %s\r\n",
                             printMinuteSecondFromMilliseconds(startTimeout));
            }

            timer = millis();
            wifiStationSetState(WIFI_STATION_STATE_WAIT_NO_USERS); // Force reset of state machine
        }

        break;

    // WiFi station consumers have internet access
    case WIFI_STATION_STATE_STABLE:

        // If WiFi connection is lost while online, restart
        if (networkInterfaceHasInternet(NETWORK_WIFI_STATION) == false)
        {
            if (settings.debugWifiState || settings.debugNetworkLayer)
            {
                // Display the delay
                systemPrintf("WiFi: WiFi station lost internet connection while stable, restarting in %s\r\n",
                             printMinuteSecondFromMilliseconds(startTimeout));
            }

            timer = millis();
            wifiStationSetState(WIFI_STATION_STATE_WAIT_NO_USERS); // Force reset of state machine
        }

        if (settings.wifiConfigOverAP == true)
        {
            // If WiFi Station is in a run state, but the webserver is running in AP mode then AP shows as 1 consumer
            // If additional consumers are detected (ie, OTA) then restart the state machine so that we can start in STA
            // mode
            if (webServerIsRunning() == true && networkConsumerCount(NETWORK_WIFI_STATION) > 1)
            {
                if (settings.debugWifiState || settings.debugNetworkLayer)
                    systemPrintf("WiFi: Resetting WiFi state machine due to Web Config AP mode with >1 consumers\r\n");

                timer = millis();
                wifiStationSetState(WIFI_STATION_STATE_WAIT_NO_USERS); // Force reset of state machine
            }
        }

        break;
    }

    // Periodically display the WiFi state
    if (PERIODIC_DISPLAY(PD_WIFI_STATE) && !inMainMenu)
    {
        systemPrintf("WiFi station state: %s%s", wifiStationStateName[wifiStationState], reason);

        if (wifiStationState == WIFI_STATION_STATE_RESTART_DELAY)
        {
            // Display the delay
            systemPrintf(" - WiFi Restart in %s", printMinuteSecondFromMilliseconds(startTimeout - (millis() - timer)));
        }

        systemPrintln();

        PERIODIC_CLEAR(PD_WIFI_STATE);
    }
}

//*********************************************************************
// Stop WiFi and release all resources
void wifiStopAll()
{
    // Stop the web server
    webServerStop();

    // Stop the Wifi layer
    wifi.enable(false, false, false, __FILE__, __LINE__);

    // Take the network offline
    networkInterfaceEventInternetLost(NETWORK_WIFI_STATION, __FILE__, __LINE__);

    // Display the heap state
    reportHeapNow(settings.debugWifiState);
}

//*********************************************************************
// Determine if any of the WiFi station SSID values are set
void wifiUpdateSettings()
{
    bool ssidSet;

    // Verify that at least one SSID is set
    ssidSet = false;
    for (int index = 0; index < MAX_WIFI_NETWORKS; index++)
        if (strlen(settings.wifiNetworks[index].ssid))
        {
            ssidSet = true;
            break;
        }

    // Remember the change in SSID values
    wifiStationSsidSet = ssidSet;

    // If there are consumers, and WiFi currently is not connected, then allow restart
    if ((networkConsumerCount(NETWORK_WIFI_STATION) > 0) &&
        (networkInterfaceHasInternet(NETWORK_WIFI_STATION) == false))
    {
        if (settings.debugWifiState)
            systemPrintln("Restarting WiFi because there are consumers and settings have changed");
        wifiStationRestart = ssidSet;
    }

    // If we are connected over WiFi, and settings change, restart connection
    bool wifiChanged =
        wifiSettingsChangedAndFree(); // Check to see if WiFi settings have been changed, then clear memory
    if (wifiChanged == true && networkInterfaceHasInternet(NETWORK_WIFI_STATION) == true)
    {
        // Restart network
        if (settings.debugWifiState)
            systemPrintln("Restarting WiFi because settings have changed");
        wifiStationRestart = ssidSet;
    }

    // Determine if the WiFi soft AP SSID string is present
    wifiSoftApSsidSet = (wifiSoftApSsid && strlen(wifiSoftApSsid));
}

//*********************************************************************
// Determine if any of the WiFi station SSID values are set
bool wifiAfterCommand(const char *settingName, void *settingData, int settingType)
{
    wifiUpdateSettings();
    return true;
}

//*********************************************************************
// Verify the WiFi tables
void wifiVerifyTables()
{
    // Verify the RTK_WIFI tables
    wifi.verifyTables();

    // Verify the WiFi station state name table
    if (WIFI_STATION_STATE_MAX != wifiStationStateNameEntries)
    {
        systemPrintf("ERROR: Fix wifiStationStateName list to match WIFI_STATION_STATES!\r\n");
        reportFatalError("Fix wifiStationStateName list to match WIFI_STATION_STATES!");
    }
}

//*********************************************************************
// Constructor
// Inputs:
//   verbose: Set to true to display additional WiFi debug data
// For AP on RTK Firmware, we set the Gateway to 192.168.4.1, not 0.0.0.0. Let's do the same here.
RTK_WIFI::RTK_WIFI(bool verbose)
    : _apCount{0}, _apDnsAddress{IPAddress((uint32_t)0)}, _apFirstDhcpAddress{IPAddress("192.168.4.32")},
      _apGatewayAddress{IPAddress("192.168.4.1")}, _apIpAddress{IPAddress("192.168.4.1")},
      _apMacAddress{0, 0, 0, 0, 0, 0}, _apSubnetMask{IPAddress("255.255.255.0")},
      _scanRunning{false}, _scanStartMsec{0}, _startPending{false}, _updating{false}, _staConnectMsec{0}, _staIpAddress{IPAddress((uint32_t)0)}, _staIpType{0}, _staMacAddress{0, 0, 0, 0, 0, 0},
      _staRemoteApSsid{nullptr}, _staRemoteApPassword{nullptr}, _started{false},
      _usingDefaultChannel{true}, _verbose{verbose}
{
    wifiChannel = 0;
    wifiEspNowOnline = false;
    wifiEspNowRunning = false;
    wifiSoftApOnline = false;
    wifiSoftApRunning = false;
    wifiStationOnline = false;
    wifiStationRunning = false;

    // Allocate the WiFi soft AP SSID
    _apSsid = (char *)rtkMalloc(SSID_LENGTH, "SSID string (_apSsid)");
    if (_apSsid)
        _apSsid[0] = 0;
}

//*********************************************************************
// Clear some of the started components
// Inputs:
//   components: Bitmask of components to clear
// Outputs:
//   Returns the bitmask of started components
WIFI_ACTION_t RTK_WIFI::clearStarted(WIFI_ACTION_t components)
{
    _started = _started & ~components;
    return _started;
}

//*********************************************************************
// Attempts a connection to all provided SSIDs
bool RTK_WIFI::connect(unsigned long timeout, bool startAP)
{
    bool started;

    // Display warning
    log_w("WiFi: Not using timeout parameter for connect!\r\n");

    // Enable WiFi station if necessary
    if (wifiStationRunning == false)
        started = enable(wifiEspNowRunning, wifiSoftApRunning, true, __FILE__, __LINE__);
    else if (startAP && !wifiSoftApRunning)
        started = enable(wifiEspNowRunning, true, wifiStationRunning, __FILE__, __LINE__);

    // Determine the WiFi station status
    if (started)
    {
        wl_status_t wifiStatus = WiFi.STA.status();
        started = (wifiStatus == WL_CONNECTED);
        if (wifiStatus == WL_DISCONNECTED)
            systemPrint("No friendly WiFi networks detected.\r\n");
        else if (wifiStatus != WL_CONNECTED)
            systemPrintf("WiFi failed to connect: error #%d - %s\r\n", wifiStatus, wifiPrintState(wifiStatus));
    }
    return started;
}

//*********************************************************************
// Display components begin started or stopped
// Inputs:
//   text: Text describing the component list
//   components: A bit mask of the components
void RTK_WIFI::displayComponents(const char *text, WIFI_ACTION_t components)
{
    WIFI_ACTION_t mask;

    systemPrintf("%s: 0x%08x\r\n", text, components);
    for (int index = wifiStartNamesEntries - 1; index >= 0; index--)
    {
        mask = 1 << index;
        if (components & mask)
            systemPrintf("    0x%08lx: %s\r\n", mask, wifiStartNames[index]);
    }
}

//*********************************************************************
// Enable or disable the WiFi modes
// Inputs:
//   enableESPNow: Enable ESP-NOW mode
//   enableSoftAP: Enable soft AP mode
//   enableStation: Enable station mode
//   fileName: Name of file calling the enable routine
//   lineNumber: Line number in the file calling the enable routine
// Outputs:
//   Returns true if the modes were successfully configured
bool RTK_WIFI::enable(bool enableESPNow, bool enableSoftAP, bool enableStation, const char *fileName, int lineNumber)
{
    int authIndex;
    bool startOrStopSomething;
    WIFI_ACTION_t starting;
    bool status;
    WIFI_ACTION_t stopping;

    // Turn on WiFi debugging if necessary
    if (_verbose)
    {
        settings.debugEspNow = true;
        settings.debugWifiState = true;
    }

    // Determine the next actions
    starting = 0;
    stopping = 0;

    // Display the parameters
    if (settings.debugWifiState && _verbose)
    {
        systemPrintf("WiFi: RTK_WIFI::enable called from %s line %d\r\n", fileName, lineNumber);
        systemPrintf("enableESPNow: %s\r\n", enableESPNow ? "true" : "false");
        systemPrintf("enableSoftAP: %s\r\n", enableSoftAP ? "true" : "false");
        systemPrintf("enableStation: %s\r\n", enableStation ? "true" : "false");
    }

    // Update the ESP-NOW state
    if (enableESPNow)
    {
        starting |= WIFI_START_ESP_NOW;
        wifiEspNowRunning = true;
    }
    else
    {
        stopping |= WIFI_START_ESP_NOW;
        wifiEspNowRunning = false;
    }

    // Update the soft AP state
    if (enableSoftAP)
    {
        // Verify that the SSID is set
        if (wifiSoftApSsidSet)
        {
            // Allocate the soft AP SSID
            if (!_apSsid)
            {
                _apSsid = (char *)rtkMalloc(SSID_LENGTH + 1 + 4 + 1, "SSID string (_apSsid)");
                if (_apSsid)
                    _apSsid[0] = 0;
                else
                    systemPrintf("ERROR: Failed to allocate buffer for AP SSID\r\n");
            }
            if (_apSsid)
            {
                starting |= WIFI_START_SOFT_AP;
                wifiSoftApRunning = true;
            }
        }
        else
            systemPrintf("ERROR: AP SSID or password is missing\r\n");
    }
    else
    {
        stopping |= WIFI_START_SOFT_AP;
        wifiSoftApRunning = false;
    }

    // Update the station state
    if (enableStation)
    {
        // Verify that at least one SSID is set
        if (wifiStationSsidSet == false)
        {
            systemPrintf("ERROR: No valid SSID in settings to start WiFi station\r\n");
            displayNoSSIDs(2000);
        }
        else
        {
            // Start the WiFi station
            starting |= WIFI_START_STATION;
            wifiStationRunning = true;
        }
    }
    else
    {
        // Stop the WiFi station
        stopping |= WIFI_START_STATION;
        wifiStationRunning = false;
    }

    // A station start is waiting for its scan or IP address. Leave any other change that keeps the
    // station to that start: update() applies the requested state on its next call. Changing the
    // WiFi mode, protocols or channel now would end the scan or the connection attempt.
    if (_startPending && !_updating && enableStation && wifiStationRunning)
    {
        if (settings.debugWifiState && _verbose)
            systemPrintf("WiFi: RTK_WIFI::enable deferred to the pending station start\r\n");
        return true;
    }

    // Stop and start the WiFi components
    startOrStopSomething = (stopping & _started) | (starting & ~_started);
    if (startOrStopSomething)
        status = stopStart(stopping, starting);
    else
        // Nothing to do, verify the required devices are online
        status = (enableESPNow == ((_started & WIFI_EN_ESP_NOW_ONLINE) != 0)) &&
                 (enableSoftAP == ((_started & WIFI_AP_ONLINE) != 0)) &&
                 (enableStation == ((_started & WIFI_STA_ONLINE) != 0));

    // Display the final status
    if (settings.debugWifiState && _verbose)
        systemPrintf("WiFi: RTK_WIFI::enable returning %s\r\n", status ? "true" : "false");
    return status;
}

//*********************************************************************
// Get the ESP-NOW status
// Outputs:
//   Returns true when ESP-NOW is online and ready for use
bool RTK_WIFI::espNowOnline()
{
    return (_started & WIFI_EN_ESP_NOW_ONLINE) ? true : false;
}

//*********************************************************************
// Handle the WiFi event
void RTK_WIFI::eventHandler(arduino_event_id_t event, arduino_event_info_t info)
{
    bool success;

    if (settings.debugWifiState)
        systemPrintf("event: %d (%s)\r\n", event, Network.eventName(event));

    // Handle the event
    switch (event)
    {

        //------------------------------
        // Controller events
        //------------------------------

    case ARDUINO_EVENT_WIFI_OFF:
    case ARDUINO_EVENT_WIFI_READY:
        break;

        //----------------------------------------
        // Scan events
        //----------------------------------------

    case ARDUINO_EVENT_WIFI_SCAN_DONE:
        stationEventHandler(event, info);
        break;

    //------------------------------
    // Station events
    //------------------------------
    case ARDUINO_EVENT_WIFI_STA_START:
    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
    case ARDUINO_EVENT_WIFI_STA_GOT_IP6:
    case ARDUINO_EVENT_WIFI_STA_LOST_IP:
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
    case ARDUINO_EVENT_WIFI_STA_STOP:
    case ARDUINO_EVENT_WIFI_STA_AUTHMODE_CHANGE:
        stationEventHandler(event, info);
        break;

        //----------------------------------------
        // Soft AP events
        //----------------------------------------

    case ARDUINO_EVENT_WIFI_AP_START:
    case ARDUINO_EVENT_WIFI_AP_STOP:
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
    case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED:
    case ARDUINO_EVENT_WIFI_AP_PROBEREQRECVED:
    case ARDUINO_EVENT_WIFI_AP_GOT_IP6:
        softApEventHandler(event, info);
        break;
    }
}

//*********************************************************************
// Get the current WiFi channel
// Outputs:
//   Returns the current WiFi channel number
WIFI_CHANNEL_t RTK_WIFI::getChannel()
{
    return wifiChannel;
}

//*********************************************************************
// Set the WiFi mode
// Inputs:
//   setMode: Modes to set
//   xorMode: Modes to toggle
//
// Math: result = (mode | setMode) ^ xorMode
//
//                              setMode
//                      0                   1
//  xorMode 0       No change           Set bit
//          1       Toggle bit          Clear bit
//
// Outputs:
//   Returns true if successful and false upon failure
bool RTK_WIFI::setWiFiMode(uint8_t setMode, uint8_t xorMode)
{
    uint8_t mode;
    uint8_t newMode;
    bool started;

    started = false;
    do
    {
        // Get the current mode
        mode = (uint8_t)WiFi.getMode();
        if (settings.debugWifiState && _verbose)
            systemPrintf("Current WiFi mode: 0x%08x (%s)\r\n", mode,
                         ((mode == 0)
                              ? "WiFi off"
                              : ((mode & (WIFI_MODE_AP | WIFI_MODE_STA)) == (WIFI_MODE_AP | WIFI_MODE_STA)
                                     ? "Soft AP + STA"
                                     : ((mode & (WIFI_MODE_AP | WIFI_MODE_STA)) == WIFI_MODE_AP ? "Soft AP" : "STA"))));

        // Determine the new mode
        newMode = (mode | setMode) ^ xorMode;
        started = (newMode == mode);
        if (started)
            break;

        // Turning WiFi off destroys the WiFi station and soft AP network interfaces. mDNS keeps a pointer to the
        // station interface until the station disconnects, which an ESP-NOW only station never does. mDNS still
        // running on Ethernet then uses the freed interface on its next packet and panics. Stop mDNS while the
        // interfaces are valid, and start it again on the remaining interfaces once WiFi is off.
        bool restartMdns = (newMode == WIFI_MODE_NULL) && networkMdnsRunning;
        if (restartMdns)
        {
            MDNS.end();
            networkMdnsRunning = 0;
            if (settings.debugNetworkLayer)
                systemPrintln("mDNS stopped for WiFi off");
        }

        // Set the new mode
        started = WiFi.mode((wifi_mode_t)newMode);
        if (restartMdns)
            networkMulticastDNSUpdate(false);
        if (!started)
        {
            reportHeapNow(true);
            systemPrintf("Current WiFi mode: 0x%08x (%s)\r\n", mode,
                         ((mode == 0)
                              ? "WiFi off"
                              : ((mode & (WIFI_MODE_AP | WIFI_MODE_STA)) == (WIFI_MODE_AP | WIFI_MODE_STA)
                                     ? "Soft AP + STA"
                                     : ((mode & (WIFI_MODE_AP | WIFI_MODE_STA)) == WIFI_MODE_AP ? "Soft AP" : "STA"))));
            systemPrintf("ERROR: Failed to set %d (%s)!\r\n", newMode,
                         ((newMode == 0)
                              ? "WiFi off"
                              : ((newMode & (WIFI_MODE_AP | WIFI_MODE_STA)) == (WIFI_MODE_AP | WIFI_MODE_STA)
                                     ? "Soft AP + STA mode"
                                     : ((newMode & (WIFI_MODE_AP | WIFI_MODE_STA)) == WIFI_MODE_AP ? "Soft AP mode"
                                                                                                   : "STA mode"))));
            break;
        }
        if (settings.debugWifiState && _verbose)
            systemPrintf("Set WiFi: %d (%s)\r\n", newMode,
                         ((newMode == 0)
                              ? "Off"
                              : ((newMode & (WIFI_MODE_AP | WIFI_MODE_STA)) == (WIFI_MODE_AP | WIFI_MODE_STA)
                                     ? "Soft AP + STA mode"
                                     : ((newMode & (WIFI_MODE_AP | WIFI_MODE_STA)) == WIFI_MODE_AP ? "Soft AP mode"
                                                                                                   : "STA mode"))));
    } while (0);

    // Return the final status
    return started;
}

//*********************************************************************
// Set the WiFi radio protocols
// Inputs:
//   interface: Interface on which to set the protocols
//   enableWiFiProtocols: When true, enable the WiFi protocols
//   enableLongRangeProtocol: When true, enable the long range protocol
// Outputs:
//   Returns true if successful and false upon failure
bool RTK_WIFI::setWiFiProtocols(wifi_interface_t interface, bool enableWiFiProtocols, bool enableLongRangeProtocol)
{
    uint8_t newProtocols;
    uint8_t oldProtocols;
    bool started;
    esp_err_t status;

    started = false;
    do
    {
        // Get the current protocols
        status = esp_wifi_get_protocol(interface, &oldProtocols);
        started = (status == ESP_OK);
        if (!started)
        {
            systemPrintf("ERROR: Failed to get the WiFi %s radio protocols!\r\n",
                         (interface == WIFI_IF_AP) ? "soft AP" : "station");
            break;
        }
        if (settings.debugWifiState && _verbose)
            systemPrintf(
                "Current WiFi protocols (%d%s%s%s%s%s)\r\n", oldProtocols,
                oldProtocols & WIFI_PROTOCOL_11AX ? ", 11AX" : "", oldProtocols & WIFI_PROTOCOL_11B ? ", 11B" : "",
                oldProtocols & WIFI_PROTOCOL_11G ? ", 11G" : "", oldProtocols & WIFI_PROTOCOL_11N ? ", 11N" : "",
                oldProtocols & WIFI_PROTOCOL_LR ? ", LR" : "");

        // Determine which protocols to enable
        newProtocols = oldProtocols;
        if (enableLongRangeProtocol || enableWiFiProtocols)
        {
            // Enable the WiFi protocols
            newProtocols |= WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N;

            // Enable the ESP-NOW long range protocol
            if (enableLongRangeProtocol)
                newProtocols |= WIFI_PROTOCOL_LR;
            else
                newProtocols &= ~WIFI_PROTOCOL_LR;
        }

        // Disable the protocols
        else
            newProtocols = 0;

        // Display the new protocols
        if (settings.debugWifiState && _verbose)
            systemPrintf(
                "Setting WiFi protocols (%d%s%s%s%s%s)\r\n", newProtocols,
                newProtocols & WIFI_PROTOCOL_11AX ? ", 11AX" : "", newProtocols & WIFI_PROTOCOL_11B ? ", 11B" : "",
                newProtocols & WIFI_PROTOCOL_11G ? ", 11G" : "", newProtocols & WIFI_PROTOCOL_11N ? ", 11N" : "",
                newProtocols & WIFI_PROTOCOL_LR ? ", LR" : "");

        // Set the new protocols
        started = true;
        if (newProtocols != oldProtocols)
        {
            status = esp_wifi_set_protocol(interface, newProtocols);
            started = (status == ESP_OK);
        }
        if (!started)
        {
            systemPrintf(
                "Current WiFi protocols (%d%s%s%s%s%s)\r\n", oldProtocols,
                oldProtocols & WIFI_PROTOCOL_11AX ? ", 11AX" : "", oldProtocols & WIFI_PROTOCOL_11B ? ", 11B" : "",
                oldProtocols & WIFI_PROTOCOL_11G ? ", 11G" : "", oldProtocols & WIFI_PROTOCOL_11N ? ", 11N" : "",
                oldProtocols & WIFI_PROTOCOL_LR ? ", LR" : "");
            systemPrintf(
                "Setting WiFi protocols (%d%s%s%s%s%s)\r\n", newProtocols,
                newProtocols & WIFI_PROTOCOL_11AX ? ", 11AX" : "", newProtocols & WIFI_PROTOCOL_11B ? ", 11B" : "",
                newProtocols & WIFI_PROTOCOL_11G ? ", 11G" : "", newProtocols & WIFI_PROTOCOL_11N ? ", 11N" : "",
                newProtocols & WIFI_PROTOCOL_LR ? ", LR" : "");
            systemPrintf("ERROR: Failed to set the WiFi %s radio protocols!\r\n",
                         (interface == WIFI_IF_AP) ? "soft AP" : "station");
            break;
        }
    } while (0);

    // Return the final status
    return started;
}

//*********************************************************************
// Configure the soft AP
// Inputs:
//   ipAddress: IP address of the soft AP
//   subnetMask: Subnet mask for the soft AP network
//   firstDhcpAddress: First IP address to use in the DHCP range
//   dnsAddress: IP address to use for DNS lookup (translate name to IP address)
//   gatewayAddress: IP address of the gateway to a larger network (internet?)
// Outputs:
//   Returns true if the soft AP was successfully configured.
bool RTK_WIFI::softApConfiguration(IPAddress ipAddress, IPAddress subnetMask, IPAddress firstDhcpAddress,
                                   IPAddress dnsAddress, IPAddress gatewayAddress)
{
    bool success;

    _apIpAddress = ipAddress;
    _apSubnetMask = subnetMask;
    _apFirstDhcpAddress = firstDhcpAddress;
    _apDnsAddress = dnsAddress;
    _apGatewayAddress = gatewayAddress;

    // Restart the soft AP if necessary
    success = true;
    if (softApOnline())
    {
        success = enable(false, false, wifiStationRunning, __FILE__, __LINE__);
        if (success)
            success = enable(false, true, wifiStationRunning, __FILE__, __LINE__);
    }
    return success;
}

//*********************************************************************
// Display the soft AP configuration
// Inputs:
//   display: Address of a Print object
void RTK_WIFI::softApConfigurationDisplay(Print *display)
{
    display->printf("Soft AP configuration:\r\n");
    display->printf("    %s: IP Address\r\n", _apIpAddress.toString().c_str());
    display->printf("    %s: Subnet mask\r\n", _apSubnetMask.toString().c_str());
    if ((uint32_t)_apFirstDhcpAddress)
        display->printf("    %s: First DHCP address\r\n", _apFirstDhcpAddress.toString().c_str());
    if ((uint32_t)_apDnsAddress)
        display->printf("    %s: DNS address\r\n", _apDnsAddress.toString().c_str());
    if ((uint32_t)_apGatewayAddress)
        display->printf("    %s: Gateway address\r\n", _apGatewayAddress.toString().c_str());
}

//*********************************************************************
// Handle the soft AP events
void RTK_WIFI::softApEventHandler(arduino_event_id_t event, arduino_event_info_t info)
{
    // Handle the event
    switch (event)
    {
    case ARDUINO_EVENT_WIFI_AP_STOP:
        // Mark the soft AP as offline
        if (settings.debugWifiState && softApOnline())
            systemPrintf("AP: Offline\r\n");
        _started = _started & ~WIFI_AP_ONLINE;
        if (settings.debugWifiState && _verbose)
            systemPrintf("_started: 0x%08x\r\n", _started);
        break;

    case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
        if (settings.debugWifiState)
            systemPrintln("Device connected to Soft AP!");
        wifiSoftApConnected = true;

        // Provide audible feedback when a phone or laptop joins the access point
        beepPlay(BEEP_MODE_ENTER);
        break;
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
        if (settings.debugWifiState)
            systemPrintln("Device disconnected from Soft AP!");
        wifiSoftApConnected = false;
        break;
    }
}

//*********************************************************************
// Get the soft AP IP address
// Returns the soft IP address
IPAddress RTK_WIFI::softApIpAddress()
{
    if (softApOnline())
        return _apIpAddress;
    return IPAddress((uint32_t)0);
}

//*********************************************************************
// Get the soft AP status
bool RTK_WIFI::softApOnline()
{
    return (_started & WIFI_AP_ONLINE) ? true : false;
}

//*********************************************************************
// Set the soft AP host name
// Inputs:
//   hostName: Zero terminated host name character string
// Outputs:
//   Returns true if successful and false upon failure
bool RTK_WIFI::softApSetHostName(const char *hostName)
{
    bool nameSet;

    do
    {
        // Verify that a host name was specified
        nameSet = (hostName != nullptr) && (strlen(hostName) != 0);
        if (!nameSet)
        {
            systemPrintf("ERROR: No host name specified!\r\n");
            break;
        }

        // Set the host name
        if (settings.debugWifiState)
            systemPrintf("WiFi setting AP host name\r\n");
        nameSet = WiFi.AP.setHostname(hostName);
        if (!nameSet)
        {
            systemPrintf("ERROR: Failed to set the Wifi AP host name!\r\n");
            break;
        }
        if (settings.debugWifiState)
            systemPrintf("WiFi AP hostname: %s\r\n", hostName);
    } while (0);
    return nameSet;
}

//*********************************************************************
// Set the soft AP configuration
// Inputs:
//   ipAddress: IP address of the server, nullptr or empty string causes
//              default 192.168.4.1 to be used
//   subnetMask: Subnet mask for local network segment, nullptr or empty
//              string causes default 0.0.0.0 to be used, unless ipAddress
//              is not specified, in which case 255.255.255.0 is used
//   gatewayAddress: Gateway to internet IP address, nullptr or empty string
//            causes default 0.0.0.0 to be used (no access to internet)
//   dnsAddress: Domain name server (name to IP address translation) IP address,
//              nullptr or empty string causes 0.0.0.0 to be used (only
//              mDNS name translation, if started)
//   dhcpStartAddress: Start of DHCP IP address assignments for the local
//              network segment, nullptr or empty string causes default
//              0.0.0.0 to be used (disable DHCP server)  unless ipAddress
//              was not specified in which case 192.168.4.2
// Outputs:
//   Returns true if successful and false upon failure
bool RTK_WIFI::softApSetIpAddress(const char *ipAddress, const char *subnetMask, const char *gatewayAddress,
                                  const char *dnsAddress, const char *dhcpFirstAddress)
{
    bool configured;
    uint32_t uDhcpFirstAddress;
    uint32_t uDnsAddress;
    uint32_t uGatewayAddress;
    uint32_t uIpAddress;
    uint32_t uSubnetMask;

    // Convert the IP address
    if ((!ipAddress) || (strlen(ipAddress) == 0))
        uIpAddress = 0;
    else
        uIpAddress = (uint32_t)IPAddress(ipAddress);

    // Convert the subnet mask
    if ((!subnetMask) || (strlen(subnetMask) == 0))
    {
        if (uIpAddress == 0)
            uSubnetMask = IPAddress("255.255.255.0");
        else
            uSubnetMask = 0;
    }
    else
        uSubnetMask = (uint32_t)IPAddress(subnetMask);

    // Convert the gateway address
    if ((!gatewayAddress) || (strlen(gatewayAddress) == 0))
        uGatewayAddress = 0;
    else
        uGatewayAddress = (uint32_t)IPAddress(gatewayAddress);

    // Convert the first DHCP address
    if ((!dhcpFirstAddress) || (strlen(dhcpFirstAddress) == 0))
    {
        if (uIpAddress == 0)
            uDhcpFirstAddress = IPAddress("192.168.4.32");
        else
            uDhcpFirstAddress = uIpAddress + 0x1f000000;
    }
    else
        uDhcpFirstAddress = (uint32_t)IPAddress(dhcpFirstAddress);

    // Convert the DNS address
    if ((!dnsAddress) || (strlen(dnsAddress) == 0))
        uDnsAddress = 0;
    else
        uDnsAddress = (uint32_t)IPAddress(dnsAddress);

    // Use the default IP address if not specified
    if (uIpAddress == 0)
        uIpAddress = IPAddress("192.168.4.1");

    // Display the soft AP configuration
    if (settings.debugWifiState)
        softApConfigurationDisplay(&Serial);

    // Configure the soft AP
    configured = WiFi.AP.config(IPAddress(uIpAddress), IPAddress(uGatewayAddress), IPAddress(uSubnetMask),
                                IPAddress(uDhcpFirstAddress), IPAddress(uDnsAddress));
    if (!configured)
        systemPrintf("ERROR: Failed to configure the soft AP with IP addresses!\r\n");
    return configured;
}

//*********************************************************************
// Set the soft AP SSID and password
// Outputs:
//   Returns true if successful and false upon failure
bool RTK_WIFI::softApSetSsidPassword(const char *ssid, const char *password)
{
    bool created;

    // Set the WiFi soft AP SSID and password
    if (settings.debugWifiState)
        systemPrintf("WiFi AP: Attempting to set AP SSID and password\r\n");
    // Local firmware update and Web Config: allow only one device to connect. Web Config's AP is open (no
    // password), so a second device can't join while the user is configuring the unit. Channel 1 and 4
    // connections are the create() defaults.
    bool oneDevice = otaLocalApActive || inWebConfigMode();
    created = WiFi.AP.create(ssid, password, 1, 0, oneDevice ? 1 : 4);
    if (!created)
        systemPrintf("ERROR: Failed to set soft AP SSID and Password!\r\n");
    else
    {
        if (settings.debugWifiState)
            systemPrintf("WiFi AP: SSID: %s%s%s\r\n", ssid, password ? ", Password: " : "", secretMask(password));

        // A device that leaves without disconnecting (a phone that walks away or switches networks) keeps the
        // only slot until the AP's inactivity timeout, 300 seconds by default. With one device allowed, free the
        // slot sooner. A connected browser receives page updates every second, so it is never idle this long.
        uint16_t inactiveSeconds = oneDevice ? 30 : 300;
        esp_err_t status = esp_wifi_set_inactive_time(WIFI_IF_AP, inactiveSeconds);
        if (status != ESP_OK)
            systemPrintf("WARNING: Failed to set the soft AP inactive time, error: %s\r\n", esp_err_to_name(status));
        else if (settings.debugWifiState)
            systemPrintf("WiFi AP: Inactive devices removed after %d seconds\r\n", inactiveSeconds);
    }
    return created;
}

//*********************************************************************
// Attempt to start the soft AP mode
// Inputs:
//    forceAP: Set to true to force AP to start, false will only start
//             soft AP if settings.wifiConfigOverAP is true
// Outputs:
//    Returns true if the soft AP was started successfully and false
//    otherwise
bool RTK_WIFI::startAp(bool forceAP)
{
    return enable(wifiEspNowRunning, forceAP | settings.wifiConfigOverAP, wifiStationRunning, __FILE__, __LINE__);
}

//*********************************************************************
// Connect the station to a remote AP
// Return true if the connection was successful and false upon failure.
bool RTK_WIFI::stationConnectAP()
{
    bool connected;

    do
    {
        // Connect to the remote AP
        if (settings.debugWifiState)
            systemPrintf("WiFi connecting to %s on channel %d with %s authorization\r\n", _staRemoteApSsid, wifiChannel,
                         (_staAuthType < WIFI_AUTH_MAX) ? wifiAuthorizationName[_staAuthType] : "Unknown");
        connected = (WiFi.STA.connect(_staRemoteApSsid, _staRemoteApPassword, wifiChannel));
        if (!connected)
        {
            if (settings.debugWifiState)
                systemPrintf("WIFI failed to connect to SSID %s with password %s\r\n", _staRemoteApSsid,
                             secretMask(_staRemoteApPassword));
            break;
        }
        if (settings.debugWifiState)
            systemPrintf("WiFi station connected to %s on channel %d with %s authorization\r\n", _staRemoteApSsid,
                         wifiChannel, (_staAuthType < WIFI_AUTH_MAX) ? wifiAuthorizationName[_staAuthType] : "Unknown");

    } while (0);
    return connected;
}

//*********************************************************************
// Disconnect the station from an AP
// Outputs:
//   Returns true if successful and false upon failure
bool RTK_WIFI::stationDisconnect()
{
    bool disconnected;

    do
    {
        // Determine if station is connected to a remote AP
        disconnected = !_staConnected;
        if (disconnected)
        {
            if (settings.debugWifiState)
                systemPrintf("Station already disconnected from remote AP\r\n");
            break;
        }

        // Disconnect from the remote AP
        if (settings.debugWifiState)
            systemPrintf("WiFi disconnecting station from remote AP\r\n");
        disconnected = WiFi.STA.disconnect();
        if (!disconnected)
        {
            systemPrintf("ERROR: Failed to disconnect WiFi from the remote AP!\r\n");
            break;
        }
        if (settings.debugWifiState)
            systemPrintf("WiFi disconnected from the remote AP\r\n");
    } while (0);
    return disconnected;
}

//*********************************************************************
// Handle the WiFi station events
void RTK_WIFI::stationEventHandler(arduino_event_id_t event, arduino_event_info_t info)
{
    WIFI_CHANNEL_t channel;
    IPAddress ipAddress;
    char ssid[sizeof(info.wifi_sta_connected.ssid) + 1];
    bool success;
    int type;

    //------------------------------
    // WiFi Status Values:
    //     WL_CONNECTED: assigned when connected to a WiFi network
    //     WL_CONNECTION_LOST: assigned when the connection is lost
    //     WL_CONNECT_FAILED: assigned when the connection fails for all the attempts
    //     WL_DISCONNECTED: assigned when disconnected from a network
    //     WL_IDLE_STATUS: it is a temporary status assigned when WiFi.begin() is called and
    //                     remains active until the number of attempts expires (resulting in
    //                     WL_CONNECT_FAILED) or a connection is established (resulting in
    //                     WL_CONNECTED)
    //     WL_NO_SHIELD: assigned when no WiFi shield is present
    //     WL_NO_SSID_AVAIL: assigned when no SSID are available
    //     WL_SCAN_COMPLETED: assigned when the scan networks is completed
    //
    // WiFi Station State Machine
    //
    //   .--------+<----------+<-----------+<-------------+<----------+<----------+<------------.
    //   v        |           |            |              |           |           |             |
    // STOP --> READY --> STA_START --> SCAN_DONE --> CONNECTED --> GOT_IP --> LOST_IP --> DISCONNECTED
    //            ^                                       ^           ^           |             |
    //            |                                       |           '-----------'             |
    // OFF -------'                                       '-------------------------------------'
    //
    // Notify the upper layers that WiFi is no longer available
    //------------------------------

    switch (event)
    {
    case ARDUINO_EVENT_WIFI_STA_START:
        WiFi.STA.macAddress((uint8_t *)_staMacAddress);
        if (settings.debugWifiState)
            systemPrintf("WiFi Event: Station start: MAC: %02X:%02X:%02X:%02X:%02X:%02X\r\n", _staMacAddress[0],
                         _staMacAddress[1], _staMacAddress[2], _staMacAddress[3], _staMacAddress[4], _staMacAddress[5]);

        // Fall through
        //      |
        //      |
        //      V

    case ARDUINO_EVENT_WIFI_STA_STOP:
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
        // Start the reconnection timer
        if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
            networkInterfaceEventInternetLost(NETWORK_WIFI_STATION, __FILE__, __LINE__);

        // Fall through
        //      |
        //      |
        //      V

    case ARDUINO_EVENT_WIFI_SCAN_DONE:
    case ARDUINO_EVENT_WIFI_STA_AUTHMODE_CHANGE:
        // A Web Config scan leaves the station's connection alone
        if ((event == ARDUINO_EVENT_WIFI_SCAN_DONE) && wifiWebScanRunning)
            break;

        // The WiFi station is no longer connected to the remote AP
        if (settings.debugWifiState && _staConnected)
            systemPrintf("WiFi: Station disconnected from %s\r\n", _staRemoteApSsid);
        _staConnected = false;

        // Fall through
        //      |
        //      |
        //      V

    case ARDUINO_EVENT_WIFI_STA_LOST_IP:
        if (event == ARDUINO_EVENT_WIFI_STA_LOST_IP)
            networkInterfaceEventInternetLost(NETWORK_WIFI_STATION, __FILE__, __LINE__);

        // Mark the WiFi station offline
        if (_started & WIFI_STA_ONLINE)
            systemPrintf("WiFi: Station offline!\r\n");
        _started = _started & ~WIFI_STA_ONLINE;

        // Notify user of loss of IP address
        if (settings.debugWifiState && _staHasIp)
            systemPrintf("WiFi station lost IPv%c address %s\r\n", _staIpType, _staIpAddress.toString().c_str());
        _staHasIp = false;
        _staIpAddress = IPAddress((uint32_t)0);
        _staIpType = 0;
        break;

        //------------------------------
        // Bring the WiFi station back online
        //------------------------------

    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
        _staConnected = true;
        if (settings.debugWifiState)
        {
            memcpy(ssid, info.wifi_sta_connected.ssid, info.wifi_sta_connected.ssid_len);
            ssid[info.wifi_sta_connected.ssid_len] = 0;
            systemPrintf("WiFi: STA connected to %s\r\n", ssid);
        }
        break;

    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
    case ARDUINO_EVENT_WIFI_STA_GOT_IP6:
        _staIpAddress = WiFi.STA.localIP();
        type = (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) ? '4' : '6';

        // Display the IP address
        if (settings.debugWifiState)
            systemPrintf("WiFi: Got IPv%c address %s\r\n", type, _staIpAddress.toString().c_str());
        networkInterfaceEventInternetAvailable(NETWORK_WIFI_STATION);
        networkPriorityForDisplay = NETWORK_NONE; // Make displayFullIPAddress update the address
        break;
    } // End of switch
}

//*********************************************************************
// Set the station's host name
// Inputs:
//   hostName: Zero terminated host name character string
// Outputs:
//   Returns true if successful and false upon failure
bool RTK_WIFI::stationHostName(const char *hostName)
{
    bool nameSet;

    do
    {
        // Verify that a host name was specified
        nameSet = (hostName != nullptr) && (strlen(hostName) != 0);
        if (!nameSet)
        {
            systemPrintf("ERROR: No host name specified!\r\n");
            break;
        }

        // Set the host name
        if (settings.debugWifiState)
            systemPrintf("WiFi setting station host name\r\n");
        nameSet = WiFi.STA.setHostname(hostName);
        if (!nameSet)
        {
            systemPrintf("ERROR: Failed to set the Wifi station host name!\r\n");
            break;
        }
        if (settings.debugWifiState)
            systemPrintf("WiFi station hostname: %s\r\n", hostName);
    } while (0);
    return nameSet;
}

//*********************************************************************
// Get the WiFi station IP address
// Returns the IP address of the WiFi station
IPAddress RTK_WIFI::stationIpAddress()
{
    if (stationOnline())
        return _staIpAddress;
    return IPAddress((uint32_t)0);
}

//*********************************************************************
// Get the station status
bool RTK_WIFI::stationOnline()
{
    return (_started & WIFI_STA_ONLINE) ? true : false;
}

//*********************************************************************
// Determine if a WiFi start is still in progress
// Outputs:
//   Returns true while the station's scan or IP address is pending
bool RTK_WIFI::startPending()
{
    return _startPending;
}

//*********************************************************************
// Continue a WiFi start that is in progress
void RTK_WIFI::update()
{
    if (_startPending)
    {
        _updating = true;
        enable(wifiEspNowRunning, wifiSoftApRunning, wifiStationRunning, __FILE__, __LINE__);
        _updating = false;
    }
}

//*********************************************************************
// Start a scan of the WiFi network for remote APs. The scan runs in the background: call
// stationScanCheck() for the result, so the main loop keeps running during the scan.
// Inputs:
//   channel: Channel number for the scan, zero (0) scan all channels
// Outputs:
//   Returns true when the scan started
bool RTK_WIFI::stationScanStart(WIFI_CHANNEL_t channel)
{
    int16_t status;

    // Determine if scanning a single channel or all channels
    if (settings.debugWifiState)
    {
        if (channel)
            systemPrintf("WiFi starting scan for remote APs on channel %d\r\n", channel);
        else
            systemPrintf("WiFi starting scan for remote APs\r\n");
    }

    // Start the WiFi scan
    wifiLastScanChannel = channel;
    status = WiFi.scanNetworks(true,     // async
                               false,    // show_hidden
                               false,    // passive
                               300,      // max_ms_per_chan
                               channel,  // channel number
                               nullptr,  // ssid *
                               nullptr); // bssid *
    if (status != WIFI_SCAN_RUNNING)
    {
        systemPrintf("ERROR: WiFi scan failed to start, status: %d!\r\n", status);
        return false;
    }
    _scanRunning = true;
    _scanStartMsec = millis();
    return true;
}

//*********************************************************************
// Check the WiFi scan for remote APs started by stationScanStart()
// Outputs:
//   Returns WIFI_SCAN_RUNNING while the scan is running, a negative value when the scan failed,
//   otherwise the number of access points found
int16_t RTK_WIFI::stationScanCheck()
{
    int16_t apCount;

    apCount = WiFi.scanComplete();
    if (apCount == WIFI_SCAN_RUNNING)
    {
        // A full scan takes about 4 seconds (300 ms per channel): give up if it never finishes
        if ((millis() - _scanStartMsec) < WIFI_SCAN_TIMEOUT_MSEC)
            return apCount;
        systemPrintf("ERROR: WiFi scan did not finish!\r\n");
        stationScanStop();
        return WIFI_SCAN_FAILED;
    }
    _scanRunning = false;
    if (apCount < 0)
    {
        systemPrintf("ERROR: WiFi scan failed, status: %d!\r\n", apCount);
        return apCount;
    }
    _apCount = apCount;
    if (settings.debugWifiState)
        systemPrintf("WiFi scan complete, found %d remote APs\r\n", _apCount);
    return apCount;
}

//*********************************************************************
// Stop a WiFi scan that is running and release its results
void RTK_WIFI::stationScanStop()
{
    if (_scanRunning)
    {
        if (settings.debugWifiState)
            systemPrintf("WiFi: Stopping the scan for remote APs\r\n");
        esp_wifi_scan_stop();
        WiFi.scanDelete();
        _scanRunning = false;
    }
}

//*********************************************************************
// Select the AP and channel to use for WiFi station
// Inputs:
//   apCount: Number to APs detected by the WiFi scan
//   list: Determine if the APs should be listed
// Outputs:
//   Returns the channel number of the AP
WIFI_CHANNEL_t RTK_WIFI::stationSelectAP(uint8_t apCount, bool list)
{
    int ap;
    WIFI_CHANNEL_t apChannel;
    bool apFound;
    int authIndex;
    WIFI_CHANNEL_t channel;
    const char *ssid;
    String ssidString;
    int type;

    // Verify that an AP was found
    if (apCount == 0)
        return 0;

    // Print the header
    //                                    1                 1         2         3
    //             1234   1234   123456789012345   12345678901234567890123456789012
    if (settings.debugWifiState || list)
    {
        systemPrintf(" dBm   Chan   Authorization     SSID\r\n");
        systemPrintf("----   ----   ---------------   --------------------------------\r\n");
    }

    // Walk the list of APs that were found during the scan
    apFound = false;
    apChannel = 0;
    for (ap = 0; ap < apCount; ap++)
    {
        // The APs are listed in decending signal strength order
        // Check for a requested AP
        ssidString = WiFi.SSID(ap);
        ssid = ssidString.c_str();
        type = WiFi.encryptionType(ap);
        channel = WiFi.channel(ap);
        if (!apFound)
        {
            for (authIndex = 0; authIndex < MAX_WIFI_NETWORKS; authIndex++)
            {
                // Determine if this authorization matches the AP's SSID
                if (strlen(settings.wifiNetworks[authIndex].ssid) &&
                    (strcmp(ssid, settings.wifiNetworks[authIndex].ssid) == 0) &&
                    ((type == WIFI_AUTH_OPEN) || (strlen(settings.wifiNetworks[authIndex].password))))
                {
                    if (settings.debugWifiState)
                        systemPrintf("WiFi: Found remote AP: %s\r\n", ssid);

                    // A match was found, save it and stop looking
                    _staRemoteApSsid = settings.wifiNetworks[authIndex].ssid;
                    _staRemoteApPassword = settings.wifiNetworks[authIndex].password;
                    apChannel = channel;
                    _staAuthType = type;
                    apFound = true;
                    break;
                }
            }

            // Check for done
            if (apFound && (!(settings.debugWifiState | list)))
                break;
        }

        // Display the list of APs
        if (settings.debugWifiState || list)
            systemPrintf("%4d   %4d   %s   %s\r\n", WiFi.RSSI(ap), channel,
                         (type < WIFI_AUTH_MAX) ? wifiAuthorizationName[type] : "Unknown", ssid);
    }

    // Return the channel number
    return apChannel;
}

//*********************************************************************
// Get the SSID of the remote AP
const char *RTK_WIFI::stationSsid()
{
    if (stationOnline())
        return _staRemoteApSsid;
    else
        return "";
}

//*********************************************************************
// Stop and start WiFi components
// Inputs:
//   stopping: WiFi components that need to be stopped
//   starting: WiFi components that need to be started
// Outputs:
//   Returns true if the modes were successfully configured
bool RTK_WIFI::stopStart(WIFI_ACTION_t stopping, WIFI_ACTION_t starting)
{
    const WIFI_ACTION_t allOnline = WIFI_AP_ONLINE | WIFI_EN_ESP_NOW_ONLINE | WIFI_STA_ONLINE;
    int authIndex;
    WIFI_CHANNEL_t channel;
    bool defaultChannel;
    WIFI_ACTION_t delta;
    WIFI_ACTION_t expected;
    WIFI_ACTION_t mask;
    WIFI_ACTION_t notStarted;
    uint8_t primaryChannel;
    WIFI_ACTION_t restarting;
    wifi_second_chan_t secondaryChannel;
    WIFI_ACTION_t startingNow;
    esp_err_t status;
    WIFI_ACTION_t stillRunning;

    // Determine the next actions
    notStarted = 0;

    // A start in progress (scan or IP address pending) continues here: the steps already done are in _started
    bool resuming = _startPending;
    _startPending = false;

    // Display the parameters
    if (settings.debugWifiState && _verbose)
    {
        systemPrintf("WiFi: RTK_WIFI::stopStart called\r\n");
        systemPrintf("stopping: 0x%08x\r\n", stopping);
        systemPrintf("starting: 0x%08x\r\n", starting);
        reportHeapNow(true);
    }

    //****************************************
    // Select the channel
    //
    // The priority order for the channel is:
    //      1. Active channel (not using default channel)
    //      2. Remote AP channel determined by scan
    //      3. Use the previous saved channel (defaults to channel 1)
    //****************************************

    // Determine if there is an active channel
    defaultChannel = _usingDefaultChannel;
    _usingDefaultChannel = false;
    if ((allOnline & _started & ~stopping) && wifiChannel && !defaultChannel)
    {
        // Continue to use the active channel
        channel = wifiChannel;
        if (settings.debugWifiState && _verbose)
            systemPrintf("channel: %d, active channel\r\n", channel);
    }

    // Determine if a scan for remote APs is needed
    else if (starting & WIFI_STA_START_SCAN)
    {
        channel = 0;
        if (settings.debugWifiState && _verbose)
            systemPrintf("channel: Determine by remote AP scan\r\n");

        // Restart ESP-NOW if necessary. A resumed start already did this before its scan began:
        // doing it again would change the WiFi protocols, restarting the station and ending the scan.
        if (wifiEspNowRunning && !resuming)
            stopping |= WIFI_START_ESP_NOW;
    }

    // No channel specified and scan not being done, use the previous channel
    else
    {
        channel = settings.wifiChannel;
        _usingDefaultChannel = true;
        if (settings.debugWifiState && _verbose)
            systemPrintf("channel: %d, default channel\r\n", channel);
    }

    //****************************************
    // Determine if DNS needs to start
    //****************************************

    if (starting & WIFI_AP_START_DNS_SERVER)
    {
        // Only start the DNS server when the captive portal is enabled
        if (!settings.enableCaptivePortal)
            starting &= ~WIFI_AP_START_DNS_SERVER;
    }

    //****************************************
    // Perform some optimizations
    //****************************************

    // A scan in progress is not in _started yet: stop it with the station
    if ((stopping & WIFI_STA_START_SCAN) && !(starting & WIFI_STA_START_SCAN))
        stationScanStop();

    // Only stop the started components
    stopping &= _started;

    // Determine the components that are being started
    expected = (starting | (_started & ~stopping)) & allOnline;

    // Determine which components are being restarted
    restarting = _started & stopping & starting;
    if (settings.debugWifiState && _verbose)
    {
        systemPrintf("0x%08x: _started\r\n", _started);
        systemPrintf("0x%08x: stopping\r\n", stopping);
        systemPrintf("0x%08x: starting\r\n", starting);
        systemPrintf("0x%08x: restarting\r\n", restarting);
        systemPrintf("0x%08x: expected\r\n", expected);
    }

    // Don't start components that are already running and are not being
    // stopped
    starting &= ~(_started & ~stopping);

    // Display the starting and stopping
    if (settings.debugWifiState)
    {
        bool startEspNow = starting & WIFI_EN_ESP_NOW_ONLINE;
        bool startSoftAP = starting & WIFI_AP_ONLINE;
        bool startStation = starting & WIFI_STA_ONLINE;
        bool start = startEspNow || startSoftAP || startStation;
        bool stopEspNow = stopping & WIFI_EN_ESP_NOW_ONLINE;
        bool stopSoftAP = stopping & WIFI_AP_ONLINE;
        bool stopStation = stopping & WIFI_STA_ONLINE;
        bool stop = stopEspNow || stopSoftAP || stopStation;

        if ((start || stop) && !(resuming && !stop))
            systemPrintf("WiFi:%s%s%s%s%s%s%s%s%s%s%s%s%s%s\r\n", start ? " Starting (" : "",
                         startEspNow ? "ESP-NOW" : "", (startEspNow && (startSoftAP || startStation)) ? ", " : "",
                         startSoftAP ? "Soft AP" : "", (startSoftAP && startStation) ? ", " : "",
                         startStation ? "Station" : "", start ? ")" : "", stop ? " Stopping (" : "",
                         stopEspNow ? "ESP-NOW" : "", (stopEspNow && (stopSoftAP || stopStation)) ? ", " : "",
                         stopSoftAP ? "Soft AP" : "", (stopSoftAP && stopStation) ? ", " : "",
                         stopStation ? "Station" : "", stop ? ")" : "");
    }

    //****************************************
    // Determine which components should end up online
    //****************************************

    // Stop the components
    startingNow = starting;
    do
    {
        //****************************************
        // Display the items being stopped
        //****************************************

        if (settings.debugWifiState && _verbose && stopping)
            displayComponents("Stopping", stopping);

        //****************************************
        // Stop the ESP-NOW components
        //****************************************

        // Mark the ESP-NOW offline
        if (stopping & WIFI_EN_ESP_NOW_ONLINE)
        {
            if (settings.debugWifiState)
                systemPrintf("WiFi: ESP-NOW offline!\r\n");
            _started = _started & ~WIFI_EN_ESP_NOW_ONLINE;
        }

        // Stop the ESP-NOW layer
        if (stopping & WIFI_EN_START_ESP_NOW)
        {
            if (settings.debugWifiState && _verbose)
                systemPrintf("WiFi: Stopping ESP-NOW\r\n");
            if (!espNowStop())
            {
                systemPrintf("ERROR: Failed to stop ESP-NOW!\r\n");
                break;
            }
            _started = _started & ~WIFI_EN_START_ESP_NOW;
            if (settings.debugWifiState && _verbose)
                systemPrintf("WiFi: ESP-NOW stopped\r\n");
        }

        // Stop the promiscuous RX callback handler
        if (stopping & WIFI_EN_PROMISCUOUS_RX_CALLBACK)
        {
            if (settings.debugWifiState && _verbose)
                systemPrintf("Calling esp_wifi_set_promiscuous_rx_cb\r\n");
            status = esp_wifi_set_promiscuous_rx_cb(nullptr);
            if (status != ESP_OK)
            {
                systemPrintf("ERROR: Failed to stop WiFi promiscuous RX callback\r\n");
                break;
            }
            if (settings.debugWifiState)
                systemPrintf("WiFi: Stopped WiFi promiscuous RX callback\r\n");
            _started = _started & ~WIFI_EN_PROMISCUOUS_RX_CALLBACK;
        }

        // Stop promiscuous mode
        if (stopping & WIFI_EN_SET_PROMISCUOUS_MODE)
        {
            if (settings.debugWifiState && _verbose)
                systemPrintf("Calling esp_wifi_set_promiscuous\r\n");
            status = esp_wifi_set_promiscuous(false);
            if (status != ESP_OK)
            {
                systemPrintf("ERROR: Failed to stop WiFi promiscuous mode, status: %d\r\n", status);
                break;
            }
            if (settings.debugWifiState && _verbose)
                systemPrintf("WiFi: Promiscuous mode stopped\r\n");
            _started = _started & ~WIFI_EN_SET_PROMISCUOUS_MODE;
        }

        // Handle WiFi set channel
        if (stopping & WIFI_EN_SET_CHANNEL)
            _started = _started & ~WIFI_EN_SET_CHANNEL;

        // Stop the long range radio protocols
        if (stopping & WIFI_EN_SET_PROTOCOLS)
        {
            // Mirrors the guard on the start side above: changing the STA protocol bitmap
            // while associated forces the radio to disassociate/reconnect, dropping the
            // station's IP address. Skip it here if the station has a live connection that
            // is staying up (e.g. ESP-NOW turning off when Web Config starts) - the leftover
            // long range bit is harmless until the station's own restart/reconnect corrects it.
            bool staStayingOnline = stationOnline() && !(stopping & WIFI_STA_ONLINE);
            if (staStayingOnline)
            {
                if (settings.debugWifiState && _verbose)
                    systemPrintf("WiFi: Station remaining online, deferring long range protocol removal\r\n");
            }
            else if (!setWiFiProtocols(WIFI_IF_STA, true, false))
                break;
            _started = _started & ~WIFI_EN_SET_PROTOCOLS;
        }

        //****************************************
        // Stop the WiFi station components
        //****************************************

        // Mark the WiFi station offline
        if (stopping & WIFI_STA_ONLINE)
        {
            if (_started & WIFI_STA_ONLINE)
                systemPrintf("WiFi: Station offline!\r\n");
            _started = _started & ~WIFI_STA_ONLINE;
        }

        // Disconnect from the remote AP
        if (stopping & WIFI_STA_CONNECT_TO_REMOTE_AP)
        {
            if (!stationDisconnect())
                break;
            _started = _started & ~WIFI_STA_CONNECT_TO_REMOTE_AP;
        }

        // Handle auto reconnect
        if (stopping & WIFI_STA_DISABLE_AUTO_RECONNECT)
            _started = _started & ~WIFI_STA_DISABLE_AUTO_RECONNECT;

        // Handle WiFi station host name
        if (stopping & WIFI_STA_SET_HOST_NAME)
            _started = _started & ~WIFI_STA_SET_HOST_NAME;

        // Handle WiFi select channel
        if (stopping & WIFI_SELECT_CHANNEL)
            _started = _started & ~(stopping & WIFI_SELECT_CHANNEL);

        // Handle WiFi station select remote AP
        if (stopping & WIFI_STA_SELECT_REMOTE_AP)
            _started = _started & ~WIFI_STA_SELECT_REMOTE_AP;

        // Handle WiFi station scan
        if (stopping & WIFI_STA_START_SCAN)
            _started = _started & ~WIFI_STA_START_SCAN;

        // Stop the WiFi station radio protocols
        if (stopping & WIFI_STA_SET_PROTOCOLS)
            _started = _started & ~WIFI_STA_SET_PROTOCOLS;

        // Stop station mode
        if (stopping & (WIFI_EN_SET_MODE | WIFI_STA_SET_MODE))
        {
            // Determine which bits to clear
            mask = ~(stopping & (WIFI_EN_SET_MODE | WIFI_STA_SET_MODE));

            // Stop WiFi station if users are gone
            if (!(_started & mask & (WIFI_EN_SET_MODE | WIFI_STA_SET_MODE)))
            {
                if (!setWiFiMode(WIFI_MODE_STA, WIFI_MODE_STA))
                    break;
            }

            // Remove this WiFi station user
            _started = _started & mask;
        }

        //****************************************
        // Stop the soft AP components
        //****************************************

        // Stop soft AP mode
        // Mark the soft AP offline
        if (stopping & WIFI_AP_ONLINE)
        {
            if (softApOnline())
                systemPrintf("WiFi: Soft AP offline!\r\n");
            _started = _started & ~WIFI_AP_ONLINE;
        }

        // Stop the DNS server
        // if (stopping & _started & WIFI_AP_START_DNS_SERVER) ???
        if (stopping & WIFI_AP_START_DNS_SERVER)
        {
            if (settings.debugWifiState && _verbose)
                systemPrintf("Calling dnsServer.stop for soft AP\r\n");
            dnsServer.stop();
            _started = _started & ~WIFI_AP_START_DNS_SERVER;
        }

        // Handle the soft AP host name
        if (stopping & WIFI_AP_SET_HOST_NAME)
            _started = _started & ~WIFI_AP_SET_HOST_NAME;

        // Stop soft AP mode
        if (stopping & WIFI_AP_SET_MODE)
        {
            if (!setWiFiMode(WIFI_MODE_AP, WIFI_MODE_AP))
                break;
            _started = _started & ~WIFI_AP_SET_MODE;
        }

        // Disable the radio protocols for soft AP
        if (stopping & WIFI_AP_SET_PROTOCOLS)
            _started = _started & ~WIFI_AP_SET_PROTOCOLS;

        // Stop using the soft AP IP address
        if (stopping & WIFI_AP_SET_IP_ADDR)
            _started = _started & ~WIFI_AP_SET_IP_ADDR;

        // Stop use of SSID and password
        if (stopping & WIFI_AP_SET_SSID_PASSWORD)
        {
            _started = _started & ~WIFI_AP_SET_SSID_PASSWORD;
            if (_apSsid)
                _apSsid[0] = 0;
        }

        stillRunning = _started;

        //****************************************
        // Channel reset
        //****************************************

        // Reset the channel if all components are stopped. A resumed start keeps the channel chosen
        // by its scan: the station is not online yet while it waits for its IP address.
        if ((!resuming) && (softApOnline() == false) && (stationOnline() == false))
        {
            wifiChannel = 0;
            _usingDefaultChannel = true;
        }

        //****************************************
        // Delay to allow mDNS to shutdown and restart properly
        //****************************************

        if (stopping)
            delay(100);

        //****************************************
        // Display the items already started and being started
        //****************************************

        if (settings.debugWifiState && _verbose && _started)
            displayComponents("Started", _started);

        if (settings.debugWifiState && _verbose && startingNow)
            displayComponents("Starting", startingNow);

        //****************************************
        // Start the radio operations
        //****************************************

        // Start the soft AP mode
        if (starting & WIFI_AP_SET_MODE)
        {
            if (!setWiFiMode(WIFI_MODE_AP, 0))
                break;
            _started = _started | WIFI_AP_SET_MODE;
        }

        // Start the station mode
        if (starting & (WIFI_EN_SET_MODE | WIFI_STA_SET_MODE))
        {
            if (!setWiFiMode(WIFI_MODE_STA, 0))
                break;
            _started = _started | (starting & (WIFI_EN_SET_MODE | WIFI_STA_SET_MODE));
        }

        // Start the soft AP protocols
        if (starting & WIFI_AP_SET_PROTOCOLS)
        {
            if (!setWiFiProtocols(WIFI_IF_AP, true, false))
                break;
            _started = _started | WIFI_AP_SET_PROTOCOLS;
        }

        // Start the WiFi station radio protocols
        if (starting & (WIFI_EN_SET_PROTOCOLS | WIFI_STA_SET_PROTOCOLS))
        {
            // The long range protocol changes the beacon's basic rate set in a way that
            // makes the soft AP invisible to phones, so only request it for ESP-NOW when
            // the soft AP is not also online.
            //
            // Changing the STA protocol bitmap - adding OR removing the long range bit -
            // while the station is actively associated forces the radio to disassociate
            // and reconnect, dropping the station's IP address. This bites us in both
            // directions: enabling ESP-NOW while already connected (avoided below by
            // skipping the call), and disabling ESP-NOW earlier having left a stale long
            // range bit that this same call would then try to clear. So if the station is
            // already online and this isn't its own fresh bring-up (WIFI_STA_SET_PROTOCOLS),
            // leave the bitmap alone entirely - the station's next real restart/reconnect
            // (via WIFI_STA_SET_PROTOCOLS) will set the correct final protocol set anyway.
            bool staOnline = stationOnline();
            bool staStartingFresh = starting & WIFI_STA_SET_PROTOCOLS;
            if (staOnline && !staStartingFresh)
            {
                if (settings.debugWifiState && _verbose)
                    systemPrintf("WiFi: Station already online, deferring long range protocol change\r\n");
            }
            else
            {
                bool apOnline = (starting | (_started & ~stopping)) & WIFI_AP_ONLINE;
                bool lrEnable =
                    ((starting & WIFI_EN_SET_PROTOCOLS) && !apOnline && !staOnline) ? true : false;
                if (!setWiFiProtocols(WIFI_IF_STA, true, lrEnable))
                    break;
            }
            _started = _started | (starting & (WIFI_EN_SET_PROTOCOLS | WIFI_STA_SET_PROTOCOLS));
        }

        // Scan for remote APs. The scan runs in the background: leave and continue here on a later call
        // (update()) once it is done, so the main loop isn't held for the seconds a scan takes.
        if (starting & WIFI_STA_START_SCAN)
        {
            int16_t apCount;

            if (_scanRunning == false)
            {
                if (settings.debugWifiState && _verbose)
                    systemPrintf("channel: %d\r\n", channel);

                systemPrintln("Scanning for WiFi...");
                apCount = stationScanStart(channel) ? WIFI_SCAN_RUNNING : WIFI_SCAN_FAILED;
            }
            else
                apCount = stationScanCheck();

            if (apCount == WIFI_SCAN_RUNNING)
            {
                _startPending = true;
                break;
            }
            _started = _started | WIFI_STA_START_SCAN;

            // Determine if WiFi scan failed, stop WiFi station startup
            if (apCount < 0)
            {
                starting &= ~WIFI_STA_FAILED_SCAN;
                notStarted |= WIFI_STA_FAILED_SCAN;
            }
        }

        // Select an AP from the list
        if (starting & WIFI_STA_SELECT_REMOTE_AP)
        {
            channel = stationSelectAP(_apCount, false);
            _started = _started | WIFI_STA_SELECT_REMOTE_AP;
            if (channel == 0)
            {
                // Report the channel only when the scan was limited to one channel
                if (wifiLastScanChannel)
                    systemPrintf("WiFi STA: No matching remote AP found on channel %d!\r\n", wifiLastScanChannel);
                else
                    systemPrintf("WiFi STA: No matching remote AP found!\r\n");
                wifiStationLastFailure = WIFI_STA_FAILURE_NOT_FOUND;
                wifiStationFailureCount++;

                // Stop bringing up WiFi station
                starting &= ~WIFI_STA_NO_REMOTE_AP;
                notStarted |= WIFI_STA_FAILED_SCAN;
            }
        }

        // Finish the channel selection
        if (starting & WIFI_SELECT_CHANNEL)
        {
            _started = _started | (starting & WIFI_SELECT_CHANNEL);
            if (channel && (starting & WIFI_STA_START_SCAN))
            {
                if (settings.debugWifiState && _verbose)
                    systemPrintf("Channel: %d, determined by remote AP scan\r\n", channel);
            }

            // Use the default channel if necessary
            if (!channel)
                channel = WIFI_DEFAULT_CHANNEL;
            wifiChannel = channel;

            // Save the updated channel
            if (settings.wifiChannel != wifiChannel)
            {
                settings.wifiChannel = wifiChannel;
                recordSystemSettings();
            }

            // Display the selected channel
            if (settings.debugWifiState)
                systemPrintf("Channel: %d selected\r\n", wifiChannel);
        }

        //****************************************
        // Start the soft AP components
        //****************************************

        // Set the soft AP subnet mask, IP, gateway, DNS, and first DHCP addresses
        if (starting & WIFI_AP_SET_IP_ADDR)
        {
            if (!softApSetIpAddress(_apIpAddress.toString().c_str(), _apSubnetMask.toString().c_str(),
                                    _apGatewayAddress.toString().c_str(), _apDnsAddress.toString().c_str(),
                                    _apFirstDhcpAddress.toString().c_str()))
            {
                break;
            }
            _started = _started | WIFI_AP_SET_IP_ADDR;
        }

        // Set the soft AP SSID and password
        if (starting & WIFI_AP_SET_SSID_PASSWORD)
        {
            // Append the last four digits of the MAC address
            if (strlen(_apSsid) == 0)
            {
                if (otaLocalApActive)
                    snprintf(_apSsid, SSID_LENGTH, "%s", wifiSoftApSsid); // Already includes the serial number
                else
                    snprintf(_apSsid, SSID_LENGTH, "%s %s", wifiSoftApSsid, serialNumber);
                _apSsid[SSID_LENGTH - 1] = 0;
            }

            // Set the soft AP SSID and password
            if (!softApSetSsidPassword(_apSsid, wifiSoftApPassword))
                break;
            _started = _started | WIFI_AP_SET_SSID_PASSWORD;
        }

        // Get the soft AP MAC address
        WiFi.AP.macAddress(_apMacAddress);

        // Set the soft AP host name
        if (starting & WIFI_AP_SET_HOST_NAME)
        {
            const char *hostName = &settings.mdnsHostName[0];

            // Display the host name
            if (settings.debugWifiState && _verbose)
                systemPrintf("Host name: %s\r\n", hostName);

            // Set the host name
            if (!softApSetHostName(hostName))
                break;
            _started = _started | WIFI_AP_SET_HOST_NAME;
        }

        // Start the DNS server
        if (starting & WIFI_AP_START_DNS_SERVER)
        {
            if (settings.debugWifiState || settings.debugWebServer)
                systemPrintf("Starting DNS on soft AP\r\n");
            if (dnsServer.start(53, "*", WiFi.softAPIP()) == false)
            {
                systemPrintf("ERROR: Failed to start DNS Server for soft AP\r\n");
                break;
            }
            if (settings.debugWifiState)
                systemPrintf("DNS Server started for soft AP\r\n");
            _started = _started | WIFI_AP_START_DNS_SERVER;
        }

        // Mark the soft AP as online
        if (starting & WIFI_AP_ONLINE)
        {
            _started = _started | WIFI_AP_ONLINE;

            // Display the soft AP status
            systemPrintf("WiFi: Soft AP online, SSID: %s (%s)%s%s\r\n", _apSsid ? _apSsid : "",
                         _apIpAddress.toString().c_str(), wifiSoftApPassword ? ", Password: " : "",
                         secretMask(wifiSoftApPassword));
        }

        //****************************************
        // Start the WiFi station components
        //****************************************

        // Set the host name
        if (starting & WIFI_STA_SET_HOST_NAME)
        {
            const char *hostName = &settings.mdnsHostName[0];

            // Display the host name
            if (settings.debugWifiState && _verbose)
                systemPrintf("Host name: %s\r\n", hostName);

            // Set the host name
            if (!stationHostName(hostName))
                break;
            _started = _started | WIFI_STA_SET_HOST_NAME;
        }

        // Disable auto reconnect
        if (starting & WIFI_STA_DISABLE_AUTO_RECONNECT)
        {
            if (!WiFi.setAutoReconnect(false))
            {
                systemPrintf("ERROR: Failed to disable auto-reconnect!\r\n");
                break;
            }
            _started = _started | WIFI_STA_DISABLE_AUTO_RECONNECT;
            if (settings.debugWifiState)
                systemPrintf("WiFi auto-reconnect disabled\r\n");
        }

        // Connect to the remote AP
        if (starting & WIFI_STA_CONNECT_TO_REMOTE_AP)
        {
            if (!stationConnectAP())
            {
                wifiStationLastFailure = WIFI_STA_FAILURE_CONNECT;
                wifiStationFailureCount++;
                break;
            }
            _started = _started | WIFI_STA_CONNECT_TO_REMOTE_AP;
            _staConnectMsec = millis();
        }

        // Wait for an IP address. Leave and check again on a later call (update()) rather than holding the
        // main loop while the AP connects and DHCP answers.
        if ((starting & WIFI_STA_ONLINE) && (_started & WIFI_STA_CONNECT_TO_REMOTE_AP))
        {
            IPAddress ipAddress;

            ipAddress = WiFi.STA.localIP();
            if (!(uint32_t)ipAddress)
            {
                if ((millis() - _staConnectMsec) < WIFI_IP_ADDRESS_TIMEOUT_MSEC)
                {
                    _startPending = true;
                    break;
                }
                systemPrintf("ERROR: Failed to get WiFi station IP address!\r\n");
                wifiStationLastFailure = WIFI_STA_FAILURE_CONNECT;
                wifiStationFailureCount++;

                // Disconnect, so the next attempt scans and connects again
                stationDisconnect();
                notStarted |= WIFI_STA_RECONNECT;
                break;
            }

            // Wait for the station MAC address to be set
            while (!_staMacAddress[0])
                delay(1);

            // Save the IP address. The GOT_IP event handler also sets it, but runs in another task and
            // may not have run yet.
            _staIpAddress = ipAddress;
            _staHasIp = true;
            _staIpType = (_staIpAddress.type() == IPv4) ? '4' : '6';
        }

        // Mark the station online
        if (starting & WIFI_STA_ONLINE)
        {
            _started = _started | WIFI_STA_ONLINE;
            wifiStationLastFailure = WIFI_STA_FAILURE_NONE;
            systemPrintf("WiFi: Station online (%s: %s)\r\n", _staRemoteApSsid, _staIpAddress.toString().c_str());
        }

        //****************************************
        // Start the ESP-NOW components
        //****************************************

        // Select the ESP-NOW channel
        if (starting & WIFI_EN_SET_CHANNEL)
        {
            if (settings.debugWifiState && _verbose)
                systemPrintf("Calling esp_wifi_get_channel\r\n");
            status = esp_wifi_get_channel(&primaryChannel, &secondaryChannel);
            if (status != ESP_OK)
            {
                systemPrintf("ERROR: Failed to get the WiFi channels, status: %d\r\n", status);
                break;
            }
            if (settings.debugWifiState && _verbose)
            {
                systemPrintf("primaryChannel: %d\r\n", primaryChannel);
                systemPrintf("secondaryChannel: %d (%s)\r\n", secondaryChannel,
                             (secondaryChannel == WIFI_SECOND_CHAN_NONE)
                                 ? "None"
                                 : ((secondaryChannel == WIFI_SECOND_CHAN_ABOVE) ? "Above" : "Below"));
            }

            // Set the ESP-NOW channel
            if (primaryChannel != wifiChannel)
            {
                if (settings.debugWifiState && _verbose)
                    systemPrintf("Calling esp_wifi_set_channel\r\n");
                status = esp_wifi_set_channel(wifiChannel, WIFI_SECOND_CHAN_NONE);
                if (status != ESP_OK)
                {
                    systemPrintf("ERROR: Failed to set WiFi primary channel to %d, status: %d\r\n", wifiChannel,
                                 status);
                    break;
                }
                if (settings.debugWifiState)
                    systemPrintf("WiFi: Set channel %d\r\n", wifiChannel);
            }
            _started = _started | WIFI_EN_SET_CHANNEL;
        }

        // Set promiscuous mode
        if (starting & WIFI_EN_SET_PROMISCUOUS_MODE)
        {
            if (settings.debugWifiState && _verbose)
                systemPrintf("Calling esp_wifi_set_promiscuous\r\n");
            status = esp_wifi_set_promiscuous(true);
            if (status != ESP_OK)
            {
                systemPrintf("ERROR: Failed to set WiFi promiscuous mode, status: %d\r\n", status);
                break;
            }
            if (settings.debugWifiState && _verbose)
                systemPrintf("WiFi: Enabled promiscuous mode\r\n");
            _started = _started | WIFI_EN_SET_PROMISCUOUS_MODE;
        }

        // Set promiscuous receive callback to get RSSI of action frames
        if (starting & WIFI_EN_PROMISCUOUS_RX_CALLBACK)
        {
            if (settings.debugWifiState && _verbose)
                systemPrintf("Calling esp_wifi_set_promiscuous_rx_cb\r\n");
            status = esp_wifi_set_promiscuous_rx_cb(wifiPromiscuousRxHandler);
            if (status != ESP_OK)
            {
                systemPrintf("ERROR: Failed to set the WiFi promiscuous RX callback, status: %d\r\n", status);
                break;
            }
            if (settings.debugWifiState && _verbose)
                systemPrintf("WiFi: Promiscuous RX callback established\r\n");
            _started = _started | WIFI_EN_PROMISCUOUS_RX_CALLBACK;
        }

        // Start ESP-NOW
        if (starting & WIFI_EN_START_ESP_NOW)
        {
            if (settings.debugWifiState && _verbose)
                systemPrintf("Calling espNowStart\r\n");
            if (!espNowStart())
            {
                systemPrintf("ERROR: Failed to start ESP-NOW\r\n");
                break;
            }
            if (settings.debugWifiState)
                systemPrintf("WiFi: ESP-NOW started\r\n");
            _started = _started | WIFI_EN_START_ESP_NOW;
        }

        // Mark ESP-NOW online
        if (starting & WIFI_EN_ESP_NOW_ONLINE)
        {
            // Wait for the station MAC address to be set
            while (!_staMacAddress[0])
                delay(1);

            // Display the ESP-NOW MAC address
            _started = _started | WIFI_EN_ESP_NOW_ONLINE;
            systemPrintf("WiFi: ESP-NOW online (%02X:%02X:%02X:%02X:%02X:%02X, channel: %d)\r\n", _staMacAddress[0],
                         _staMacAddress[1], _staMacAddress[2], _staMacAddress[3], _staMacAddress[4], _staMacAddress[5],
                         wifiChannel);
        }
    } while (0);

    //****************************************
    // Display the items that were not stopped
    //****************************************
    if (settings.debugWifiState && _verbose)
    {
        systemPrintf("0x%08x: stopping\r\n", stopping);
        systemPrintf("0x%08x: stillRunning\r\n", stillRunning);
    }

    // Determine which components were not stopped
    stopping &= stillRunning;
    if (settings.debugWifiState && stopping && !_startPending)
        displayComponents("ERROR: Items NOT stopped", stopping);

    //****************************************
    // Display the items that were not started
    //****************************************

    if (settings.debugWifiState && _verbose)
    {
        systemPrintf("0x%08x: startingNow\r\n", startingNow);
        systemPrintf("0x%08x: _started\r\n", _started);
    }
    startingNow &= ~_started;
    if (settings.debugWifiState && startingNow && !_startPending)
        displayComponents("ERROR: Items NOT started", startingNow);

    //****************************************
    // Display the items that were not started
    //****************************************

    if (settings.debugWifiState && _verbose)
    {
        systemPrintf("0x%08x: startingNow\r\n", startingNow);
        systemPrintf("0x%08x: _started\r\n", _started);
    }

    // Clear the items that were not started
    _started = _started & ~notStarted;

    if (settings.debugWifiState && _verbose && _started)
        displayComponents("Started items", _started);

    // Set the online flags
    wifiEspNowOnline = espNowOnline();
    wifiSoftApOnline = softApOnline();
    wifiStationOnline = stationOnline();

    // Return the enable status
    bool enabled = ((_started & allOnline) == expected);
    if (settings.debugWifiState && !enabled && !_startPending)
        systemPrintf("ERROR: RTK_WIFI::stopStart failed!\r\n");
    if (settings.debugWifiState && _verbose)
    {
        systemPrintf("WiFi: RTK_WIFI::stopStart returning; %s\r\n", enabled ? "true" : "false");
        if (enabled == false)
        {
            systemPrintf("    0x%08x: _started\r\n", _started);
            systemPrintf("    0x%08x: allOnline\r\n", allOnline);
            systemPrintf("    0x%08x: (_started & allOnline)\r\n", (_started & allOnline));
            systemPrintf("    0x%08x: expected\r\n", expected);
        }

        reportHeapNow(true);
    }
    return enabled;
}

//*********************************************************************
// Test the WiFi modes
void RTK_WIFI::test(uint32_t testDurationMsec)
{
    uint32_t currentMsec;
    bool disconnectFirst;
    static uint32_t lastScanMsec = -(1000 * 1000);
    int rand;

    // Delay the mode change until after the WiFi scan completes
    currentMsec = millis();
    if (_scanRunning)
        lastScanMsec = currentMsec;

    // Check if it time for a mode change
    else if ((currentMsec - lastScanMsec) < testDurationMsec)
        return;

    // Perform the test
    lastScanMsec = currentMsec;

    // Get a random number
    rand = random() & 0x1f;
    disconnectFirst = (rand & 0x10) ? true : false;

    // Determine the next actions
    switch (rand)
    {
    default:
        lastScanMsec = currentMsec - (1000 * 1000);
        break;

    case 0:
        systemPrintf("--------------------  %d: All Stop  --------------------\r\n", rand);
        enable(false, false, false, __FILE__, __LINE__);
        break;

    case 1:
        systemPrintf("--------------------  %d: STA Start  -------------------\r\n", rand);
        enable(false, false, true, __FILE__, __LINE__);
        break;

    case 2:
        systemPrintf("--------------------  %d: STA Disconnect  --------------\r\n", rand);
        wifi.stationDisconnect();
        break;

    case 4:
        systemPrintf("--------------------  %d: Soft AP Start  -------------------\r\n", rand);
        enable(false, true, false, __FILE__, __LINE__);
        break;

    case 5:
        systemPrintf("--------------------  %d: Soft AP & STA Start  --------------------\r\n", rand);
        enable(false, true, true, __FILE__, __LINE__);
        break;

    case 6:
        systemPrintf("--------------------  %d: Soft AP Start, STA Disconnect  -------------------\r\n", rand);
        if (disconnectFirst)
            wifi.stationDisconnect();
        enable(false, true, false, __FILE__, __LINE__);
        if (!disconnectFirst)
            wifi.stationDisconnect();
        break;

    case 8:
        systemPrintf("--------------------  %d: ESP-NOW Start  --------------------\r\n", rand);
        enable(true, false, false, __FILE__, __LINE__);
        break;

    case 9:
        systemPrintf("--------------------  %d: ESP-NOW & STA Start  -------------------\r\n", rand);
        enable(true, false, true, __FILE__, __LINE__);
        break;

    case 0xa:
        systemPrintf("--------------------  %d: ESP-NOW Start, STA Disconnect  --------------\r\n", rand);
        if (disconnectFirst)
            wifi.stationDisconnect();
        enable(true, false, false, __FILE__, __LINE__);
        if (!disconnectFirst)
            wifi.stationDisconnect();
        break;

    case 0xc:
        systemPrintf("--------------------  %d: ESP-NOW & Soft AP Start  -------------------\r\n", rand);
        enable(true, true, false, __FILE__, __LINE__);
        break;

    case 0xd:
        systemPrintf("--------------------  %d: ESP-NOW, Soft AP & STA Start  --------------------\r\n", rand);
        enable(true, true, true, __FILE__, __LINE__);
        break;

    case 0xe:
        systemPrintf("--------------------  %d: ESP-NOW & Soft AP Start, STA Disconnect  -------------------\r\n",
                     rand);
        if (disconnectFirst)
            wifi.stationDisconnect();
        enable(true, true, false, __FILE__, __LINE__);
        if (!disconnectFirst)
            wifi.stationDisconnect();
        break;
    }
}

//*********************************************************************
// Enable or disable verbose debug output
// Inputs:
//   enable: Set true to enable verbose debug output
// Outputs:
//   Return the previous enable value
bool RTK_WIFI::verbose(bool enable)
{
    bool oldVerbose;

    oldVerbose = _verbose;
    _verbose = enable;
    return oldVerbose;
}

//*********************************************************************
// Verify the WiFi tables
void RTK_WIFI::verifyTables()
{
    // Verify the authorization name table
    if (WIFI_AUTH_MAX != wifiAuthorizationNameEntries)
    {
        // https://github.com/espressif/esp-idf/blob/master/components/esp_wifi/include/esp_wifi_types_generic.h#L86
        systemPrintf(
            "ERROR: Fix wifiAuthorizationName list (%d) to match wifi_auth_mode_t (%d) in esp_wifi_types.h!\r\n",
            wifiAuthorizationNameEntries, WIFI_AUTH_MAX);
        reportFatalError("Fix wifiAuthorizationName list to match wifi_auth_mode_t in esp_wifi_types.h!");
    }

    // Verify the start name table
    if (WIFI_MAX_START != (1 << wifiStartNamesEntries))
    {
        systemPrintf("ERROR: Fix wifiStartNames list to match list of defines!\r\n");
        reportFatalError("Fix wifiStartNames list to match list of defines!!");
    }
}

//*********************************************************************
// Web Config WiFi scan: list the networks the device can see so the user can pick an SSID
//*********************************************************************

static wifi_mode_t wifiWebScanStartMode;

// Start a scan for the Web Config page. The results follow as wifiScanResults,<list>,
// Outputs:
//   Returns nullptr when the scan started, otherwise the reason it did not
const char *wifiWebScanStart()
{
    if (wifiWebScanRunning)
        return nullptr; // Already scanning, the results go to the page when done

    // Scanning needs the radio on, use the WiFi the page is connected over
    wifiWebScanStartMode = WiFi.getMode();
    if (wifiWebScanStartMode == WIFI_MODE_NULL)
        return "WiFi Off";

    // The station's own scan or connection attempt is using the radio
    if (wifi.startPending())
        return "Busy";

    // Scan all channels. When the soft AP is on, the radio returns to its channel between
    // the channels scanned, so the page stays connected.
    wifiWebScanRunning = true;
    int16_t status = WiFi.scanNetworks(true,     // async
                                       false,    // show_hidden
                                       false,    // passive
                                       300,      // max_ms_per_chan
                                       0,        // all channels
                                       nullptr,  // ssid *
                                       nullptr); // bssid *
    if (status != WIFI_SCAN_RUNNING)
    {
        systemPrintf("ERROR: WiFi scan failed to start, status: %d!\r\n", status);
        wifiWebScanRunning = false;
        return "Scan Failed";
    }
    systemPrintln("Scanning for WiFi networks for Web Config...");
    return nullptr;
}

// Check the Web Config scan, called from the main loop. When it is done, send the networks
// found, strongest first, one entry per SSID: wifiScanResults,<entry>;<entry>;...,
// Each entry is <SSID in hex>:<RSSI>:<1 if open, 0 if secured>. The SSID is sent in hex because it
// may hold any character, including the commas that separate the message fields.
void wifiWebScanUpdate()
{
    if (wifiWebScanRunning == false)
        return;

    int16_t apCount = WiFi.scanComplete();
    if (apCount == WIFI_SCAN_RUNNING)
        return;
    wifiWebScanRunning = false;

    if (apCount < 0)
    {
        systemPrintf("ERROR: WiFi scan failed, status: %d!\r\n", apCount);
        webServerSendString("wifiScanError,Scan Failed,");
    }
    else
    {
        // Build the list: 16 strongest SSIDs at most, each up to 64 hex digits plus the RSSI and flag
        const int maxEntries = 16;
        const size_t length = 20 + maxEntries * (64 + 12);
        char *message = (char *)rtkMalloc(length, "WiFi scan results");
        if (message == nullptr)
            webServerSendString("wifiScanError,No Memory,");
        else
        {
            bool used[apCount];
            memset(used, 0, sizeof(used));
            strcpy(message, "wifiScanResults,");
            size_t offset = strlen(message);
            int entries = 0;

            while (entries < maxEntries)
            {
                // Find the strongest AP not yet listed
                int best = -1;
                for (int ap = 0; ap < apCount; ap++)
                {
                    if (used[ap])
                        continue;
                    if ((best < 0) || (WiFi.RSSI(ap) > WiFi.RSSI(best)))
                        best = ap;
                }
                if (best < 0)
                    break;
                used[best] = true;

                // Skip hidden networks and SSIDs already listed by a stronger AP
                String ssid = WiFi.SSID(best);
                if (ssid.length() == 0)
                    continue;
                bool duplicate = false;
                for (int ap = 0; ap < apCount; ap++)
                {
                    if (used[ap] && (ap != best) && (WiFi.SSID(ap) == ssid) && (WiFi.RSSI(ap) >= WiFi.RSSI(best)))
                    {
                        duplicate = true;
                        break;
                    }
                }
                if (duplicate)
                    continue;

                // Add the entry
                if (entries)
                    message[offset++] = ';';
                for (size_t i = 0; (i < ssid.length()) && (i < 32); i++)
                    offset += snprintf(&message[offset], length - offset, "%02x", (uint8_t)ssid[i]);
                offset += snprintf(&message[offset], length - offset, ":%d:%d", WiFi.RSSI(best),
                                   (WiFi.encryptionType(best) == WIFI_AUTH_OPEN) ? 1 : 0);
                entries++;
            }
            snprintf(&message[offset], length - offset, ",");
            systemPrintf("WiFi scan found %d networks\r\n", entries);
            webServerSendString(message);
            rtkFree(message, "WiFi scan results");
        }
    }

    // Release the results unless the station started a scan of its own meanwhile and is
    // reading them, then put the radio back the way it was
    if (wifi.startPending() == false)
        WiFi.scanDelete();
    if ((wifiWebScanStartMode & WIFI_MODE_STA) == 0)
    {
        if ((wifiStationRunning == false) && (wifiEspNowRunning == false))
            WiFi.mode(wifiWebScanStartMode);
    }
}

#endif // COMPILE_WIFI
