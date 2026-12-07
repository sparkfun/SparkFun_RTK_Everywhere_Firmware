/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
  ESPNOW.ino

  Handle the ESP-NOW events
  Use ESP NOW protocol to transmit RTCM between RTK Products via 2.4GHz
  ESP-NOW start and stop based upon example 4_9_ESP_NOW in hw EVK repo

  How pairing works:
    1. Device enters pairing mode
    2. Device adds the broadcast MAC (all 0xFFs) as peer
    3. Device waits for incoming pairing packet from remote
    4. If valid pairing packet received, add peer, immediately transmit
       a pairing packet to that peer and exit.

  ESP NOW is bare metal, there is no guaranteed packet delivery. For RTCM
  byte transmissions using ESP NOW:
  * We don't care about dropped packets or packets out of order.  The GNSS
    checks the integrity of the RTCM packet.
  * We don't care if the ESP NOW packet is corrupt or not. RTCM has its own
    CRC. RTK needs valid RTCM once every few seconds so a single dropped
    frame is not critical.
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#ifdef COMPILE_ESPNOW

//****************************************
// Types
//****************************************

// Create a struct for ESP NOW pairing
typedef struct _ESP_NOW_PAIR_MESSAGE
{
    uint8_t macAddress[6];
    bool encrypt;
    uint8_t channel;
    uint8_t crc; // Simple check - add MAC together and limit to 8 bit
} ESP_NOW_PAIR_MESSAGE;

//****************************************
// Locals
//****************************************

uint16_t espNowBytesSent;    // May be more than 255
unsigned long espNowLastAdd; // Tracks how long since the last byte was added to the outgoing buffer
unsigned long espNowLastRssiUpdate;
uint8_t espNowOutgoing[250];  // ESP NOW has max of 250 characters
uint8_t espNowOutgoingSpot;   // ESP Now has a max of 250 characters
uint8_t espNowReceivedMAC[6]; // Holds the MAC received during pairing
ESPNOWState espNowState;
ESPNOWState espNowPrePairingState;

//*********************************************************************
// Add a peer to the ESP-NOW network
esp_err_t espNowAddPeer(const uint8_t *peerMac, bool encrypt)
{
    esp_now_peer_info_t peerInfo;

    // Describe the peer
    memcpy(peerInfo.peer_addr, peerMac, 6);
    peerInfo.channel = 0;
    peerInfo.ifidx = WIFI_IF_STA;
    peerInfo.encrypt = false;

    // Add the peer
    if (settings.debugEspNow)
        systemPrintf("Calling esp_now_add_peer\r\n");
    esp_err_t result = esp_now_add_peer(&peerInfo);
    if (result != ESP_OK)
    {
        systemPrintf("ERROR: Failed to add ESP-NOW peer %02X:%02X:%02X:%02X:%02X:%02X, result: %d (%s)\r\n", peerMac[0],
                     peerMac[1], peerMac[2], peerMac[3], peerMac[4], peerMac[5], result, esp_err_to_name(result));
    }
    else if (settings.debugEspNow)
        systemPrintf("Added ESP-NOW peer %02X:%02X:%02X:%02X:%02X:%02X\r\n", peerMac[0], peerMac[1], peerMac[2],
                     peerMac[3], peerMac[4], peerMac[5]);
    return result;
}

//*********************************************************************
// Add a given MAC address to the peer list
esp_err_t espNowAddPeer(const uint8_t *peerMac)
{
    return espNowAddPeer(peerMac, true); // Encrypt by default
}

//*********************************************************************
// Start ESP-NOW if needed, put ESP-NOW into broadcast state
void espNowBeginPairing()
{
    if (settings.enableEspNow == false)
    {
        settings.enableEspNow = true;
        recordSystemSettings();

        if (settings.debugEspNow)
            systemPrintln("espNowBeginPairing enabling ESP-NOW");
    }

    // Start ESP-NOW if necessary
    wifiEspNowOn(__FILE__, __LINE__);

    // If this device has been paired to other units, the broadcastMAC is not yet enabled. Enable it for pairing.
    if (esp_now_is_peer_exist(espNowBroadcastAddr) == false)
    {
        // Add the broadcast peer
        esp_err_t result = espNowAddPeer(espNowBroadcastAddr);
        if (settings.debugEspNow == true)
        {
            if (result != ESP_OK)
                systemPrintln("Failed to add broadcast peer");
            else
                systemPrintln("Broadcast peer added");
        }
    }

    espNowPrePairingState =
        espNowState; // Once pairing is completed or canceled, we will need to return to the original state

    // Start the shared 30s pairing window - see espNowPairingStartTime's declaration
    espNowPairingStartTime = millis();

    espNowSetState(ESPNOW_PAIRING);
}

