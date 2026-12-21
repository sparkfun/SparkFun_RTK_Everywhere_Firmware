/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
GNSS.ino

  GNSS layer implementation

  For any given GNSS receiver, the following functions need to be implemented:
  * begin() - Start communication with the device and its library
  * configure() - Runs once after a system wide factory reset. Any settings that need to be set but are not exposed to
the user.
  * configureRover() - Change mode to Rover. Request NMEA and RTCM changes as needed.
  * configureBase() - Change mode to Base. Fixed/Temp are controlled in states.ino. Request NMEA and RTCM changes as
needed.
  * setBaudRateComm() - Set baud rate for connection between microcontroller and GNSS receiver
  * setBaudRateData() - Set baud rate for connection to the GNSS UART connected to the connector labeled DATA
  * setBaudRateRadio() - Set baud rate for connection to the GNSS UART connected to the connector labeled RADIO
  * setRate() - Set the report rate of the GNSS receiver. May or may not drive NMEA/RTCM rates directly.
  * setConstellations() - Set the constellations and bands for the GNSS receiver
  * setElevation() - Set the degrees a GNSS satellite must be above the horizon in order to be used in location
calculation
  * setMinCN0() - Set dBHz a GNSS satellite's signal strength must be above in order to be used in location calculation
  * setPPS() - Set the width, period, and polarity of the pulse-per-second signal
  * setModel() - Set the model used when calculating a location
  * setMessagesNMEA() - Set the NMEA messages output during Base or Rover mode
  * setMessagesRTCMBase() - Set the RTCM messages output during Base mode
  * setMessagesRTCMRover() - Set the RTCM messages output during Rover mode
  * setMessagesOther(); - Set extra/other messages that should be logged and reported to consumers (Bluetooth, TCP, etc)
  * setPppService() - Set the PPP/HAS E6 capabilities of the receiver
  * setMultipathMitigation() - Set the multipath capabilities of the receiver
  * setTilt() - Set the GNSS receiver's output to be compatible with a tilt sensor
  * setExternalCorrections() - Set corrections protocol(s) on the UART connected to the RADIO port
  * saveConfiguration() - Save the current receiver's settings to the receiver's NVM
  * reset() - Reset the receiver (through software or hardware)
  * factoryReset() - Reset the receiver to factory settings
  There are many more but these form the core of any configuration interface.
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

//----------------------------------------
// Constants
//----------------------------------------

// The LG290P Serial test is fast. Give that the highest presentPriority
// Use the LG290P test to give the ZED time to start up. Do ZED next as I2C is quick
// ZED-X20P does not report the MOD= module name. So, test for F9P first...
// Mosaic is really slow to boot. Leave that until last
const GNSS_SUPPORT_ROUTINES gnssSupportRoutines[] =
{
#ifdef  COMPILE_LG290P
    {
        "LG290P",                 // name
        "L",                      // gnssModelIdentifier for Facet FP deviceName
        GNSS_RECEIVER_LG290P,     // _receiver
        lg290pIsPresentOnFacetFP, // _present
        0,                        // _presentPriority : highest
        lg290pNewClass,           // _newClass
        lg290pCommandList,        // _commandList
        lg290pCommandTypeJson,    // _commandTypeJson
        lg290pCreateString,       // _createString
        lg290pGetSettingValue,    // _getSettingValue
        lg290pNewSettingValue,    // _newSettingValue
        lg290pSettingsToFile,     // _settingToFile
    },
#endif // COMPILE_LG290P
#ifdef COMPILE_MOSAICX5
    {
        "Mosaic-X5",              // name
        "M",                      // gnssModelIdentifier for Facet FP deviceName
        GNSS_RECEIVER_MOSAIC_X5,  // _receiver
        mosaicIsPresentOnFacetFP, // _present
        -1,                       // _presentPriority
        mosaicNewClass,           // _newClass
        mosaicCommandList,        // _commandList
        mosaicCommandTypeJson,    // _commandTypeJson
        mosaicCreateString,       // _createString
        mosaicGetSettingValue,    // _getSettingValue
        mosaicNewSettingValue,    // _newSettingValue
        mosaicSettingsToFile,     // _settingToFile
    },
#endif // COMPILE_MOSAICX5
#ifdef COMPILE_UM980
    {
        "UM980",               // name
        "U",                   // gnssModelIdentifier for Facet FP deviceName
        GNSS_RECEIVER_UNKNOWN, // _receiver
        nullptr,               // _present
        -1,                    // _presentPriority
        nullptr,               // _newClass
        um980CommandList,      // _commandList
        um980CommandTypeJson,  // _commandTypeJson
        um980CreateString,     // _createString
        um980GetSettingValue,  // _getSettingValue
        um980NewSettingValue,  // _newSettingValue
        um980SettingsToFile,   // _settingToFile
    },
#endif // COMPILE_UM980
#ifdef COMPILE_ZED
    {
        "ZED-F9P",             // name
        "F",                   // gnssModelIdentifier for Facet FP deviceName
        GNSS_RECEIVER_F9P,     // _receiver
        f9pIsPresentOnFacetFP, // _present
        1,                     // _presentPriority : second highest, F9P reports the MOD= device name
        f9pNewClass,           // _newClass
        zedCommandList,        // _commandList
        zedCommandTypeJson,    // _commandTypeJson
        zedCreateString,       // _createString
        zedGetSettingValue,    // _getSettingValue
        zedNewSettingValue,    // _newSettingValue
        zedSettingsToFile,     // _settingToFile
    },
    {
        "ZED-X20P",             // name
        "X",                    // gnssModelIdentifier for Facet FP deviceName
        GNSS_RECEIVER_X20P,     // _receiver
        x20pIsPresentOnFacetFP, // _present
        2,                      // _presentPriority : third highest, does not report MOD=
        x20pNewClass,           // _newClass
        zedCommandList,         // _commandList
        zedCommandTypeJson,     // _commandTypeJson
        zedCreateString,        // _createString
        zedGetSettingValue,     // _getSettingValue
        zedNewSettingValue,     // _newSettingValue
        zedSettingsToFile,      // _settingToFile
    },
#endif // COMPILE_ZED
};
#define GNSS_SUPPORT_ROUTINES_ENTRIES (sizeof(gnssSupportRoutines) / sizeof(gnssSupportRoutines[0]))

