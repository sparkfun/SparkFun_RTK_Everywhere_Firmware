/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
States.ino

  This is the main state machine for the device. It's big but controls each step of the system.
  See system state diagram for a visual representation of how states can change to/from.
  Statemachine diagram:
  https://lucid.app/lucidchart/53519501-9fa5-4352-aa40-673f88ca0c9b/edit?invitationId=inv_ebd4b988-513d-4169-93fd-c291851108f8
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

static uint32_t lastStateTime = 0;

// Fixed base start timeout. If the receiver can't be put into fixed base mode within this time, give up and return
// to Rover rather than retry forever (each failed LG290P attempt includes a save and reset). Generous because the
// UM980 waits for a fix before applying geodetic coordinates with the geoidal separation subtracted.
static const uint32_t maxFixedBaseStartWait_ms = 5 * 60 * 1000;
static uint32_t fixedBaseStartWait_ms = 0;  // Time spent in STATE_BASE_FIXED_NOT_STARTED
static uint32_t fixedBaseStartLastTick = 0; // millis() of the last STATE_BASE_FIXED_NOT_STARTED update

// Web Config time limits. Web Config's AP has no password, so it closes on its own: the unit resets, as
// Web Config's Exit and Reset does, and returns to its previous mode.
static const uint32_t webConfigNoBrowserTimeout_ms = 2 * MILLISECONDS_IN_A_MINUTE; // Time to join and open the page
static const uint32_t webConfigBrowserGoneTimeout_ms = 60 * 1000;                 // After the browser disconnects
static const uint32_t webConfigMaxSession_ms = 60 * MILLISECONDS_IN_A_MINUTE;      // Even with a browser connected
static uint32_t webConfigStartTime;        // millis() when Web Config started
static uint32_t webConfigLastActivityTime; // millis() of the start, a device joining the AP, or a connected browser
static bool webConfigBrowserSeen;          // A browser has connected since Web Config started
static bool webConfigDeviceJoined;         // A device was on the AP at the last check

// Base restart requests made when a base setting changes (ie, from the serial menu or the CLI). These are not made
// with requestChangeState() because they only make sense if the unit is still operating as a base when the state
// machine runs again: the user may have switched modes (ie, System menu 'R') before leaving the menu. A generic state
// request would be applied anyway and pull the unit back into Base mode.
static volatile bool baseRestartRequested = false;       // Survey-In <-> Fixed change: restart Base mode
static volatile bool fixedBaseReapplyRequested = false;  // Fixed base coordinates changed while transmitting

// Restart Base mode (STATE_BASE_NOT_STARTED) if still operating as a base when the state machine next runs
void stateRequestBaseRestart()
{
    baseRestartRequested = true;
}

// Return to STATE_BASE_FIXED_NOT_STARTED if still transmitting as a fixed base when the state machine next runs
void stateRequestFixedBaseReapply()
{
    fixedBaseReapplyRequested = true;
}

// Base Assist: make the current position the fixed base position
// Called when entering STATE_BASE_ASSIST_NOT_STARTED, and by Web Config's Base Assist button, which captures the
// position before the reset so the precision of an RTK Fix or a converged PPP solution is kept
// The caller must check for a fix first: without one the position is zero
// The settings are changed in RAM only; the caller records them
void baseAssistCapturePosition()
{
    // Copy current position into fixed base position
    settings.fixedBase = true;
    if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
    {
        settings.fixedLat = gnss->getLatitude();
        settings.fixedLong = gnss->getLongitude();

        // See issue #809
        // gnss->getAltitude() will always return Height above ellipsoid
        // even if the underlying library getAltitude does not
        settings.fixedAltitude = gnss->getAltitude();

        // Subtract the antennaHeight and antennaPhaseCenter
        // settings.fixedAltitude is the pole tip altitude, not the GNSS antenna altitude
        settings.fixedAltitude -= ((settings.antennaHeight_mm + settings.antennaPhaseCenter_mm) / 1000.0);

        systemPrint("Switching to Fixed Base mode using:");
        systemPrint(" Lat: ");
        systemPrint(settings.fixedLat, haeNumberOfDecimals);
        systemPrint(", Lon: ");
        systemPrint(settings.fixedLong, haeNumberOfDecimals);
        systemPrint(", Alt: ");
        systemPrintln(settings.fixedAltitude, 4);
    }
    else
    {
        double ecefX = 0;
        double ecefY = 0;
        double ecefZ = 0;
        // Don't subtract antennaHeight_mm + antennaPhaseCenter_mm
        geodeticToEcef(gnss->getLatitude(), gnss->getLongitude(), gnss->getAltitude(), &ecefX, &ecefY, &ecefZ);
        settings.fixedEcefX = ecefX;
        settings.fixedEcefY = ecefY;
        settings.fixedEcefZ = ecefZ;

        systemPrint("Switching to Fixed Base mode using ECEF: ");
        systemPrint(settings.fixedEcefX, 4);
        systemPrint(",");
        systemPrint(settings.fixedEcefY, 4);
        systemPrint(",");
        systemPrintln(settings.fixedEcefZ, 4);
    }
}