//*********************************************************************
// Determine if ESP-NOW is paired
bool espNowIsPaired()
{
    return (espNowState == ESPNOW_PAIRED);
}

bool espNowIsPairing()
{
    return (espNowState == ESPNOW_PAIRING);
}

bool espNowIsBroadcasting()
{
    return (espNowState == ESPNOW_BROADCASTING);
}

//*********************************************************************
// Callback when data is received
void espNowOnDataReceived(const esp_now_recv_info *mac, const uint8_t *incomingData, int len)
{
    //    typedef struct esp_now_recv_info {
    //        uint8_t * src_addr;             // Source address of ESPNOW packet
    //        uint8_t * des_addr;             // Destination address of ESPNOW packet
    //        wifi_pkt_rx_ctrl_t * rx_ctrl;   // Rx control info of ESPNOW packet
    //    } esp_now_recv_info_t;

    // Display the packet
    if (settings.debugEspNow == true)
    {
        systemPrintf(
            "*** ESP-NOW: RX %02X:%02X:%02X:%02X:%02X:%02X --> %02X:%02X:%02X:%02X:%02X:%02X, %d bytes, rssi: %d\r\n",
            mac->src_addr[0], mac->src_addr[1], mac->src_addr[2], mac->src_addr[3], mac->src_addr[4], mac->src_addr[5],
            mac->des_addr[0], mac->des_addr[1], mac->des_addr[2], mac->des_addr[3], mac->des_addr[4], mac->des_addr[5],
            len, packetRSSI);
    }

    if (espNowState == ESPNOW_PAIRING)
    {
        ESP_NOW_PAIR_MESSAGE pairMessage;
        if (len == sizeof(pairMessage)) // First error check
        {
            memcpy(&pairMessage, incomingData, len);

            // Compute the CRC
            uint8_t tempCRC = 0;
            for (int x = 0; x < 6; x++)
                tempCRC += pairMessage.macAddress[x];

            // Check the CRC
            if (tempCRC == pairMessage.crc)
            {
                // Valid CRC, save the MAC address
                memcpy(&espNowReceivedMAC, pairMessage.macAddress, 6);
                espNowSetState(ESPNOW_MAC_RECEIVED);
            }
            // else Pair CRC failed
        }
    }
    else
    {
        espNowRSSI = packetRSSI; // Record this packet's RSSI as an ESP NOW packet

        // We've just received ESP-NOW data. We assume this is RTCM and push it directly to the GNSS.
        // Determine if ESPNOW is the correction source
        // This callback runs in the WiFi/ESP-NOW task context, independent of the main loop() -
        // it can fire at any time, including while a firmware update is blocking loop() and using
        // the same GNSS UART for its own reads/writes. Skip the push while that's happening so the
        // two don't interleave and corrupt each other (tasksStopGnssUart() only stops the loop()-
        // driven consumers/producers, not this async callback).
        if (correctionLastSeen(CORR_ESPNOW) && (online.otaClient == false))
        {
            // Pass RTCM bytes (presumably) from ESP NOW out ESP32-UART to GNSS
            gnss->pushRawData((uint8_t *)incomingData, len);
            sempParseNextBytes(rtcmParse, (uint8_t *)incomingData, len); // Parse the data for RTCM1005/1006

            if ((settings.debugEspNow == true || settings.debugCorrections == true) && !inMainMenu)
                systemPrintf("ESPNOW received %d RTCM bytes, pushed to GNSS, RSSI: %d\r\n", len, espNowRSSI);
        }
        else
        {
            if ((settings.debugEspNow == true || settings.debugCorrections == true) && !inMainMenu)
                systemPrintf("ESPNOW received %d RTCM bytes, NOT pushed due to priority, RSSI: %d\r\n", len,
                             espNowRSSI);
        }

        espNowIncomingRTCM = true; // Display a download icon
        espNowLastRssiUpdate = millis();
    }
}