// We may receive a command or the user may change a setting that needs to modify the configuration of the GNSS receiver
// Because this can take time, we group all the changes together and re-configure the receiver once the user has exited
// the menu system, closed the Web Config, or the CLI is closed.
enum
{
    GNSS_CONFIG_ONCE, // Settings specific to a receiver that don't fit into other setting categories
    GNSS_CONFIG_ROVER,
    GNSS_CONFIG_BASE,        // Apply any settings before the start of survey-in or fixed base
    GNSS_CONFIG_BASE_SURVEY, // Start survey in base
    GNSS_CONFIG_BASE_FIXED,  // Start fixed base
    GNSS_CONFIG_BAUD_RATE_RADIO,
    GNSS_CONFIG_BAUD_RATE_DATA,
    GNSS_CONFIG_FIX_RATE,
    GNSS_CONFIG_CONSTELLATION, // Turn on/off a constellation
    GNSS_CONFIG_ELEVATION,
    GNSS_CONFIG_CN0,
    GNSS_CONFIG_PPS,
    GNSS_CONFIG_MODEL,
    GNSS_CONFIG_MESSAGE_RATE_NMEA,       // Update NMEA message rates
    GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER, // Update RTCM Rover message rates
    GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE,  // Update RTCM Base message rates
    GNSS_CONFIG_MESSAGE_RATE_OTHER,      // Update any other messages (UBX, PQTM, etc)
    GNSS_CONFIG_PPP,                     // Enable/disable HAS E6 capabilities
    GNSS_CONFIG_MULTIPATH,
    GNSS_CONFIG_TILT,            // Enable/disable any output needed for tilt compensation
    GNSS_CONFIG_EXT_CORRECTIONS, // Enable / disable corrections protocol(s) on the Radio External port
    GNSS_CONFIG_LOGGING,         // Enable / disable logging
    GNSS_CONFIG_SAVE,            // Indicates current settings be saved to GNSS receiver NVM
    GNSS_CONFIG_RESET,           // Indicates receiver needs resetting
    GNSS_CONFIG_GNSS_SPECIFIC,   // Settings specific to this GNSS
    GNSS_CONFIG_RTCM_1033,       // Configure the RTCM 1033 Antenna Description on X5 / LG290P / UM980
    GNSS_CONFIG_GEOID,           // Built-in or custom geoid separation (applied to NMEA by the ESP32 on ZED)

    // Add new entries above here
    GNSS_CONFIG_MAX,
};

static const char *gnssConfigDisplayNames[] = {
    "ONCE",
    "ROVER",
    "BASE",
    "BASE SURVEY",
    "BASE FIXED",
    "BAUD_RATE_RADIO",
    "BAUD_RATE_DATA",
    "RATE",
    "CONSTELLATION",
    "ELEVATION",
    "CN0",
    "PPS",
    "MODEL",
    "MESSAGE_RATE_NMEA",
    "MESSAGE_RATE_RTCM_ROVER",
    "MESSAGE_RATE_RTCM_BASE",
    "MESSAGE_RATE_RTCM_OTHER",
    "PPP_HAS_B2B",
    "MULTIPATH",
    "TILT",
    "EXT_CORRECTIONS",
    "LOGGING",
    "SAVE",
    "RESET",
    "GNSS_SPECIFIC",
    "RTCM_1033",
    "GEOID",
};

static const int gnssConfigStateEntries = sizeof(gnssConfigDisplayNames) / sizeof(gnssConfigDisplayNames[0]);

volatile bool gnssConfigureInProgress = false;

// Set by $SPEXE,APPLY: service the pending GNSS configuration requests without waiting for the BLE
// command channel to go idle. Cleared once all requests are complete.
volatile bool gnssConfigureApplyRequested = false;

// On platforms that support / need it (i.e. mosaic-X5), refresh the
// COM port by sending an escape sequence or similar to make the
// GNSS snap out of it...
// Outputs:
//   Returns true if successful and false upon failure
bool GNSS::comPortRefresh()
{
    return true;
}

//----------------------------------------
// Indicate if there are any additional settings specific to this GNSS
// This governs setGnssSpecificConfiguration() and menuGnssSpecificConfiguration()
//----------------------------------------
bool GNSS::hasGnssSpecificConfiguration()
{
    return false; // Default to false ("no"). GNSS class implementation - if present - return true.
}

//----------------------------------------
// Returns true if the antenna is shorted
//----------------------------------------
bool GNSS::isAntennaShorted()
{
    return false;
}

//----------------------------------------
// Returns true if the antenna is shorted
//----------------------------------------
bool GNSS::isAntennaOpen()
{
    return false;
}

//----------------------------------------
// Configure any settings specific to this GNSS
//----------------------------------------
void GNSS::menuGnssSpecificConfiguration()
{
    ; // Nothing to do here....
}

//----------------------------------------
// Configure any additional settings specific to this GNSS
//----------------------------------------
bool GNSS::setGnssSpecificConfiguration()
{
    return true; // Return true to clear GNSS_CONFIG_GNSS_SPECIFIC
}

//----------------------------------------
// Antenna Short / Open detection
//----------------------------------------
bool GNSS::supportsAntennaShortOpen()
{
    return false;
}