// Given the current state, see if conditions have moved us to a new state
// A user pressing the mode button (change between rover/base) is handled by buttonCheckTask()
void stateUpdate()
{
    if (((millis() - lastSystemStateUpdate) > 500) || (forceSystemStateUpdate == true))
    {
        lastSystemStateUpdate = millis();
        forceSystemStateUpdate = false;

        // Check to see if any external sources need to change state
        if (newSystemStateRequested == true)
        {
            newSystemStateRequested = false;
            if (systemState != requestedSystemState)
            {
                changeState(requestedSystemState);
                lastStateTime = millis();
            }
        }

        // Base setting changes. Ignored if the unit is no longer in the matching base state.
        if (baseRestartRequested == true)
        {
            baseRestartRequested = false;
            if ((systemState >= STATE_BASE_NOT_STARTED) && (systemState <= STATE_BASE_FIXED_TRANSMITTING))
                changeState(STATE_BASE_NOT_STARTED);
        }
        if (fixedBaseReapplyRequested == true)
        {
            fixedBaseReapplyRequested = false;
            if (systemState == STATE_BASE_FIXED_TRANSMITTING)
                changeState(STATE_BASE_FIXED_NOT_STARTED);
        }

        if (settings.enablePrintStates && ((millis() - lastStateTime) > 15000))
        {
            changeState(systemState);
            lastStateTime = millis();
        }

        // Move between states as needed
        DMW_st(changeState, systemState);
        switch (systemState)
        {
        /*
                          .-----------------------------------.
                          |      STATE_ROVER_NOT_STARTED      |
                          | Text: 'Rover' and 'Rover Started' |
                          '-----------------------------------'
                                            |
                                            |
                                            |
                                            V
                          .-----------------------------------.
                          |         STATE_ROVER_NO_FIX        |
                          |           SIV Icon Blink          |
                          |            "HPA: >30m"            |
                          |             "SIV: 0"              |
                          '-----------------------------------'
                                            |
                                            | GPS Lock
                                            | 3D, 3D+DR
                                            V
                          .-----------------------------------.
                          |          STATE_ROVER_FIX          | Carrier
                          |           SIV Icon Solid          | Solution = 2
                .-------->|            "HPA: .513"            |---------.
                |         |             "SIV: 30"             |         |
                |         '-----------------------------------'         |
                |                           |                           |
                |                           | Carrier Solution = 1      |
                |                           V                           |
                |         .-----------------------------------.         |
                |         |       STATE_ROVER_RTK_FLOAT       |         |
                |  No RTK |     Double Crosshair Blinking     |         |
                +<--------|           "*HPA: .080"            |         |
                ^         |             "SIV: 30"             |         |
                |         '-----------------------------------'         |
                |                        ^         |                    |
                |                        |         | Carrier            |
                |                        |         | Solution = 2       |
                |                        |         V                    |
                |                Carrier |         +<-------------------'
                |           Solution = 1 |         |
                |                        |         V
                |         .-----------------------------------.
                |         |        STATE_ROVER_RTK_FIX        |
                |  No RTK |       Double Crosshair Solid      |
                '---------|           "*HPA: .014"            |
                          |             "SIV: 30"             |
                          '-----------------------------------'

        */
        case (STATE_ROVER_NOT_STARTED): {
            RTK_MODE(RTK_MODE_ROVER);

            baseStatusLedOff();

            gnssConfigure(GNSS_CONFIG_ROVER); // Request reconfigure to rover mode

            setMuxport(settings.dataPortChannel); // Return mux to original channel

            webServerStop(); // Stop the web config server

            // Start Bluetooth if it is not already started
            bluetoothStartWithSettings();

            baseCasterDisableOverride(); // Disable casting overrides

            if (online.gnss == false)
            {
                // Allow a device with a failed GNSS connection to advance through states, including display updates
                changeState(STATE_ROVER_NO_FIX);
            }

            // Start the UART connected to the GNSS receiver for NMEA data (enables logging)
            else if (tasksStartGnssUart() == true)
            {
                settings.lastState = STATE_ROVER_NOT_STARTED;
                recordSystemSettings(); // Record this state for next POR

                changeState(STATE_ROVER_CONFIG_WAIT);
            }
        }
        break;

        case (STATE_ROVER_CONFIG_WAIT): {
            if (gnssConfigureComplete())
            {
                systemPrintln("Rover configured");
                displayRoverSuccess(500); // Show 'Rover Started'
                changeState(STATE_ROVER_NO_FIX);
            }
        }
        break;

        case (STATE_ROVER_NO_FIX): {
            if (gnss->isFixed()) // 3D, 3D+DR
                changeState(STATE_ROVER_FIX);
        }
        break;

        case (STATE_ROVER_FIX): {
            if (gnss->isRTKFloat())
                changeState(STATE_ROVER_RTK_FLOAT);
            else if (gnss->isRTKFix())
                changeState(STATE_ROVER_RTK_FIX);
        }
        break;

        case (STATE_ROVER_RTK_FLOAT): {
            if (gnss->isRTKFix() == false && gnss->isRTKFloat() == false) // No RTK
                changeState(STATE_ROVER_FIX);
            if (gnss->isRTKFix() == true)
                changeState(STATE_ROVER_RTK_FIX);
        }
        break;

        case (STATE_ROVER_RTK_FIX): {
            if (gnss->isRTKFix() == false && gnss->isRTKFloat() == false) // No RTK
                changeState(STATE_ROVER_FIX);
            if (gnss->isRTKFloat())
                changeState(STATE_ROVER_RTK_FLOAT);
        }
        break;

            /*
                              .-----------------------------------.
                              |  STATE_BASE_ASSIST_NOT_STARTED    |
                              |            Text: 'Base'           |
                              '-----------------------------------'
                                                |
                                                | Copy current position into settings
                                                | Set fixedBase true
                                                | STATE_BASE_NOT_STARTED falls into
                                                | STATE_BASE_FIXED_NOT_STARTED
                                                |
                                                V
                              .-----------------------------------.
                  startBase() |      STATE_BASE_NOT_STARTED       |
                 .------------|            Text: 'Base'           |
                 |    = false '-----------------------------------'
                 |                              |
                 |  Stop WiFi,                  | startBase() = true
                 |      Stop                    | Stop WiFi
                 |  Bluetooth                   | Start Bluetooth
                 |                              V
                 |            .-----------------------------------.
                 |            |      STATE_BASE_TEMP_SETTLE       |
                 |            |   Temp Base Icon. Blinking HPA.   |
                 |            |           "HPA: 7.15"             |
                 |            |             "SIV: 5"              |
                 |            '-----------------------------------'
                 V                              |
              STATE_BASE_FIXED_NOT_STARTED      | gnssGetHorizontalAccuracy() > 0.0
              (next diagram)                    | && gnssGetHorizontalAccuracy()
                                                |  < settings.surveyInStartingAccuracy
                                                | && gnssSurveyInStart() == true
                                                V
                              .-----------------------------------.
                              |   STATE_BASE_TEMP_SURVEY_STARTED  | svinObservationTime >
                              |       Temp Base Icon blinking     | maxSurveyInWait_s
                              |           "Mean: 0.089"           |--------------.
                              |            "Time: 36"             |              |
                              '-----------------------------------'              |
                                                |                                |
                                                | getSurveyInValid()             |
                                                | = true                         V
                                                |              STATE_ROVER_NOT_STARTED
                                                V                   (Previous diagram)
                              .-----------------------------------.
                              |    STATE_BASE_TEMP_TRANSMITTING   |
                              |        Temp Base Icon solid       |
                              |             "Xmitting"            |
                              |            "RTCM: 2145"           |
                              '-----------------------------------'

            */

        case (STATE_BASE_CASTER_NOT_STARTED): {
            baseCasterEnableOverride();

            changeState(STATE_BASE_NOT_STARTED);
        }
        break;

        // User wants to switch to fixed base, using the current position as
        // the fixed base position.
        // Note: this works when switching from Rover (e.g. with RTK Fix)
        //       or when switching from Temporary Base (after Survey-In)
        case (STATE_BASE_ASSIST_NOT_STARTED): {
            // Mark RTK_MODE as BASE_UNDECIDED to avoid starting NTRIP Client when we do not need it
            RTK_MODE(RTK_MODE_BASE_UNDECIDED);

            if (online.gnss == false)
                return;

            // The current position becomes the fixed base position, so wait for a fix. Without one the position is
            // zero: the receiver refuses it, and the zeros would overwrite the saved fixed base coordinates.
            // changeState() says so once on entry
            if (gnss->isFixed() == false)
                return;

            // Copy current position into fixed base position
            baseAssistCapturePosition();

            // STATE_BASE_NOT_STARTED will record settings for next POR

            changeState(STATE_BASE_NOT_STARTED);
        }
        break;

        case (STATE_BASE_NOT_STARTED): {
            // Mark RTK_MODE as BASE_UNDECIDED to avoid starting NTRIP Client when we may not need it
            RTK_MODE(RTK_MODE_BASE_UNDECIDED);

            if (online.gnss == false)
                return;

            baseStatusLedOff();

            gnssConfigure(GNSS_CONFIG_BASE); // Request reconfigure to base mode via gnss->configureBase()

            webServerStop(); // Stop the web config server

            // Start Bluetooth if it is not already started
            bluetoothStartWithSettings();

            // Start the UART connected to the GNSS receiver for NMEA data (enables logging)
            if (tasksStartGnssUart())
            {
                settings.lastState = STATE_BASE_NOT_STARTED; // Record this state for next POR
                recordSystemSettings();                      // Record this state for next POR

                changeState(STATE_BASE_CONFIG_WAIT);
            }
        }
        break;

        case (STATE_BASE_CONFIG_WAIT): {
            if (gnssConfigureComplete())
            {
                systemPrintln("Base configured");
                displayBaseSuccess(500); // Show 'Base Started'

                if (settings.fixedBase == false)
                {
                    changeState(STATE_BASE_TEMP_SETTLE);
                    RTK_MODE(RTK_MODE_BASE_SURVEY_IN); // Now allow NTRIP Client to start
                }
                else
                {
                    gnssConfigure(GNSS_CONFIG_BASE_FIXED); // Request start of fixed base
                    changeState(STATE_BASE_FIXED_NOT_STARTED);
                    // RTK_MODE_BASE_FIXED (which allows the NTRIP Server and Base Caster to start) is set once
                    // the fixed base has been started. See STATE_BASE_FIXED_NOT_STARTED.
                }
            }
        }
        break;

        // Wait for horizontal accuracy to reach a certain level before starting survey in
        case (STATE_BASE_TEMP_SETTLE): {
            // Blink base LED slowly while we wait for first fix
            if ((millis() - lastBaseLEDupdate) > 1000)
            {
                lastBaseLEDupdate = millis();

                baseStatusLedBlink(); // Toggle the base/status LED
            }

            int siv = gnss->getSatellitesInView();
            float hpa = gnss->getHorizontalAccuracy();

            // Check for horizontal accuracy threshold before starting survey in
            char accuracy[20];
            char temp[20];
            const char *units = getHpaUnits(hpa, temp, sizeof(temp), 2, true);

            // surveyInStartingAccuracy is 10m max
            const char *accUnits = getHpaUnits(settings.surveyInStartingAccuracy, accuracy, sizeof(accuracy), 2, false);

            systemPrintf("Waiting for Horz Accuracy < %s (%s): %s%s%s%s, SIV: %d\r\n", accuracy, accUnits, temp,
                         (accUnits != units) ? " (" : "", (accUnits != units) ? units : "",
                         (accUnits != units) ? ")" : "", siv);

            // On the mosaic-X5, the HPA is undefined while the GNSS is determining its fixed position
            // We need to skip the HPA check...
            if ((hpa > 0.0 && hpa < settings.surveyInStartingAccuracy) || present.gnss_mosaicX5)
            {
                gnssConfigure(GNSS_CONFIG_BASE_SURVEY); // Request reconfigure to base survey in mode

                displaySurveyStarted(500); // Show 'Survey Started'

                changeState(STATE_BASE_TEMP_SURVEY_STARTED);
            }
        }
        break;

        // Check survey status until it completes or 15 minutes elapses and we go back to rover
        case (STATE_BASE_TEMP_SURVEY_STARTED): {
            // Blink base LED quickly during survey in
            if ((millis() - lastBaseLEDupdate) > 500)
            {
                lastBaseLEDupdate = millis();

                baseStatusLedBlink(); // Toggle the base/status LED
            }

            // Get the data once to avoid duplicate slow responses
            int observationTime = gnss->getSurveyInObservationTime();
            float meanAccuracy = gnss->getSurveyInMeanAccuracy();
            int siv = gnss->getSatellitesInView();

            if (gnss->isSurveyInComplete() == true) // Survey in complete
            {
                systemPrintf("Observation Time: %d\r\n", observationTime);
                systemPrintln("Base survey complete! RTCM now broadcasting.");

                baseStatusLedOn(); // Indicate survey complete

                // Start the NTRIP server if requested
                RTK_MODE(RTK_MODE_BASE_FIXED);

                rtcmPacketsSent = 0; // Reset any previous number
                changeState(STATE_BASE_TEMP_TRANSMITTING);
            }
            else
            {
                char temp[20];
                const char *units = getHpaUnits(meanAccuracy, temp, sizeof(temp), 3, true);
                systemPrintf("Time elapsed: %d Accuracy (%s): %s SIV: %d\r\n", observationTime, units, temp, siv);

                if (observationTime > maxSurveyInWait_s)
                {
                    systemPrintf("Survey-In took more than %d minutes. Returning to rover mode.\r\n",
                                 maxSurveyInWait_s / 60);

                    if (gnss->surveyInReset() == false)
                    {
                        systemPrintln("Survey reset failed - attempt 1/3");
                        if (gnss->surveyInReset() == false)
                        {
                            systemPrintln("Survey reset failed - attempt 2/3");
                            if (gnss->surveyInReset() == false)
                            {
                                systemPrintln("Survey reset failed - attempt 3/3");
                            }
                        }
                    }

                    changeState(STATE_ROVER_NOT_STARTED);
                }
            }
        }
        break;

        // Leave base temp transmitting over external radio, or WiFi/NTRIP, or ESP NOW
        case (STATE_BASE_TEMP_TRANSMITTING): {
        }
        break;

        /*
                          .-----------------------------------.
              startBase() |   STATE_BASE_FIXED_NOT_STARTED    |
                  = false |        Text: "Base Started"       |
            .-------------|                                   |
            |             '-----------------------------------'
            V                                 |
          STATE_ROVER_NOT_STARTED             | startBase() = true
          (Rover diagram)                     V
                          .-----------------------------------.
                          |   STATE_BASE_FIXED_TRANSMITTING   |
                          |       Castle Base Icon solid      |
                          |            "Xmitting"             |
                          |            "RTCM: 0"              |
                          '-----------------------------------'

        */

        // User has switched to base with fixed option enabled. Let's configure and try to get there.
        // If fixed base fails, gnssConfigure() will attempt again
        case (STATE_BASE_FIXED_NOT_STARTED): {
            // Only wait for the requests needed to transmit as a fixed base. Waiting for every request
            // (gnssConfigureComplete()) would leave the base stuck here if an unrelated request kept failing.
            if ((gnssConfigurePending(GNSS_CONFIG_BASE) == false) &&
                (gnssConfigurePending(GNSS_CONFIG_BASE_FIXED) == false) &&
                (gnssConfigurePending(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE) == false))
            {
                baseStatusLedOn();             // Turn on the base/status LED
                RTK_MODE(RTK_MODE_BASE_FIXED); // Now allow NTRIP Server to start
                changeState(STATE_BASE_FIXED_TRANSMITTING);
                break;
            }

            // Accumulate the time spent waiting. Gaps (ie, while the serial menu is open, during which neither the
            // state machine nor gnssUpdate() run) are capped so they don't count against the timeout.
            uint32_t elapsed = millis() - fixedBaseStartLastTick;
            fixedBaseStartLastTick = millis();
            fixedBaseStartWait_ms += (elapsed > 1000) ? 1000 : elapsed;

            if (fixedBaseStartWait_ms > maxFixedBaseStartWait_ms)
            {
                systemPrintf("ERROR: Failed to start fixed base within %d seconds. Returning to Rover mode.\r\n",
                             (int)(maxFixedBaseStartWait_ms / 1000));
                displayBaseFail(1000);
                gnssConfigureClear(GNSS_CONFIG_BASE_FIXED); // Stop retrying
                gnssConfigureClear(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE);
                changeState(STATE_ROVER_NOT_STARTED);
            }
        }
        break;

        // Leave base fixed transmitting if user has enabled WiFi/NTRIP
        case (STATE_BASE_FIXED_TRANSMITTING): {
        }
        break;

        case (STATE_DISPLAY_SETUP): {
            if (lastSetupMenuChange.millisSinceUpdate() > 10000) // Exit Setup after 10s
            {
                firstButtonThrownOut = false;
                changeState(lastSystemState); // Return to the last system state
            }
        }
        break;

        case (STATE_WEB_CONFIG_NOT_STARTED): {
            if (pin_bluetoothStatusLED != PIN_UNDEFINED)
            {
                // Start BT LED Fade to indicate the start of WiFi
                bluetoothLedTask.detach(); // Increase BT LED blinker task rate
                bluetoothLedTask.attach(bluetoothLedTaskPace33Hz,
                                        tickerBluetoothLedUpdate); // Rate in seconds, callback
            }

            baseStatusLedOff(); // Turn off the status LED

            displayWebConfigNotStarted(); // Display immediately while we wait for server to start

            bluetoothEnd(); // Bluetooth must end to allow enough RAM for AP+STA (firmware check)

            // We don't need ESP-NOW during web config, other than to support pairing from the
            // Web Config page itself - remember whether it was already running so that a
            // pairing attempt that doesn't succeed can restore this instead of leaving
            // ESP-NOW silently enabled (see ESPNOW.ino's ESPNOW_PAIRING case).
            espNowEnabledBeforeWebConfig = settings.enableEspNow;
            wifiEspNowOff(__FILE__, __LINE__);

            // The GNSS UART task is left running to allow GNSS receivers to obtain LLh data for 1Hz page updates
            // A rover's NTRIP Client keeps running so its corrections continue (RTK Fix kept, for Base Assist).
            // Stop any other NTRIP Client, and any NTRIP Server
            if (ntripClientKeepForWebConfig())
                systemPrintln("Web Config: NTRIP Client left running");
            else
                ntripClientStop(true); // Do not allocate new wifiClient
            for (int serverIndex = 0; serverIndex < NTRIP_SERVER_MAX; serverIndex++)
                ntripServerStop(serverIndex, true); // Do not allocate new wifiClient

            webServerStart(); // Start the webserver state machine for web config

            webConfigStartTime = millis();
            webConfigLastActivityTime = webConfigStartTime;
            webConfigBrowserSeen = false;
            webConfigDeviceJoined = false;

            RTK_MODE(RTK_MODE_WEB_CONFIG);
            changeState(STATE_WEB_CONFIG);
        }
        break;

        case (STATE_WEB_CONFIG): {
            if (incomingSettingsSpot > 0)
            {
                // Allow for 250ms before we parse buffer for all data to arrive
                if ((millis() - timeSinceLastIncomingSetting) > 250)
                {
                    // Confirm receipt so the web interface stops sending the config blob
                    if (settings.debugWebServer == true)
                        systemPrintln("Sending receipt confirmation of settings");
                    webServerSendString("confirmDataReceipt,1,");

                    // Disallow new data to flow from websocket while we are parsing the current data
                    currentlyParsingData = true;

                    systemPrint("Parsing: ");
                    printSettingsCsvMasked(incomingSettings, incomingSettingsSpot);
                    systemPrintln();

                    // Create temporary copy of Settings, so that we can check if they change while parsing
                    // Useful for detecting when we need to change WiFi station settings
                    wifiSettingsClone();

                    webServerParseIncomingSettings();

                    // Each setting update requests any required GNSS reconfiguration via
                    // its per-setting callback. Avoid forcing a full defaults request here,
                    // which can trigger unrelated GNSS config churn.
                    //gnssConfigureDefaults(); // Cause full reconfiguration

                    recordSystemSettings(); // Record these settings to unit

                    // Clear buffer
                    incomingSettingsSpot = 0;
                    memset(incomingSettings, 0, AP_CONFIG_SETTING_SIZE);

                    currentlyParsingData = false; // Allow new data from websocket
                }
            }

#ifdef COMPILE_WIFI
#ifdef COMPILE_AP
            // Handle dynamic requests coming from web config page
            if (webServerIsConnected() == true)
            {
                // Update the coordinates on the AP page
                if ((millis() - lastDynamicDataUpdate) > 1000)
                {
                    lastDynamicDataUpdate = millis();
                    webServerSendSettings();
                }

                // If a firmware version was requested, and obtained, report it back to the web page
                if (strlen(otaReportedVersion) > 0)
                {
                    webServerSendFirmwareVersion();
                    otaReportedVersion[0] = '\0'; // Zero out the reported version
                }

                webConfigLastActivityTime = millis();
                webConfigBrowserSeen = true;
            }

            // A device joining the AP restarts the countdown, giving it time to open the page
            if (wifiSoftApConnected && (webConfigDeviceJoined == false))
                webConfigLastActivityTime = millis();
            webConfigDeviceJoined = wifiSoftApConnected;

            // Close Web Config when no browser connects soon enough, when the browser has been gone for a while,
            // or after the maximum session time. Wait until any received settings are parsed and saved, and any
            // firmware update finishes.
            if ((incomingSettingsSpot == 0) && (currentlyParsingData == false) &&
                (apConfigFirmwareUpdateInProcess == false) && (Update.isRunning() == false))
            {
                const char *reason = nullptr;
                uint32_t idleTimeout_ms =
                    webConfigBrowserSeen ? webConfigBrowserGoneTimeout_ms : webConfigNoBrowserTimeout_ms;
                if ((millis() - webConfigLastActivityTime) > idleTimeout_ms)
                    reason = webConfigBrowserSeen ? "browser disconnected" : "no browser connected";
                else if ((millis() - webConfigStartTime) > webConfigMaxSession_ms)
                    reason = "maximum session time reached";

                if (reason)
                {
                    systemPrintf("Web Config closed: %s. Resetting.\r\n", reason);
                    delay(100); // Allow the message to print
                    ESP.restart();
                }
            }

#endif // COMPILE_AP
#endif // COMPILE_WIFI
        }
        break;

        case (STATE_PROFILE): {
            // Do nothing - display only
        }
        break;

        case (STATE_KEYS_REQUESTED): {
            settings.requestKeyUpdate = true; // Force a key update
            changeState(lastSystemState);     // Return to the last system state
        }
        break;

        case (STATE_ESPNOW_PAIRING_NOT_STARTED): {
#ifdef COMPILE_ESPNOW

            paintEspNowPairing();

            // Let the ESP-NOW state machine know we want to start pairing
            espnowRequestPair = true;

            changeState(STATE_ESPNOW_PAIRING);
#else  // COMPILE_ESPNOW
            changeState(STATE_ROVER_NOT_STARTED);
#endif // COMPILE_ESPNOW
        }
        break;

        case (STATE_ESPNOW_PAIRING): {
            // The ESP-NOW state machine handles the pairing process. Watch espnowRequestPair
            // (not espNowIsPairing()) to decide when to leave this screen: turning on the
            // ESP-NOW radio from cold (as happens when pairing is started from the display or
            // serial menu, rather than Web Config where WiFi is already running) can take longer
            // than one state-machine tick, so espNowIsPairing() may still read false for a bit
            // after pairing has been requested. espnowRequestPair stays true for the whole
            // attempt and is only cleared on success or explicit cancellation (display, serial
            // menu, or Web Config), so it doesn't race with ESPNOW.ino's startup.
            if (espnowRequestPair == false)
                // Pairing finished (paired) or was canceled - return to the previous state
                changeState(lastSystemState);
        }
        break;

#ifdef COMPILE_NTP
        case (STATE_NTPSERVER_NOT_STARTED): {
            RTK_MODE(RTK_MODE_NTP);

            if (online.gnss == false)
                return;

            displayNtpStart(500); // Show 'NTP'

            // Start UART connected to the GNSS receiver for NMEA data (enables logging)
            if (tasksStartGnssUart() && ntpConfigureUbloxModule())
            {
                settings.lastState = STATE_NTPSERVER_NOT_STARTED; // Record this state for next POR
                gnssConfigureDefaults(); // Set all bits in the request bitfield to cause the GNSS receiver to go
                                         // through a full (re)configuration
                recordSystemSettings();

                if (online.ethernetNTPServer)
                {
                    if (settings.debugNtp)
                        systemPrintln("NTP Server started");
                    displayNtpStarted(500); // Show 'NTP Started'
                    changeState(STATE_NTPSERVER_NO_SYNC);
                }
                else
                {
                    if (settings.debugNtp)
                        systemPrintln("NTP Server waiting for Ethernet");
                    displayNtpNotReady(1000); // Show 'Ethernet Not Ready'
                    changeState(STATE_NTPSERVER_NO_SYNC);
                }
            }
            else
            {
                if (settings.debugNtp)
                    systemPrintln("NTP Server configuration failed");
                displayNTPFail(1000); // Show 'NTP Failed'
                // Do we stay in STATE_NTPSERVER_NOT_STARTED? Or should we reset?
            }
        }
        break;

        case (STATE_NTPSERVER_NO_SYNC): {
            if (rtcSyncd)
            {
                if (settings.debugNtp)
                    systemPrintln("NTP Server RTC synchronized");
                changeState(STATE_NTPSERVER_SYNC);
            }
        }
        break;

        case (STATE_NTPSERVER_SYNC): {
            // The time pulse resyncs the clock every ~59 s. Without GNSS time the clock runs free: stop serving
            // time once the last sync is older than three resyncs. tpISR() sets rtcSyncd again at the next good
            // pulse.
            if (rtcSyncd && ((millis() - lastRTCSync) > (3 * 60 * 1000)))
            {
                rtcSyncd = false;
                if (settings.debugNtp)
                    systemPrintln("NTP Server: no time pulse sync for 3 minutes");
            }

            if (!rtcSyncd)
            {
                if (settings.debugNtp)
                    systemPrintln("NTP Server RTC sync lost");
                changeState(STATE_NTPSERVER_NO_SYNC);
            }
        }
        break;

#endif // COMPILE_NTP

        case (STATE_SHUTDOWN): {
            forceDisplayUpdate = true;
            powerDown(true);
        }
        break;

        default: {
            systemPrintf("Unknown state: %d\r\n", systemState);
        }
        break;
        }
    }
}