//*********************************************************************
// Buffer RTCM data and send to ESP-NOW peer
void espNowProcessRTCM(byte incoming)
{
    // If we are paired,
    // Or if the radio is broadcasting
    // Then add bytes to the outgoing buffer
    if (espNowState == ESPNOW_PAIRED || espNowState == ESPNOW_BROADCASTING)
    {
        // Move this byte into ESP NOW to send buffer
        espNowOutgoing[espNowOutgoingSpot++] = incoming;
        espNowLastAdd = millis();
    }

    // Send buffer when full
    if (espNowOutgoingSpot == sizeof(espNowOutgoing))
    {
        espNowOutgoingSpot = 0; // Wrap

        if (espNowState == ESPNOW_PAIRED)
            esp_now_send(0, (uint8_t *)&espNowOutgoing, sizeof(espNowOutgoing)); // Send packet to all peers
        else // if (espNowState == ESPNOW_BROADCASTING)
        {
            esp_now_send(espNowBroadcastAddr, (uint8_t *)&espNowOutgoing,
                         sizeof(espNowOutgoing)); // Send packet via broadcast
        }

        delay(10); // We need a small delay between sending multiple packets

        espNowBytesSent += sizeof(espNowOutgoing);

        espNowOutgoingRTCM = true;
    }
}

//*********************************************************************
// Update the state of the ESP Now state machine
//
//      +---------------------+
//      |     ESPNOW_OFF      |
//      +---------------------+
//          |             |
//          |             | No pairs listed
//          |             V
//          |  +---------------------+
//          |  | ESPNOW_BROADCASTING |
//          |  +---------------------+
//          |             |
//          |             |
//          |             V
//          |  +--------------------+
//          |  |   ESPNOW_PAIRING   |
//          |  +--------------------+
//          |             |
//          |             |
//          |             V
//          |  +---------------------+
//          |  | ESPNOW_MAC_RECEIVED |
//          |  +---------------------+
//          |             |
//          |             |
//          |             V
//          |  +--------------------+
//          '->|   ESPNOW_PAIRED    |
//             +--------------------+
//
// Send RTCM in either ESPNOW_BROADCASTING or ESPNOW_PAIRED state.
// Receive RTCM in ESPNOW_BROADCASTING, ESPNOW_MAC_RECEIVED and
// ESPNOW_PAIRED states.
//*********************************************************************

//*********************************************************************
// Remove a given MAC address from the peer list
esp_err_t espNowRemovePeer(const uint8_t *peerMac)
{
    esp_err_t result = esp_now_del_peer(peerMac);
    if (settings.debugEspNow == true)
    {
        if (result != ESP_OK)
            systemPrintf("ERROR: Failed to remove ESP-NOW peer %02X:%02X:%02X:%02X:%02X:%02X, result: %s\r\n",
                         peerMac[0], peerMac[1], peerMac[2], peerMac[3], peerMac[4], peerMac[5],
                         esp_err_to_name(result));
        else
            systemPrintf("Removed ESP-NOW peer %02X:%02X:%02X:%02X:%02X:%02X\r\n", peerMac[0], peerMac[1], peerMac[2],
                         peerMac[3], peerMac[4], peerMac[5]);
    }
    return result;
}

//*********************************************************************
// Create special pair packet to a given MAC
esp_err_t espNowSendPairMessage(const uint8_t *sendToMac)
{
    // Assemble message to send
    ESP_NOW_PAIR_MESSAGE pairMessage;

    // Get unit MAC address
    memcpy(pairMessage.macAddress, wifiMACAddress, 6);
    pairMessage.encrypt = false;
    pairMessage.channel = 0;

    pairMessage.crc = 0; // Calculate CRC
    for (int x = 0; x < 6; x++)
        pairMessage.crc += wifiMACAddress[x];

    if (settings.debugEspNow == true && !inMainMenu)
        systemPrintln("ESPNOW send pair message\r\n");

    return (esp_now_send(sendToMac, (uint8_t *)&pairMessage, sizeof(pairMessage))); // Send packet to given MAC
}