void gnssUpdate()
{
    if (online.gnss == false)
        return;

    // Belt and suspender
    if (gnss == nullptr)
        return;

    // Allow the GNSS platform to update itself
    gnss->update();

    if (gnssConfigureComplete() == true)
    {
        gnssConfigureApplyRequested = false; // Nothing left to apply

        // We need to establish the logging type:
        //  After a device has completed boot up (the GNSS may or may not have been reconfigured)
        //  After a user changes the message configurations (NMEA, RTCM, or OTHER).
        if (loggingType == LOGGING_UNKNOWN)
            setLoggingType(); // Update Standard, PPP, or custom for icon selection

        return; // No configuration requests
    }

    // Handle any requested configuration changes
    // Only update the GNSS receiver once the CLI, serial menu, and Web Config interfaces are disconnected
    // This is to avoid multiple reconfigure delays when multiple commands are received, ie enable GPS, disable Galileo,
    // should only trigger one GNSS reconfigure
    // A mode change (ie, $SPSET,setState) blocks the state machine until the GNSS is configured. Don't wait for
    // the BLE command channel to go idle: the app may keep polling (ie, $SPGET,setState) and the idle timeout
    // would never expire. Likewise, $SPEXE,APPLY asks for the pending changes to be applied now.
    if ((inMainMenu == false) && (inWebConfigMode() == false) &&
        ((bluetoothCommandIsConnected() == false) || gnssModeChangePending() || gnssConfigureApplyRequested))
    {
        gnssConfigureInProgress = true; // Set the 'semaphore'
        bool result = true;

        // Service requests
        // Clear the requests as they are completed successfully
        // If a platform requires a device reset to complete the config (ie, LG290P changing constellations) then
        // the platform specific function should call gnssConfigure(GNSS_CONFIG_RESET)

        if (gnssConfigureRequested(GNSS_CONFIG_ONCE))
        {
            if (gnss->configure() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_ONCE);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        // For some receivers (ie, UM980) changing the model changes to Rover/Base.
        // Configure model before setting the mode and message rates
        if (gnssConfigureRequested(GNSS_CONFIG_MODEL))
        {
            if (gnss->setModel(settings.dynamicModel) == true)
            {
                gnssConfigureClear(GNSS_CONFIG_MODEL);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        // The UM980 needs the undulation set before it enters base mode
        if (gnssConfigureRequested(GNSS_CONFIG_GEOID))
        {
            if (gnss->setGeoidSeparation(settings.enableCustomGeoidSeparation, settings.customGeoidSeparation) ==
                true)
            {
                gnssConfigureClear(GNSS_CONFIG_GEOID);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_ROVER))
        {
            if (gnss->configureRover() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_ROVER);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_BASE))
        {
            if (gnss->configureBase() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_BASE);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        // Starting a survey-in or a fixed base only makes sense in the matching base states. A request can be left
        // over if the mode changed before it was serviced (ie, coordinates changed, then System menu 'R' to Rover,
        // or a request bit restored from NVM at power on). Servicing it would put the receiver into base mode while
        // the system is a rover. The state machine requests these again when it enters the base states.
        if (gnssConfigurePending(GNSS_CONFIG_BASE_SURVEY) && (systemState != STATE_BASE_TEMP_SETTLE) &&
            (systemState != STATE_BASE_TEMP_SURVEY_STARTED))
        {
            if (settings.debugGnssConfig)
                systemPrintln("Ignoring BASE SURVEY request: not in survey-in base mode");
            gnssConfigureClear(GNSS_CONFIG_BASE_SURVEY);
        }
        if (gnssConfigurePending(GNSS_CONFIG_BASE_FIXED) && (systemState != STATE_BASE_FIXED_NOT_STARTED) &&
            (systemState != STATE_BASE_FIXED_TRANSMITTING))
        {
            if (settings.debugGnssConfig)
                systemPrintln("Ignoring BASE FIXED request: not in fixed base mode");
            gnssConfigureClear(GNSS_CONFIG_BASE_FIXED);
        }

        if (gnssConfigureRequested(GNSS_CONFIG_BASE_SURVEY))
        {
            if (gnss->surveyInStart() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_BASE_SURVEY);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_BASE_FIXED))
        {
            if (gnss->fixedBaseStart() == true)
            {
                gnssFixedBaseMarkApplied(); // Record the coordinates now in use by the receiver
                gnssConfigureClear(GNSS_CONFIG_BASE_FIXED);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_RTCM_1033))
        {
            if (gnss->configureRtcm1033() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_RTCM_1033);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_BAUD_RATE_RADIO))
        {
            uint32_t baud = getBaudRateForGnssRadio(); // Override with LoRa baud if needed
            if (settings.debugGnssConfig == true)
                systemPrintf("Setting GNSS radio port baud to %ld\r\n", baud);
            if (gnss->setBaudRateRadio(baud) == true)
            {
                gnssConfigureClear(GNSS_CONFIG_BAUD_RATE_RADIO);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_BAUD_RATE_DATA))
        {
            if (gnss->setBaudRateData(settings.dataPortBaud) == true)
            {
                gnssConfigureClear(GNSS_CONFIG_BAUD_RATE_DATA);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_FIX_RATE))
        {
            // Backstop for the interfaces: never apply a rate that breaks tilt compensation (ie, a Web Config
            // save that turned tilt compensation back on, or a rate set before tilt was enabled)
            if (gnssMeasurementRateAllowed(settings.measurementRateMs) == false)
            {
                systemPrintf("%s. Using 5Hz.\r\n", TILT_MEASUREMENT_RATE_ERROR);
                settings.measurementRateMs = TILT_MEASUREMENT_RATE_MS_MAX;
            }

            if (gnss->setRate(settings.measurementRateMs / 1000.0) == true)
            {
                gnssConfigureClear(GNSS_CONFIG_FIX_RATE);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_CONSTELLATION))
        {
            if (gnss->setConstellations() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_CONSTELLATION);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_ELEVATION))
        {
            if (gnss->setElevation(settings.minElev) == true)
            {
                gnssConfigureClear(GNSS_CONFIG_ELEVATION);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_CN0))
        {
            if (gnss->setMinCN0(settings.minCN0) == true)
            {
                gnssConfigureClear(GNSS_CONFIG_CN0);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_PPS))
        {
            if (gnss->setPPS() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_PPS);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_PPP))
        {
            if (gnss->setPppService() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_PPP);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_MULTIPATH))
        {
            if (gnss->setMultipathMitigation(settings.enableMultipathMitigation) == true)
            {
                gnssConfigureClear(GNSS_CONFIG_MULTIPATH);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_MESSAGE_RATE_NMEA))
        {
            if (gnss->setMessagesNMEA() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_MESSAGE_RATE_NMEA);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
                setLoggingType();                // Update Standard, PPP, or custom for icon selection
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER))
        {
            if (settings.debugGnssConfig == true && gnss->gnssInRoverMode() == false)
                systemPrintln("Warning: Change to RTCM Rover rates requested but not in Rover mode.");

            if (gnss->setMessagesRTCMRover() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
                setLoggingType();                // Update Standard, PPP, or custom for icon selection
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE))
        {
            if (settings.debugGnssConfig == true)
                if (gnss->gnssInBaseFixedMode() == false && gnss->gnssInBaseSurveyInMode() == false)
                    systemPrintln("Warning: Change to RTCM Base rates requested but not in Base mode.");

            if (gnss->setMessagesRTCMBase() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
                setLoggingType();                // Update Standard, PPP, or custom for icon selection
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_MESSAGE_RATE_OTHER))
        {
            if (gnss->setMessagesOther() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_MESSAGE_RATE_OTHER);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
                setLoggingType();                // Update Standard, PPP, or custom for icon selection
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_TILT))
        {
            if (gnss->setTilt() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_TILT);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_EXT_CORRECTIONS))
        {
            // If settings.enableExtCorrRadio is true, we need RTCM input
            // On Facet FP, we also need RTCM if LoRa is enabled
            bool lora;
            bool enableExtCorrRadio = gnssExternalCorrectionsSelected(lora);
            // Set the protocols if either LoRa or External Radio _may_ need the port
            // Note: this is probably redundant. correctionUpdateSource() will enable / disable
            // the port protocols as needed, based on the priority of external radio (and LoRa)
            // corrections
            if (gnss->setExternalCorrections(getGnssExternalCorrectionsPort(), enableExtCorrRadio,
                true, "gnssUpdate GNSS_CONFIG_EXT_CORRECTIONS") == true) // Force the setting
            {
                gnssConfigureClear(GNSS_CONFIG_EXT_CORRECTIONS);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_LOGGING))
        {
            if (gnss->setLogging() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_LOGGING);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        if (gnssConfigureRequested(GNSS_CONFIG_GNSS_SPECIFIC))
        {
            if (gnss->setGnssSpecificConfiguration() == true)
            {
                gnssConfigureClear(GNSS_CONFIG_GNSS_SPECIFIC);
                gnssConfigure(GNSS_CONFIG_SAVE); // Request receiver commit this change to NVM
            }
        }

        // Save changes to NVM
        if (gnssConfigureRequested(GNSS_CONFIG_SAVE))
        {
            if (gnss->saveConfiguration())
                gnssConfigureClear(GNSS_CONFIG_SAVE);
        }

        if (gnssConfigureRequested(GNSS_CONFIG_RESET))
        {
            if (gnss->reset())
                gnssConfigureClear(GNSS_CONFIG_RESET);
        }

        // If gnssConfigureRequest bits are still set, the next update will attempt to service them.

        if (settings.gnssConfigureRequest != 0)
        {
            if (settings.debugGnssConfig)
            {
                systemPrint("Remaining gnssConfigureRequest: ");

                for (int x = 0; x < GNSS_CONFIG_MAX; x++)
                {
                    if (gnssConfigureRequested(x))
                        systemPrintf("%s ", gnssConfigDisplayNames[x]);
                }
                systemPrintln();
            }

            // On Facet FP mosaic-X5:
            //   If NTRIP has been connected and corrections have been pushed to the GNSS over COM1
            //   Then the corrections are stopped (e.g. NTRIP is disabled)
            //   COM1 can ignore incoming commands and the above GNSS configuration fails with a timeout
            //   The solution is to send the escape sequence
            gnss->comPortRefresh();
        }

        // settings.gnssConfigureRequest was likely changed. Record the current config state to ESP32 NVM
        recordSystemSettings();

        gnssConfigureInProgress = false; // Clear the 'semaphore'

    } // end bleCommandIdleTimeout, inMainMenu, inWebConfigMode()
}