// System state changes may only occur within main state machine
// To allow state changes from external sources (ie, Button Tasks) requests can be made
// Requests are handled at the start of stateUpdate()
void requestChangeState(SystemState requestedState)
{
    newSystemStateRequested = true;
    requestedSystemState = requestedState;
    log_d("Requested System State: %d", requestedSystemState);
}

// Print the current state
const char *getState(SystemState state)
{
    switch (state)
    {
    default:
        return "UNKNOWN";

    case (STATE_ROVER_NOT_STARTED):
        return "STATE_ROVER_NOT_STARTED";
    case (STATE_ROVER_CONFIG_WAIT):
        return "STATE_ROVER_CONFIG_WAIT";
    case (STATE_ROVER_NO_FIX):
        return "STATE_ROVER_NO_FIX";
    case (STATE_ROVER_FIX):
        return "STATE_ROVER_FIX";
    case (STATE_ROVER_RTK_FLOAT):
        return "STATE_ROVER_RTK_FLOAT";
    case (STATE_ROVER_RTK_FIX):
        return "STATE_ROVER_RTK_FIX";
    case (STATE_BASE_CASTER_NOT_STARTED):
        return "STATE_BASE_CASTER_NOT_STARTED";
    case (STATE_BASE_ASSIST_NOT_STARTED):
        return "STATE_BASE_ASSIST_NOT_STARTED";
    case (STATE_BASE_NOT_STARTED):
        return "STATE_BASE_NOT_STARTED";
    case (STATE_BASE_CONFIG_WAIT):
        return "STATE_BASE_CONFIG_WAIT";
    case (STATE_BASE_TEMP_SETTLE):
        return "STATE_BASE_TEMP_SETTLE";
    case (STATE_BASE_TEMP_SURVEY_STARTED):
        return "STATE_BASE_TEMP_SURVEY_STARTED";
    case (STATE_BASE_TEMP_TRANSMITTING):
        return "STATE_BASE_TEMP_TRANSMITTING";
    case (STATE_BASE_FIXED_NOT_STARTED):
        return "STATE_BASE_FIXED_NOT_STARTED";
    case (STATE_BASE_FIXED_TRANSMITTING):
        return "STATE_BASE_FIXED_TRANSMITTING";

    case (STATE_DISPLAY_SETUP):
        return "STATE_DISPLAY_SETUP";
    case (STATE_WEB_CONFIG_NOT_STARTED):
        return "STATE_WEB_CONFIG_NOT_STARTED";
    case (STATE_WEB_CONFIG_WAIT_FOR_NETWORK):
    case (STATE_WEB_CONFIG):
        return "STATE_WEB_CONFIG";
    case (STATE_PROFILE):
        return "STATE_PROFILE";

    case (STATE_KEYS_REQUESTED):
        return "STATE_KEYS_REQUESTED";

    case (STATE_ESPNOW_PAIRING_NOT_STARTED):
        return "STATE_ESPNOW_PAIRING_NOT_STARTED";
    case (STATE_ESPNOW_PAIRING):
        return "STATE_ESPNOW_PAIRING";

    case (STATE_NTPSERVER_NOT_STARTED):
        return "STATE_NTPSERVER_NOT_STARTED";
    case (STATE_NTPSERVER_NO_SYNC):
        return "STATE_NTPSERVER_NO_SYNC";
    case (STATE_NTPSERVER_SYNC):
        return "STATE_NTPSERVER_SYNC";

    case (STATE_SHUTDOWN):
        return "STATE_SHUTDOWN";
    case (STATE_NOT_SET):
        return "STATE_NOT_SET";
    }
}