//*********************************************************************
// Update the state of the ESP-NOW subsystem
void espNowSetState(ESPNOWState newState)
{
    const char *name[] = {
        "ESPNOW_OFF", "ESPNOW_BROADCASTING", "ESPNOW_PAIRING", "ESPNOW_MAC_RECEIVED", "ESPNOW_PAIRED",
    };
    const int nameCount = sizeof(name) / sizeof(name[0]);
    const char *newName;
    char nLine[80];
    const char *oldName;
    char oLine[80];

    if (settings.debugEspNow == true)
    {
        // Get the old state name
        if (espNowState < ESPNOW_MAX)
            oldName = name[espNowState];
        else
        {
            sprintf(oLine, "Unknown state: %d", espNowState);
            oldName = &oLine[0];
        }

        // Get the new state name
        if (newState < ESPNOW_MAX)
            newName = name[newState];
        else
        {
            sprintf(nLine, "Unknown state: %d", newState);
            newName = &nLine[0];
        }

        // Display the state change
        if (newState == espNowState)
            systemPrintf("ESP-NOW: *%s\r\n", newName);
        else
            systemPrintf("ESP-NOW: %s --> %s\r\n", oldName, newName);
    }
    espNowState = newState;
}

//*********************************************************************
// Start ESP-NOW layer
bool espNowStart()
{
    int index;
    bool started;
    esp_err_t status;

    do
    {
        started = false;

        // Initialize the ESP-NOW layer
        if (settings.debugEspNow)
            systemPrintf("Calling esp_now_init\r\n");
        status = esp_now_init();
        if (status != ESP_OK)
        {
            systemPrintf("ERROR: Failed to initialize ESP-NOW, status: %d\r\n", status);
            break;
        }

        // Set the receive packet routine address
        if (settings.debugEspNow)
            systemPrintf("Calling esp_now_register_recv_cb\r\n");
        status = esp_now_register_recv_cb(espNowOnDataReceived);
        if (status != ESP_OK)
        {
            systemPrintf("ERROR: Failed to set ESP_NOW RX callback, status: %d\r\n", status);
            break;
        }

        // Using ESP-NOW, a receiver will receive all packets addressed to its MAC and the broadcast MAC
        // with no peers added. It is the transmitter that needs peers assigned to filter out packets.
        // Therefore, if ESP-NOW is enabled, we add the broadcast MAC to the peer list by default to allow
        // the link to function without pairing, and allow pairing messages if pairing is started.

        // Check for peers listed in settings
        if (settings.espnowPeerCount == 0)
        {
            // No peers, enter broadcast mode
            // Determine if the broadcast peer already exists
            if (esp_now_is_peer_exist(espNowBroadcastAddr) == true)
            {
                if (settings.debugEspNow == true)
                    systemPrintln("Broadcast peer already exists");
            }
            else
            {
                // Add the broadcast peer
                esp_err_t result = espNowAddPeer(espNowBroadcastAddr);
                if (settings.debugEspNow == true)
                {
                    if (result != ESP_OK)
                        systemPrintln("Failed to add broadcast peer");
                    else
                        systemPrintln("Broadcast peer added");
                }
            }
            espNowSetState(ESPNOW_BROADCASTING);
        }
        else // settings.espnowPeerCount > 0
        {
            // If we have peers, move to paired state
            espNowSetState(ESPNOW_PAIRED);

            if (settings.debugEspNow == true)
                systemPrintf("Adding %d espNow peers\r\n", settings.espnowPeerCount);

            // Loop through the peers listed in settings. Only the first espnowPeerCount entries are peers: the
            // rest may hold radios that were forgotten, or nothing (00:00:00:00:00:00).
            int peerCount = min((int)settings.espnowPeerCount, (int)ESPNOW_MAX_PEERS);
            for (index = 0; index < peerCount; index++)
            {
                // Determine if peer exists
                if (esp_now_is_peer_exist(settings.espnowPeers[index]))
                {
                    if (settings.debugEspNow == true)
                        systemPrintf("ESP-NOW peer %02X:%02X:%02X:%02X:%02X:%02X, status: already exists\r\n",
                                     settings.espnowPeers[index][0], settings.espnowPeers[index][1],
                                     settings.espnowPeers[index][2], settings.espnowPeers[index][3],
                                     settings.espnowPeers[index][4], settings.espnowPeers[index][5]);
                }
                else
                {
                    // Add peer if necessary
                    status = espNowAddPeer(&settings.espnowPeers[index][0]);
                    if (status == ESP_OK)
                    {
                        if (settings.debugEspNow == true)
                            systemPrintf("Added ESP-NOW peer %02X:%02X:%02X:%02X:%02X:%02X\r\n",
                                         settings.espnowPeers[index][0], settings.espnowPeers[index][1],
                                         settings.espnowPeers[index][2], settings.espnowPeers[index][3],
                                         settings.espnowPeers[index][4], settings.espnowPeers[index][5]);
                    }
                    else
                    {
                        if (settings.debugEspNow == true)
                            systemPrintf(
                                "ERROR: Failed to add ESP-NOW peer %02X:%02X:%02X:%02X:%02X:%02X, status: %d, %s\r\n",
                                settings.espnowPeers[index][0], settings.espnowPeers[index][1],
                                settings.espnowPeers[index][2], settings.espnowPeers[index][3],
                                settings.espnowPeers[index][4], settings.espnowPeers[index][5], status,
                                esp_err_to_name(status));
                        break;
                    }
                }
            }

            // Determine if an error occurred
            if (index < peerCount)
                break;
        }

        // ESP-NOW has started successfully
        if (settings.debugEspNow)
            systemPrintf("ESP-NOW online\r\n");

        started = true;
    } while (0);

    return started;
}