//----------------------------------------
// Verify the GNSS tables
//----------------------------------------
void gnssVerifyTables()
{
    if (gnssConfigStateEntries != GNSS_CONFIG_MAX)
        reportFatalError("Fix gnssConfigStateEntries to match GNSS Config Enum");

#ifdef COMPILE_ZED
    // Many ZED support functions (e.g. getMessageNumberByName) return uint8_t
    if (MAX_UBX_MSG > 255)
        reportFatalError("Fix ZED support functions to match MAX_UBX_MSG");
    // Validate ZED MAX_UBX_MSG_RTCM. Not great, but something...
    GNSS_ZED zed;
    if (MAX_UBX_MSG_RTCM
        != (zed.getMessageNumberByNameSkipChecks("RXM_COR")
            - zed.getMessageNumberByNameSkipChecks("RTCM_1005")))
        reportFatalError("Fix MAX_UBX_MSG_RTCM to match RTCM messages");
#endif
}

// Given a bit to configure, set that bit in the overall bitfield
void gnssConfigure(uint32_t configureBit)
{
    uint32_t mask = (1 << configureBit);
    settings.gnssConfigureRequest |= mask; // Set the bit
}

// Given a bit to configure, clear that bit from the overall bitfield
void gnssConfigureClear(uint32_t configureBit)
{
    uint32_t mask = (1 << configureBit);

    if (settings.debugGnssConfig && (settings.gnssConfigureRequest & mask))
        systemPrintf("GNSS Config Clear: %s\r\n", gnssConfigDisplayNames[configureBit]);

    settings.gnssConfigureRequest &= ~mask; // Clear the bit
}

// Return true if a given bit is set
bool gnssConfigureRequested(uint32_t configureBit)
{
    uint32_t mask = (1 << configureBit);

    if (settings.debugGnssConfig && (settings.gnssConfigureRequest & mask))
        systemPrintf("GNSS Config Request: %s\r\n", gnssConfigDisplayNames[configureBit]);

    return (settings.gnssConfigureRequest & mask);
}

// Return true if a given bit is set. Unlike gnssConfigureRequested(), does not print a debug message, so it can be
// polled (ie, by the state machine) without flooding the output.
bool gnssConfigurePending(uint32_t configureBit)
{
    uint32_t mask = (1 << configureBit);
    return (settings.gnssConfigureRequest & mask);
}

//----------------------------------------
// Returns true if this measurement rate (milliseconds between measurements) can be used. With a tilt sensor
// online and tilt compensation enabled, the rate must be 5Hz or faster.
//----------------------------------------
bool gnssMeasurementRateAllowed(double rateMs)
{
    if (present.imu_im19 && settings.enableTiltCompensation && (rateMs > TILT_MEASUREMENT_RATE_MS_MAX))
        return (false);
    return (true);
}

// Set all bits in the request bitfield to cause the GNSS receiver to go through a full (re)configuration
void gnssConfigureDefaults()
{
    for (int x = 0; x < GNSS_CONFIG_MAX; x++)
        gnssConfigure(x);

    // Clear request bits that do not need to be set after a factory reset
    gnssConfigureClear(GNSS_CONFIG_BASE);
    gnssConfigureClear(GNSS_CONFIG_BASE_SURVEY);
    gnssConfigureClear(GNSS_CONFIG_BASE_FIXED);
    gnssConfigureClear(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE);
    gnssConfigureClear(GNSS_CONFIG_RESET);
}

// Returns true once all configuration requests are cleared
bool gnssConfigureComplete()
{
    if (settings.gnssConfigureRequest == 0)
        return (true);
    return (false);
}

// GSV is large and changes slowly, so it is never output faster than once per second. A slower rate set by the
// user is kept. rate is the number of solutions between outputs (ZED, LG290P), 0 is off. The setting itself is
// not changed, only the rate sent to the receiver.
uint8_t gnssLimitGsvRate(uint8_t rate, uint32_t msBetweenSolutions)
{
    return (gnssLimitMessageRate(rate, msBetweenSolutions, 1000));
}

// Limit a message rate so the message is output no more often than every minimumMs. rate is the number of
// solutions between outputs, 0 is off. A slower rate set by the user is kept.
uint8_t gnssLimitMessageRate(uint8_t rate, uint32_t msBetweenSolutions, uint32_t minimumMs)
{
    if ((rate == 0) || (msBetweenSolutions == 0))
        return (rate);

    uint32_t minimumRate = (minimumMs + msBetweenSolutions - 1) / msBetweenSolutions; // Rounded up
    if (minimumRate > 255)
        minimumRate = 255;
    if (rate < minimumRate)
        rate = minimumRate;
    return (rate);
}

// Returns true if the state machine is waiting on the GNSS to complete a mode change (Rover, Base, Survey-in,
// Fixed base). These requests are serviced immediately rather than waiting for the BLE command channel to go idle.
bool gnssModeChangePending()
{
    switch (systemState)
    {
    case STATE_ROVER_CONFIG_WAIT:
    case STATE_BASE_CONFIG_WAIT:
    case STATE_BASE_FIXED_NOT_STARTED:
        return (true);
    case STATE_BASE_TEMP_SURVEY_STARTED:
        return (gnssConfigureRequested(GNSS_CONFIG_BASE_SURVEY));
    default:
        return (false);
    }
}

//----------------------------------------
// Re-send the RTCM configuration (MSM type, RTCM minimum elevation) for the current mode
//----------------------------------------
void gnssConfigureRtcmForMode()
{
    if (inBaseMode())
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE);
    else
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER);
}