// Change states and print the new state
void changeState(SystemState newState)
{
    const char *arrow = "";
    const char *asterisk = "";
    const char *initialState = "";
    const char *endingState = "";

    // Log the heap size at the state change
    reportHeapNow(false);

    // Debug print of new state, add leading asterisk for repeated states
    if ((!settings.enablePrintDuplicateStates) && (newState == systemState))
        return;

    // If an ESP-NOW pairing attempt is still in progress and the user is navigating to an
    // unrelated mode (Rover, Base, Config, etc), cancel it so ESPNOW.ino stops scanning in the
    // background. STATE_DISPLAY_SETUP and the ESP-NOW pairing states themselves are transient/
    // related, so passing through them does not cancel an in-progress pairing attempt.
    // Moving within a mode (ie, rover gaining or losing a fix, or a survey-in completing) is not navigating
    // away, so it does not cancel: otherwise a pairing started in rover ends at the next fix change.
    if (espnowRequestPair && newState != STATE_DISPLAY_SETUP && newState != STATE_ESPNOW_PAIRING_NOT_STARTED &&
        newState != STATE_ESPNOW_PAIRING && (stateModeGroup(newState) != stateModeGroup(systemState)))
        espnowRequestPair = false;

    if (settings.enablePrintStates)
    {
        arrow = "";
        asterisk = "";
        initialState = "";
        if (newState == systemState)
            asterisk = "*";
        else
        {
            initialState = getState(systemState);
            arrow = " --> ";
        }
    }

    // Base Assist uses the current position, so it waits in STATE_BASE_ASSIST_NOT_STARTED for a fix
    if ((newState == STATE_BASE_ASSIST_NOT_STARTED) && (systemState != STATE_BASE_ASSIST_NOT_STARTED) &&
        online.gnss && (gnss->isFixed() == false))
        systemPrintln("Base Assist: waiting for a GNSS fix");

    // Start the fixed base start timeout
    if ((newState == STATE_BASE_FIXED_NOT_STARTED) && (systemState != STATE_BASE_FIXED_NOT_STARTED))
    {
        fixedBaseStartWait_ms = 0;
        fixedBaseStartLastTick = millis();
    }

    // Set the new state
    systemState = newState;
    if (settings.enablePrintStates)
    {
        endingState = getState(newState);

        if (!online.rtc)
            systemPrintf("%s%s%s%s\r\n", asterisk, initialState, arrow, endingState);
        else
            // Timestamp the state change
            systemPrintf("%s%s%s%s, %s\r\n", asterisk, initialState, arrow, endingState, getTimeStamp());
    }
}