//*********************************************************************
// Stop ESP-NOW layer
bool espNowStop()
{
    uint8_t mode;
    esp_now_peer_num_t peerCount;
    uint8_t primaryChannel;
    uint8_t protocols;
    wifi_second_chan_t secondaryChannel;
    bool stopped;
    esp_err_t status;

    do
    {
        stopped = false;

        //   3. esp_now_unregister_recv_cb()
        if (settings.debugEspNow)
            systemPrintf("Calling esp_now_unregister_recv_cb\r\n");
        status = esp_now_unregister_recv_cb();
        if (status != ESP_OK)
        {
            systemPrintf("ERROR: Failed to clear ESP_NOW RX callback, status: %d\r\n", status);
            break;
        }
        if (settings.debugEspNow)
            systemPrintf("ESP-NOW: RX callback removed\r\n");

        if (settings.debugEspNow)
            systemPrintf("ESP-NOW offline\r\n");

        //   4. Remove all peers by calling espNowRemovePeer
        if (settings.debugEspNow)
            systemPrintf("Calling esp_now_is_peer_exist\r\n");
        if (esp_now_is_peer_exist(espNowBroadcastAddr))
        {
            if (settings.debugEspNow)
                systemPrintf("Calling espNowRemovePeer\r\n");
            status = espNowRemovePeer(espNowBroadcastAddr);
            if (status != ESP_OK)
            {
                systemPrintf("ERROR: Failed to delete broadcast peer, status: %d\r\n", status);
                break;
            }
            if (settings.debugEspNow)
                systemPrintf("ESP-NOW removed broadcast peer\r\n");
        }

        // Walk the unicast peers
        while (1)
        {
            esp_now_peer_info_t peerInfo;

            // Get the next unicast peer
            if (settings.debugEspNow)
                systemPrintf("Calling esp_now_fetch_peer\r\n");
            status = esp_now_fetch_peer(true, &peerInfo);
            if (status != ESP_OK)
                break;

            // Remove the unicast peer
            if (settings.debugEspNow)
                systemPrintf("Calling espNowRemovePeer\r\n");
            status = espNowRemovePeer(peerInfo.peer_addr);
            if (status != ESP_OK)
            {
                systemPrintf("ERROR: Failed to delete peer %02X:%02X:%02X:%02X:%02X:%02X, status: %d\r\n",
                             peerInfo.peer_addr[0], peerInfo.peer_addr[1], peerInfo.peer_addr[2], peerInfo.peer_addr[3],
                             peerInfo.peer_addr[4], peerInfo.peer_addr[5], status);
                break;
            }
            if (settings.debugEspNow)
                systemPrintf("ESP-NOW removed peer %02X:%02X:%02X:%02X:%02X:%02X\r\n", peerInfo.peer_addr[0],
                             peerInfo.peer_addr[1], peerInfo.peer_addr[2], peerInfo.peer_addr[3], peerInfo.peer_addr[4],
                             peerInfo.peer_addr[5]);
        }
        if (status != ESP_ERR_ESPNOW_NOT_FOUND)
        {
            systemPrintf("ERROR: Failed to get peer info for deletion, status: %d\r\n", status);
            break;
        }

        // Get the number of peers
        if (settings.debugEspNow)
        {
            systemPrintf("Calling esp_now_get_peer_num\r\n");
            status = esp_now_get_peer_num(&peerCount);
            if (status != ESP_OK)
            {
                systemPrintf("ERROR: Failed to get the peer count, status: %d\r\n", status);
                break;
            }
            systemPrintf("peerCount: %d\r\n", peerCount);
        }

        // Stop the ESP-NOW state machine
        espNowSetState(ESPNOW_OFF);

        //   9. Turn off ESP-NOW. call esp_now_deinit
        if (settings.debugEspNow)
            systemPrintf("Calling esp_now_deinit\r\n");
        status = esp_now_deinit();
        if (status != ESP_OK)
        {
            systemPrintf("ERROR: Failed to deinit ESP-NOW, status: %d\r\n", status);
            break;
        }

        //  11. Restart WiFi if necessary

        // ESP-NOW has stopped successfully
        if (settings.debugEspNow)
            systemPrintf("ESP-NOW stopped\r\n");
        stopped = true;
    } while (0);

    // Return the stopped status
    return stopped;
}