//----------------------------------------
// Request the GNSS configuration for a single-value GNSS setting following a set command
// (ie, $SPSET,minElev,15). The serial menus request these directly.
//----------------------------------------
bool gnssCmdUpdateSetting(const char *settingName, void *settingData, int settingType)
{
    if (strcmp(settingName, "minElev") == 0)
        gnssConfigure(GNSS_CONFIG_ELEVATION);
    else if (strcmp(settingName, "minCN0") == 0)
        gnssConfigure(GNSS_CONFIG_CN0);
    else if (strcmp(settingName, "measurementRateMs") == 0)
        gnssConfigure(GNSS_CONFIG_FIX_RATE);
    else if (strcmp(settingName, "dynamicModel") == 0)
        gnssConfigure(GNSS_CONFIG_MODEL);
    else if ((strcmp(settingName, "useMSM7") == 0) || (strcmp(settingName, "rtcmMinElev") == 0))
        gnssConfigureRtcmForMode();
    else if (strcmp(settingName, "enableMultipathMitigation") == 0)
        gnssConfigure(GNSS_CONFIG_MULTIPATH);
    else if ((strcmp(settingName, "enableCustomGeoidSeparation") == 0) ||
             (strcmp(settingName, "customGeoidSeparation") == 0))
        gnssConfigure(GNSS_CONFIG_GEOID);
    else if (strcmp(settingName, "dataPortBaud") == 0) // Range checked in processCommand()
        gnssConfigure(GNSS_CONFIG_BAUD_RATE_DATA);
    else if (strcmp(settingName, "radioPortBaud") == 0) // Range checked in processCommand()
        gnssConfigure(GNSS_CONFIG_BAUD_RATE_RADIO);
    else if (strncmp(settingName, "ppp", 3) == 0) // pppMode, pppDatum, pppTimeout, ppp*Convergence
        gnssConfigure(GNSS_CONFIG_PPP);
    else if (strcmp(settingName, "enableNmeaOnRadio") == 0) // Same as the Ports menu
    {
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA);  // Enable / disable NMEA on the radio or DATA port
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_OTHER); // Make sure PQTMRTCMIS is enabled on LG290P
    }
    else if (strcmp(settingName, "enableExtCorrRadio") == 0) // Same as the Ports menu
    {
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA);
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_OTHER);
        gnssConfigure(GNSS_CONFIG_EXT_CORRECTIONS);
    }

    return (true);
}

//----------------------------------------
// Update the constellations following a set command
//----------------------------------------
bool gnssCmdUpdateConstellations(const char *settingName, void *settingData, int settingType)
{
    gnssConfigure(GNSS_CONFIG_CONSTELLATION); // Request receiver to use new settings

    return (true);
}

//----------------------------------------
// Reconfigure the GNSS after enableLora changes, as the Radio menu does: NMEA, other messages and
// the corrections input depend on it
//----------------------------------------
bool gnssCmdUpdateLora(const char *settingName, void *settingData, int settingType)
{
    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA);
    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_OTHER);
    gnssConfigure(GNSS_CONFIG_EXT_CORRECTIONS);
    return (true);
}

//----------------------------------------
// Update the message rates following a set command
//----------------------------------------
bool gnssCmdUpdateMessageRates(const char *settingName, void *settingData, int settingType)
{
    bool requested = false;

    // NMEA stream / rate settings
    if ((strncmp(settingName, "messageRateNMEA_", strlen("messageRateNMEA_")) == 0) ||
        (strncmp(settingName, "ubxMessageRate_NMEA_", strlen("ubxMessageRate_NMEA_")) == 0) ||
        (strncmp(settingName, "messageStreamNMEA_", strlen("messageStreamNMEA_")) == 0) ||
        (strncmp(settingName, "streamIntervalNMEA_", strlen("streamIntervalNMEA_")) == 0))
    {
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA);
        requested = true;
    }

    // Rover RTCM stream / rate settings
    if ((strncmp(settingName, "messageRateRTCMRover_", strlen("messageRateRTCMRover_")) == 0) ||
        (strncmp(settingName, "ubxMessageRate_RTCM_", strlen("ubxMessageRate_RTCM_")) == 0) ||
        (strncmp(settingName, "messageIntervalRTCMRover_", strlen("messageIntervalRTCMRover_")) == 0) ||
        (strncmp(settingName, "messageEnabledRTCMRover_", strlen("messageEnabledRTCMRover_")) == 0))
    {
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER);
        requested = true;
    }

    // Base RTCM stream / rate settings
    if ((strncmp(settingName, "messageRateRTCMBase_", strlen("messageRateRTCMBase_")) == 0) ||
        (strncmp(settingName, "ubxMessageRateBase_RTCM_", strlen("ubxMessageRateBase_RTCM_")) == 0) ||
        (strncmp(settingName, "messageIntervalRTCMBase_", strlen("messageIntervalRTCMBase_")) == 0) ||
        (strncmp(settingName, "messageEnabledRTCMBase_", strlen("messageEnabledRTCMBase_")) == 0))
    {
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE);
        requested = true;
    }

    // Other message groups (e.g. UBX RXM / PQTM)
    if ((strncmp(settingName, "ubxMessageRate_RXM_", strlen("ubxMessageRate_RXM_")) == 0) ||
        (strncmp(settingName, "messageRatePQTM_", strlen("messageRatePQTM_")) == 0))
    {
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_OTHER);
        requested = true;
    }

    // Fallback for unknown message-rate keys: preserve legacy behavior
    if (requested == false)
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER);

    return (true);
}

//----------------------------------------
// Fixed base coordinate tracking
//
// The GNSS receivers store their fixed base mode and coordinates in their own NVM. fixedBaseStart() skips
// reconfiguration when the receiver is already in fixed base mode to avoid needless (and on some platforms,
// ie LG290P, slow) resets. To detect when the user has entered new coordinates, a fingerprint (CRC32) of all the
// settings used by fixedBaseStart() is recorded once the coordinates are applied. If the current fingerprint does
// not match the recorded one, the coordinates are re-applied even if the receiver is already in fixed base mode.
//
// The fingerprint is stored in its own LittleFS file (not in settings) because it describes the state of the
// receiver, which is shared by all profiles.
//----------------------------------------
static const char *fixedBaseAppliedFileName = "/fixedBaseApplied.txt";
static uint32_t fixedBaseAppliedFingerprint = 0;
static bool fixedBaseAppliedFingerprintLoaded = false;

// Compute a fingerprint of all the settings that fixedBaseStart() sends to the receiver
uint32_t gnssFixedBaseFingerprint()
{
    uint32_t crc = 0;
    crc = crc32Compute(crc, (const uint8_t *)&settings.fixedBaseCoordinateType, sizeof(settings.fixedBaseCoordinateType));
    crc = crc32Compute(crc, (const uint8_t *)&settings.fixedEcefX, sizeof(settings.fixedEcefX));
    crc = crc32Compute(crc, (const uint8_t *)&settings.fixedEcefY, sizeof(settings.fixedEcefY));
    crc = crc32Compute(crc, (const uint8_t *)&settings.fixedEcefZ, sizeof(settings.fixedEcefZ));
    crc = crc32Compute(crc, (const uint8_t *)&settings.fixedLat, sizeof(settings.fixedLat));
    crc = crc32Compute(crc, (const uint8_t *)&settings.fixedLong, sizeof(settings.fixedLong));
    crc = crc32Compute(crc, (const uint8_t *)&settings.fixedAltitude, sizeof(settings.fixedAltitude));
    crc = crc32Compute(crc, (const uint8_t *)&settings.antennaHeight_mm, sizeof(settings.antennaHeight_mm));
    crc = crc32Compute(crc, (const uint8_t *)&settings.antennaPhaseCenter_mm, sizeof(settings.antennaPhaseCenter_mm));
    crc = crc32Compute(crc, (const uint8_t *)&settings.um980FixedBaseLLHSubtractSeparation,
                       sizeof(settings.um980FixedBaseLLHSubtractSeparation));
    return (crc);
}