// RTK mode structure
typedef struct _RTK_MODE_ENTRY
{
    const char *modeName;
    SystemState first;
    SystemState last;
} RTK_MODE_ENTRY;

const RTK_MODE_ENTRY stateModeTable[] = {
    {"Rover", STATE_ROVER_NOT_STARTED, STATE_ROVER_RTK_FIX},
    {"Base Caster", STATE_BASE_CASTER_NOT_STARTED, STATE_BASE_CASTER_NOT_STARTED},
    {"Base Assist", STATE_BASE_ASSIST_NOT_STARTED, STATE_BASE_ASSIST_NOT_STARTED},
    {"Base", STATE_BASE_NOT_STARTED, STATE_BASE_FIXED_TRANSMITTING},
    {"Setup", STATE_DISPLAY_SETUP, STATE_PROFILE}, // Covers SETUP, WEB_CONFIG, TEST
    {"Provisioning", STATE_KEYS_REQUESTED, STATE_KEYS_REQUESTED},
    {"ESPNOW Pairing", STATE_ESPNOW_PAIRING_NOT_STARTED, STATE_ESPNOW_PAIRING},
    {"NTP", STATE_NTPSERVER_NOT_STARTED, STATE_NTPSERVER_SYNC},
    {"Shutdown", STATE_SHUTDOWN, STATE_SHUTDOWN}};