//*********************************************************************
// Called from main loop
// Update the ESP-NOW state machine to allow for broadcasting partial packets, pairing, etc.
// Control incoming/outgoing RTCM data from internal ESP NOW radio
void espNowUpdate()
{
    // Override setting because user has initiated pairing via the display menu or CLI
    // We don't save settings here; they are saved after successful pairing.
    if (espnowRequestPair == true && settings.enableEspNow == false)
        settings.enableEspNow = true;

    switch (espNowState)
    {
    case ESPNOW_OFF:
        if (settings.enableEspNow == true)
        {
            wifiEspNowOn(__FILE__, __LINE__); // Turn on ESP-NOW hardware

            if (settings.espnowPeerCount == 0)
                espNowSetState(ESPNOW_BROADCASTING);
            else
                espNowSetState(ESPNOW_PAIRED);
        }

        break;

    case ESPNOW_PAIRED:
    case ESPNOW_BROADCASTING:
        if (settings.enableEspNow == false)
        {
            wifiEspNowOff(__FILE__, __LINE__); // Turn off ESP-NOW hardware
            espNowSetState(ESPNOW_OFF);
        }

        // If it's been longer than 50ms since we last added a byte to the buffer
        // then we've reached the end of the RTCM stream. Send partial buffer.
        if ((espNowOutgoingSpot > 0) && ((millis() - espNowLastAdd) > 50))
        {
            if (espNowState == ESPNOW_PAIRED)
                esp_now_send(0, (uint8_t *)&espNowOutgoing, espNowOutgoingSpot); // Send partial packet to all peers
            else // if (espNowState == ESPNOW_BROADCASTING)
                esp_now_send(espNowBroadcastAddr, (uint8_t *)&espNowOutgoing,
                             espNowOutgoingSpot); // Send packet via broadcast

            if (settings.debugEspNow == true && !inMainMenu)
                systemPrintf("ESPNOW transmitted %d RTCM bytes\r\n", espNowBytesSent + espNowOutgoingSpot);
            espNowBytesSent = 0;
            espNowOutgoingSpot = 0; // Reset
        }

        // If we don't receive an ESP NOW packet after some time, set RSSI to very negative
        // This removes the ESPNOW icon from the display when the link goes down
        if (((millis() - espNowLastRssiUpdate) > 5000) && (espNowRSSI > -255))
            espNowRSSI = -255;

        // The display menu, serial menu, or CLI may request pairing be started
        if (espnowRequestPair == true)
        {
            // Start ESP-NOW if needed, put ESP-NOW into broadcast state
            espNowBeginPairing();
        }
        break;

    case ESPNOW_PAIRING:
        if (settings.enableEspNow == false)
        {
            wifiEspNowOff(__FILE__, __LINE__); // Turn off ESP-NOW hardware
            espNowSetState(ESPNOW_OFF);
        }

        // Give up after 30s if no peer has been found - applies the same regardless of
        // whether pairing was requested from the display, serial menu, or Web Config (Web
        // Config's page also runs its own independent 30s JS timer, so its UI times out
        // right along with this).
        if ((millis() - espNowPairingStartTime) > 30000)
        {
            espnowRequestPair = false;
            if (!inMainMenu)
                systemPrintln("ESP-NOW pairing timed out");
            paintEspNowPairingTimeout();
        }

        if (espnowRequestPair == false) // The menuRadio can cancel a pairing request. We also end once paired.
        {
            // Web Config's "Pair Radios" button relies on the auto-enable at the top of
            // this function to turn ESP-NOW on just for the attempt. If it didn't
            // succeed, and ESP-NOW wasn't already running before Web Config started,
            // turn it back off rather than leaving it silently enabled for the rest of
            // the session - otherwise, return to the original state as usual.
            if (inWebConfigMode() && espNowEnabledBeforeWebConfig == false && settings.enableEspNow == true)
            {
                settings.enableEspNow = false;
                wifiEspNowOff(__FILE__, __LINE__);
                espNowSetState(ESPNOW_OFF);
            }
            else
                espNowSetState(espNowPrePairingState); // Return to the original state
        }
        else
        {
            // Send our MAC at random intervals until we receive a remote MAC
            randomSeed(millis());
            static unsigned long lastMacSend = millis();
            static int timeout = 1000 + random(0, 100); // Pick a random number between 1000 to 1100ms
            if ((millis() - lastMacSend) > timeout)
            {
                lastMacSend = millis();
                espNowSendPairMessage(
                    espNowBroadcastAddr); // Send unit's MAC address over broadcast, no ack, no encryption

                if(!inMainMenu)
                    systemPrintf("Scanning for other radio on channel %d...\r\n", wifiChannel);
            }

            // Callback espNowOnDataReceived() will change state if a MAC is received
        }

        break;

    case ESPNOW_MAC_RECEIVED:
        if (settings.enableEspNow == false)
        {
            wifiEspNowOff(__FILE__, __LINE__); // Turn off ESP-NOW hardware
            espNowSetState(ESPNOW_OFF);
        }

        paintEspNowPaired();

        // Remove broadcast peer
        espNowRemovePeer(espNowBroadcastAddr);

        // Is the received MAC already paired?
        if (esp_now_is_peer_exist(espNowReceivedMAC) == true)
        {
            // Yes, already paired
            if (settings.debugEspNow == true)
                systemPrintln("Peer already exists");
        }
        else if (settings.espnowPeerCount >= ESPNOW_MAX_PEERS)
        {
            // The list is full. Adding another radio would overwrite a paired one, so don't pair.
            systemPrintf("ESP-NOW pairing failed: %d radios are already paired. Forget the paired radios to pair "
                         "another.\r\n",
                         ESPNOW_MAX_PEERS);
            espnowRequestPair = false;
            espNowSetState(ESPNOW_PAIRED);
            break;
        }
        else
        {
            // No, add new peer to system
            espNowAddPeer(espNowReceivedMAC);

            // Record this MAC to peer list
            memcpy(settings.espnowPeers[settings.espnowPeerCount], espNowReceivedMAC, 6);
            settings.espnowPeerCount++;
        }

        // Send message directly to the received MAC (not unicast)
        espNowSendPairMessage(espNowReceivedMAC);

        // Let Web Config know a pairing attempt just concluded successfully - it only
        // watches for peer MAC addresses while a pairing attempt from that page is
        // active (see main.js's pairingSucceeded()), so this must be a one-shot event
        // rather than the always-on peer list webServerCreateDynamicDataString() sends
        // otherwise; a device with a peer from a previous session would falsely report
        // an immediate "success" the moment the next periodic update went out.
        espnowNewPeerPaired = true;

        // Report success to the CLI
        commandSendStringOkResponse((char *)"SPEXE", (char *)"UPDATEPAIR", (char *)"SUCCESS");

        // Record enableEspNow setting and espnowPeerCount to NVM
        recordSystemSettings();

        espNowSetState(ESPNOW_PAIRED);

        systemPrintln("Pairing complete");
        espnowRequestPair = false;
        break;
    }
}

#endif // COMPILE_ESPNOW