// Returns true if the current fixed base settings match those last applied to the receiver
bool gnssFixedBaseCoordinatesApplied()
{
    if (fixedBaseAppliedFingerprintLoaded == false)
    {
        fixedBaseAppliedFingerprintLoaded = true;
        fixedBaseAppliedFingerprint = 0;

        if (LittleFS.exists(fixedBaseAppliedFileName))
        {
            File file = LittleFS.open(fixedBaseAppliedFileName, FILE_READ);
            if (file)
            {
                uint32_t value;
                if (file.read((uint8_t *)&value, sizeof(value)) == sizeof(value))
                    fixedBaseAppliedFingerprint = value;
                file.close();
            }
        }
    }

    bool applied = (fixedBaseAppliedFingerprint == gnssFixedBaseFingerprint());
    if (settings.debugGnssConfig && (applied == false))
        systemPrintln("Fixed base coordinates have changed and need to be applied");
    return (applied);
}

// Record that the current fixed base settings have been applied to the receiver
void gnssFixedBaseMarkApplied()
{
    uint32_t fingerprint = gnssFixedBaseFingerprint();
    fixedBaseAppliedFingerprintLoaded = true;
    if (fingerprint == fixedBaseAppliedFingerprint)
        return; // Nothing changed, avoid a needless flash write

    fixedBaseAppliedFingerprint = fingerprint;

    File file = LittleFS.open(fixedBaseAppliedFileName, FILE_WRITE);
    if (!file)
    {
        if (settings.debugGnssConfig)
            systemPrintf("%s failed to open\r\n", fixedBaseAppliedFileName);
        return;
    }
    file.write((const uint8_t *)&fingerprint, sizeof(fingerprint));
    file.close();
}

// Call after any setting used by fixedBaseStart() is changed (coordinates, coordinate type, antenna height, APC).
// If the system is operating as a fixed base, request the receiver use the new settings. Otherwise, just change the
// setting: this prevents a user, while in Rover mode but changing a Base setting, from entering Base mode. The new
// settings are applied the next time fixed base mode starts.
void gnssFixedBaseSettingsChanged()
{
    if ((settings.fixedBase == true) &&
        ((systemState == STATE_BASE_FIXED_NOT_STARTED) || (systemState == STATE_BASE_FIXED_TRANSMITTING)))
    {
        gnssConfigure(GNSS_CONFIG_BASE_FIXED); // Request receiver to use new settings

        // Return to STATE_BASE_FIXED_NOT_STARTED until the new coordinates are applied. This shows the base as
        // starting rather than transmitting, and applies the fixed base start timeout: if the new coordinates
        // can't be applied, the unit returns to Rover rather than continue to transmit the old coordinates.
        if (systemState == STATE_BASE_FIXED_TRANSMITTING)
            stateRequestFixedBaseReapply();
    }
}

// Call after settings.fixedBase is changed (Survey-In <-> Fixed). Switching between Survey-In and Fixed requires
// walking the base state machine again: STATE_BASE_NOT_STARTED requests configureBase() for the new base type, then
// STATE_BASE_CONFIG_WAIT starts either the survey-in (STATE_BASE_TEMP_SETTLE) or the fixed base
// (STATE_BASE_FIXED_NOT_STARTED). Simply requesting GNSS_CONFIG_BASE does not do this because the state machine
// stays in the old base state. If not operating as a base, just change the setting: this prevents a user, while in
// Rover mode but changing a Base setting, from entering Base mode.
void gnssBaseTypeChanged()
{
    bool runningSurveyIn = (systemState >= STATE_BASE_TEMP_SETTLE) && (systemState <= STATE_BASE_TEMP_TRANSMITTING);
    bool runningFixed = (systemState >= STATE_BASE_FIXED_NOT_STARTED) && (systemState <= STATE_BASE_FIXED_TRANSMITTING);
    bool configuring = (systemState == STATE_BASE_NOT_STARTED) || (systemState == STATE_BASE_CONFIG_WAIT);

    // Only restart if the running base type no longer matches the setting. This avoids interrupting a running
    // base when the setting is re-sent with the same value (ie, the menu toggled twice, or an app re-sending
    // all its settings). While configuring, the base type may already have been used, so restart to be safe.
    if ((runningSurveyIn && settings.fixedBase) || (runningFixed && !settings.fixedBase) || configuring)
    {
        if (settings.debugGnssConfig)
            systemPrintf("Base type changed to %s, restarting Base mode\r\n",
                         settings.fixedBase ? "Fixed" : "Survey-In");
        stateRequestBaseRestart();
    }
}

//----------------------------------------
// Restart Base mode following a base type change from a set command (ie, $SPSET,fixedBase,1)
//----------------------------------------
bool gnssCmdUpdateBaseType(const char *settingName, void *settingData, int settingType)
{
    gnssBaseTypeChanged();
    return (true);
}

//----------------------------------------
// Resend the NMEA message rates following a set command that changes them (ie, $SPSET,enableTiltCompensation,0)
//----------------------------------------
bool gnssCmdUpdateNmeaRates(const char *settingName, void *settingData, int settingType)
{
    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA);
    return (true);
}

//----------------------------------------
// Apply new fixed base coordinates following a set command (ie, $SPSET,fixedEcefX,-1280206.568)
//----------------------------------------
bool gnssCmdUpdateFixedBase(const char *settingName, void *settingData, int settingType)
{
    gnssFixedBaseSettingsChanged();
    return (true);
}

// Periodically push GGA sentence over NTRIP Client, to Caster, if enabled
// We must not push to the Caster while we are reading data from the Caster
// See #695
// pushGPGGA is called by processUart1Message from gnssReadTask
// ntripClient->read is called by ntripClientUpdate and ntripClientResponse from networkUpdate from loop
// We need to make sure processUart1Message doesn't gatecrash
// If ggaData is provided, store it. If ggaData is nullptr, try to push it
static void pushGPGGA(char *ggaData)
{
    static char storedGPGGA[100];

    static SemaphoreHandle_t reentrant = xSemaphoreCreateMutex(); // Create the mutex

    if (xSemaphoreTake(reentrant, 10 / portTICK_PERIOD_MS) == pdPASS)
    {
        do
        {
            // Save the ggaData string
            if (ggaData)
            {
                snprintf(storedGPGGA, sizeof(storedGPGGA), "%s", ggaData);
                break;
            }

            // Verify that a GGA string has been saved
            if (storedGPGGA[0])
                // Push our current GGA sentence to caster
                ntripClientPushGGA(storedGPGGA);
        } while (0);
        xSemaphoreGive(reentrant);
    }
}