const int stateModeTableEntries = sizeof(stateModeTable) / sizeof(stateModeTable[0]);

const char *stateToRtkMode(SystemState state)
{
    const RTK_MODE_ENTRY *mode;

    static char modeName[20];

    strncpy(modeName, "Unknown Mode", sizeof(modeName) - 1); // Reset to unknown at each function call

    // Walk the RTK mode table
    for (int index = 0; index < stateModeTableEntries; index++)
    {
        mode = &stateModeTable[index];
        if ((state >= mode->first) && (state <= mode->last))
            snprintf(modeName, sizeof(modeName), "%s", mode->modeName);
    }

    // Base Cast mode looks like Base mode to the table lookup, but we want to report it differently
    if (state >= STATE_BASE_NOT_STARTED && state <= STATE_BASE_FIXED_TRANSMITTING)
    {
        if (settings.baseCasterOverride == true)
            return "Base Caster";
    }

    return (const char *)modeName;
}

// The mode a state belongs to: rover, base, Web Config or NTP. Every other state is its own group.
int stateModeGroup(SystemState state)
{
    if ((state >= STATE_ROVER_NOT_STARTED) && (state <= STATE_ROVER_RTK_FIX))
        return (-1);
    if ((state >= STATE_BASE_CASTER_NOT_STARTED) && (state <= STATE_BASE_FIXED_TRANSMITTING))
        return (-2);
    if ((state >= STATE_WEB_CONFIG_NOT_STARTED) && (state <= STATE_WEB_CONFIG))
        return (-3);
    if ((state >= STATE_NTPSERVER_NOT_STARTED) && (state <= STATE_NTPSERVER_SYNC))
        return (-4);
    return ((int)state);
}