// Detect what type of GNSS receiver module is installed
// using serial or other begin() methods
// To reduce potential false ID's, record the ID to NVM
// If we have a previous ID, use it
bool gnssDetectReceiverType()
{
    int index;
    bool ranDetection;

    // Currently only the Facet FP requires GNSS receiver detection
    if (productVariant != RTK_FACET_FP)
        return true;

    if (gpioExpanderDetectGnss() == true)
    {
        gpioGnssBoot(); // Tell GNSS to run

        // Start auto-detect if NVM is not yet set
        ranDetection = false;
        if (settings.detectedGnssReceiver == GNSS_RECEIVER_UNKNOWN)
        {
            ranDetection = true;
            systemPrintln("Beginning GNSS autodetection");
            displayGNSSAutodetect(0);

            // Construct a vector of GNSS _present tests by priority:
            //  0 : highest priority
            //  1 : next highest priority
            // -1 : no priority
            // If two entries have the same _presentPriority, they will prioritised by order
            std::vector<int> gnssPresentByPriority;
            gnssPresentByPriority.clear(); // Redundant?

            // Determine the highest priority value actually present, since it can exceed
            // GNSS_SUPPORT_ROUTINES_ENTRIES if receivers are compile guarded out
            int8_t maxPriority = -1;
            for (index = 0; index < GNSS_SUPPORT_ROUTINES_ENTRIES; index++)
            {
                if (gnssSupportRoutines[index]._present && gnssSupportRoutines[index]._presentPriority > maxPriority)
                    maxPriority = gnssSupportRoutines[index]._presentPriority;
            }

            for (int8_t priority = 0; priority <= maxPriority; priority++)
            {
                for (index = 0; index < GNSS_SUPPORT_ROUTINES_ENTRIES; index++)
                {
                    if ((gnssSupportRoutines[index]._present)
                        && (gnssSupportRoutines[index]._presentPriority == priority))
                        gnssPresentByPriority.push_back(index);
                }
            }

            for (index = 0; index < GNSS_SUPPORT_ROUTINES_ENTRIES; index++)
            {
                if ((gnssSupportRoutines[index]._present)
                    && (gnssSupportRoutines[index]._presentPriority < 0)) // -1 is "no priority"
                    gnssPresentByPriority.push_back(index);
            }

            // Step through the _present detection routines in order of priority. A receiver that does not
            // answer (ie, an LG290P hung after power on) is reset and tested a second time.
            for (int attempt = 0; attempt < 2; attempt++)
            {
                if (attempt > 0)
                {
                    systemPrintln("GNSS receiver not identified. Resetting the GNSS and trying again");
                    gpioExpanderDetectGnssForced(); // Reset the GNSS
                    gpioGnssBoot();                 // Tell GNSS to run
                }

                for (auto it = gnssPresentByPriority.begin(); it != gnssPresentByPriority.end(); it = std::next(it))
                {
                    if (gnssSupportRoutines[*it]._present())
                    {
                        systemPrintf("Auto-detected GNSS receiver: %s\r\n",
                                    gnssSupportRoutines[*it].name);
                        settings.detectedGnssReceiver = gnssSupportRoutines[*it]._receiver;
                        recordSystemSettings(); // Record the detected GNSS receiver and avoid this test in the future
                        break;
                    }
                }

                if (settings.detectedGnssReceiver != GNSS_RECEIVER_UNKNOWN)
                    break;
            }
        }

        if (settings.detectedGnssReceiver != GNSS_RECEIVER_UNKNOWN)
        {
            // Create the GNSS class instance
            for (index = 0; index < GNSS_SUPPORT_ROUTINES_ENTRIES; index++)
            {
                if (settings.detectedGnssReceiver == gnssSupportRoutines[index]._receiver)
                {
                    if (gnssSupportRoutines[index]._newClass)
                        gnssSupportRoutines[index]._newClass();
                    return ranDetection;
                }
            }
        }
    }

    // Auto ID failed, mark everything as unknown
    // Note: there can be only one! If you use "gnss = (GNSS *)new GNSS_None();"
    // more than once, you get a really obscure linker error and your compilation
    // will fail... The code above has been rearranged so we only need to use it once.
    gnss = (GNSS *)new GNSS_None();
    systemPrintln("Failed to detect or identify a Flex module.");
    settings.enablePrintBatteryMessages = true; // Print _something_ to the console
    displayGNSSAutodetectFailed(2000);
    return true;
}

//----------------------------------------
// Restore the GNSS to the factory settings
//----------------------------------------
void gnssFactoryReset()
{
    gnss->factoryReset();
}

//----------------------------------------
void gnssBeginFirmwareUpdate()
{
    // Note: UM980 needs its own dedicated update function, due to the T@ and bootloader trigger

    // Flag that we are in direct connect mode
    inDirectConnectMode = true;

    // Note: we can't call gnssRemovePassthroughFile() here as closing Tera Term will reset the ESP32,
    //       returning the firmware to normal operation...

    // Paint GNSS Update
    paintGnssUpdate();

    // On Facet FP, set SW5 to provide a direct connection from GNSS UART1 to CH342 Channel A
    if (productVariant == RTK_FACET_FP)
        gnssFirmwareDirectConnectHardware();
    else
        gnssFirmwareDirectConnectSoftware();

    // Remove the special file. See #763 . Do the file removal in the loop
    gnssRemovePassthroughFile();

    systemFlush(); // Complete prints

    ESP.restart();
}

//----------------------------------------
void gnssFirmwareDirectConnectSoftware()
{
    // Note: UM980 needs its own dedicated update function, due to the T@ and bootloader trigger

    // Note: gnssBeginFirmwareUpdate is called during setup, after identify board. I2C, gpio expanders, buttons
    //  and display have all been initialized. But, importantly, the UARTs have not yet been started.
    //  This makes our job much easier...

    // Stop all UART tasks. Redundant
    tasksStopGnssUart();

    uint32_t serialBaud = 115200;

    forceGnssCommunicationRate(serialBaud);

    systemPrintln();
    systemPrintln("Entering GNSS direct connect for firmware update and configuration");
    systemPrintln("Disconnect this terminal connection");
    systemPrintln("Use the GNSS manufacturer software to update the firmware");
    systemPrintf("Baudrate: %dbps\r\n", serialBaud);
    systemPrintf("Press the %s button to return to normal operation\r\n", present.button_mode ? "mode" : "power");
    systemPrintf("Or send %s to return to normal operation without a button\r\n", DIRECT_CONNECT_EXIT_SEQUENCE);
    systemFlush();

    Serial.end(); // We must end before we begin otherwise the UART settings are corrupted
    Serial.begin(serialBaud);

    if (serialGNSS == nullptr)
        serialGNSS = new HardwareSerial(1); // Use UART1 on the ESP32 for communication with the GNSS module

    serialGNSS->setRxBufferSize(settings.uartReceiveBufferSize);
    serialGNSS->setTimeout(settings.serialTimeoutGNSS); // Requires serial traffic on the UART pins for detection

    serialGNSS->begin(serialBaud, SERIAL_8N1, pin_GnssUart_RX, pin_GnssUart_TX);

    // Echo everything to/from GNSS
    task.endDirectConnectMode = false;
    while (!task.endDirectConnectMode)
    {
        if (Serial.available()) // Note: use if, not while
        {
            uint8_t data = Serial.read();
            serialGNSS->write(data);
            directConnectCheckExit(data);
        }

        if (serialGNSS->available()) // Note: use if, not while
            Serial.write(serialGNSS->read());

        // Button task will set task.endDirectConnectMode true
    }
}