bool inRoverMode()
{
    if ((systemState >= STATE_ROVER_NOT_STARTED) && (systemState <= STATE_ROVER_RTK_FIX))
        return (true);
    return (false);
}

bool inBaseMode()
{
    if ((systemState >= STATE_BASE_CASTER_NOT_STARTED) && (systemState <= STATE_BASE_FIXED_TRANSMITTING))
        return (true);
    return (false);
}

bool inWebConfigMode()
{
    if ((systemState >= STATE_WEB_CONFIG_NOT_STARTED) && (systemState <= STATE_WEB_CONFIG))
        return (true);
    return (false);
}

bool inNtpMode()
{
    if ((systemState >= STATE_NTPSERVER_NOT_STARTED) && (systemState <= STATE_NTPSERVER_SYNC))
        return (true);
    return (false);
}

void addSetupButton(std::vector<setupButton> *buttons, const char *name, SystemState newState)
{
    setupButton button;
    button.name = name;
    button.newState = newState;
    buttons->push_back(button);
}

// Construct menu 'buttons' to allow user to pause on one and double tap to select it
void constructSetupDisplay(std::vector<setupButton> *buttons)
{
    buttons->clear();

    // Can't use inBaseMode() or inRoverMode() here because we are in STATE_DISPLAY_SETUP
    addSetupButton(buttons, "Rover", STATE_ROVER_NOT_STARTED);
    addSetupButton(buttons, "Base", STATE_BASE_NOT_STARTED);
    addSetupButton(buttons, "BaseCast", STATE_BASE_CASTER_NOT_STARTED);
    if (present.display_type == DISPLAY_128x64)
        addSetupButton(buttons, "BaseAssist", STATE_BASE_ASSIST_NOT_STARTED);
    else
        addSetupButton(buttons, "BaseAsst", STATE_BASE_ASSIST_NOT_STARTED);

    if (present.ethernet_ws5500 == true)
    {
        addSetupButton(buttons, "NTP", STATE_NTPSERVER_NOT_STARTED);
    }

    addSetupButton(buttons, "Config", STATE_WEB_CONFIG_NOT_STARTED);

    if (pointPerfectIsEnabled() && pointPerfectServiceUsesKeys())
    {
        addSetupButton(buttons, "Get Keys", STATE_KEYS_REQUESTED);
    }

    addSetupButton(buttons, "E-Pair", STATE_ESPNOW_PAIRING_NOT_STARTED);

    // If only one active profile do not show any profiles
    if (getProfileCount() > 1)
    {
        for (int x = 0; x < getProfileCount(); x++)
        {
            int profile = getProfileNumberFromUnit(x);
            if (profile >= 0)
            {
                setupButton button;
                button.name = &profileNames[profile][0];
                button.newState = STATE_PROFILE;
                button.newProfile = x; // paintProfile needs the unit
                buttons->push_back(button);
            }
        }
    }

    addSetupButton(buttons, "Exit", STATE_NOT_SET);
}