//----------------------------------------
void gnssFirmwareDirectConnectHardware() // Facet FP only
{
    uint32_t platformGnssCommunicationRate =
        settings.dataPortBaud;
    forceGnssCommunicationRate(platformGnssCommunicationRate);

    systemPrintln();
    systemPrintln("Entering GNSS direct connect for firmware update and configuration");
    systemPrintf("Use the GNSS manufacturer software to update the firmware via %s\r\n", present.gnssUpdatePort);
    if (present.gnss_lg290p)
    {
        systemPrintln("With QGNSS:");
        systemPrintln("  Open Tools / Firmware Update");
        systemPrintln("  Select the .pkg firmware file");
        systemPrintln("  On the top tool bar, click \"Reboot\" (blue circle-back icon)");
        systemPrintln("  Then click the green arrow to start the Firmware Update");
        systemPrintln("  Hit R to reset the GNSS manually if needed - after starting the Update");
    }
    else
        systemPrintln("Hit R to reset the GNSS manually if needed");
    systemPrintf("Initial baudrate: %dbps\r\n", platformGnssCommunicationRate);
    systemPrintf("Press the %s button or hit any key (except R) to return to normal operation\r\n",
                 present.button_mode ? "mode" : "power");
    systemFlush();

    gpioExpanderConnectGNSSToCH342();

    while (Serial.available())
        Serial.read(); // Ensure the buffer is empty

    // Spin our wheels until the user presses a button or hits a key
    task.endDirectConnectMode = false;
    while (1)
    {
        delay(1);

         // Button task will set task.endDirectConnectMode true
        if (task.endDirectConnectMode)
            break; // Break on button push

        if (Serial.available())
        {
            char c = Serial.read();
            if ((c == 'r') || (c == 'R'))
                // If the GNSS is a LG290P, putting it into reset will bring down I2C
                // So use the fast GNSS reset
                gpioExpanderGnssResetFast();
            else
                break; // Break on any other character
        }
    }

    gpioExpanderConnectGNSSToESP32(); // Redundant...

    if (!task.endDirectConnectMode) // buttonCheckTask has its own print
    {
        systemPrintln("Exiting GNSS direct connect");
        systemPrintln("Restarting...");
    }
}

// Handle the file creation and tear down the for the firmware update process.
bool gnssCreatePassthroughFile()
{
    return createFileLfs("/updateGnssFirmware.txt");
}

bool gnssCheckPassthroughFile()
{
    return fileExistsLfs("/updateGnssFirmware.txt");
}
void gnssRemovePassthroughFile()
{
    removeFile("/updateGnssFirmware.txt");
}

//----------------------------------------
// List available settings, their type in CSV, and value
//----------------------------------------
bool gnssCommandList(RTK_Settings_Types type, int settingsIndex, bool inCommands, int qualifier, char *settingName,
                     size_t settingNameSize, char *settingValue)
{
    for (int index = 0; index < GNSS_SUPPORT_ROUTINES_ENTRIES; index++)
    {
        if (gnssSupportRoutines[index]._commandList &&
            gnssSupportRoutines[index]._commandList(type, settingsIndex, inCommands, qualifier, settingName,
                                                    settingNameSize, settingValue))
            return true;
    }
    return false;
}

//----------------------------------------
// Add types to a JSON array
//----------------------------------------
void gnssCommandTypeJson(JsonArray &command_types)
{
    for (int index = 0; index < GNSS_SUPPORT_ROUTINES_ENTRIES; index++)
    {
        if (gnssSupportRoutines[index]._commandTypeJson)
            gnssSupportRoutines[index]._commandTypeJson(command_types);
    }
}

//----------------------------------------
// Called by createSettingsString to build settings file string
//----------------------------------------
bool gnssCreateString(RTK_Settings_Types type, int settingsIndex, char *newSettings)
{
    for (int index = 0; index < GNSS_SUPPORT_ROUTINES_ENTRIES; index++)
    {
        if (gnssSupportRoutines[index]._createString &&
            gnssSupportRoutines[index]._createString(type, settingsIndex, newSettings))
            return true;
    }
    return false;
}

//----------------------------------------
// Return setting value as a string
//----------------------------------------
bool gnssGetSettingValue(RTK_Settings_Types type, const char *suffix, int settingsIndex, int qualifier,
                         char *settingValueStr)
{
    for (int index = 0; index < GNSS_SUPPORT_ROUTINES_ENTRIES; index++)
    {
        if (gnssSupportRoutines[index]._getSettingValue &&
            gnssSupportRoutines[index]._getSettingValue(type, suffix, settingsIndex, qualifier, settingValueStr))
            return true;
    }
    return false;
}

//----------------------------------------
// Called by parseLine to parse GNSS specific settings
//----------------------------------------
bool gnssNewSettingValue(struct Settings * tempSettings, RTK_Settings_Types type, const char *suffix, int qualifier, double d)
{
    // We must parse all GNSS. tCmnCnst etc. are present in all GNSS
    bool retval = false;
    for (int index = 0; index < GNSS_SUPPORT_ROUTINES_ENTRIES; index++)
    {
        if (gnssSupportRoutines[index]._newSettingValue)
        {
            retval |= gnssSupportRoutines[index]._newSettingValue(tempSettings, type, suffix, qualifier, d);
        }
    }
    return retval;
}

//----------------------------------------
// Called by recordSystemSettingsToFile to save GNSS specific settings
//----------------------------------------
bool gnssSettingsToFile(char * line, size_t lineSize, RTK_Settings_Types type, int settingsIndex)
{
    for (int index = 0; index < GNSS_SUPPORT_ROUTINES_ENTRIES; index++)
    {
        if (gnssSupportRoutines[index]._settingToFile &&
            gnssSupportRoutines[index]._settingToFile(line, lineSize, type, settingsIndex))
            return true;
    }
    return false;
}

//----------------------------------------
// Gets the five version number parts
//----------------------------------------
bool gnssGetVersion(int &major, int &minor, int &patch, int &revision, int &releaseCandidate)
{
    uint16_t m1;
    uint8_t m2;
    uint8_t p;
    uint8_t r;

    major = 0;
    minor = 0;
    patch = 0;
    revision = 0;
    releaseCandidate = 0;
    if (online.gnss && gnss->getVersion(m1, m2, p, r))
    {
        major = m1;
        minor = m2;
        patch = p;
        revision = r;
        return true;
    }
    return false;
}
