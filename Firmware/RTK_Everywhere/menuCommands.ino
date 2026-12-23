/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
menuCommands.ino
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

// Size of the stack buffers used to build a CLI response. Longer responses (ie, a long string setting with
// escaped quotes) are built on the heap.
#define COMMAND_RESPONSE_LENGTH 200

// Size of the buffers that getSettingValue() writes into. Must hold the longest setting value.
#define COMMAND_VALUE_LENGTH 250
static_assert(COMMAND_VALUE_LENGTH > OTA_FIRMWARE_CSV_URL_LENGTH, "csvUrl is the longest setting value");

char otaOutcome[21] = {0}; // Modified by otaUpdate(), used to respond to espNewFirmwareVersion commands
// Number of rows counted by commandSendExecuteListResponse() while the LIST command counts its rows, or -1 when
// not counting. While counting, command responses are not sent.
int systemWriteCounts = -1;
// Where commandSendAllInterfaces() sends CLI responses. Normally all interfaces, but responses containing
// a password or key go only to the interface that sent the request (see processCommand())
PrintEndpoint commandResponseEndpoint = PRINT_ENDPOINT_ALL;
// Set when $SPEXE,TCPPAIR arrives over the Bluetooth command channel, whose task's stack is too small to pair
// (see commandTcpPairService())
static volatile bool commandTcpPairRequested;

// Sends the responses for the rest of a command to only the requesting interface when the command reads or
// writes a password or key, then restores the default when the command completes
class CommandSecretResponse
{
  public:
    CommandSecretResponse(bool secret, PrintEndpoint requester)
    {
        if (secret)
            commandResponseEndpoint = requester;
    }
    ~CommandSecretResponse()
    {
        commandResponseEndpoint = PRINT_ENDPOINT_ALL;
    }
};

// True when $SPEXE,CHECKFIRMWARE, rather than the deprecated $SPGET,espNewFirmwareVersion, requested the
// firmware version check
bool commandCheckFirmwareByExecute = false;

// Report a failed firmware version check to the CLI command that requested it
void commandSendFirmwareCheckError(const char *errorVerbose)
{
    if (commandCheckFirmwareByExecute)
        commandSendExecuteErrorResponse("SPEXE", "CHECKFIRMWARE", errorVerbose);
    else
        commandSendErrorResponse("SPGET", "espNewFirmwareVersion", errorVerbose);
}

bool reportingChangedSettings = false;
int changedSettingsReportCount = 0;
const Settings *changedSettingsDefaults = nullptr;

// Return true if the setting holds a password or key. LIST, Web Config and the serial menus show these as
// SECRET_MASK. $SPGET/$SPSET responses for them go only to the requesting interface, and only a secure
// interface (see secretsAllowedOnEndpoint()) receives the real value.
// Ex: wifiNetwork_0Password, ntripClientCasterUserPW, ntripServerMountPointPW_2
bool commandIsSecretSetting(const char *settingName)
{
    if (strstr(settingName, "Password") || strstr(settingName, "UserPW") || strstr(settingName, "MountPointPW"))
        return true;
    if (strcmp(settingName, "pointPerfectDeviceProfileToken") == 0)
        return true;
    return false;
}

// Return the text to print for a password or key: SECRET_MASK when one is set, an empty string otherwise.
// Use this wherever a secret could be printed or sent. Print the real value only when the user asks for it.
const char *secretMask(const char *secret)
{
    return (secret && secret[0]) ? SECRET_MASK : "";
}

// Return true if passwords and keys may be shown on this interface. Only the USB serial port qualifies:
// it needs a cable to the unit. Bluetooth and the TCP server have no user authentication, so they only
// ever receive SECRET_MASK. Web Config is handled separately (it also shows SECRET_MASK).
bool secretsAllowedOnEndpoint(PrintEndpoint endpoint)
{
    return (endpoint == PRINT_ENDPOINT_SERIAL);
}

// Return true if the serial menu may show passwords and keys: it must be reading from, and printing to,
// only the USB serial port. Over Bluetooth or TCP the menu mirrors its output to every interface.
bool secretsAllowedInMenu()
{
    return (readEndpoint == PRINT_ENDPOINT_SERIAL) && (printEndpoint == PRINT_ENDPOINT_SERIAL);
}

// Print a reason when the serial menu is asked to show passwords over an insecure interface
void secretsNotAllowedMessage()
{
    systemPrintln("Passwords can only be shown over the USB serial port");
}

// Print a Web Config settings CSV (name,value,name,value,...) with passwords and keys masked
void printSettingsCsvMasked(const char *csv, int length)
{
    int start = 0;
    bool isName = true;
    bool maskValue = false;
    char name[100];

    for (int x = 0; x <= length; x++)
    {
        if ((x < length) && (csv[x] != ','))
            continue;

        // csv[start..x) is one field
        int fieldLength = x - start;
        if (isName)
        {
            int copyLength = (fieldLength < (int)sizeof(name) - 1) ? fieldLength : (int)sizeof(name) - 1;
            memcpy(name, &csv[start], copyLength);
            name[copyLength] = 0;
            maskValue = commandIsSecretSetting(name);
            systemWrite((const uint8_t *)&csv[start], fieldLength);
        }
        else if (maskValue && fieldLength)
            systemPrint(SECRET_MASK);
        else
            systemWrite((const uint8_t *)&csv[start], fieldLength);

        if (x < length)
            systemWrite(',');
        isName = !isName;
        start = x + 1;
    }
}

// Return true when a setting value should be included in a changed-settings report.
bool commandSettingChanged(const void *settingValue, size_t settingSize)
{
    if (!reportingChangedSettings)
        return true;

    ptrdiff_t offset = (const uint8_t *)settingValue - (const uint8_t *)&settings;
    if (offset < 0 || (size_t)offset + settingSize > sizeof(settings))
        return false;

    return memcmp(settingValue, (const uint8_t *)changedSettingsDefaults + offset, settingSize) != 0;
}

// Return the storage size for CLI settings that can be compared to defaults.
size_t commandSettingSize(const RTK_Settings_Entry &entry)
{
    switch (entry.type)
    {
    case _bool:
        return sizeof(bool);
    case _int:
        return sizeof(int);
    case _float:
        return sizeof(float);
    case _double:
        return sizeof(double);
    case _uint8_t:
        return sizeof(uint8_t);
    case _uint16_t:
        return sizeof(uint16_t);
    case _uint32_t:
        return sizeof(uint32_t);
    case _uint64_t:
        return sizeof(uint64_t);
    case _int8_t:
        return sizeof(int8_t);
    case _int16_t:
        return sizeof(int16_t);
    case tMuxConn:
        return sizeof(muxConnectionType_e);
    case tSysState:
        return sizeof(SystemState);
    case tPulseEdg:
        return sizeof(pulseEdgeType_e);
    case tBtRadio:
        return sizeof(BluetoothRadioType_e);
    case tPerDisp:
        return sizeof(PeriodicDisplay_t);
    case tCoordInp:
        return sizeof(CoordinateInputType);
    case tCharArry:
        return entry.qualifier;
    case _IPString:
        return sizeof(IPAddress);
    case tEspNowPr:
        return entry.qualifier * sizeof(settings.espnowPeers[0]);
    case tWiFiNet:
        return entry.qualifier * sizeof(WiFiNetwork);
    case tNSCEn:
        return entry.qualifier * sizeof(settings.ntripServer_CasterEnabled[0]);
    case tNSCHost:
        return entry.qualifier * sizeof(settings.ntripServer_CasterHost[0]);
    case tNSCPort:
        return entry.qualifier * sizeof(settings.ntripServer_CasterPort[0]);
    case tNSCUser:
        return entry.qualifier * sizeof(settings.ntripServer_CasterUser[0]);
    case tNSCUsrPw:
        return entry.qualifier * sizeof(settings.ntripServer_CasterUserPW[0]);
    case tNSMtPt:
        return entry.qualifier * sizeof(settings.ntripServer_MountPoint[0]);
    case tNSMtPtPw:
        return entry.qualifier * sizeof(settings.ntripServer_MountPointPW[0]);
    case tCorrSPri:
        return entry.qualifier * sizeof(settings.correctionsSourcesPriority[0]);
#ifdef COMPILE_ZED
    case tUbxMsgRt:
        return entry.qualifier * sizeof(settings.ubxMessageRates[0]);
    case tUbxConst:
        return entry.qualifier * sizeof(settings.ubxConstellationsEnabled[0]);
    case tUbMsgRtb:
        return entry.qualifier * sizeof(settings.ubxMessageRatesBase[0]);
#endif // COMPILE_ZED
#ifdef COMPILE_UM980
    case tUmMRNmea:
        return entry.qualifier * sizeof(settings.um980MessageRatesNMEA[0]);
    case tUmMRRvRT:
        return entry.qualifier * sizeof(settings.um980MessageRatesRTCMRover[0]);
    case tUmMRBaRT:
        return entry.qualifier * sizeof(settings.um980MessageRatesRTCMBase[0]);
    case tUmConst:
        return entry.qualifier * sizeof(settings.um980Constellations[0]);
#endif // COMPILE_UM980
#ifdef COMPILE_MOSAICX5
    case tMosaicConst:
        return entry.qualifier * sizeof(settings.mosaicConstellations[0]);
    case tMosaicMSNmea:
        return entry.qualifier * sizeof(settings.mosaicMessageStreamNMEA[0]);
    case tMosaicSINmea:
        return entry.qualifier * sizeof(settings.mosaicStreamIntervalsNMEA[0]);
    case tMosaicMIRvRT:
        return entry.qualifier * sizeof(settings.mosaicMessageIntervalsRTCMv3Rover[0]);
    case tMosaicMIBaRT:
        return entry.qualifier * sizeof(settings.mosaicMessageIntervalsRTCMv3Base[0]);
    case tMosaicMERvRT:
        return entry.qualifier * sizeof(settings.mosaicMessageEnabledRTCMv3Rover[0]);
    case tMosaicMEBaRT:
        return entry.qualifier * sizeof(settings.mosaicMessageEnabledRTCMv3Base[0]);
#endif // COMPILE_MOSAICX5
#ifdef COMPILE_LG290P
    case tLgMRNmea:
        return entry.qualifier * sizeof(settings.lg290pMessageRatesNMEA[0]);
    case tLgMRRvRT:
        return entry.qualifier * sizeof(settings.lg290pMessageRatesRTCMRover[0]);
    case tLgMRBaRT:
        return entry.qualifier * sizeof(settings.lg290pMessageRatesRTCMBase[0]);
    case tLgMRPqtm:
        return entry.qualifier * sizeof(settings.lg290pMessageRatesPQTM[0]);
    case tLgConst:
        return entry.qualifier * sizeof(settings.lg290pConstellations[0]);
#endif // COMPILE_LG290P
    case tGnssReceiver:
        return sizeof(gnssReceiverType_e);
    default:
        return 0;
    }
}

// Build an in-memory snapshot of what settings.* would contain if this platform/GNSS
// combination had never been touched by the user: struct defaults, plus the
// lastState/correctionsSourcesPriority overrides, plus the receiver-conditional
// defaults that checkGNSSArrayDefaults() normally resolves into the live settings
// at boot. Shared by the CLI "$SPGET,changedSettings" command and the Web Config
// changed-from-default optimization in createSettingsString().
// Caller must rtkFree() the result.
Settings *allocateEffectiveDefaultSettings(const char *mallocTag)
{
    Settings *defaultSettings = (Settings *)rtkMalloc(sizeof(*defaultSettings), mallocTag);
    if (defaultSettings == nullptr)
        return nullptr;

    getDefaultSettings(defaultSettings);
    defaultSettings->lastState = productVariantProperties->defaultSystemState;
    for (int i = 0; i < CORR_NUM; i++)
        defaultSettings->correctionsSourcesPriority[i] = i;
    checkGNSSArrayDefaults(defaultSettings, false);
    return defaultSettings;
}

// List CLI settings which differ from their default values, followed by the count.
void commandSendChangedSettings()
{
    // Keep the large default settings snapshot off the task stack.
    Settings *defaultSettings = allocateEffectiveDefaultSettings("CLI default settings");
    if (defaultSettings == nullptr)
    {
        commandSendErrorResponse((char *)"SPGET", (char *)"changedSettings", (char *)"Insufficient memory");
        return;
    }

    changedSettingsReportCount = 0;
    changedSettingsDefaults = defaultSettings;
    reportingChangedSettings = true;

    // Include device metadata the app needs to interpret the following settings.
    char settingType[100];
    char settingValue[12];

    snprintf(settingType, sizeof(settingType), "char[%d]", strlen(platformPrefix));
    commandSendExecuteListResponse("deviceName", settingType, platformPrefix);

    snprintf(settingType, sizeof(settingType), "char[%d]", strlen(serialNumber));
    commandSendExecuteListResponse("bluetoothId", settingType, serialNumber);

    snprintf(settingType, sizeof(settingType), "char[%d]", strlen(printDeviceId()));
    commandSendExecuteListResponse("deviceId", settingType, printDeviceId());

    snprintf(settingValue, sizeof(settingValue), "%d", profileNumber);
    commandSendExecuteListResponse("profileNumber", "uint8_t", settingValue);

    snprintf(settingType, sizeof(settingType), "char[%d]", strlen(printEspFirmwareVersion()));
    commandSendExecuteListResponse("espFirmwareVersion", settingType, printEspFirmwareVersion());

    snprintf(settingType, sizeof(settingType), "char[%d]", strlen(printGnssModuleInfo()));
    commandSendExecuteListResponse("gnssModuleInfo", settingType, printGnssModuleInfo());

    for (int i = 0; i < numRtkSettingsEntries; i++)
    {
        const RTK_Settings_Entry &entry = rtkSettingsEntries[i];
        size_t settingSize = commandSettingSize(entry);
        if (!entry.inCommands || !settingAvailableOnPlatform(i) || entry.var == nullptr || settingSize == 0)
            continue;

        // Settings-table variables point into settings; use the same offset in the default snapshot.
        ptrdiff_t offset = (uint8_t *)entry.var - (uint8_t *)&settings;
        if (offset < 0 || (size_t)offset + settingSize > sizeof(settings))
            continue;

        const uint8_t *defaultValue = (const uint8_t *)defaultSettings + offset;
        if (memcmp(entry.var, defaultValue, settingSize) != 0)
        {
            commandList(true, i);
        }
    }

    reportingChangedSettings = false;
    changedSettingsDefaults = nullptr;
    rtkFree(defaultSettings, "CLI default settings");

    char countBuffer[12];
    snprintf(countBuffer, sizeof(countBuffer), "%d", changedSettingsReportCount);
    commandSendValueOkResponse("SPGET", "changedSettings", countBuffer);
}

// setState modes, used by $SPSET,setState and $SPGET,setState. 0-3 match the lastState values.
enum
{
    SET_STATE_ROVER = 0,
    SET_STATE_BASE,
    SET_STATE_NTP,
    SET_STATE_BASE_CASTER,
    SET_STATE_BASE_ASSIST,
    SET_STATE_WEB_CONFIG,
};

// Handle $SPSET,setState,<mode>: change the system mode now, without a reset. The state machine
// records the new mode in lastState once it starts, so it is also used at the next power on.
// Web Config is the exception: it is not recorded in lastState.
// Returns false if the mode is unknown or not supported on this device. Otherwise returns true and the
// state to request; the caller sends the OK response, then calls commandRequestState().
bool commandSetState(const char *value, SystemState *requestedState)
{
    char *end;
    long mode = strtol(value, &end, 10);
    if ((end == value) || (*end != '\0'))
        return false;

    SystemState newState;
    switch (mode)
    {
    default:
        return false;
    case SET_STATE_ROVER:
        newState = STATE_ROVER_NOT_STARTED;
        break;
    case SET_STATE_BASE:
        newState = STATE_BASE_NOT_STARTED;
        break;
    case SET_STATE_NTP:
        if (present.ethernet_ws5500 == false)
            return false;
        newState = STATE_NTPSERVER_NOT_STARTED;
        break;
    case SET_STATE_BASE_CASTER:
        newState = STATE_BASE_CASTER_NOT_STARTED; // Enables the caster override
        break;
    case SET_STATE_BASE_ASSIST:
        newState = STATE_BASE_ASSIST_NOT_STARTED;
        break;
    case SET_STATE_WEB_CONFIG:
        // Web Config ends Bluetooth (to free RAM for AP+STA), so a BLE client is disconnected
        newState = STATE_WEB_CONFIG_NOT_STARTED;
        break;
    }

    // Leave Caster mode unless going to it (Rover also does this when it starts)
    // Web Config is a temporary mode: leave the caster setting for the mode the unit returns to
    if ((mode != SET_STATE_BASE_CASTER) && (mode != SET_STATE_WEB_CONFIG))
        baseCasterDisableOverride();

    *requestedState = newState;
    return true;
}

// Change to the state validated by commandSetState(), after the OK response has been sent
void commandRequestState(SystemState newState)
{
    if (newState == STATE_WEB_CONFIG_NOT_STARTED)
    {
        // Web Config ends Bluetooth. Give the BLE stack time to deliver the OK response first.
        delay(250);
        forceMenuExit = true; // Leave serial command mode so the main loop starts Web Config
    }

    // processCommand() may run in the Bluetooth command task, so let stateUpdate() make the change
    requestChangeState(newState);
    forceSystemStateUpdate = true; // Immediately go to this new state
}

// Handle $SPGET,setState: the current mode, as a setState value, or -1 when in some other mode
// (setup, pairing, etc.)
int commandGetState()
{
    if (inWebConfigMode())
        return SET_STATE_WEB_CONFIG;
    if (inRoverMode())
        return SET_STATE_ROVER;
    if (systemState == STATE_BASE_ASSIST_NOT_STARTED)
        return SET_STATE_BASE_ASSIST;
    if (inBaseMode())
        return (settings.baseCasterOverride ? SET_STATE_BASE_CASTER : SET_STATE_BASE);
    if (inNtpMode())
        return SET_STATE_NTP;
    return -1;
}

// Handle $SPGET,loggingState: is a microSD card present, and if logging, what type of messages
LoggingState commandGetLoggingState()
{
    bool logging = online.logging;
    bool sdPresent = online.microSD;

    // The mosaic-X5 logs to its own internal microSD card
    if (present.mosaicMicroSd)
    {
        logging |= logMosaicIncreasing;
        sdPresent |= (mosaicSdCardSize > 0);
    }

    if (logging)
    {
        if (loggingType == LOGGING_STANDARD)
            return LOGGING_STATE_DEFAULT;
        if (loggingType == LOGGING_PPP)
            return LOGGING_STATE_PPP;
        if (loggingType == LOGGING_CUSTOM)
            return LOGGING_STATE_CUSTOM;
        return LOGGING_STATE_TYPE_UNKNOWN;
    }

    if (sdPresent)
        return LOGGING_STATE_NOT_LOGGING;
    return LOGGING_STATE_NO_SD;
}

// On Facet FP, ensure detectedGnssReceiver matches attached hardware before
// building Web Config CSV output that depends on platform filtering.
void normalizeDetectedGnssReceiverForFacetFp()
{
    if (productVariant != RTK_FACET_FP)
        return;

    if (present.gnss_mosaicX5)
        settings.detectedGnssReceiver = GNSS_RECEIVER_MOSAIC_X5;
    else if (present.gnss_lg290p)
        settings.detectedGnssReceiver = GNSS_RECEIVER_LG290P;
    else if (present.gnss_zedx20p)
        settings.detectedGnssReceiver = GNSS_RECEIVER_X20P;
    else if (present.gnss_zedf9p)
        settings.detectedGnssReceiver = GNSS_RECEIVER_F9P;
    else if (present.gnss_um980)
        settings.detectedGnssReceiver = GNSS_RECEIVER_UM980;
}

// Drop the rest of a command line that was too long, so that it is not processed as another command.
// Stops at the end of the line, or once no characters arrive for 50 ms.
void commandDiscardLine()
{
    unsigned long lastCharacter = millis();
    while ((millis() - lastCharacter) < 50)
    {
        if (systemAvailable() == 0)
        {
            delay(1);
            continue;
        }

        byte incoming = systemRead();
        if ((incoming == '\r') || (incoming == '\n'))
            break;
        lastCharacter = millis();
    }
}

void menuCommands()
{
    char cmdBuffer[200];
    char responseBuffer[200];
    char valueBuffer[100];
    const int MAX_TOKENS = 10;
    char *tokens[MAX_TOKENS];
    const char *delimiter = ",";

    systemPrintln("COMMAND MODE");
    while (1)
    {
        // Turn off echo, and keep any command that arrived while the last reply was being sent
        InputResponse response = getUserInputString(cmdBuffer, sizeof(cmdBuffer), false, false);

        if (forceMenuExit == true) // BT disconnect etc. forces menu exit
        {
            systemPrintln("Command mode forced exit...");
            // Don't clear forceMenuExit here. We want to exit the menus completely
            break; // Exit while(1) loop
        }

        if (response == INPUT_RESPONSE_OVERFLOW)
        {
            // Tell the client, rather than leaving it to wait for its timeout
            commandDiscardLine();
            commandSendErrorResponse("SP", "Command too long");
            continue;
        }

        if (response != INPUT_RESPONSE_VALID)
            continue;

        // $SPEXE,EXIT comes from a program: leave the menus too, so the main loop applies the changes, as
        // the CLI documentation says. Typing exit (or x) returns to the main menu.
        bool executeExit = (strncmp(cmdBuffer, "$SPEXE,EXIT", strlen("$SPEXE,EXIT")) == 0);

        // Process this input and exit mode if command dictates. The menu may be running over USB serial,
        // Bluetooth or the TCP server; readEndpoint is where this command came from.
        if (processCommand(cmdBuffer, readEndpoint) == CLI_EXIT)
        {
            systemPrintln("Exiting command mode");
            if (executeExit)
                forceMenuExit = true; // Leave the main menu as well
            break; // Exit while(1) loop
        }
        else
        {
            // processCommand prints the results
        }
    } // while(1)
}

// Return true if the value is a finite number, and set number
bool commandParseNumber(const char *value, double *number)
{
    char *end;
    *number = strtod(value, &end);
    return (end != value) && (*end == '\0') && isfinite(*number);
}

// Send an SPSET error whose text is built from a format. The text is built in PSRAM to keep it off the stack.
void commandSendSetError(const char *command, const char *settingName, const char *format, ...)
{
    const size_t errorTextSize = 60;
    char *errorText = (char *)rtkMalloc(errorTextSize, "SPSET error");
    if (errorText == nullptr)
    {
        commandSendErrorResponse(command, settingName, "Invalid value");
        return;
    }

    va_list args;
    va_start(args, format);
    vsnprintf(errorText, errorTextSize, format, args);
    va_end(args);

    commandSendErrorResponse(command, settingName, errorText);
    rtkFree(errorText, "SPSET error");
}

// Settings whose valid range is narrower than their type: the limits the serial menus use. Without these an
// SPSET could store a value the menus would refuse, such as a negative survey-in accuracy or a LoRa frequency
// outside the band.
typedef struct
{
    const char *name;
    double minimum;
    double maximum;
} CommandSettingRange;

static const CommandSettingRange commandSettingRanges[] = {
    {"antennaHeight", -15000, 15000},                                   // mm
    {"antennaPhaseCenter", -200.0, 200.0},                              // mm
    {"autoFirmwareCheckMinutes", 1, 999999},                            //
    {"baseMotionThreshold", 0.5, 10.0},                                 // Degrees
    {"correctionsSourcesLifetime", 5, 120},                             // Seconds
    {"customGeoidSeparation", -200.0, 200.0},                           // Meters
    {"espnowPeerCount", 0, ESPNOW_MAX_PEERS},                           // Entries used in espnowPeers
    {"ethernetNtpPort", 1, 65535},                                      //
    {"loraCoordinationFrequency", 903.0, 927.0},                        // MHz
    {"loraTransmitGain", 0, 13},                                        // dB
    {"minCN0", 0, 60},                                                  // dBHz
    {"minElev", 0, 90},                                                 // Degrees
    {"ntpPollExponent", 3, 17},                                         // 2^n seconds
    {"ntpPrecision", -30, 0},                                           // 2^n seconds
    {"ntpRootDelay", 0, 1000000},                                       // Microseconds
    {"ntpRootDispersion", 0, 1000000},                                  // Microseconds
    {"observationPositionAccuracy", 1.0, maxObservationPositionAccuracy}, // Meters
    {"observationSeconds", 60, 60 * 10},                                //
    {"shutdownNoChargeTimeoutMinutes", 0, 60 * 24 * 7},                 //
    {"surveyInStartingAccuracy", 0.1, maxSurveyInStartingAccuracy},     // Meters
    {"systemMessageRate_PSPNANT", 0, 3600},                             // Seconds, 0 = off
    {"systemMessageRate_PSPNATT", 0, 3600},                             // Seconds, 0 = off
    {"systemMessageRate_PSPNBAT", 0, 3600},                             // Seconds, 0 = off
    {"systemMessageRate_PSPNCOR", 0, 3600},                             // Seconds, 0 = off
    {"systemMessageRate_PSPNSYS", 0, 3600},                             // Seconds, 0 = off
    {"systemMessageRate_PSPNTLT", 0, 3600},                             // Seconds, 0 = off
    {"tiltBridgeSeconds", 0, 10},                                       // Seconds, 0 = off
    {"tiltMinimumFix", TILT_MINIMUM_FIX_RTK, TILT_MINIMUM_FIX_3D},      // RTK Fix, RTK Float or PPP, 3D Fix
};

// Check that an SPSET value fits the type of the setting. Returns true when it does, otherwise sends the
// error response. Settings outside the settings table, and text valued GNSS settings, are checked where they
// are handled. Web Config and the settings files don't use this.
bool commandValidateValue(const char *command, const char *settingName, const char *value)
{
    double number;
    double minimum = 0;
    double maximum = 0;
    size_t maximumLength = 0;

    // With tilt compensation, the GNSS measurement rate must stay at 5Hz or faster
    double rateMs = -1;
    if (commandParseNumber(value, &number) && (number > 0))
    {
        if (strcmp(settingName, "measurementRateMs") == 0)
            rateMs = number;
        else if (strcmp(settingName, "measurementRateHz") == 0)
            rateMs = 1000.0 / number;
        else if (strcmp(settingName, "measurementRateSec") == 0)
            rateMs = number * 1000.0;
    }
    // measurementRateMs is a uint16_t: a slower rate given in Hz or seconds would wrap around
    if (rateMs > UINT16_MAX)
    {
        commandSendSetError(command, settingName, "Out of range (slowest rate is %d ms)", UINT16_MAX);
        return false;
    }
    if ((rateMs > 0) && (gnssMeasurementRateAllowed(rateMs) == false))
    {
        commandSendErrorResponse(command, settingName, TILT_MEASUREMENT_RATE_ERROR);
        return false;
    }

    // The lookup needs space for the name split at its suffix. Use PSRAM to keep it off the stack.
    const int nameLength = 51;
    char *names = (char *)rtkMalloc(2 * nameLength, "SPSET names");
    if (names == nullptr)
    {
        commandSendErrorResponse(command, settingName, "Insufficient memory");
        return false;
    }
    int i = commandLookupSettingName(true, settingName, names, nameLength, &names[nameLength], nameLength);
    bool wifiSsid = (strstr(&names[nameLength], "SSID") != nullptr);
    rtkFree(names, "SPSET names");
    if (i < 0)
        return true;

    for (int x = 0; x < sizeof(commandSettingRanges) / sizeof(commandSettingRanges[0]); x++)
    {
        if (strcmp(settingName, commandSettingRanges[x].name) != 0)
            continue;
        if ((commandParseNumber(value, &number) == false) || (number < commandSettingRanges[x].minimum) ||
            (number > commandSettingRanges[x].maximum))
        {
            commandSendSetError(command, settingName, "Out of range (%g to %g)", commandSettingRanges[x].minimum,
                                commandSettingRanges[x].maximum);
            return false;
        }
        break; // In range: the type checks below still apply
    }

    switch (rtkSettingsEntries[i].type)
    {
    // GNSS specific types hold numbers (message rates, constellations, ...)
    default:
        if (commandParseNumber(value, &number))
            return true;
        commandSendSetError(command, settingName, "Not a number");
        return false;

    // Stream intervals may be given by name ("10ms")
    case tMosaicSINmea:
        return true;

    case _bool:
    case tNSCEn:
        if ((strcmp(value, "true") == 0) || (strcmp(value, "false") == 0) || (strcmp(value, "1") == 0) ||
            (strcmp(value, "0") == 0))
            return true;
        commandSendSetError(command, settingName, "Must be true, false, 1 or 0");
        return false;

    case _float:
    case _double:
        if (commandParseNumber(value, &number))
            return true;
        commandSendSetError(command, settingName, "Not a number");
        return false;

    case _int8_t:
        minimum = INT8_MIN;
        maximum = INT8_MAX;
        break;
    case _int16_t:
        minimum = INT16_MIN;
        maximum = INT16_MAX;
        break;
    case _int:
        minimum = INT32_MIN;
        maximum = INT32_MAX;
        break;
    case _uint8_t:
    case tCorrSPri:
        maximum = UINT8_MAX;
        break;
    case _uint16_t:
    case tNSCPort:
        maximum = UINT16_MAX;
        break;
    case _uint32_t:
        maximum = UINT32_MAX;
        break;
    case _uint64_t:
    case tPerDisp:
        maximum = (double)UINT64_MAX;
        break;

    // Enumerations
    case tMuxConn:
    case tSysState:
    case tPulseEdg:
    case tBtRadio:
    case tGnssReceiver:
        maximum = INT32_MAX;
        break;
    case tCoordInp:
        maximum = COORDINATE_INPUT_TYPE_INVALID_UNKNOWN - 1;
        break;

    case tCharArry:
        maximumLength = rtkSettingsEntries[i].qualifier - 1;
        break;
    case tWiFiNet:
        if (wifiSsid)
            maximumLength = sizeof(settings.wifiNetworks[0].ssid) - 1;
        else
            maximumLength = sizeof(settings.wifiNetworks[0].password) - 1;
        break;
    case tNSCHost:
    case tNSCUser:
    case tNSCUsrPw:
    case tNSMtPt:
    case tNSMtPtPw:
        maximumLength = NTRIP_SERVER_STRING_SIZE - 1;
        break;

    case _IPString: {
        IPAddress address;
        if (address.fromString(value))
            return true;
        commandSendSetError(command, settingName, "Not an IP address");
        return false;
    }

    case tEspNowPr: {
        int mac[6];
        char extra;
        if (sscanf(value, "%X:%X:%X:%X:%X:%X%c", &mac[0], &mac[1], &mac[2], &mac[3], &mac[4], &mac[5], &extra) == 6)
            return true;
        commandSendSetError(command, settingName, "Not a MAC address");
        return false;
    }
    }

    // Strings
    if (maximumLength)
    {
        if (strlen(value) <= maximumLength)
            return true;
        commandSendSetError(command, settingName, "Too long (%d characters max)", (int)maximumLength);
        return false;
    }

    // Integers. A whole number written as a float (ie, 5.0) is accepted, and so are true and false, which
    // updateSettingWithValue() stores as 1 and 0.
    if ((strcmp(value, "true") == 0) || (strcmp(value, "false") == 0))
        return true;
    if ((commandParseNumber(value, &number) == false) || (number != floor(number)))
    {
        commandSendSetError(command, settingName, "Not a whole number");
        return false;
    }
    if ((number < minimum) || (number > maximum))
    {
        commandSendSetError(command, settingName, "Out of range (%.0f to %.0f)", minimum, maximum);
        return false;
    }
    return true;
}

// Checks the string for validity and parses as necessary
// requester is the interface the command arrived on: PRINT_ENDPOINT_SERIAL, PRINT_ENDPOINT_BLUETOOTH or
// PRINT_ENDPOINT_TCP_SERVER (serial menu command mode), or PRINT_ENDPOINT_BLUETOOTH_COMMAND
// Returns the various types of command responses
t_cliResult processCommand(char *cmdBuffer, PrintEndpoint requester)
{
    bool framed = false; // True once the $ and checksum are removed

    // These commands are not part of the CLI and allow quick testing without validity check
    if ((strcmp(cmdBuffer, "x") == 0) || (strcmp(cmdBuffer, "exit") == 0))
    {
        if (settings.debugCLI == true)
            systemPrintln("Exiting CLI...");
        return (CLI_EXIT); // Exit command mode
    }
    else if (strcmp(cmdBuffer, "list") == 0)
    {
        printAvailableSettings();
        return (CLI_LIST); // Stay in command mode
    }
    else if (strcmp(cmdBuffer, "changed") == 0)
    {
        // Direct shortcut for listing changed settings without NMEA command framing.
        commandSendChangedSettings();
        return (CLI_LIST); // Stay in command mode
    }
    else if (strcmp(cmdBuffer, "corrections") == 0)
    {
        // Direct shortcut for the correction source table without NMEA command framing
        correctionPrintStatus();
        return (CLI_LIST); // Stay in command mode
    }
    // Allow serial input to skip the validation step. Used for testing.
    else if (cmdBuffer[0] != '$')
    {
    }

    // Verify command structure
    else
    {
        if (commandValid(cmdBuffer) == false)
        {
            commandSendErrorResponse((char *)"SP", (char *)"Bad command structure or checksum");
            return (CLI_BAD_FORMAT);
        }

        // Remove $
        memmove(cmdBuffer, &cmdBuffer[1], strlen(cmdBuffer));

        // Change * to , and null terminate on the first CRC character
        cmdBuffer[strlen(cmdBuffer) - 3] = ',';
        cmdBuffer[strlen(cmdBuffer) - 2] = '\0';
        framed = true;
    }

    const int MAX_TOKENS = 10;
    char valueBuffer[12]; // Numbers only: string settings are read into a heap buffer
    t_cliResult localUpdateResult;

    char *tokens[MAX_TOKENS];
    int tokenCount = 0;
    int originalLength = strlen(cmdBuffer);

    // We can't use strtok because there may be ',' inside of settings (ie, wifi password: "hello,world")

    tokens[tokenCount++] = &cmdBuffer[0]; // Point at first token

    // The comma that replaced the * ends the last token, so it can't be escaped
    int lastEscapable = framed ? (originalLength - 2) : (originalLength - 1);

    // A backslash escapes the next character: \" is a quote and \\ is a backslash. Escaped characters
    // don't start or end a quoted string, and don't split tokens. A backslash at the end is kept as is.
    bool inQuote = false;
    bool inEscape = false;
    for (int spot = 0; spot < originalLength; spot++)
    {
        if (inEscape)
            inEscape = false;
        else if ((cmdBuffer[spot] == '\\') && (spot < lastEscapable))
            inEscape = true;
        else if (cmdBuffer[spot] == '\"')
            inQuote = !inQuote;
        else if ((cmdBuffer[spot] == ',') && (inQuote == false))
        {
            cmdBuffer[spot] = '\0';

            // A comma at the end of the string just terminates the last token
            if (spot < (originalLength - 1))
            {
                if (tokenCount == MAX_TOKENS)
                {
                    commandSendErrorResponse((char *)"SP", (char *)"Too many arguments");
                    return (CLI_BAD_FORMAT);
                }
                tokens[tokenCount++] = &cmdBuffer[spot + 1];
            }
        }
    }

    if (inQuote == true)
    {
        commandSendErrorResponse((char *)"SP", (char *)"Unclosed quote");
        return (CLI_BAD_FORMAT);
    }

    // Trim surrounding quotes from any token
    for (int x = 0; x < tokenCount; x++)
    {
        // Remove leading ", then the closing quote that matches it
        if (tokens[x][0] == '"')
        {
            tokens[x] = &tokens[x][1];

            int length = strlen(tokens[x]);
            if ((length > 0) && (tokens[x][length - 1] == '"'))
                tokens[x][length - 1] = '\0';
        }
    }

    // Remove the escape characters from within tokens, keeping the escaped characters
    for (int x = 0; x < tokenCount; x++)
    {
        int k = 0;
        for (int i = 0; tokens[x][i] != '\0'; ++i)
        {
            if ((tokens[x][i] == '\\') && (tokens[x][i + 1] != '\0'))
                i++;
            tokens[x][k++] = tokens[x][i];
        }
        tokens[x][k] = '\0';
    }

    // Responses that read or write a password or key go only to the requesting interface. So does the
    // TCP server client token created by $SPEXE,TCPPAIR.
    bool secretResponse = (tokenCount >= 2) &&
                          ((((strcmp(tokens[0], "SPGET") == 0) || (strcmp(tokens[0], "SPSET") == 0)) &&
                            commandIsSecretSetting(tokens[1])) ||
                           ((strcmp(tokens[0], "SPEXE") == 0) && (strcmp(tokens[1], "TCPPAIR") == 0)));
    CommandSecretResponse secretResponseScope(secretResponse, requester);

    // Valid commands: CMD, GET, SET, EXE,
    if (strcmp(tokens[0], "SPCMD") == 0)
    {
        commandSendOkResponse(tokens[0]);
        return (CLI_OK);
    }
    else if (strcmp(tokens[0], "SPGET") == 0)
    {
        if (tokenCount != 2)
        {
            commandSendErrorResponse(tokens[0], (char *)"Incorrect number of arguments");
            return (CLI_BAD_FORMAT);
        }
        else
        {
            auto field = tokens[1];

            if (strcmp(field, "changedSettings") == 0)
            {
                commandSendChangedSettings();
                return (CLI_OK);
            }

            // updateStatus and subsystemVersions are not settings (OTA_Local.ino)
            if (otaLocalGet(tokens[0], field))
                return (CLI_OK);

            // setState is not a setting: report the current mode
            if (strcmp(field, "setState") == 0)
            {
                snprintf(valueBuffer, sizeof(valueBuffer), "%d", commandGetState());
                commandSendValueResponse(tokens[0], field, valueBuffer);
                return (CLI_OK);
            }

            // profileNumber is not a setting: report the active profile, as LIST and changedSettings do
            if (strcmp(field, "profileNumber") == 0)
            {
                snprintf(valueBuffer, sizeof(valueBuffer), "%d", profileNumber);
                commandSendValueResponse(tokens[0], field, valueBuffer);
                return (CLI_OK);
            }

            // gnssConfigPending is not a setting: 1 while a GNSS configuration is pending or running, else 0
            if (strcmp(field, "gnssConfigPending") == 0)
            {
                bool pending = (gnssConfigureComplete() == false) || gnssConfigureInProgress;
                snprintf(valueBuffer, sizeof(valueBuffer), "%d", pending ? 1 : 0);
                commandSendValueResponse(tokens[0], field, valueBuffer);
                return (CLI_OK);
            }

            // correctionsSource is not a setting: name of the source providing corrections, or "None"
            if (strcmp(field, "correctionsSource") == 0)
            {
                commandSendStringResponse(tokens[0], field, (char *)correctionGetInUseName());
                return (CLI_OK);
            }

            // correctionsStatus is not a setting: one $SPCOR sentence per correction source
            if (strcmp(field, "correctionsStatus") == 0)
            {
                correctionSendStatus(tokens[0], field);
                return (CLI_OK);
            }

#ifdef COMPILE_TCP_SERVER
            // tcpServerPaired is not a setting: 1 when a TCP server client token exists, else 0
            if (strcmp(field, "tcpServerPaired") == 0)
            {
                snprintf(valueBuffer, sizeof(valueBuffer), "%d", tcpServerTlsPaired() ? 1 : 0);
                commandSendValueResponse(tokens[0], field, valueBuffer);
                return (CLI_OK);
            }
#endif // COMPILE_TCP_SERVER

            // Large enough for the longest setting, so keep it off the Bluetooth command task's stack
            char *settingValue = (char *)rtkMalloc(COMMAND_VALUE_LENGTH, "SPGET value");
            if (settingValue == nullptr)
            {
                commandSendErrorResponse(tokens[0], field, (char *)"Insufficient memory");
                return (CLI_BAD_FORMAT);
            }

            t_cliResult result = CLI_OK;
            // Only settings on the CLI, as for SPSET and LIST
            SettingValueResponse response = getSettingValue(true, field, settingValue);

            // Bluetooth and TCP only ever see SECRET_MASK (or an empty string) for a password or key
            if (((response == SETTING_KNOWN) || (response == SETTING_KNOWN_STRING)) &&
                commandIsSecretSetting(field) && (secretsAllowedOnEndpoint(requester) == false))
            {
                const char *masked = secretMask(settingValue);
                memmove(settingValue, masked, strlen(masked) + 1);
            }

            if (response == SETTING_KNOWN)
                commandSendValueResponse(tokens[0], field, settingValue); // Send structured response
            else if (response == SETTING_KNOWN_STRING)
                commandSendStringResponse(tokens[0], field,
                                          settingValue); // Wrap the string setting in quotes in the response, no OK
            else
            {
                commandSendErrorResponse(tokens[0], field, (char *)"Unknown setting");
                result = CLI_UNKNOWN_SETTING;
            }
            rtkFree(settingValue, "SPGET value");
            return (result);
        }
    }
    else if (strcmp(tokens[0], "SPSET") == 0)
    {
        if (tokenCount != 3)
        {
            if (tokenCount == 2)
                commandSendErrorResponse(tokens[0], tokens[1],
                                         (char *)"Incorrect number of arguments"); // Incorrect number of arguments
            else
                commandSendErrorResponse(tokens[0],
                                         (char *)"Incorrect number of arguments"); // Incorrect number of arguments

            return (CLI_BAD_FORMAT);
        }
        else
        {
            auto field = tokens[1];
            auto value = tokens[2];

            // setState is not a setting: change the mode now, without a reset
            if (strcmp(field, "setState") == 0)
            {
                SystemState requestedState;
                if (commandSetState(value, &requestedState))
                {
                    // Web Config's AP is open, so it may only be started by someone holding the unit: from the
                    // buttons or the USB serial port, not over Bluetooth or TCP
                    if ((requestedState == STATE_WEB_CONFIG_NOT_STARTED) && (requester != PRINT_ENDPOINT_SERIAL))
                    {
                        commandSendErrorResponse(tokens[0], field,
                                                 (char *)"Web Config can only be started from the buttons or USB");
                        return (CLI_BAD_FORMAT);
                    }

                    commandSendValueOkResponse(tokens[0], field, value);
                    commandRequestState(requestedState); // After the response, which Web Config could cut off
                    return (CLI_OK);
                }
                commandSendErrorResponse(tokens[0], field, (char *)"Unknown or unsupported state");
                return (CLI_BAD_FORMAT);
            }

            // LIST shows a set password or key as ********. If an app writes that back (ie, saving a whole
            // settings screen), keep the stored value rather than replacing it with asterisks.
            if (commandIsSecretSetting(field) && (strcmp(value, SECRET_MASK) == 0))
            {
                commandSendStringOkResponse(tokens[0], field, value);
                return (CLI_OK);
            }

            bool usbSerialBaudChange = (strcmp(field, "usbSerialBaud") == 0);
            if (usbSerialBaudChange && (usbSerialBaudIsAllowed(strtoul(value, nullptr, 10)) == false))
            {
                commandSendErrorResponse(tokens[0], field,
                                         usbSerialBaudIsAllowed(921600) ? (char *)"Must be 115200 or 921600"
                                                                        : (char *)"Must be 115200");
                return (CLI_BAD_FORMAT);
            }

            if ((strcmp(field, "extPortBaud") == 0) && (extPortBaudIsAllowed(strtoul(value, nullptr, 10)) == false))
            {
                commandSendErrorResponse(tokens[0], field, (char *)"Unsupported baud rate (4800 to 230400)");
                return (CLI_BAD_FORMAT);
            }

            // The GNSS data and radio ports: same range check as the serial menu (menuPorts.ino)
            if ((strcmp(field, "dataPortBaud") == 0) || (strcmp(field, "radioPortBaud") == 0))
            {
                if (gnss == nullptr)
                {
                    commandSendErrorResponse(tokens[0], field, (char *)"GNSS not available");
                    return (CLI_BAD_FORMAT);
                }

                char *end;
                unsigned long newBaud = strtoul(value, &end, 10);
                if ((end == value) || (*end != '\0') || (gnss->baudIsAllowed(newBaud) == false))
                {
                    // Some receivers (ie, LG290P) allow only standard rates within this range
                    char errorText[60];
                    snprintf(errorText, sizeof(errorText), "Unsupported baud rate (%lu to %lu)",
                             (unsigned long)gnss->baudGetMinimum(), (unsigned long)gnss->baudGetMaximum());
                    commandSendErrorResponse(tokens[0], field, errorText);
                    return (CLI_BAD_FORMAT);
                }
            }

            // Reject a value that doesn't fit the type of the setting, rather than storing 0
            if (commandValidateValue(tokens[0], field, value) == false)
                return (CLI_BAD_FORMAT);

            SettingValueResponse response = updateSettingWithValue(true, field, value);

            // Don't echo a new password or key back over Bluetooth or TCP
            if (commandIsSecretSetting(field) && (secretsAllowedOnEndpoint(requester) == false))
                value = (char *)secretMask(value);

            if (response == SETTING_KNOWN)
            {
                commandSendValueOkResponse(tokens[0], field,
                                           value); // Just respond with the setting (not quotes needed)

                // Save now, as changing the terminal rate may reset the ESP32. Then change the rate after the
                // response has been sent at the old rate.
                if (usbSerialBaudChange)
                {
                    recordSystemSettings();
                    usbSerialSetBaud(settings.usbSerialBaud);
                }
                return (CLI_OK);
            }
            else if (response == SETTING_KNOWN_STRING)
            {
                commandSendStringOkResponse(tokens[0], field,
                                            value); // Wrap the string setting in quotes in the response, add OK
                return (CLI_OK);
            }
            else if (response == SETTING_KNOWN_READ_ONLY)
            {
                commandSendErrorResponse(tokens[0], field, (char *)"Setting is read only");
                return (CLI_SETTING_READ_ONLY);
            }
            else
            {
                commandSendErrorResponse(tokens[0], field, (char *)"Unknown setting");
                return (CLI_UNKNOWN_SETTING);
            }
        }
    }
    else if ((strcmp(tokens[0], "SPEXE") == 0) && (tokenCount >= 2) &&
             otaLocalExecute(tokens, tokenCount, localUpdateResult))
    {
        // Local firmware update: UPDATEAP, UPDATEFILE, UPDATESTART, UPDATECANCEL (OTA_Local.ino)
        return (localUpdateResult);
    }
    else if ((strcmp(tokens[0], "SPEXE") == 0) && (tokenCount == 3) && (strcmp(tokens[1], "DISPLAYTEST") == 0))
    {
        // Force the 184x88 display into a canned test scenario (DisplayTest.ino)
        if (displayTestCommand(tokens[2]) == false)
            return (CLI_OK); // LIST or bad argument - stay in command mode

        commandSendExecuteOkResponse(tokens[0], tokens[1]);
        forceMenuExit = true; // Leave the menus so displayUpdate() runs
        return (CLI_EXIT);
    }
    else if (strcmp(tokens[0], "SPEXE") == 0)
    {
        if (tokenCount != 2)
        {
            commandSendErrorResponse(tokens[0],
                                     (char *)"Incorrect number of arguments"); // Incorrect number of arguments
            return (CLI_BAD_FORMAT);
        }
        else
        {
            if (strcmp(tokens[1], "APPLY") == 0)
            {
                // Apply the pending GNSS configuration now rather than waiting for the BLE command channel
                // to go idle. Over USB the serial command mode blocks the main loop, so the changes are
                // applied once command mode is exited. Poll $SPGET,gnssConfigPending to know when done.
                gnssConfigureApplyRequested = true;
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                return (CLI_OK);
            }
            else if (strcmp(tokens[1], "CHECKFIRMWARE") == 0)
            {
                // Check online for new firmware. WiFi networks should previously be set. The result follows as
                // $SPGET,newSubsystemFirmware once the check completes.
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                commandCheckFirmwareByExecute = true;
                otaRequestFirmwareVersionCheck = true;

                // Force exit all config menus and/or command modes to allow OTA state machine to run
                forceMenuExit = true;
                return (CLI_EXIT);
            }
            else if (strcmp(tokens[1], "EXIT") == 0)
            {
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                return (CLI_EXIT);
            }
            else if (strcmp(tokens[1], "FACTORYRESET") == 0)
            {
                // Apply factory defaults, then reset
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                factoryReset(false); // We do not have the SD semaphore
                return (CLI_OK);     // We should never get this far.
            }
            else if (strcmp(tokens[1], "LOOKUPGEOID") == 0)
            {
                // Look up the geoid separation at the current position from the NGS API. WiFi networks should
                // previously be set. On success $SPGET,customGeoidSeparation,<meters> follows, and the custom
                // separation is enabled and saved. On failure $SPEXE,LOOKUPGEOID,ERROR,<reason> follows.
                const char *errorText = geoidLookupRequest(GEOID_LOOKUP_CLI);
                if (errorText)
                {
                    commandSendExecuteErrorResponse(tokens[0], tokens[1], errorText);
                    return (CLI_OK);
                }
                commandSendExecuteOkResponse(tokens[0], tokens[1]);

                // Force exit all config menus and/or command modes to allow the lookup to run
                forceMenuExit = true;
                return (CLI_EXIT);
            }
            else if (strcmp(tokens[1], "LOOKUPGEOIDINTERNAL") == 0)
            {
                // Look up the geoid separation at the current position in the GEOID18 lookup table. On success
                // the OK is followed immediately by $SPGET,customGeoidSeparation,<meters>, and the custom
                // separation is enabled and saved. Otherwise $SPEXE,LOOKUPGEOIDINTERNAL,ERROR,<reason>.
                double separation;
                const char *errorText = geoidLookupInternal(&separation);
                if (errorText)
                {
                    commandSendExecuteErrorResponse(tokens[0], tokens[1], errorText);
                    return (CLI_OK);
                }
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                char value[20];
                snprintf(value, sizeof(value), "%0.4f", separation);
                commandSendValueResponse("SPGET", "customGeoidSeparation", value);
                return (CLI_OK);
            }
            else if (strcmp(tokens[1], "LIST") == 0)
            {
                // Respond with a list of variables, types, and current value

                // First calculate the lines in the LIST response
                systemWriteCounts = 0;
                printAvailableSettings();
                int listRows = systemWriteCounts;
                systemWriteCounts = -1; // Done counting

                // Print the list entry with the number of items in the list, including the list entry
                char settingValue[6];                                             // 12345
                snprintf(settingValue, sizeof(settingValue), "%d", listRows + 1); // Add list command
                commandSendExecuteListResponse("list", "int", settingValue);

                // Now actually print the list
                printAvailableSettings();
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                return (CLI_OK);
            }
            else if (strcmp(tokens[1], "PAIR") == 0)
            {
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                espnowRequestPair = true; // Start ESP-NOW pairing process
                // Force exit all config menus and/or command modes to allow OTA state machine to run
                forceMenuExit = true;
                return (CLI_EXIT); // Exit the CLI to allow OTA state machine to run
            }
            else if (strcmp(tokens[1], "PAIRSTOP") == 0)
            {
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                espnowRequestPair = false; // Stop ESP-NOW pairing process
                // Force exit all config menus and/or command modes to allow OTA state machine to run
                forceMenuExit = true;
                return (CLI_EXIT); // Exit the CLI to allow OTA state machine to run
            }
            else if (ENABLE_DEVELOPER && (strcmp(tokens[1], "PANIC") == 0))
            {
                // Crash on purpose to test the panic handling: the unit should reboot and report ESP_RST_PANIC
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                delay(50); // Allow for final print
                volatile uint32_t *badAddress = nullptr;
                *badAddress = 0; // StoreProhibited
            }
            else if (strcmp(tokens[1], "REBOOT") == 0)
            {
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                delay(50); // Allow for final print
                ESP.restart();
            }
            else if (strcmp(tokens[1], "SAVE") == 0)
            {
                recordSystemSettings();
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                return (CLI_OK);
            }
#ifdef COMPILE_TCP_SERVER
            else if (strcmp(tokens[1], "TCPPAIR") == 0)
            {
                // Create a new TCP server client token, replacing any old one, and turn on TLS. The reply goes
                // only to the requesting interface (see commandTcpPair()).
                if (requester == PRINT_ENDPOINT_BLUETOOTH_COMMAND)
                {
                    // The Bluetooth command task's stack is too small to create the certificate: the main loop
                    // pairs and sends the reply (tcpServerUpdate())
                    commandTcpPairRequested = true;
                    return (CLI_OK);
                }
                commandTcpPair();

                // Leave the menus so the main loop restarts the TCP server with TLS. A client paired over the
                // plain TCP connection is dropped and reconnects with TLS.
                forceMenuExit = true;
                return (CLI_EXIT);
            }
            else if (strcmp(tokens[1], "TCPUNPAIR") == 0)
            {
                // Delete the TCP server client token. With TLS on, every client is refused until paired again.
                if (tcpServerTlsUnpair() == false)
                {
                    commandSendExecuteErrorResponse(tokens[0], tokens[1], "Failed to delete the token");
                    return (CLI_OK);
                }
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                forceMenuExit = true; // Let the main loop drop the connected clients
                return (CLI_EXIT);
            }
#endif // COMPILE_TCP_SERVER
            else if (strcmp(tokens[1], "UPDATEFIRMWARE") == 0)
            {
                // Begin a firmware update. WiFi networks should previously be set.
                commandSendExecuteOkResponse(tokens[0], tokens[1]);
                otaRequestFirmwareUpdate = true;

                // Force exit all config menus and/or command modes to allow OTA state machine to run
                forceMenuExit = true;
                return (CLI_EXIT); // Exit the CLI to allow OTA state machine to run
            }
            else
            {
                commandSendExecuteErrorResponse(tokens[0], tokens[1], (char *)"Unknown command");
                return (CLI_UNKNOWN_COMMAND);
            }
        }
    }
    else
    {
        commandSendErrorResponse(tokens[0], (char *)"Unknown command");
        return (CLI_UNKNOWN_COMMAND);
    }

    return (CLI_UNKNOWN); // We should not get here
}

#ifdef COMPILE_TCP_SERVER
// Called from the main loop: pair for the Bluetooth command channel and send the reply only to that channel
void commandTcpPairService()
{
    if (commandTcpPairRequested == false)
        return;
    commandTcpPairRequested = false;
    commandResponseEndpoint = PRINT_ENDPOINT_BLUETOOTH_COMMAND;
    commandTcpPair();
    commandResponseEndpoint = PRINT_ENDPOINT_ALL;
}

// Pair a TCP server client: create a new client token and turn on TLS. Sends the reply, the only time the token
// is shown, to commandResponseEndpoint, which the caller sets to the requesting interface:
// $SPEXE,TCPPAIR,rtk_<64 hex digits>,<server certificate SHA-256 fingerprint>,OK*FF
// or $SPEXE,TCPPAIR,ERROR,<reason>*FF
void commandTcpPair()
{
    const size_t innerSize = 256;
    const size_t fingerprintSize = 100;
    const size_t bufferSize = innerSize + TCP_SERVER_TLS_TOKEN_LINE_SIZE + fingerprintSize;

    char *innerBuffer = (char *)rtkMalloc(bufferSize, "TCPPAIR response");
    if (innerBuffer == nullptr)
    {
        commandSendExecuteErrorResponse("SPEXE", "TCPPAIR", "Insufficient memory");
        return;
    }
    char *token = &innerBuffer[innerSize];
    char *fingerprint = &token[TCP_SERVER_TLS_TOKEN_LINE_SIZE];
    const char *errorText = "";
    if (tcpServerTlsPair(token, TCP_SERVER_TLS_TOKEN_LINE_SIZE, fingerprint, fingerprintSize, &errorText))
    {
        snprintf(innerBuffer, innerSize, "SPEXE,TCPPAIR,%s,%s,OK", token, fingerprint);
        commandSendResponse(innerBuffer);
    }
    else
        commandSendExecuteErrorResponse("SPEXE", "TCPPAIR", errorText);
    memset(innerBuffer, 0, bufferSize);
    rtkFree(innerBuffer, "TCPPAIR response");
}
#endif // COMPILE_TCP_SERVER

// Given a command, send structured OK response
// Ex: SPCMD = "$SPCMD,OK*61"
void commandSendOkResponse(const char *command)
{
    // Create string between $ and * for checksum calculation
    char innerBuffer[COMMAND_RESPONSE_LENGTH];
    snprintf(innerBuffer, sizeof(innerBuffer), "%s,OK", command);
    commandSendResponse(innerBuffer);
}

// Given a command, send response sentence with OK and checksum and <CR><LR>
// Ex: SPEXE,EXIT =
void commandSendExecuteOkResponse(const char *command, const char *settingName)
{
    // Create string between $ and * for checksum calculation
    char innerBuffer[COMMAND_RESPONSE_LENGTH];
    snprintf(innerBuffer, sizeof(innerBuffer), "%s,%s,OK", command, settingName);
    commandSendResponse(innerBuffer);
}

// Send [prefix]"[value]"[suffix] with a backslash added before each quote and backslash in the value
// The response is built on the heap: this runs in the Bluetooth command task, which has a small stack
// Ex: "SPGET,profileName,", My "base", "" = $SPGET,profileName,"My \"base\""*FF
void commandSendQuotedResponse(const char *prefix, const char *value, const char *suffix)
{
    // Worst case, every character of the value is escaped
    size_t length = strlen(prefix) + 1 + (2 * strlen(value)) + 1 + strlen(suffix) + 1;

    char *innerBuffer = (char *)rtkMalloc(length, "CLI response");
    if (innerBuffer == nullptr)
    {
        commandSendErrorResponse("SP", "Insufficient memory");
        return;
    }

    size_t bp = snprintf(innerBuffer, length, "%s\"", prefix);
    for (size_t sp = 0; value[sp]; sp++)
    {
        if ((value[sp] == '\"') || (value[sp] == '\\'))
            innerBuffer[bp++] = '\\';
        innerBuffer[bp++] = value[sp];
    }
    snprintf(&innerBuffer[bp], length - bp, "\"%s", suffix);

    commandSendResponse(innerBuffer);
    rtkFree(innerBuffer, "CLI response");
}

// Given a command, send structured ERROR response
// Response format: $SPEXE,[setting name],ERROR,[Verbose error description]*FF<CR><LF>
// Ex: $SPEXE,UPDATEFIRMWARE*77 = $SPEXE,UPDATEFIRMWARE,ERROR,No Internet*15
void commandSendExecuteErrorResponse(const char *command, const char *settingName, const char *errorVerbose)
{
    // Create string between $ and * for checksum calculation
    char innerBuffer[COMMAND_RESPONSE_LENGTH];
    snprintf(innerBuffer, sizeof(innerBuffer), "%s,%s,ERROR,%s", command, settingName, errorVerbose);
    commandSendResponse(innerBuffer);
}

// Given a command, and a value, send response sentence with OK and checksum and <CR><LR>
// Ex: SPSET,ntripClientCasterUserPW,thePassword = $SPSET,ntripClientCasterUserPW,"thePassword",OK*2F
void commandSendStringOkResponse(char *command, char *settingName, char *valueBuffer)
{
    char prefix[100]; // Command and setting name
    snprintf(prefix, sizeof(prefix), "%s,%s,", command, settingName);
    commandSendQuotedResponse(prefix, valueBuffer, ",OK");
}

// Given a command, and a value, send response sentence with checksum and <CR><LR>
// Ex: $SPGET,ntripClientCasterUserPW*35 = $SPSET,ntripClientCasterUserPW,"thePassword",OK*2F
void commandSendStringResponse(char *command, char *settingName, char *valueBuffer)
{
    char prefix[100]; // Command and setting name
    snprintf(prefix, sizeof(prefix), "%s,%s,", command, settingName);
    commandSendQuotedResponse(prefix, valueBuffer, "");
}

// Given a command, send response sentence with OK and checksum and <CR><LR>
// Ex: observationPositionAccuracy,float,0.5 =
void commandSendExecuteListResponse(const char *settingName, const char *settingType, const char *settingValue)
{
    if (reportingChangedSettings)
        changedSettingsReportCount++;

    // The LIST command first counts its rows: count this $SPLST row, nothing else ($SPCTY header,
    // multi-part writes, debug prints), so the announced total matches the rows sent
    if (systemWriteCounts >= 0)
    {
        systemWriteCounts++;
        return;
    }

    // Don't send passwords or keys in the list. Report only whether one is set. Apps read the actual
    // value with $SPGET, which responds to only the requesting interface.
    if (commandIsSecretSetting(settingName))
        settingValue = secretMask(settingValue);

    // Put quotes around char settings, and escape any quotes and backslashes within them
    if (strstr(settingType, "char"))
    {
        char prefix[100]; // Command, setting name and type
        snprintf(prefix, sizeof(prefix), "SPLST,%s,%s,", settingName, settingType);
        commandSendQuotedResponse(prefix, settingValue, "");
    }
    else
    {
        // Create string between $ and * for checksum calculation
        char innerBuffer[COMMAND_RESPONSE_LENGTH];
        snprintf(innerBuffer, sizeof(innerBuffer), "SPLST,%s,%s,%s", settingName, settingType, settingValue);
        commandSendResponse(innerBuffer);
    }
}

// Given a command, and a value, send response sentence with checksum and <CR><LR>
// Ex: SPGET,elvMask,0.25 = "$SPGET,elvMask,0.25*07"
void commandSendValueResponse(const char *command, const char *settingName, const char *valueBuffer)
{
    // Create string between $ and * for checksum calculation
    char innerBuffer[COMMAND_RESPONSE_LENGTH];
    snprintf(innerBuffer, sizeof(innerBuffer), "%s,%s,%s", command, settingName, valueBuffer);
    commandSendResponse(innerBuffer);
}

// Given a command, and a value, send response sentence with OK and checksum and <CR><LR>
// Ex: SPSET,elvMask,0.77 = "$SPSET,elvMask,0.77,OK*3C"
void commandSendValueOkResponse(const char *command, const char *settingName, const char *valueBuffer)
{
    // Create string between $ and * for checksum calculation
    char innerBuffer[COMMAND_RESPONSE_LENGTH];
    snprintf(innerBuffer, sizeof(innerBuffer), "%s,%s,%s,OK", command, settingName, valueBuffer);
    commandSendResponse(innerBuffer);
}

// Given a command, send structured ERROR response
// Response format: $SPxET,[setting name],,ERROR,[Verbose error description]*FF<CR><LF>
// Ex: SPGET,maxHeight,'Unknown setting' = "$SPGET,maxHeight,,ERROR,Unknown setting*58"
void commandSendErrorResponse(const char *command, const char *settingName, const char *errorVerbose)
{
    // Create string between $ and * for checksum calculation
    char innerBuffer[COMMAND_RESPONSE_LENGTH];
    snprintf(innerBuffer, sizeof(innerBuffer), "%s,%s,,ERROR,%s", command, settingName, errorVerbose);
    commandSendResponse(innerBuffer);
}

// Given a command, send structured ERROR response
// Response format: $SPxET,,,ERROR,[Verbose error description]*FF<CR><LF>
// Ex: SPGET, 'Incorrect number of arguments' = "$SPGET,ERROR,Incorrect number of arguments*1E"
void commandSendErrorResponse(const char *command, const char *errorVerbose)
{
    // Create string between $ and * for checksum calculation
    char innerBuffer[COMMAND_RESPONSE_LENGTH];
    snprintf(innerBuffer, sizeof(innerBuffer), "%s,,,ERROR,%s", command, errorVerbose);
    commandSendResponse(innerBuffer);
}

// Given an inner buffer, send response sentence with checksum and <CR><LR>
// Ex: SPGET,elvMask,0.25 = $SPGET,elvMask,0.25*07
void commandSendResponse(const char *innerBuffer)
{
    size_t innerLength = strlen(innerBuffer);

    uint8_t calculatedChecksum = 0; // XOR chars between '$' and '*'
    for (int x = 0; x < innerLength; x++)
        calculatedChecksum = calculatedChecksum ^ innerBuffer[x];

    // $, *FF, <CR><LF> and the zero termination. Built on the heap: this runs in the Bluetooth command task,
    // which has a small stack, below the BLE stack's own calls.
    size_t length = innerLength + 7;
    char *responseBuffer = (char *)rtkMalloc(length, "CLI response");
    if (responseBuffer == nullptr)
    {
        // Send the sentence in pieces instead
        commandSendResponseUnbuffered("$", innerBuffer);
        return;
    }

    snprintf(responseBuffer, length, "$%s*%02X\r\n", innerBuffer, calculatedChecksum);

    // CLI interactions may come from BLE or serial, respond to all interfaces
    commandSendAllInterfaces(responseBuffer);

    rtkFree(responseBuffer, "CLI response");
}

// Given an inner buffer, send response sentence with checksum and <CR><LR>
// Ex: SPGET,elvMask,0.25 = $SPGET,elvMask,0.25*07
void commandSendResponseUnbuffered(const char *prefix, const char *innerBuffer)
{
    uint8_t calculatedChecksum = 0; // XOR chars between '$' and '*'
    for (int x = 1; x < strlen(prefix); x++)
        calculatedChecksum = calculatedChecksum ^ prefix[x];
    for (int x = 0; x < strlen(innerBuffer); x++)
        calculatedChecksum = calculatedChecksum ^ innerBuffer[x];

    char suffix[6];
    sprintf(suffix, "*%02X\r\n", calculatedChecksum);

    // CLI interactions may come from BLE or serial, respond to all interfaces
    commandSendAllInterfaces((char *)prefix);
    commandSendAllInterfaces((char *)innerBuffer);
    commandSendAllInterfaces(suffix);
}

// Pass a command string to the all interfaces
void commandSendAllInterfaces(char *rxData)
{
    // The LIST command is counting its rows (commandSendExecuteListResponse() counts them): send nothing
    if (systemWriteCounts >= 0)
        return;

    // The LIST command dumps a large amount of data across the BLE link causing "esp_ble_gatts_send_ notify: rc=-1"
    // errors

    // With debug=debug, 788 characters are printed locally that slow down the interface enough to avoid errors,
    // or 68.4ms at 115200
    // With debug=error, can we delay 70ms after every line print and avoid errors? Yes! Works
    // well. 50ms is good, 25ms works sometimes without error, 5 is bad.

    if (bluetoothCommandIsConnected())
        delay(settings.cliBlePrintDelay_ms);

    // Send to all interfaces (BLE, SPP, and Serial), or only the requester for a password or key. Write to the
    // endpoint directly: this may run in the Bluetooth command task, and changing printEndpoint would also send
    // whatever the main loop prints meanwhile to every interface.
    systemWriteToEndpoint(commandResponseEndpoint, (const uint8_t *)rxData, strlen(rxData));
}

// Checks structure of command and checksum
// If valid, returns true
// $SPCMD*49
// $SPGET,elvMask,15*1A
// getUserInputString() has removed any trailing <CR><LF> to the command
bool commandValid(char *commandString)
{
    // Check $/*
    if (commandString[0] != '$')
        return (false);

    if (commandString[strlen(commandString) - 3] != '*')
        return (false);

    // Check checksum is HEX
    char checksumMSN = commandString[strlen(commandString) - 2];
    char checksumLSN = commandString[strlen(commandString) - 1];
    if (isxdigit(checksumMSN) == false || isxdigit(checksumLSN) == false)
        return (false);

    // Convert checksum from ASCII to int
    char checksumChar[3] = {'\0'};
    checksumChar[0] = checksumMSN;
    checksumChar[1] = checksumLSN;
    uint8_t checksum = strtol(checksumChar, NULL, 16);

    // From: http://engineeringnotes.blogspot.com/2015/02/generate-crc-for-nmea-strings-arduino.html
    uint8_t calculatedChecksum = 0; // XOR chars between '$' and '*'
    for (int x = 1; x < strlen(commandString) - 3; x++)
        calculatedChecksum = calculatedChecksum ^ commandString[x];

    if (checksum != calculatedChecksum)
        return (false);

    return (true);
}

// Split a settingName into a truncatedName and a suffix
void commandSplitName(const char *settingName, char *truncatedName, int truncatedNameLen, char *suffix, int suffixLen)
{
    // The settingName contains an underscore at the split point, search
    // for the underscore, the truncatedName is on the left including
    // the underscore and the suffix is on the right.
    const char *underscore = strstr(settingName, "_");
    if (underscore != nullptr)
    {
        // Underscore found, so truncate
        int length = (underscore - settingName) / sizeof(char);
        length++; // Include the underscore
        if (length >= truncatedNameLen)
            length = truncatedNameLen - 1;
        strncpy(truncatedName, settingName, length);
        truncatedName[length] = 0; // Manually NULL-terminate because length < strlen(settingName)
        strncpy(suffix, &settingName[length], suffixLen - 1);
        suffix[suffixLen - 1] = 0;
    }
    else
    {
        strncpy(truncatedName, settingName, truncatedNameLen - 1);
        truncatedName[truncatedNameLen - 1] = 0;
        suffix[0] = 0;
    }
}

// Read the array index from the suffix of a setting name (ie, the 2 of wifiNetwork_2SSID) using the sscanf
// format. Returns true only when the index is within the setting's array of count entries.
bool commandSuffixIndex(const char *suffix, const char *format, int count, int *index)
{
    return (sscanf(suffix, format, index) == 1) && (*index >= 0) && (*index < count);
}

// Using the settingName string, return the index of the setting within command array
int commandLookupSettingNameAfterPriority(bool inCommands, const char *settingName, char *truncatedName,
                                          int truncatedNameLen, char *suffix, int suffixLen)
{
    return commandLookupSettingNameSelective(inCommands, settingName, truncatedName, truncatedNameLen, suffix,
                                             suffixLen, true);
}
int commandLookupSettingName(bool inCommands, const char *settingName, char *truncatedName, int truncatedNameLen,
                             char *suffix, int suffixLen)
{
    return commandLookupSettingNameSelective(inCommands, settingName, truncatedName, truncatedNameLen, suffix,
                                             suffixLen, false);
}
int commandLookupSettingNameSelective(bool inCommands, const char *settingName, char *truncatedName,
                                      int truncatedNameLen, char *suffix, int suffixLen, bool usePrioritySettingsEnd)
{
    const char *command;

    int prioritySettingsEnd = 0;
    if (usePrioritySettingsEnd)
        // Find "endOfPrioritySettings"
        prioritySettingsEnd = findEndOfPrioritySettings();
    // If "endOfPrioritySettings" is not found, prioritySettingsEnd will be zero

    // Adjust prioritySettingsEnd if needed - depending on platform type
    prioritySettingsEnd = adjustEndOfPrioritySettings(prioritySettingsEnd);

    // Loop through the valid command entries - starting at prioritySettingsEnd
    for (int i = prioritySettingsEnd; i < commandCount; i++)
    {
        // Verify that this command does not get split
        if ((commandIndex[i] >= 0) && (!rtkSettingsEntries[commandIndex[i]].useSuffix) &&
            ((!inCommands) || (inCommands && rtkSettingsEntries[commandIndex[i]].inCommands)))
        {
            command = commandGetName(0, commandIndex[i]);

            // For speed, compare the first letter, then the whole string
            if ((command[0] == settingName[0]) && (strcmp(command, settingName) == 0))
            {
                return commandIndex[i];
            }
        }
    }

    // Split a settingName into a truncatedName and a suffix
    commandSplitName(settingName, truncatedName, truncatedNameLen, suffix, suffixLen);

    // Loop through the settings entries
    // This could be speeded up by
    // E.g. by storing the previous value of i and starting there.
    // Most of the time, the match will be i+1.
    for (int i = prioritySettingsEnd; i < commandCount; i++)
    {
        // Verify that this command gets split
        if ((commandIndex[i] >= 0) && rtkSettingsEntries[commandIndex[i]].useSuffix)
        {
            command = commandGetName(0, commandIndex[i]);

            // For speed, compare the first letter, then the whole string
            if ((command[0] == truncatedName[0]) && (strcmp(command, truncatedName) == 0))
            {
                return commandIndex[i];
            }
        }
    }

    // Command not found
    if (settings.debugCLI == true)
        systemPrintf("commandLookupSettingName: Setting not found: %s\r\n", settingName);

    return COMMAND_UNKNOWN;
}

// Check for unknown variables
bool commandCheckListForVariable(const char *settingName, const char **entry, int tableEntries)
{
    const char **tableEnd;

    // Walk table of unused variables - read to avoid errors
    tableEnd = &entry[tableEntries];
    while (entry < tableEnd)
    {
        // Determine if the settingName is found in the table
        if (strcmp(settingName, *entry++) == 0)
            return true;
    }
    return false;
}

// Copy a value into a string setting, truncating it if needed so the setting is always zero terminated.
// strncpy() fills the rest of the setting with zeros.
void commandCopyString(char *setting, const char *value, size_t settingSize)
{
    strncpy(setting, value, settingSize - 1);
    setting[settingSize - 1] = '\0';
}

// Given a settingName, and string value, update a given setting
SettingValueResponse updateSettingWithValue(bool inCommands, const char *settingName, const char *settingValueStr)
{
    int i;
    char *ptr;
    int qualifier;
    double settingValue;
    char suffix[51];
    char truncatedName[51];
    RTK_Settings_Types type;
    void *var;

    // Convert the value from a string into a number
    settingValue = strtod(settingValueStr, &ptr);
    if (strcmp(settingValueStr, "true") == 0)
        settingValue = 1;
    if (strcmp(settingValueStr, "false") == 0)
        settingValue = 0;

    bool knownSetting = false;
    bool settingIsString = false; // Goes true when setting needs to be surrounded by quotes during command
                                  // response. Generally char arrays but some others.

    // Loop through the valid command entries
    i = commandLookupSettingName(inCommands, settingName, truncatedName, sizeof(truncatedName), suffix, sizeof(suffix));

    // Determine if settingName is in the command table
    if (i >= 0)
    {
        qualifier = rtkSettingsEntries[i].qualifier;
        type = rtkSettingsEntries[i].type;
        var = rtkSettingsEntries[i].var;

        // Handle the generic types
        switch (type)
        {
        default:
            break;
        case _bool: {
            bool *ptr = (bool *)var;
            *ptr = (bool)settingValue;
            knownSetting = true;
        }
        break;
        case _int: {
            int *ptr = (int *)var;
            *ptr = (int)settingValue;
            knownSetting = true;
        }
        break;
        case _float: {
            float *ptr = (float *)var;
            *ptr = (float)settingValue;
            knownSetting = true;
        }
        break;
        case _double: {
            double *ptr = (double *)var;
            *ptr = settingValue;
            knownSetting = true;
        }
        break;
        case _uint8_t: {
            uint8_t *ptr = (uint8_t *)var;
            *ptr = (uint8_t)settingValue;
            knownSetting = true;
        }
        break;
        case _uint16_t: {
            uint16_t *ptr = (uint16_t *)var;
            *ptr = (uint16_t)settingValue;
            knownSetting = true;
        }
        break;
        case _uint32_t: {
            uint32_t *ptr = (uint32_t *)var;
            *ptr = (uint32_t)settingValue;
            knownSetting = true;
        }
        break;
        case _uint64_t: {
            uint64_t *ptr = (uint64_t *)var;
            *ptr = (uint64_t)settingValue;
            knownSetting = true;
        }
        break;
        case _int8_t: {
            int8_t *ptr = (int8_t *)var;
            *ptr = (int8_t)settingValue;
            knownSetting = true;
        }
        break;
        case _int16_t: {
            int16_t *ptr = (int16_t *)var;
            *ptr = (int16_t)settingValue;
            knownSetting = true;
        }
        break;
        case tMuxConn: {
            muxConnectionType_e *ptr = (muxConnectionType_e *)var;
            *ptr = (muxConnectionType_e)settingValue;
            knownSetting = true;
        }
        break;
        case tSysState: {
            SystemState *ptr = (SystemState *)var;
            knownSetting = true;

            // DEPRECATED for apps: setting lastState only takes effect after a reset. Use
            // $SPSET,setState,<mode> instead - it changes the mode immediately and updates
            // lastState on its own. Kept for Web Config and existing clients.
            // 0 = Rover, 1 = Base, 2 = NTP, 3 = Base Caster
            settings.lastState = STATE_ROVER_NOT_STARTED; // Default
            if (settingValue == 1)
                settings.lastState = STATE_BASE_NOT_STARTED;
            else if (settingValue == 2 && productVariant == RTK_EVK)
                settings.lastState = STATE_NTPSERVER_NOT_STARTED;
            else if (settingValue == 3)
                settings.lastState = STATE_BASE_CASTER_NOT_STARTED;
        }
        break;
        case tPulseEdg: {
            pulseEdgeType_e *ptr = (pulseEdgeType_e *)var;
            *ptr = (pulseEdgeType_e)settingValue;
            knownSetting = true;
        }
        break;
        case tBtRadio: {
            BluetoothRadioType_e *ptr = (BluetoothRadioType_e *)var;
            *ptr = (BluetoothRadioType_e)settingValue;
            knownSetting = true;
        }
        break;
        case tPerDisp: {
            PeriodicDisplay_t *ptr = (PeriodicDisplay_t *)var;
            *ptr = (PeriodicDisplay_t)settingValue;
            knownSetting = true;
        }
        break;
        case tCoordInp: {
            CoordinateInputType *ptr = (CoordinateInputType *)var;
            *ptr = (CoordinateInputType)settingValue;
            knownSetting = true;
        }
        break;
        case tCharArry: {
            char *ptr = (char *)var;
            commandCopyString(ptr, settingValueStr, qualifier); // Pads with zeros, as ntpReferenceId needs
            knownSetting = true;

            settingIsString = true;
        }
        break;
        case _IPString: {
            String tempString = String(settingValueStr);
            IPAddress *ptr = (IPAddress *)var;
            ptr->fromString(tempString);
            knownSetting = true;
            settingIsString = true;
        }
        break;
        case tEspNowPr: {
            int suffixNum;
            if (commandSuffixIndex(suffix, "%d", qualifier, &suffixNum))
            {
                int mac[6];
                if (sscanf(settingValueStr, "%X:%X:%X:%X:%X:%X", &mac[0], &mac[1], &mac[2], &mac[3], &mac[4],
                           &mac[5]) == 6)
                {
                    for (int i = 0; i < 6; i++)
                        settings.espnowPeers[suffixNum][i] = mac[i];
                    knownSetting = true;
                    settingIsString = true;
                }
            }
        }
        break;
        case tWiFiNet: {
            int network;

            if (strstr(suffix, "SSID") != nullptr)
            {
                if (commandSuffixIndex(suffix, "%dSSID", qualifier, &network))
                {
                    commandCopyString(settings.wifiNetworks[network].ssid, settingValueStr,
                                      sizeof(settings.wifiNetworks[0].ssid));
                    knownSetting = true;
                    settingIsString = true;
                }
            }
            else if (strstr(suffix, "Password") != nullptr)
            {
                if (commandSuffixIndex(suffix, "%dPassword", qualifier, &network))
                {
                    commandCopyString(settings.wifiNetworks[network].password, settingValueStr,
                                      sizeof(settings.wifiNetworks[0].password));
                    knownSetting = true;
                    settingIsString = true;
                }
            }
        }
        break;
        case tNSCEn: {
            int server;
            if (commandSuffixIndex(suffix, "%d", qualifier, &server))
            {
                settings.ntripServer_CasterEnabled[server] = (bool)settingValue;
                knownSetting = true;
            }
        }
        break;
        case tNSCHost: {
            int server;
            if (commandSuffixIndex(suffix, "%d", qualifier, &server))
            {
                commandCopyString(&settings.ntripServer_CasterHost[server][0], settingValueStr,
                                  sizeof(settings.ntripServer_CasterHost[server]));
                knownSetting = true;
                settingIsString = true;
            }
        }
        break;
        case tNSCPort: {
            int server;
            if (commandSuffixIndex(suffix, "%d", qualifier, &server))
            {
                settings.ntripServer_CasterPort[server] = settingValue;
                knownSetting = true;
            }
        }
        break;
        case tNSCUser: {
            int server;
            if (commandSuffixIndex(suffix, "%d", qualifier, &server))
            {
                commandCopyString(&settings.ntripServer_CasterUser[server][0], settingValueStr,
                                  sizeof(settings.ntripServer_CasterUser[server]));
                knownSetting = true;
                settingIsString = true;
            }
        }
        break;
        case tNSCUsrPw: {
            int server;
            if (commandSuffixIndex(suffix, "%d", qualifier, &server))
            {
                commandCopyString(&settings.ntripServer_CasterUserPW[server][0], settingValueStr,
                                  sizeof(settings.ntripServer_CasterUserPW[server]));
                knownSetting = true;
                settingIsString = true;
            }
        }
        break;
        case tNSMtPt: {
            int server;
            if (commandSuffixIndex(suffix, "%d", qualifier, &server))
            {
                commandCopyString(&settings.ntripServer_MountPoint[server][0], settingValueStr,
                                  sizeof(settings.ntripServer_MountPoint[server]));
                knownSetting = true;
                settingIsString = true;
            }
        }
        break;
        case tNSMtPtPw: {
            int server;
            if (commandSuffixIndex(suffix, "%d", qualifier, &server))
            {
                commandCopyString(&settings.ntripServer_MountPointPW[server][0], settingValueStr,
                                  sizeof(settings.ntripServer_MountPointPW[server]));
                knownSetting = true;
                settingIsString = true;
            }
        }
        break;

        case tCorrSPri: {
            for (int x = 0; x < qualifier; x++)
            {
                if ((suffix[0] == correctionGetName(x)[0]) && (strcmp(suffix, correctionGetName(x)) == 0))
                {
                    settings.correctionsSourcesPriority[x] = settingValue;
                    knownSetting = true;
                    break;
                }
            }
        }
        break;

#ifdef COMPILE_MOSAICX5
        case tMosaicSINmea: {
            int stream;
            if (commandSuffixIndex(suffix, "%d", qualifier, &stream))
            {
                double settingValue_d;
                int x;

                // Check if stream interval settingValue is text format ("10ms" etc.)
                for (x = 0; x < MAX_MOSAIC_MSG_RATES; x++)
                {
                    if (strcmp(settingValueStr, mosaicMsgRates[x].humanName) == 0)
                    {
                        settingValue_d = x;
                        break;
                    }
                }

                // If stream interval is not text, x will be MAX_MOSAIC_MSG_RATES
                if (x == MAX_MOSAIC_MSG_RATES)
                    settingValue_d = settingValue;

                settings.mosaicStreamIntervalsNMEA[stream] = settingValue_d;
                knownSetting = true;
                break;
            }
        }
        break;
#endif // COMPILE_MOSAICX5

        case tGnssReceiver: {
            gnssReceiverType_e *ptr = (gnssReceiverType_e *)var;
            *ptr = (gnssReceiverType_e)settingValue;
            knownSetting = true;
        }
        break;
        }

        // Handle the GNSS specific types
        if (knownSetting == false)
        {
            if (gnssNewSettingValue(&settings, type, suffix, qualifier, settingValue))
                knownSetting = true;
        }

        // Done when the setting is found
        if (knownSetting == true && settingIsString == true)
        {
            // Determine if extra work needs to be done when the setting changes
            if (rtkSettingsEntries[i].afterSetCmd)
                rtkSettingsEntries[i].afterSetCmd(settingName, (void *)settingValueStr, (int)type);
            return (SETTING_KNOWN_STRING);
        }
        else if (knownSetting == true)
        {
            // Determine if extra work needs to be done when the setting changes
            if (rtkSettingsEntries[i].afterSetCmd)
                rtkSettingsEntries[i].afterSetCmd(settingName, &settingValue, (int)type);
            return (SETTING_KNOWN);
        }
    }

    if (strcmp(settingName, "fixedLatText") == 0)
    {
        // Invalid entries are rejected and the previous coordinate is kept. Previously the coordinate was
        // silently set to 0.0, which would send the base to the equator / prime meridian.
        double newCoordinate = 0.0;
        CoordinateInputType newCoordinateInputType =
            coordinateIdentifyInputType((char *)settingValueStr, &newCoordinate);
        if ((newCoordinateInputType == COORDINATE_INPUT_TYPE_INVALID_UNKNOWN) || (newCoordinate < -90.0) ||
            (newCoordinate > 90.0))
            systemPrintf("Invalid fixed base latitude '%s' ignored. Latitude remains %0.9f\r\n", settingValueStr,
                         settings.fixedLat);
        else
        {
            settings.fixedLat = newCoordinate;
            settings.coordinateInputType = newCoordinateInputType;
            gnssFixedBaseSettingsChanged(); // Re-apply the coordinates if operating as a fixed base
        }
        knownSetting = true;
    }
    else if (strcmp(settingName, "fixedLongText") == 0)
    {
        // Invalid entries are rejected and the previous coordinate is kept
        double newCoordinate = 0.0;
        if ((coordinateIdentifyInputType((char *)settingValueStr, &newCoordinate) ==
             COORDINATE_INPUT_TYPE_INVALID_UNKNOWN) ||
            (newCoordinate < -180.0) || (newCoordinate > 180.0))
            systemPrintf("Invalid fixed base longitude '%s' ignored. Longitude remains %0.9f\r\n", settingValueStr,
                         settings.fixedLong);
        else
        {
            settings.fixedLong = newCoordinate;
            gnssFixedBaseSettingsChanged(); // Re-apply the coordinates if operating as a fixed base
        }
        knownSetting = true;
    }

    else if (strcmp(settingName, "measurementRateHz") == 0)
    {
        settings.measurementRateMs = 1000 / settingValue; // Convert Hz to ms
        gnssConfigure(GNSS_CONFIG_FIX_RATE);              // Request receiver to use new settings
        knownSetting = true;
    }
    else if (strcmp(settingName, "measurementRateSec") == 0)
    {
        settings.measurementRateMs = settingValue * 1000; // Convert seconds to ms
        gnssConfigure(GNSS_CONFIG_FIX_RATE);              // Request receiver to use new settings
        knownSetting = true;
    }

    else if (strstr(settingName, "stationECEF") != nullptr)
    {
        replaceCharacter((char *)settingValueStr, ' ', ','); // Replace all ' ' with ',' before recording to file
        recordLineToSD(stationCoordinateECEFFileName, settingValueStr);
        recordLineToLFS(stationCoordinateECEFFileName, settingValueStr);
        if (settings.debugWebServer == true)
            systemPrintf("%s recorded\r\n", settingValueStr);
        knownSetting = true;
    }
    else if (strstr(settingName, "stationGeodetic") != nullptr)
    {
        replaceCharacter((char *)settingValueStr, ' ', ','); // Replace all ' ' with ',' before recording to file
        recordLineToSD(stationCoordinateGeodeticFileName, settingValueStr);
        recordLineToLFS(stationCoordinateGeodeticFileName, settingValueStr);
        if (settings.debugWebServer == true)
            systemPrintf("%s recorded\r\n", settingValueStr);
        knownSetting = true;
    }
    else if (strcmp(settingName, "minCN0") == 0)
    {
        settings.minCN0 = settingValue;
        gnssConfigure(GNSS_CONFIG_CN0); // Request receiver to use new settings

        knownSetting = true;
    }
    else if (strcmp(settingName, "fixedHAEAPC") == 0)
    {
        // Display only - intentionally ignored. The web config computes fixedAltitude (the HAE of the mark) from the
        // HAE APC the user entered, and sends fixedAltitude. The firmware stores the mark height and adds the antenna
        // height and phase center itself (see fixedBaseStart()). Applying this value as well would double count the
        // antenna. Newer web configs no longer send it; it is accepted here for older ones.
        knownSetting = true;
    }
    else if (strcmp(settingName, "baseTypeFixed") == 0)
    {
        bool newFixedBase = ((settingValue == 1) ? true : false);
        if (newFixedBase != settings.fixedBase)
        {
            settings.fixedBase = newFixedBase;
            gnssBaseTypeChanged(); // Restart Base mode if operating as a base
        }
        knownSetting = true;
    }
    else if (strcmp(settingName, "fixedBaseCoordinateTypeECEF") == 0)
    {
        settings.fixedBaseCoordinateType = ((settingValue == 1) ? COORD_TYPE_ECEF : COORD_TYPE_GEODETIC);
        gnssFixedBaseSettingsChanged(); // Re-apply the coordinates if operating as a fixed base
        knownSetting = true;
    }

    // Special human-machine-interface commands/actions
    else if (strcmp(settingName, "firmwareFileName") == 0)
    {
        microSDMountThenUpdate(settingValueStr);

        // If update is successful, it will force system reset and not get here.

        if (productVariant == RTK_EVK)
            requestChangeState(STATE_BASE_NOT_STARTED); // If update failed, return to Base mode.
        else
            requestChangeState(STATE_ROVER_NOT_STARTED); // If update failed, return to Rover mode.
        knownSetting = true;
    }
    else if (strcmp(settingName, "factoryDefaultReset") == 0)
    {
        factoryReset(false); // We do not have the sdSemaphore
        // We will not get here because factoryReset() will force a system reset.

        knownSetting = true;
    }
    else if (strcmp(settingName, "espnowRequestPair") == 0)
    {
        // Let the ESP-NOW state machine know we want to start pairing
        espnowRequestPair = true;
        knownSetting = true;
    }
    else if (strcmp(settingName, "espnowCancelPair") == 0)
    {
        // Web Config's "Pair Radios" button gave up (timed out, or the user navigated
        // away) - let the ESP-NOW state machine know to stop scanning for a peer.
        espnowRequestPair = false;
        knownSetting = true;
    }
    else if (strcmp(settingName, "exitAndReset") == 0)
    {
        // Confirm receipt
        if (settings.debugWebServer == true)
            systemPrintln("Sending reset confirmation");

        webServerSendString((char *)"confirmReset,1,");
        delay(500); // Allow for delivery

        systemPrintln("Reset after AP Config");

        ESP.restart();
    }
    else if (strcmp(settingName, "baseAssist") == 0)
    {
        // Web Config's Base Assist button. Capture the position now, before the reset, so the precision of an
        // RTK Fix or a converged PPP solution is kept: the unit then starts as a fixed base, which needs no
        // corrections. A rover's NTRIP Client keeps running in Web Config, so its RTK Fix is kept until now.
        // The page shows the solution type before the user confirms.
        knownSetting = true;
        if (inWebConfigMode())
        {
            if ((online.gnss == false) || (gnss->isFixed() == false))
            {
                systemPrintln("Base Assist: no GNSS fix, position not captured");
                webServerSendString((char *)"baseAssistFailed,1,");
            }
            else
            {
                systemPrintf("Base Assist: using the %s position\r\n", gnssSolutionName());
                baseAssistCapturePosition();
                baseCasterDisableOverride();
                settings.lastState = STATE_BASE_NOT_STARTED; // Start as a fixed base after the reset
                recordSystemSettings();

                webServerSendString((char *)"confirmReset,1,");
                delay(500); // Allow for delivery

                systemPrintln("Reset after Base Assist");
                ESP.restart();
            }
        }
    }

    // setProfile was used in the original Web Config interface
    else if (strcmp(settingName, "setProfile") == 0)
    {
        char *settingsCsvList;

        // Change to new profile
        if (settings.debugWebServer == true)
            systemPrintf("Changing to profile number %d\r\n", (int)settingValue);
        changeProfileNumber(settingValue);

        // Load new profile into system
        loadSettings();

        // Send new settings to browser.
        settingsCsvList = (char *)rtkMalloc(AP_CONFIG_SETTING_SIZE, "Command CSV settings list");
        if (settingsCsvList)
        {
            createSettingsString(settingsCsvList);

            if (settings.debugWebServer == true)
            {
                systemPrintf("Sending profile %d\r\n", (int)settingValue);
                systemPrintln("Profile contents:");
                for (int x = 0; x < strlen(settingsCsvList); x++) // Print manually
                    systemWrite(settingsCsvList[x]);
                systemPrintln();
            }

            webServerSendString(settingsCsvList);
            rtkFree(settingsCsvList, "Command CSV settings list");
        }
        knownSetting = true;
    }

    // profileNumber is used in the newer CLI with get/set capabilities
    else if (strcmp(settingName, "profileNumber") == 0)
    {
        // Change to new profile
        if (settings.debugCLI == true)
            systemPrintf("Changing to profile number %d\r\n", (int)settingValue);
        changeProfileNumber(settingValue);

        // Load new profile into system
        loadSettings();

        knownSetting = true;
    }

    else if (strcmp(settingName, "resetProfile") == 0)
    {
        char *settingsCsvList;

        // Preserve the detected receiver across reset so platform-filtered settings
        // remain valid (e.g. all mosaic constellation controls in Web Config).
        gnssReceiverType_e detectedReceiver = settings.detectedGnssReceiver;

        settingsToDefaults(); // Overwrite our current settings with defaults

        settings.detectedGnssReceiver = detectedReceiver;
        normalizeDetectedGnssReceiverForFacetFp();

        recordSystemSettings(); // Overwrite profile file and NVM with these settings

        // Get bitmask of active profiles
        activeProfiles = loadProfileNames();

        // Send new settings to browser.
        settingsCsvList = (char *)rtkMalloc(AP_CONFIG_SETTING_SIZE, "Command CSV settings list");
        if (settingsCsvList)
        {
            createSettingsString(settingsCsvList);

            if (settings.debugWebServer == true)
            {
                systemPrintf("Sending reset profile %d\r\n", (int)settingValue);
                systemPrintln("Profile contents:");
                for (int x = 0; x < strlen(settingsCsvList); x++) // Print manually
                    systemWrite(settingsCsvList[x]);
                systemPrintln();
            }

            webServerSendString(settingsCsvList);
            rtkFree(settingsCsvList, "Command CSV settings list");
        }
        knownSetting = true;
    }
    else if (strcmp(settingName, "copyProfile") == 0)
    {
        char *settingsCsvList;

        int8_t destinationProfile = -1;
        for (int offset = 1; offset < MAX_PROFILE_COUNT; offset++)
        {
            int8_t testProfile = (profileNumber + offset) % MAX_PROFILE_COUNT;
            if ((activeProfiles & (1 << testProfile)) == 0)
            {
                destinationProfile = testProfile;
                break;
            }
        }

        if (destinationProfile >= 0)
        {
            // Settings is a large struct (message rate tables, NTRIP/WiFi arrays, etc).
            // Pull it from PSRAM (falls back to RAM) rather than this task's stack.
            struct Settings *sourceSettings =
                (struct Settings *)rtkMalloc(sizeof(*sourceSettings), "copyProfile sourceSettings");
            if (sourceSettings == nullptr)
            {
                systemPrintln("ERROR: Failed to allocate sourceSettings, copy aborted");
                reportHeapNow(true);
            }
            else
            {
                char sourceProfileName[sizeof(settings.profileName)];
                char copiedProfileBase[sizeof(settings.profileName)];
                char copiedProfileName[sizeof(settings.profileName)];
                uint8_t sourceProfileNumber = profileNumber;

                memcpy(sourceSettings, &settings, sizeof(*sourceSettings));
                strncpy(sourceProfileName, profileNames[sourceProfileNumber], sizeof(sourceProfileName));
                sourceProfileName[sizeof(sourceProfileName) - 1] = '\0';

                strncpy(copiedProfileBase, sourceProfileName, sizeof(copiedProfileBase));
                copiedProfileBase[sizeof(copiedProfileBase) - 1] = '\0';

                int copyNumber = 1;
                char *suffix = strstr(copiedProfileBase, "-Copy");
                if (suffix != nullptr)
                {
                    bool validSuffix = true;
                    int parsedNumber = 0;
                    char *numberStart = suffix + 5;

                    if (*numberStart == '\0')
                    {
                        copyNumber = 2;
                    }
                    else
                    {
                        for (char *ptr = numberStart; *ptr != '\0'; ptr++)
                        {
                            if (*ptr < '0' || *ptr > '9')
                            {
                                validSuffix = false;
                                break;
                            }
                            parsedNumber *= 10;
                            parsedNumber += *ptr - '0';
                        }

                        if (validSuffix)
                            copyNumber = parsedNumber + 1;
                    }

                    if (validSuffix)
                        *suffix = '\0';
                }

                bool copyNameInUse = false;
                do
                {
                    if (copyNumber == 1)
                        snprintf(copiedProfileName, sizeof(copiedProfileName), "%s-Copy", copiedProfileBase);
                    else
                        snprintf(copiedProfileName, sizeof(copiedProfileName), "%s-Copy%d", copiedProfileBase,
                                 copyNumber);

                    copyNameInUse = false;
                    for (int x = 0; x < MAX_PROFILE_COUNT; x++)
                    {
                        if ((activeProfiles & (1 << x)) && (strcmp(profileNames[x], copiedProfileName) == 0))
                        {
                            copyNameInUse = true;
                            break;
                        }
                    }
                    copyNumber++;
                } while (copyNameInUse && (copyNumber < 100));

                changeProfileNumber(destinationProfile); // Saves source first, then switches to destination

                memcpy(&settings, sourceSettings, sizeof(settings));
                strncpy(settings.profileName, copiedProfileName, sizeof(settings.profileName));
                settings.profileName[sizeof(settings.profileName) - 1] = '\0';

                recordSystemSettings();
                setProfileName(profileNumber);

                changeProfileNumber(sourceProfileNumber, false);

                activeProfiles = loadProfileNames();

                rtkFree(sourceSettings, "copyProfile sourceSettings");
            }
        }

        // Send updated settings and profile names to browser.
        settingsCsvList = (char *)rtkMalloc(AP_CONFIG_SETTING_SIZE, "Command CSV settings list");
        if (settingsCsvList)
        {
            normalizeDetectedGnssReceiverForFacetFp();
            createSettingsString(settingsCsvList);
            webServerSendString(settingsCsvList);
            rtkFree(settingsCsvList, "Command CSV settings list");
        }

        knownSetting = true;
    }
    else if (strcmp(settingName, "deleteProfile") == 0)
    {
        char *settingsCsvList;

        deleteProfileFiles(profileNumber, false); // We don't yet have the SD semaphore

        // We need to load these settings from file so that we can
        // record a profile name change correctly
        changeProfileNumber(0, false);

        // Get bitmask of active profiles
        activeProfiles = loadProfileNames();

        // Send updated settings and profile names to browser.
        settingsCsvList = (char *)rtkMalloc(AP_CONFIG_SETTING_SIZE, "Command CSV settings list");
        if (settingsCsvList)
        {
            normalizeDetectedGnssReceiverForFacetFp();
            createSettingsString(settingsCsvList);
            webServerSendString(settingsCsvList);
            rtkFree(settingsCsvList, "Command CSV settings list");
        }

        knownSetting = true;
    }

    // Update the profile name of the currently selected profile number.
    else if (strcmp(settingName, "profileNameSelected") == 0)
    {
        commandCopyString(settings.profileName, settingValueStr,
                          sizeof(settings.profileName)); // Copy the new profile name into the settings.profileName

        setProfileName(profileNumber); // Copy the current settings.profileName into the array of profile
                                       // names at location profileNumber

        // Send the new name back so that the web config displays this new name in the list of profile names
        char newProfileName[sizeof("profile0Name,") + 50 + 2];
        snprintf(newProfileName, sizeof(newProfileName), "profile%dName,%d: %s,", profileNumber, profileNumber + 1,
                 settings.profileName);

        webServerSendString(newProfileName);

        knownSetting = true;
    }

    // Is this a profile name change request? ie, 'profile2Name'
    // Search by first letter first to speed up search
    else if ((settingName[0] == 'p') && (strstr(settingName, "profile") != nullptr) &&
             (strcmp(&settingName[8], "Name") == 0))
    {
        int profileNumber = settingName[7] - '0';
        if (profileNumber >= 0 && profileNumber < MAX_PROFILE_COUNT)
        {
            commandCopyString(profileNames[profileNumber], settingValueStr, sizeof(profileNames[0]));
            knownSetting = true;
        }
    }
    else if (strcmp(settingName, "forgetEspNowPeers") == 0)
    {
        // Forget all ESP-NOW Peers
        for (int x = 0; x < settings.espnowPeerCount; x++)
            espNowRemovePeer(settings.espnowPeers[x]);
        settings.espnowPeerCount = 0;
        // Also clear the stored MAC addresses, not just the count - otherwise each slot
        // still compares as non-default and Web Config's next settings dump (createSettingsString's
        // tEspNowPr case) re-sends the "forgotten" peers, making them reappear on refresh
        memset(settings.espnowPeers, 0, sizeof(settings.espnowPeers));
        knownSetting = true;
    }
    else if (strcmp(settingName, "startNewLog") == 0)
    {
        if (settings.enableLogging == true && online.logging == true)
        {
            endLogging(false, true); //(gotSemaphore, releaseSemaphore) Close file. Reset parser stats.
            beginLogging();          // Create new file based on current RTC.

            char newFileNameCSV[sizeof("logFileName,") + sizeof(logFileName) + 2];
            snprintf(newFileNameCSV, sizeof(newFileNameCSV), "logFileName,%s,", logFileName);

            webServerSendString(newFileNameCSV); // Tell the config page the name of the file we just created
        }
        knownSetting = true;
    }
    else if ((strcmp(settingName, "enableRcFirmware") == 0)
             || (strcmp(settingName, "enableRCFirmware") == 0))
    {
        // Actual request types are computed by otaEffectiveRequestType() - this just
        // unlocks the ESP32 RC path, and (for GNSS/LoRa/IMU) whatever developer override
        // is already stored, for the remainder of this boot/session
        bool allowBeta = (settingValue != 0);
        if (allowBeta != otaAllowBetaFirmware)
            otaForgetUpdatesFound(); // An earlier check chose its targets with the previous choice
        otaAllowBetaFirmware = allowBeta;

        knownSetting = true;
    }
    else if (strcmp(settingName, "checkNewFirmware") == 0)
    {
        if (settings.debugWebServer == true)
            systemPrintln("Checking for new OTA Pull firmware");

        webServerSendString((char *)"checkingNewFirmware,1,"); // Tell the config page we received their request

        knownSetting = true;

        // Inform the OTA state machine that it is needed
        otaRequestFirmwareVersionCheck = true;
    }
    else if (strcmp(settingName, "geoidLookup") == 0)
    {
        // Look up the geoid separation at the current position. The result follows as
        // geoidLookupResult,<meters>, or geoidLookupError,<reason>,
        const char *errorText = geoidLookupRequest(GEOID_LOOKUP_WEB_CONFIG);
        if (errorText)
        {
            char response[40];
            snprintf(response, sizeof(response), "geoidLookupError,%s,", errorText);
            webServerSendString(response);
        }
        else
            webServerSendString((char *)"geoidLookupStarted,1,");
        knownSetting = true;
    }
    else if (strcmp(settingName, "wifiScan") == 0)
    {
        // Scan for WiFi networks. The result follows as wifiScanResults,<list>, or wifiScanError,<reason>,
        const char *errorText = wifiWebScanStart();
        if (errorText)
        {
            char response[40];
            snprintf(response, sizeof(response), "wifiScanError,%s,", errorText);
            webServerSendString(response);
        }
        knownSetting = true;
    }
    else if (strcmp(settingName, "geoidLookupInternal") == 0)
    {
        // Look up the geoid separation at the current position in the lookup table. The result is
        // geoidLookupResult,<meters>, or geoidLookupError,<reason>,
        double separation;
        char response[40];
        const char *errorText = geoidLookupInternal(&separation);
        if (errorText)
            snprintf(response, sizeof(response), "geoidLookupError,%s,", errorText);
        else
            snprintf(response, sizeof(response), "geoidLookupResult,%0.4f,", separation);
        webServerSendString(response);
        knownSetting = true;
    }
    else if (strcmp(settingName, "getNewFirmware") == 0)
    {
        if (settings.debugWebServer == true)
            systemPrintln("Getting new OTA Pull firmware");

        webServerSendString((char *)"gettingNewFirmware,1,");

        // Let the OTA state machine know it needs to report its progress to the websocket
        apConfigFirmwareUpdateInProcess = true;

        // Notify the network layer we need access, and let OTA state machine take over
        otaRequestFirmwareUpdate = true;

        knownSetting = true;
    }

    // Convert antenna in meters (from Web Config) to mm (internal settings)
    else if (strcmp(settingName, "antennaHeightM") == 0)
    {
        settings.antennaHeight_mm = settingValue * 1000;
        knownSetting = true;
    }

    // Unused variables from the Web Config interface - read to avoid errors
    // Check if this setting an unused element from the Web Config interface
    if (knownSetting == false)
    {
        const char *table[] = {
            "baseTypeSurveyIn",
            "enableAutoReset",
            "enableFactoryDefaults",
            "enableFirmwareUpdate",
            "enableForgetRadios",
            "fileSelectAll",
            "fixedBaseCoordinateTypeGeo",
            "fixedHAEAPC",
            "nicknameECEF",
            "nicknameGeodetic",
            "saveToArduino",
            "shutdownNoChargeTimeoutMinutesCheckbox",
        };
        const int tableEntries = sizeof(table) / sizeof(table[0]);

        // Compare the above table against this settingName
        if (commandCheckListForVariable(settingName, table, tableEntries))
        {
            if (settings.debugWebServer == true)
                systemPrintf("Setting '%s' is known web interface element. Ignoring.\r\n", settingName);
            return (SETTING_KNOWN_WEB_CONFIG_INTERFACE_ELEMENT);
        }
    }

    // Check if this setting is read only. Used with the CLI.
    if (knownSetting == false)
    {
        const char *table[] = {
            "batteryLevelPercent",   "batteryVoltage", "batteryChargingPercentPerHour",
            "bluetoothId",           "deviceId",       "deviceName",
            "gnssModuleInfo",        "list",           "espFirmwareVersion",
            "espNewFirmwareVersion", "tiltState",      "loggingState",
            "profileNumber",         "tiltAngle",      "tiltCompensating",
        };
        const int tableEntries = sizeof(table) / sizeof(table[0]);

        // Compare the above table against this settingName
        if (commandCheckListForVariable(settingName, table, tableEntries))
            return (SETTING_KNOWN_READ_ONLY);
    }

    // Last catch
    if (knownSetting == false)
    {
        size_t length;
        char *name;
        char *suffix;

        // Allocate the buffers
        length = strlen(settingName) + 1;
        name = (char *)rtkMalloc(2 * length, "name & suffix buffers");
        if (name == nullptr)
            systemPrintf("ERROR: Failed allocation, Unknown '%s': %0.3lf\r\n", settingName, settingValue);
        else
        {
            int rtkIndex;

            suffix = &name[length];

            // Split the name
            commandSplitName(settingName, name, length, suffix, length);

            // Loop through the settings entries
            for (rtkIndex = 0; rtkIndex < numRtkSettingsEntries; rtkIndex++)
            {
                const char *command = rtkSettingsEntries[rtkIndex].name;

                // For speed, compare the first letter, then the whole string
                if ((command[0] == settingName[0]) && (strcmp(command, name) == 0))
                    break;
            }

            if (rtkIndex >= numRtkSettingsEntries)
                systemPrintf("updateSettingWithValue: Unknown '%s': %0.3lf\r\n", settingName, settingValue);

            // An array setting gets here only when the index in its name is out of range (commandSuffixIndex)
            else if (rtkSettingsEntries[rtkIndex].useSuffix)
                systemPrintf("updateSettingWithValue: Index out of range '%s'\r\n", settingName);

            // Web Config sends every field, including ones this platform doesn't use: accept them without
            // storing. The CLI reports them as unknown, as LIST doesn't show them, rather than answering OK
            // without making the change.
            else if (inCommands == false)
            {
                // Display the warning
                if (settings.debugWebServer == true)
                    systemPrintf("Warning: '%s' not stored: %0.3lf\r\n", settingName, settingValue);
                knownSetting = true;
            }
        }

        // Done with the buffer
        rtkFree(name, "name & suffix buffers");
    }

    // If we've received a setting update for a setting that is not valid to this platform,
    // allow it, but throw a warning.
    // This is often caused by the Web Config page reporting all cells including
    // those that are hidden because of platform limitations
    if (knownSetting == false && (i >= 0) && rtkSettingsEntries[i].inWebConfig && (settingAvailableOnPlatform(i) == false))
    {
        if (settings.debugWebServer == true)
            systemPrintf("Setting '%s' received but not supported on this platform\r\n", settingName);
    }

    if (knownSetting == true && settingIsString == true)
        return (SETTING_KNOWN_STRING);
    else if (knownSetting == true)
        return (SETTING_KNOWN);

    return (SETTING_UNKNOWN);
}

// Create a csv string with current settings
// The order of variables matches the order found in settings.h
// Single unambiguous platform/model code for the Web Config page, sent ahead of every
// other setting so the browser can show/hide platform-specific UI and pick the right
// defaults before the rest of the CSV arrives. Facet FP's sub-variant is derived from
// the detected GNSS receiver; ZED-F9P (legacy) is grouped in with ZED-X20P as "FPX".
const char *webConfigModelName()
{
    switch (productVariant)
    {
    case RTK_EVK:
        return "EVK";
    case RTK_FACET_MOSAIC:
        return "FacetX5";
    case RTK_TORCH:
        return "Torch";
    case RTK_POSTCARD:
        return "Postcard";
    case RTK_TORCH_X2:
        return "TX2";
    case RTK_FACET_FP:
        switch (settings.detectedGnssReceiver)
        {
        case GNSS_RECEIVER_MOSAIC_X5:
            return "FPM";
        case GNSS_RECEIVER_LG290P:
            return "FPL";
        case GNSS_RECEIVER_X20P:
        case GNSS_RECEIVER_F9P:
        default:
            return "FPX"; // ZED family (and not-yet-resolved), grouped together
        }
    default:
        return "Unknown";
    }
}

// webConfigKnownDefaultNames[] - generated by Firmware/Tools/generate_settings_defaults_js.py
// from settings.h alongside AP-Config/src/settingsDefaults.js. A setting only appears
// here when that same script could confidently resolve BOTH a single scalar CSV field
// name and a plain-value firmware default for it - i.e. exactly the settings the
// browser can correctly redisplay when the ESP32 omits them. That excludes settings
// whose default depends on runtime state (dynamicModel, enableExtCorrRadio - resolved
// per-GNSS-receiver by checkGNSSArrayDefaults()), array/suffix settings (constellation_*,
// WiFi networks, NTRIP casters, ...), and any setting whose CSV name doesn't textually
// match its C++ struct member (e.g. "antennaHeight" vs. settings.antennaHeight_mm).
// (webConfigOptimizedSettings.h is included from RTK_Everywhere.ino.)

// True if the browser already knows this setting's platform-effective default (via
// SETTINGS_DEFAULTS in settingsDefaults.js), and so createSettingsString() is free to
// omit it from the CSV when the live value matches that default.
bool settingHasKnownWebConfigDefault(int i)
{
    // All 4 receivers' constellation rows share the name "constellation_", so a plain
    // name lookup can't tell them apart - distinguish by type instead. LG290P/UM980/
    // Mosaic always default to "all enabled" (checkGNSSArrayDefaults() in
    // menuSupport.ino unconditionally resets them), so the browser's generated default
    // (settingsDefaults.js) is always correct for those. ZED constellations also default to
    // "all enabled", but some are only offered on certain firmware versions
    // (constellationSupported() in GNSS_ZED.ino), so the whole row can't be skipped.
    // zedCreateString() skips the always-supported ones individually instead.
    RTK_Settings_Types type = rtkSettingsEntries[i].type;
    if (type == tLgConst || type == tUmConst || type == tMosaicConst)
        return true;
    if (type == tUbxConst)
        return false;

    const char *name = rtkSettingsEntries[i].name;
    for (int x = 0; x < webConfigKnownDefaultNamesCount; x++)
    {
        if (strcmp(name, webConfigKnownDefaultNames[x]) == 0)
            return true;
    }
    return false;
}

// True if the byte range at `liveElem` differs from the same offset within
// `defaultSettings`. Used for PER-ELEMENT skipping inside array/suffix settings
// (WiFi networks, NTRIP servers, ESP-NOW peers) so that unused/default slots (e.g.
// WiFi network 2 of 4, still blank) can be omitted individually, rather than only
// when EVERY slot in the array matches default. Only called when the caller has
// already confirmed the row is in the settingHasKnownWebConfigDefault() allowlist -
// falls back to "changed" (always send) if that's not the case, or if the element
// falls outside the settings struct, so this can only ever make the CSV send MORE.
bool webConfigElementChanged(const Settings *defaultSettings, const void *liveElem, size_t elemSize)
{
    if (defaultSettings == nullptr)
        return true;

    ptrdiff_t offset = (const uint8_t *)liveElem - (const uint8_t *)&settings;
    if (offset < 0 || (size_t)offset + elemSize > sizeof(settings))
        return true;

    const uint8_t *defaultElem = (const uint8_t *)defaultSettings + offset;
    return memcmp(liveElem, defaultElem, elemSize) != 0;
}

void createSettingsString(char *newSettings)
{
    char tagText[80];
    char nameText[64];
    RTK_Settings_Types type;

    newSettings[0] = '\0'; // Erase current settings string

    // Keep the large default settings snapshot off the task stack. May be nullptr if
    // allocation fails; the loop below falls back to sending everything in that case.
    Settings *defaultSettings = allocateEffectiveDefaultSettings("Web Config default settings");

    stringRecord(newSettings, "platformModel", (char *)webConfigModelName());

    stringRecord(newSettings, "productBrand", (char *)getBrandAttributeFromProductVariant(productVariant)->name);

    // System Info
    char apPlatformPrefix[80];
    strncpy(apPlatformPrefix, platformPrefix, sizeof(apPlatformPrefix));
    stringRecord(newSettings, "platformPrefix", apPlatformPrefix);

    if (productVariant == RTK_FACET_FP)
    {
        for (int index = 0; index < GNSS_SUPPORT_ROUTINES_ENTRIES; index++)
        {
            if (gnssSupportRoutines[index]._receiver == settings.detectedGnssReceiver)
            {
                stringRecord(newSettings, "facetFPGNSS", (char *)gnssSupportRoutines[index].name);
                break;
            }
        }
    }

    stringRecord(newSettings, "espFirmwareVersion", (char *)printEspFirmwareVersion());
    stringRecord(newSettings, "gnssFirmwareVersion", (char *)printGnssFirmwareInfo());
    stringRecord(newSettings, "gnssFirmwareVersionInt", gnssFirmwareVersionInt);
    if (variantHousingProperties->tiltPossible == true)
        stringRecord(newSettings, "imuFirmwareVersionStr",
                     (char *)(strlen(imuFirmwareVersionStr) > 0 ? imuFirmwareVersionStr : "Not detected"));
    // Report LoRa even when the radio is offline so the user can still see it and update its firmware
    if (strlen(loraFirmwareVersionStr) > 3)
        stringRecord(newSettings, "loraFirmwareVersionStr", (char *)loraFirmwareVersionStr);
    else if (present.radio_lora == true)
        stringRecord(newSettings, "loraFirmwareVersionStr", (char *)"Unknown");

    // Pass extra setting so that web config can show/hide the tilt settings. Show them only when a tilt
    // sensor was found: all FP platforms transmit enableTiltCompensation, with or without the sensor.
    if ((variantHousingProperties->tiltPossible == true) && (present.imu_im19 == true))
        stringRecord(newSettings, "hasTilt", "1");

    // A tilt sensor is online: with tilt compensation enabled the measurement rate must stay at 5Hz or faster
    if (present.imu_im19 == true)
        stringRecord(newSettings, "tiltOnline", "1");

    // Web Config shows the TCP server TLS check box only when TLS can run
    if (online.psram == true)
    {
        stringRecord(newSettings, "hasPsram", "1");
#ifdef COMPILE_TCP_SERVER
        // Pairing is done from the CLI or the serial menu, where the token is shown once
        stringRecord(newSettings, "tcpServerPaired",
                     tcpServerTlsPaired() ? "Client token: paired" : "Client token: not paired - TLS clients are refused");
#endif // COMPILE_TCP_SERVER
    }

    char apDeviceBTID[30];
    snprintf(apDeviceBTID, sizeof(apDeviceBTID), "Device Bluetooth ID: %s", serialNumber);
    stringRecord(newSettings, "deviceBTID", apDeviceBTID);

    for (int i = 0; i < numRtkSettingsEntries; i++)
    {
        if (rtkSettingsEntries[i].inWebConfig && (settingAvailableOnPlatform(i) == true))
        {
            // Whether the browser already knows this setting's platform-effective
            // default (see settingsDefaults.js) and so can correctly redisplay it if
            // omitted - reused below both for the whole-row skip and, for array/suffix
            // settings, the per-element skip inside the switch.
            bool rowDefaultKnown = (defaultSettings != nullptr && settingHasKnownWebConfigDefault(i));

            // Skip settings that are unchanged from their platform-effective default -
            // there's no need to spend bytes sending it.
            if (rowDefaultKnown)
            {
                size_t settingSize = commandSettingSize(rtkSettingsEntries[i]);
                if (rtkSettingsEntries[i].var != nullptr && settingSize != 0)
                {
                    ptrdiff_t offset = (uint8_t *)rtkSettingsEntries[i].var - (uint8_t *)&settings;
                    if (offset >= 0 && (size_t)offset + settingSize <= sizeof(settings))
                    {
                        const uint8_t *defaultValue = (const uint8_t *)defaultSettings + offset;
                        if (memcmp(rtkSettingsEntries[i].var, defaultValue, settingSize) == 0)
                            continue; // Unchanged from default; omit from Web Config CSV
                    }
                }
            }

            // Handle GNSS specific types
            type = rtkSettingsEntries[i].type;
            if (gnssCreateString(type, i, newSettings))
                continue;

            // Handle the generic types
            switch (type)
            {
            default:
                break;
            case _bool: {
                bool *ptr = (bool *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, *ptr);
            }
            break;
            case _int: {
                int *ptr = (int *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, *ptr);
            }
            break;
            case _float: {
                float *ptr = (float *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (double)*ptr, rtkSettingsEntries[i].qualifier);
            }
            break;
            case _double: {
                double *ptr = (double *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, *ptr, rtkSettingsEntries[i].qualifier);
            }
            break;
            case _uint8_t: {
                uint8_t *ptr = (uint8_t *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (int)*ptr);
            }
            break;
            case _uint16_t: {
                uint16_t *ptr = (uint16_t *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (int)*ptr);
            }
            break;
            case _uint32_t: {
                uint32_t *ptr = (uint32_t *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, *ptr);
            }
            break;
            case _uint64_t: {
                uint64_t *ptr = (uint64_t *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, *ptr);
            }
            break;
            case _int8_t: {
                int8_t *ptr = (int8_t *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (int)*ptr);
            }
            break;
            case _int16_t: {
                int16_t *ptr = (int16_t *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (int)*ptr);
            }
            break;
            case tMuxConn: {
                muxConnectionType_e *ptr = (muxConnectionType_e *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (int)*ptr);
            }
            break;
            case tSysState: {
                SystemState *ptr = (SystemState *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (int)*ptr);
            }
            break;
            case tPulseEdg: {
                pulseEdgeType_e *ptr = (pulseEdgeType_e *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (int)*ptr);
            }
            break;
            case tBtRadio: {
                BluetoothRadioType_e *ptr = (BluetoothRadioType_e *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (int)*ptr);
            }
            break;
            case tPerDisp: {
                PeriodicDisplay_t *ptr = (PeriodicDisplay_t *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, *ptr);
            }
            break;
            case tCoordInp: {
                CoordinateInputType *ptr = (CoordinateInputType *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (int)*ptr);
            }
            break;
            case tCharArry: {
                char *ptr = (char *)rtkSettingsEntries[i].var;
                if (commandIsSecretSetting(rtkSettingsEntries[i].name))
                    stringRecord(newSettings, rtkSettingsEntries[i].name, (char *)secretMask(ptr));
                else
                    stringRecord(newSettings, rtkSettingsEntries[i].name, ptr);
            }
            break;
            case _IPString: {
                IPAddress *ptr = (IPAddress *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (char *)ptr->toString().c_str());
            }
            break;

            case tCmnCnst:
                break; // Nothing to do here. Let each GNSS add its settings
            case tCmnRtNm:
                break; // Nothing to do here. Let each GNSS add its settings
            case tCnRtRtB:
                break; // Nothing to do here. Let each GNSS add its settings
            case tCnRtRtR:
                break; // Nothing to do here. Let each GNSS add its settings
            case tEspNowPr: {
                // Record ESP-NOW peer MAC addresses
                for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
                {
                    if (rowDefaultKnown &&
                        !webConfigElementChanged(defaultSettings, settings.espnowPeers[x], sizeof(settings.espnowPeers[x])))
                        continue; // This peer slot is still at default (unpaired); omit it individually

                    char tempString[50]; // espnowPeers_1=B4:C1:33:42:DE:01,
                    snprintf(tempString, sizeof(tempString), "%s%d,%02X:%02X:%02X:%02X:%02X:%02X,",
                             rtkSettingsEntries[i].name, x, settings.espnowPeers[x][0], settings.espnowPeers[x][1],
                             settings.espnowPeers[x][2], settings.espnowPeers[x][3], settings.espnowPeers[x][4],
                             settings.espnowPeers[x][5]);
                    stringRecord(newSettings, tempString);
                }
            }
            break;
            case tWiFiNet: {
                // Record WiFi credential table
                for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
                {
                    if (rowDefaultKnown &&
                        !webConfigElementChanged(defaultSettings, &settings.wifiNetworks[x], sizeof(settings.wifiNetworks[x])))
                        continue; // This network slot is still at default (blank); omit it individually

                    char tempString[100]; // wifiNetwork_0Password=parachutes

                    snprintf(tempString, sizeof(tempString), "%s%dSSID,%s,", rtkSettingsEntries[i].name, x,
                             settings.wifiNetworks[x].ssid);
                    stringRecord(newSettings, tempString);
                    snprintf(tempString, sizeof(tempString), "%s%dPassword,%s,", rtkSettingsEntries[i].name, x,
                             secretMask(settings.wifiNetworks[x].password));
                    stringRecord(newSettings, tempString);
                }
            }
            break;
            case tNSCEn: {
                for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
                {
                    if (rowDefaultKnown && !webConfigElementChanged(defaultSettings, &settings.ntripServer_CasterEnabled[x],
                                                                     sizeof(settings.ntripServer_CasterEnabled[x])))
                        continue;

                    char tempString[50];
                    snprintf(tempString, sizeof(tempString), "%s%d,%s,", rtkSettingsEntries[i].name, x,
                             settings.ntripServer_CasterEnabled[x] ? "true" : "false");
                    stringRecord(newSettings, tempString);
                }
            }
            break;
            case tNSCHost: {
                for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
                {
                    if (rowDefaultKnown && !webConfigElementChanged(defaultSettings, &settings.ntripServer_CasterHost[x],
                                                                     sizeof(settings.ntripServer_CasterHost[x])))
                        continue;

                    char tempString[50];
                    snprintf(tempString, sizeof(tempString), "%s%d,%s,", rtkSettingsEntries[i].name, x,
                             &settings.ntripServer_CasterHost[x][0]);
                    stringRecord(newSettings, tempString);
                }
            }
            break;
            case tNSCPort: {
                for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
                {
                    if (rowDefaultKnown && !webConfigElementChanged(defaultSettings, &settings.ntripServer_CasterPort[x],
                                                                     sizeof(settings.ntripServer_CasterPort[x])))
                        continue;

                    char tempString[50];
                    snprintf(tempString, sizeof(tempString), "%s%d,%d,", rtkSettingsEntries[i].name, x,
                             settings.ntripServer_CasterPort[x]);
                    stringRecord(newSettings, tempString);
                }
            }
            break;
            case tNSCUser: {
                for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
                {
                    if (rowDefaultKnown && !webConfigElementChanged(defaultSettings, &settings.ntripServer_CasterUser[x],
                                                                     sizeof(settings.ntripServer_CasterUser[x])))
                        continue;

                    char tempString[50];
                    snprintf(tempString, sizeof(tempString), "%s%d,%s,", rtkSettingsEntries[i].name, x,
                             &settings.ntripServer_CasterUser[x][0]);
                    stringRecord(newSettings, tempString);
                }
            }
            break;
            case tNSCUsrPw: {
                for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
                {
                    if (rowDefaultKnown && !webConfigElementChanged(defaultSettings, &settings.ntripServer_CasterUserPW[x],
                                                                     sizeof(settings.ntripServer_CasterUserPW[x])))
                        continue;

                    char tempString[50];
                    snprintf(tempString, sizeof(tempString), "%s%d,%s,", rtkSettingsEntries[i].name, x,
                             secretMask(&settings.ntripServer_CasterUserPW[x][0]));
                    stringRecord(newSettings, tempString);
                }
            }
            break;
            case tNSMtPt: {
                for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
                {
                    if (rowDefaultKnown && !webConfigElementChanged(defaultSettings, &settings.ntripServer_MountPoint[x],
                                                                     sizeof(settings.ntripServer_MountPoint[x])))
                        continue;

                    char tempString[50];
                    snprintf(tempString, sizeof(tempString), "%s%d,%s,", rtkSettingsEntries[i].name, x,
                             &settings.ntripServer_MountPoint[x][0]);
                    stringRecord(newSettings, tempString);
                }
            }
            break;
            case tNSMtPtPw: {
                for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
                {
                    if (rowDefaultKnown && !webConfigElementChanged(defaultSettings, &settings.ntripServer_MountPointPW[x],
                                                                     sizeof(settings.ntripServer_MountPointPW[x])))
                        continue;

                    char tempString[50];
                    snprintf(tempString, sizeof(tempString), "%s%d,%s,", rtkSettingsEntries[i].name, x,
                             secretMask(&settings.ntripServer_MountPointPW[x][0]));
                    stringRecord(newSettings, tempString);
                }
            }
            break;
            case tCorrSPri: {
                // Record corrections priorities
                for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
                {
                    char tempString[80]; // correctionsPriority.External Radio=99
                    snprintf(tempString, sizeof(tempString), "%s%s,%0d,", rtkSettingsEntries[i].name,
                             correctionGetName(x), settings.correctionsSourcesPriority[x]);
                    stringRecord(newSettings, tempString);
                }
            }
            break;
            case tGnssReceiver: {
                gnssReceiverType_e *ptr = (gnssReceiverType_e *)rtkSettingsEntries[i].var;
                stringRecord(newSettings, rtkSettingsEntries[i].name, (int)*ptr);
            }
            break;
            }
        }
    }

    // baseTypeSurveyIn/Fixed and fixedBaseCoordinateTypeECEF/Geo are radio-button-
    // friendly booleans derived from fixedBase/fixedBaseCoordinateType (both
    // inWebConfig=0, so they're never sent by the generic loop above). Skipped when
    // unchanged from default for the same reason as everywhere else - the browser
    // already knows the default (see the "fixedBase"/"fixedBaseCoordinateType"
    // handling in generate_settings_defaults_js.py / settingsDefaults.js).
    if (defaultSettings == nullptr || settings.fixedBase != defaultSettings->fixedBase)
    {
        stringRecord(newSettings, "baseTypeSurveyIn", !settings.fixedBase);
        stringRecord(newSettings, "baseTypeFixed", settings.fixedBase);
    }

    if (defaultSettings == nullptr || settings.fixedBaseCoordinateType != defaultSettings->fixedBaseCoordinateType)
    {
        if (settings.fixedBaseCoordinateType == COORD_TYPE_ECEF)
        {
            stringRecord(newSettings, "fixedBaseCoordinateTypeECEF", true);
            stringRecord(newSettings, "fixedBaseCoordinateTypeGeo", false);
        }
        else
        {
            stringRecord(newSettings, "fixedBaseCoordinateTypeECEF", false);
            stringRecord(newSettings, "fixedBaseCoordinateTypeGeo", true);
        }
    }

    stringRecord(newSettings, "measurementRateHz", 1.0 / gnss->getRateS(), 2); // 2 = decimals to print

    // System state at power on. Convert various system states to either Rover, Base, NTP, or BaseCast.
    int lastState; // 0 = Rover, 1 = Base, 2 = NTP, 3 = BaseCast
    if (present.ethernet_ws5500 == true)
    {
        lastState = 1; // Default Base
        if (settings.baseCasterOverride)
            lastState = 3;
        else if (settings.lastState >= STATE_ROVER_NOT_STARTED && settings.lastState <= STATE_ROVER_RTK_FIX)
            lastState = 0;
        else if (settings.lastState >= STATE_NTPSERVER_NOT_STARTED && settings.lastState <= STATE_NTPSERVER_SYNC)
            lastState = 2;
    }
    else
    {
        lastState = 0; // Default Rover
        if (settings.baseCasterOverride)
            lastState = 3;
        else if (settings.lastState >= STATE_BASE_NOT_STARTED && settings.lastState <= STATE_BASE_FIXED_TRANSMITTING)
            lastState = 1;
    }
    stringRecord(newSettings, "lastState", lastState);

    stringRecord(newSettings, "profileNumber", profileNumber);
    for (int index = 0; index < MAX_PROFILE_COUNT; index++)
    {
        // Unused profile slots (empty name) are omitted - the Web Config page already
        // pre-fills each profile label with its default "N: " text (see
        // initializeArrays() in main.js), so there's nothing useful to send for a slot
        // nobody has named yet.
        if (strlen(profileNames[index]) == 0)
            continue;

        snprintf(tagText, sizeof(tagText), "profile%dName", index);
        snprintf(nameText, sizeof(nameText), "%d: %s", index + 1, profileNames[index]);
        stringRecord(newSettings, tagText, nameText);
    }

    // profileName is already loaded into the setting string but it contains the name of the currently *running*
    // profile, not the name of the selected profile (users may switch profile numbers during Web Config). Add
    // profileNameSelected entry with the name of the selected profile so that Web Config can display it.
    stringRecord(newSettings, "profileNameSelected", profileNames[profileNumber]);

    // Drop downs on the AP config page expect a "1"/"0" value, whereas bools get
    // stringRecord'd as true/false in the generic loop above - so these are resent
    // here in the format the dropdown actually needs. Skipped when unchanged from
    // default for the same reason (and using the same default snapshot) as the
    // generic loop: the browser already knows the "1"/"0" default for these three via
    // SPECIAL_DOM_MAPPING in generate_settings_defaults_js.py / settingsDefaults.js.
    if (defaultSettings == nullptr || settings.wifiConfigOverAP != defaultSettings->wifiConfigOverAP)
        stringRecord(newSettings, "wifiConfigOverAP", settings.wifiConfigOverAP ? 1 : 0); // 1 = AP mode, 0 = WiFi

    if (defaultSettings == nullptr || settings.tcpOverWiFiStation != defaultSettings->tcpOverWiFiStation)
        stringRecord(newSettings, "tcpOverWiFiStation", settings.tcpOverWiFiStation ? 1 : 0); // 1 = WiFi mode, 0 = AP

    if (defaultSettings == nullptr || settings.udpOverWiFiStation != defaultSettings->udpOverWiFiStation)
        stringRecord(newSettings, "udpOverWiFiStation", settings.udpOverWiFiStation ? 1 : 0); // 1 = WiFi mode, 0 = AP

    // Single variables needed on Config page
    stringRecord(newSettings, "minCN0", settings.minCN0);

    if (present.microSd)
    {
        stringRecord(newSettings, "sdMounted", online.microSD);

        if (online.microSD)
        {
            // Add SD Characteristics
            char sdCardSizeChar[20];
            String cardSize;
            char sdFreeSpaceChar[20];
            String freeSpace;
            if (present.microSd)
            {
                stringHumanReadableSize(cardSize, sdCardSize);
                cardSize.toCharArray(sdCardSizeChar, sizeof(sdCardSizeChar));
                stringHumanReadableSize(freeSpace, sdFreeSpace);
                freeSpace.toCharArray(sdFreeSpaceChar, sizeof(sdFreeSpaceChar));
            }
            else if (present.mosaicMicroSd)
            {
                stringHumanReadableSize(cardSize, mosaicSdCardSize);
                cardSize.toCharArray(sdCardSizeChar, sizeof(sdCardSizeChar));
                stringHumanReadableSize(freeSpace, mosaicSdFreeSpace);
                freeSpace.toCharArray(sdFreeSpaceChar, sizeof(sdFreeSpaceChar));
            }

            stringRecord(newSettings, "sdFreeSpace", sdFreeSpaceChar);
            stringRecord(newSettings, "sdSize", sdCardSizeChar);
        }
    }

    // Add Device ID used for corrections
    // stringRecord(newSettings, "hardwareID", (char *)printDeviceId());

    // Add Days Remaining for these keys
    // char apDaysRemaining[20];
    // if (strlen(settings.pointPerfectCurrentKey) > 0)
    // {
    //     int daysRemaining = daysFromEpoch(settings.pointPerfectNextKeyStart + settings.pointPerfectNextKeyDuration +
    //     1); snprintf(apDaysRemaining, sizeof(apDaysRemaining), "%d", daysRemaining);
    // }
    // else
    //     snprintf(apDaysRemaining, sizeof(apDaysRemaining), "No Keys");
    // stringRecord(newSettings, "daysRemaining", apDaysRemaining);

    // Current coordinates come from HPPOSLLH call back
    stringRecord(newSettings, "geodeticLat", gnss->getLatitude(), haeNumberOfDecimals);
    stringRecord(newSettings, "geodeticLon", gnss->getLongitude(), haeNumberOfDecimals);
    stringRecord(newSettings, "geodeticAlt", gnss->getAltitude(), 3);

    double ecefX = 0;
    double ecefY = 0;
    double ecefZ = 0;

    geodeticToEcef(gnss->getLatitude(), gnss->getLongitude(), gnss->getAltitude(), &ecefX, &ecefY, &ecefZ);

    stringRecord(newSettings, "ecefX", ecefX, 3);
    stringRecord(newSettings, "ecefY", ecefY, 3);
    stringRecord(newSettings, "ecefZ", ecefZ, 3);

    // Current solution, shown with Base Assist
    stringRecord(newSettings, "gnssSolution", gnssSolutionName());
    stringRecord(newSettings, "gnssHorizontalAccuracy", (double)gnss->getHorizontalAccuracy(), 3);

    // Radio / ESP-NOW settings
    char radioMAC[18]; // Send radio MAC
    snprintf(radioMAC, sizeof(radioMAC), "%02X:%02X:%02X:%02X:%02X:%02X", wifiMACAddress[0], wifiMACAddress[1],
             wifiMACAddress[2], wifiMACAddress[3], wifiMACAddress[4], wifiMACAddress[5]);
    stringRecord(newSettings, "radioMAC", radioMAC);

    stringRecord(newSettings, "logFileName", logFileName);

    // Add battery level and icon file name
    if (online.batteryFuelGauge == false) // Product has no battery
    {
        stringRecord(newSettings, "batteryIconFileName", (char *)"src/BatteryBlank.png");
        stringRecord(newSettings, "batteryPercent", (char *)" ");
    }
    else
    {
        // Determine battery icon
        int iconLevel = 0;
        if (batteryLevelPercent < 25)
            iconLevel = 0;
        else if (batteryLevelPercent < 50)
            iconLevel = 1;
        else if (batteryLevelPercent < 75)
            iconLevel = 2;
        else // batt level > 75
            iconLevel = 3;

        char batteryIconFileName[sizeof("src/Battery2_Charging.png__")]; // sizeof() includes 1 for \0 termination

        if (isCharging())
            snprintf(batteryIconFileName, sizeof(batteryIconFileName), "src/Battery%d_Charging.png", iconLevel);
        else
            snprintf(batteryIconFileName, sizeof(batteryIconFileName), "src/Battery%d.png", iconLevel);

        stringRecord(newSettings, "batteryIconFileName", batteryIconFileName);

        // Determine battery percent
        char batteryPercent[15];
        int tempLevel = batteryLevelPercent;
        if (tempLevel > 100)
            tempLevel = 100;

        if (isCharging())
            snprintf(batteryPercent, sizeof(batteryPercent), "+%d%%", tempLevel);
        else
            snprintf(batteryPercent, sizeof(batteryPercent), "%d%%", tempLevel);
        stringRecord(newSettings, "batteryPercent", batteryPercent);
    }

    // Add ECEF station data to the end of settings
    for (int index = 0; index < COMMON_COORDINATES_MAX_STATIONS; index++) // Arbitrary 50 station limit
    {
        // stationInfo example: LocationA,-1280206.568,-4716804.403,4086665.484
        char stationInfo[100];

        // Try SD, then LFS
        if (getFileLineSD(stationCoordinateECEFFileName, index, stationInfo, sizeof(stationInfo)) ==
            true) // fileName, lineNumber, array, arraySize
        {
            trim(stationInfo); // Remove trailing whitespace

            if (settings.debugWebServer == true)
                systemPrintf("ECEF SD station %d - found: %s\r\n", index, stationInfo);

            replaceCharacter(stationInfo, ',', ' '); // Change all , to ' ' for easier parsing on the JS side
            snprintf(tagText, sizeof(tagText), "stationECEF%d", index);
            stringRecord(newSettings, tagText, stationInfo);
        }
        else if (getFileLineLFS(stationCoordinateECEFFileName, index, stationInfo, sizeof(stationInfo)) ==
                 true) // fileName, lineNumber, array, arraySize
        {
            trim(stationInfo); // Remove trailing whitespace

            if (settings.debugWebServer == true)
                systemPrintf("ECEF LFS station %d - found: %s\r\n", index, stationInfo);

            replaceCharacter(stationInfo, ',', ' '); // Change all , to ' ' for easier parsing on the JS side
            snprintf(tagText, sizeof(tagText), "stationECEF%d", index);
            stringRecord(newSettings, tagText, stationInfo);
        }
        else
        {
            // We could not find this line
            break;
        }
    }

    // Add Geodetic station data to the end of settings
    for (int index = 0; index < COMMON_COORDINATES_MAX_STATIONS; index++) // Arbitrary 50 station limit
    {
        // stationInfo example: LocationA,40.09029479,-105.18505761,1560.089
        char stationInfo[100];

        // Try SD, then LFS
        if (getFileLineSD(stationCoordinateGeodeticFileName, index, stationInfo, sizeof(stationInfo)) ==
            true) // fileName, lineNumber, array, arraySize
        {
            trim(stationInfo); // Remove trailing whitespace

            if (settings.debugWebServer == true)
                systemPrintf("Geo SD station %d - found: %s\r\n", index, stationInfo);

            replaceCharacter(stationInfo, ',', ' '); // Change all , to ' ' for easier parsing on the JS side
            snprintf(tagText, sizeof(tagText), "stationGeodetic%d", index);
            stringRecord(newSettings, tagText, stationInfo);
        }
        else if (getFileLineLFS(stationCoordinateGeodeticFileName, index, stationInfo, sizeof(stationInfo)) ==
                 true) // fileName, lineNumber, array, arraySize
        {
            trim(stationInfo); // Remove trailing whitespace

            if (settings.debugWebServer == true)
                systemPrintf("Geo LFS station %d - found: %s\r\n", index, stationInfo);

            replaceCharacter(stationInfo, ',', ' '); // Change all , to ' ' for easier parsing on the JS side
            snprintf(tagText, sizeof(tagText), "stationGeodetic%d", index);
            stringRecord(newSettings, tagText, stationInfo);
        }
        else
        {
            // We could not find this line
            break;
        }
    }

    stringRecord(newSettings, "lastSetting",
                 "1"); // Add a lastSetting entry so that the Web Config page knows when we are doing a full page update

    strcat(newSettings, "\0");
    systemPrintf("newSettings len: %d\r\n", strlen(newSettings));

    // systemPrintf("newSettings: %s\r\n", newSettings); // newSettings is >10k. Sending to systemPrint causes stack
    // overflow
    for (int x = 0; x < strlen(newSettings); x++) // Print manually
        systemWrite(newSettings[x]);

    systemPrintln();

    if (defaultSettings != nullptr)
        rtkFree(defaultSettings, "Web Config default settings");
}

// Add record with int
void stringRecord(char *csvList, const char *id, int settingValue)
{
    char record[100];
    snprintf(record, sizeof(record), "%s,%d,", id, settingValue);
    strcat(csvList, record);
}

// Add record with uint32_t
void stringRecord(char *csvList, const char *id, uint32_t settingValue)
{
    char record[100];
    snprintf(record, sizeof(record), "%s,%lu,", id, settingValue);
    strcat(csvList, record);
}

// Add record with double
void stringRecord(char *csvList, const char *id, double settingValue, int decimalPlaces)
{
    char format[10];
    snprintf(format, sizeof(format), "%%0.%dlf", decimalPlaces); // Create '%0.09lf'

    char formattedValue[20];
    snprintf(formattedValue, sizeof(formattedValue), format, settingValue);

    char record[100];
    snprintf(record, sizeof(record), "%s,%s,", id, formattedValue);
    strcat(csvList, record);
}

// Add record with bool
void stringRecord(char *csvList, const char *id, bool settingValue)
{
    char temp[10];
    if (settingValue == true)
        strcpy(temp, "true");
    else
        strcpy(temp, "false");

    char record[100];
    snprintf(record, sizeof(record), "%s,%s,", id, temp);
    strcat(csvList, record);
}

// Add string. Provide your own commas!
void stringRecord(char *csvList, const char *id)
{
    strcat(csvList, id);
}

// Add record with string
void stringRecord(char *csvList, const char *id, const char *settingValue)
{
    char record[100];
    snprintf(record, sizeof(record), "%s,%s,", id, settingValue);
    strcat(csvList, record);
}

// Add record with uint64_t
void stringRecord(char *csvList, const char *id, uint64_t settingValue)
{
    char record[100];
    snprintf(record, sizeof(record), "%s,%lld,", id, settingValue);
    strcat(csvList, record);
}

// Add record with int
void stringRecordN(char *csvList, const char *id, int n, int settingValue)
{
    char record[100];
    snprintf(record, sizeof(record), "%s_%d,%d,", id, n, settingValue);
    strcat(csvList, record);
}

// Add record with string
void stringRecordN(char *csvList, const char *id, int n, char *settingValue)
{
    char record[100];
    snprintf(record, sizeof(record), "%s_%d,%s,", id, n, settingValue);
    strcat(csvList, record);
}

void writeToString(char *settingValueStr, bool value)
{
    sprintf(settingValueStr, "%s", value ? "true" : "false");
}

void writeToString(char *settingValueStr, int value)
{
    sprintf(settingValueStr, "%d", value);
}
void writeToString(char *settingValueStr, uint64_t value)
{
    sprintf(settingValueStr, "%" PRIu64, value);
}

void writeToString(char *settingValueStr, uint32_t value)
{
    sprintf(settingValueStr, "%" PRIu32, value);
}

void writeToString(char *settingValueStr, double value)
{
    sprintf(settingValueStr, "%f", value);
}
void writeToString(char *settingValueStr, double value, int decimalPoints)
{
    sprintf(settingValueStr, "%0.*f", decimalPoints, value);
}

void writeToString(char *settingValueStr, char *value)
{
    strcpy(settingValueStr, value);
}

// Lookup table for a settingName
// Given a settingName, create a string with setting value
// Used in conjunction with the command line interface
// The order of variables matches the order found in settings.h
// $SPGET,[setting name]*FF<CR><LF>
// Ex: $SPGET,batteryLevelPercent*19
SettingValueResponse getSettingValue(bool inCommands, const char *settingName, char *settingValueStr)
{
    int i;
    int qualifier;
    char suffix[51];
    char truncatedName[51];
    RTK_Settings_Types type;
    void *var;

    bool knownSetting = false;
    bool settingIsString = false; // Goes true when setting needs to be surrounded by quotes during command
                                  // response. Generally char arrays but some others.

    // Known settings that have no value to report return an empty string, never the buffer's old contents
    settingValueStr[0] = '\0';

    // Loop through the valid command entries - but skip the priority settings and use the GNSS-specific types
    i = commandLookupSettingNameAfterPriority(inCommands, settingName, truncatedName, sizeof(truncatedName), suffix,
                                              sizeof(suffix));

    // Determine if settingName is in the command table
    if (i >= 0)
    {
        qualifier = rtkSettingsEntries[i].qualifier;
        type = rtkSettingsEntries[i].type;
        var = rtkSettingsEntries[i].var;

        // Handle GNSS specific types
        if (gnssGetSettingValue(type, suffix, i, qualifier, settingValueStr))
            knownSetting = true;
        else
        {
            // Handle generic types
            switch (type)
            {
            default:
                break;
            case _bool: {
                bool *ptr = (bool *)var;
                writeToString(settingValueStr, *ptr);
                knownSetting = true;
            }
            break;
            case _int: {
                int *ptr = (int *)var;
                writeToString(settingValueStr, *ptr);
                knownSetting = true;
            }
            break;
            case _float: {
                float *ptr = (float *)var;
                writeToString(settingValueStr, (double)*ptr, qualifier);
                knownSetting = true;
            }
            break;
            case _double: {
                double *ptr = (double *)var;
                writeToString(settingValueStr, *ptr, qualifier);
                knownSetting = true;
            }
            break;
            case _uint8_t: {
                uint8_t *ptr = (uint8_t *)var;
                writeToString(settingValueStr, (int)*ptr);
                knownSetting = true;
            }
            break;
            case _uint16_t: {
                uint16_t *ptr = (uint16_t *)var;
                writeToString(settingValueStr, (int)*ptr);
                knownSetting = true;
            }
            break;
            case _uint32_t: {
                uint32_t *ptr = (uint32_t *)var;
                writeToString(settingValueStr, *ptr);
                knownSetting = true;
            }
            break;
            case _uint64_t: {
                uint64_t *ptr = (uint64_t *)var;
                writeToString(settingValueStr, *ptr);
                knownSetting = true;
            }
            break;
            case _int8_t: {
                int8_t *ptr = (int8_t *)var;
                writeToString(settingValueStr, (int)*ptr);
                knownSetting = true;
            }
            break;
            case _int16_t: {
                int16_t *ptr = (int16_t *)var;
                writeToString(settingValueStr, (int)*ptr);
                knownSetting = true;
            }
            break;
            case tMuxConn: {
                muxConnectionType_e *ptr = (muxConnectionType_e *)var;
                writeToString(settingValueStr, (int)*ptr);
                knownSetting = true;
            }
            break;
            case tSysState: {
                SystemState *ptr = (SystemState *)var;
                writeToString(settingValueStr, (int)*ptr);
                knownSetting = true;
            }
            break;
            case tPulseEdg: {
                pulseEdgeType_e *ptr = (pulseEdgeType_e *)var;
                writeToString(settingValueStr, (int)*ptr);
                knownSetting = true;
            }
            break;
            case tBtRadio: {
                BluetoothRadioType_e *ptr = (BluetoothRadioType_e *)var;
                writeToString(settingValueStr, (int)*ptr);
                knownSetting = true;
            }
            break;
            case tPerDisp: {
                PeriodicDisplay_t *ptr = (PeriodicDisplay_t *)var;
                writeToString(settingValueStr, *ptr);
                knownSetting = true;
            }
            break;
            case tCoordInp: {
                CoordinateInputType *ptr = (CoordinateInputType *)var;
                writeToString(settingValueStr, (int)*ptr);
                knownSetting = true;
            }
            break;
            case tCharArry: {
                char *ptr = (char *)var;
                writeToString(settingValueStr, ptr);
                knownSetting = true;
                settingIsString = true;
            }
            break;
            case _IPString: {
                IPAddress *ptr = (IPAddress *)var;
                writeToString(settingValueStr, (char *)ptr->toString().c_str());
                knownSetting = true;
                settingIsString = true;
            }
            break;

            case tCmnCnst:
                break; // Nothing to do here. Let each GNSS add its settings
            case tCmnRtNm:
                break; // Nothing to do here. Let each GNSS add its settings
            case tCnRtRtB:
                break; // Nothing to do here. Let each GNSS add its settings
            case tCnRtRtR:
                break; // Nothing to do here. Let each GNSS add its settings

            case tEspNowPr: {
                int suffixNum;
                if (commandSuffixIndex(suffix, "%d", qualifier, &suffixNum))
                {
                    char peer[18];
                    snprintf(peer, sizeof(peer), "%02X:%02X:%02X:%02X:%02X:%02X", settings.espnowPeers[suffixNum][0],
                             settings.espnowPeers[suffixNum][1], settings.espnowPeers[suffixNum][2],
                             settings.espnowPeers[suffixNum][3], settings.espnowPeers[suffixNum][4],
                             settings.espnowPeers[suffixNum][5]);
                    writeToString(settingValueStr, peer);
                    knownSetting = true;
                    settingIsString = true;
                }
            }
            break;
            case tWiFiNet: {
                int network;

                if (strstr(suffix, "SSID") != nullptr)
                {
                    if (commandSuffixIndex(suffix, "%dSSID", qualifier, &network))
                    {
                        writeToString(settingValueStr, settings.wifiNetworks[network].ssid);
                        knownSetting = true;
                        settingIsString = true;
                    }
                }
                else if (strstr(suffix, "Password") != nullptr)
                {
                    if (commandSuffixIndex(suffix, "%dPassword", qualifier, &network))
                    {
                        writeToString(settingValueStr, settings.wifiNetworks[network].password);
                        knownSetting = true;
                        settingIsString = true;
                    }
                }
            }
            break;
            case tNSCEn: {
                int server;
                if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                {
                    writeToString(settingValueStr, settings.ntripServer_CasterEnabled[server]);
                    knownSetting = true;
                }
            }
            break;
            case tNSCHost: {
                int server;
                if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                {
                    writeToString(settingValueStr, settings.ntripServer_CasterHost[server]);
                    knownSetting = true;
                    settingIsString = true;
                }
            }
            break;
            case tNSCPort: {
                int server;
                if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                {
                    writeToString(settingValueStr, settings.ntripServer_CasterPort[server]);
                    knownSetting = true;
                }
            }
            break;
            case tNSCUser: {
                int server;
                if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                {
                    writeToString(settingValueStr, settings.ntripServer_CasterUser[server]);
                    knownSetting = true;
                    settingIsString = true;
                }
            }
            break;
            case tNSCUsrPw: {
                int server;
                if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                {
                    writeToString(settingValueStr, settings.ntripServer_CasterUserPW[server]);
                    knownSetting = true;
                    settingIsString = true;
                }
            }
            break;
            case tNSMtPt: {
                int server;
                if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                {
                    writeToString(settingValueStr, settings.ntripServer_MountPoint[server]);
                    knownSetting = true;
                    settingIsString = true;
                }
            }
            break;
            case tNSMtPtPw: {
                int server;
                if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                {
                    writeToString(settingValueStr, settings.ntripServer_MountPointPW[server]);
                    knownSetting = true;
                    settingIsString = true;
                }
            }
            break;
            case tCorrSPri: {
                for (int x = 0; x < qualifier; x++)
                {
                    if ((suffix[0] == correctionGetName(x)[0]) && (strcmp(suffix, correctionGetName(x)) == 0))
                    {
                        writeToString(settingValueStr, settings.correctionsSourcesPriority[x]);
                        knownSetting = true;
                        break;
                    }
                }
            }
            break;
            case tGnssReceiver: {
                gnssReceiverType_e *ptr = (gnssReceiverType_e *)var;
                writeToString(settingValueStr, (int)*ptr);
                knownSetting = true;
            }
            break;
            }
        }
    }

    // Done if the settingName was found
    if (knownSetting == true && settingIsString == true)
        return (SETTING_KNOWN_STRING);
    else if (knownSetting == true)
        return (SETTING_KNOWN);

    // Report special human-machine-interface settings

    // Is this a profile name request? profile2Name
    // Search by first letter first to speed up search
    if ((settingName[0] == 'p') && (strstr(settingName, "profile") != nullptr) &&
        (strcmp(&settingName[8], "Name") == 0))
    {
        int profileNumber = settingName[7] - '0';
        if (profileNumber >= 0 && profileNumber < MAX_PROFILE_COUNT)
        {
            writeToString(settingValueStr, profileNames[profileNumber]);
            knownSetting = true;
            settingIsString = true;
        }
    }
    else if (strcmp(settingName, "bluetoothId") == 0)
    {
        writeToString(settingValueStr, serialNumber);
        knownSetting = true;
        settingIsString = true;
    }
    else if (strcmp(settingName, "deviceName") == 0)
    {
        writeToString(settingValueStr, (char *)platformPrefix);
        knownSetting = true;
        settingIsString = true;
    }
    else if (strcmp(settingName, "deviceId") == 0)
    {
        writeToString(settingValueStr, (char *)printDeviceId());
        knownSetting = true;
        settingIsString = true;
    }
    else if (strcmp(settingName, "espFirmwareVersion") == 0)
    {
        writeToString(settingValueStr, (char *)printEspFirmwareVersion());
        knownSetting = true;
        settingIsString = true;
    }
    else if (strcmp(settingName, "espNewFirmwareVersion") == 0)
    {
        // DEPRECATED for apps: a GET should only read. Use $SPEXE,CHECKFIRMWARE instead. Kept for existing clients.
        // otaUpdate() is synchronous and called from loop() so we respond here with OK, then go check the firmware
        // version
        writeToString(settingValueStr, (char *)"OK");
        knownSetting = true;

        commandCheckFirmwareByExecute = false;
        otaRequestFirmwareVersionCheck = true;

        // Force exit all config menus and/or command modes to allow OTA state machine to run
        forceMenuExit = true;
    }

    // Special actions
    else if (strcmp(settingName, "gnssModuleInfo") == 0)
    {
        writeToString(settingValueStr, (char *)printGnssModuleInfo());
        knownSetting = true;
        settingIsString = true;
    }

    else if (strcmp(settingName, "batteryLevelPercent") == 0)
    {
        checkBatteryLevels();
        writeToString(settingValueStr, batteryLevelPercent, 0);
        knownSetting = true;
        settingIsString = true;
    }
    else if (strcmp(settingName, "batteryVoltage") == 0)
    {
        checkBatteryLevels();
        writeToString(settingValueStr, batteryVoltage, 2);
        knownSetting = true;
    }
    else if (strcmp(settingName, "batteryChargingPercentPerHour") == 0)
    {
        checkBatteryLevels();
        writeToString(settingValueStr, batteryChargingPercentPerHour, 0);
        knownSetting = true;
    }
    else if (strcmp(settingName, "tiltState") == 0)
    {
        writeToString(settingValueStr, (int)tiltState);
        knownSetting = true;
    }
    else if (strcmp(settingName, "loggingState") == 0)
    {
        writeToString(settingValueStr, (int)commandGetLoggingState());
        knownSetting = true;
    }
    else if (strcmp(settingName, "tiltAngle") == 0)
    {
        writeToString(settingValueStr, (double)tiltGetPoleAngle(), 1); // Degrees from vertical, -1 if unknown
        knownSetting = true;
    }
    else if (strcmp(settingName, "tiltCompensating") == 0)
    {
        writeToString(settingValueStr, tiltIsCompensating());
        knownSetting = true;
    }
    else if (strcmp(settingName, "measurementRateHz") == 0)
    {
        writeToString(settingValueStr, 1000.0 / settings.measurementRateMs, 2);
        knownSetting = true;
    }
    else if (strcmp(settingName, "measurementRateSec") == 0)
    {
        writeToString(settingValueStr, settings.measurementRateMs / 1000.0, 3);
        knownSetting = true;
    }

    // Unused variables - read to avoid errors
    // TODO: check this! Is this really what we want?
    else
    {
        const char *table[] = {
            "baseAssist",
            "baseTypeFixed",
            "baseTypeSurveyIn",
            "checkNewFirmware",
            "copyProfile",
            "deleteProfile",
            "enableFactoryDefaults",
            "enableFirmwareUpdate",
            "enableForgetRadios",
            "exitAndReset",
            "factoryDefaultReset",
            "fileSelectAll",
            "firmwareFileName",
            "fixedBaseCoordinateTypeECEF",
            "fixedBaseCoordinateTypeGeo",
            "fixedHAEAPC",
            "fixedLatText",
            "fixedLongText",
            "forgetEspNowPeers",
            "geoidLookup",
            "geoidLookupInternal",
            "getNewFirmware",
            "minCN0",
            "nicknameECEF",
            "nicknameGeodetic",
            "resetProfile",
            "saveToArduino",
            "setProfile",
            "startNewLog",
            "stationGeodetic",
        };
        const int tableEntries = sizeof(table) / sizeof(table[0]);

        knownSetting = commandCheckListForVariable(settingName, table, tableEntries);
    }

    if (knownSetting == false)
    {
        if (settings.debugWebServer || settings.debugCLI)
            systemPrintf("getSettingValue() Unknown setting: %s\r\n", settingName);
    }

    if (knownSetting == true && settingIsString == true)
        return (SETTING_KNOWN_STRING);
    else if (knownSetting == true)
        return (SETTING_KNOWN);

    return (SETTING_UNKNOWN);
}

// List available settings, their type in CSV, and value
// See issue: https://github.com/sparkfun/SparkFun_RTK_Everywhere_Firmware/issues/190
void commandList(bool inCommands, int i)
{
    int qualifier;
    char settingName[100];
    char settingType[100];
    RTK_Settings_Types type;

    // Large enough for the longest setting, so keep it off the Bluetooth command task's stack
    char *settingValue = (char *)rtkMalloc(COMMAND_VALUE_LENGTH, "LIST value");
    if (settingValue == nullptr)
        return;

    // Handle the GNSS specific types
    qualifier = rtkSettingsEntries[i].qualifier;
    type = rtkSettingsEntries[i].type;
    if (gnssCommandList(type, i, inCommands, qualifier, settingName, sizeof(settingName), settingValue) == false)
    {
        // Handle the generic types
        switch (type)
        {
        default:
            break;
        case _bool: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "bool", settingValue);
        }
        break;
        case _int: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "int", settingValue);
        }
        break;
        case _float: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "float", settingValue);
        }
        break;
        case _double: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "double", settingValue);
        }
        break;
        case _uint8_t: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "uint8_t", settingValue);
        }
        break;
        case _uint16_t: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "uint16_t", settingValue);
        }
        break;
        case _uint32_t: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "uint32_t", settingValue);
        }
        break;
        case _uint64_t: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "uint64_t", settingValue);
        }
        break;
        case _int8_t: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "int8_t", settingValue);
        }
        break;
        case _int16_t: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "int16_t", settingValue);
        }
        break;
        case tMuxConn: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "muxConnectionType_e", settingValue);
        }
        break;
        case tSysState: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "SystemState", settingValue);
        }
        break;
        case tPulseEdg: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "pulseEdgeType_e", settingValue);
        }
        break;
        case tBtRadio: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "BluetoothRadioType_e", settingValue);
        }
        break;
        case tPerDisp: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "PeriodicDisplay_t", settingValue);
        }
        break;
        case tCoordInp: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "CoordinateInputType", settingValue);
        }
        break;
        case tCharArry: {
            snprintf(settingType, sizeof(settingType), "char[%d]", rtkSettingsEntries[i].qualifier);
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, settingType, settingValue);
        }
        break;
        case _IPString: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "IPAddress", settingValue);
        }
        break;

        case tCmnCnst:
            break; // Nothing to do here. Let each GNSS add its commands
        case tCmnRtNm:
            break; // Nothing to do here. Let each GNSS add its commands
        case tCnRtRtB:
            break; // Nothing to do here. Let each GNSS add its commands
        case tCnRtRtR:
            break; // Nothing to do here. Let each GNSS add its commands

        case tEspNowPr: {
            // Record ESP-NOW peer MAC addresses
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                if (!commandSettingChanged(settings.espnowPeers[x], sizeof(settings.espnowPeers[x])))
                    continue;

                snprintf(settingType, sizeof(settingType), "uint8_t[%d]", sizeof(settings.espnowPeers[0]));
                snprintf(settingName, sizeof(settingName), "%s%d", rtkSettingsEntries[i].name, x);

                getSettingValue(inCommands, settingName, settingValue);
                commandSendExecuteListResponse(settingName, settingType, settingValue);
            }
        }
        break;
        case tWiFiNet: {
            // Record WiFi credential table
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                if (commandSettingChanged(settings.wifiNetworks[x].password, sizeof(settings.wifiNetworks[x].password)))
                {
                    snprintf(settingType, sizeof(settingType), "char[%d]", sizeof(settings.wifiNetworks[0].password));
                    snprintf(settingName, sizeof(settingName), "%s%dPassword", rtkSettingsEntries[i].name, x);
                    getSettingValue(inCommands, settingName, settingValue);
                    commandSendExecuteListResponse(settingName, settingType, settingValue);
                }

                if (commandSettingChanged(settings.wifiNetworks[x].ssid, sizeof(settings.wifiNetworks[x].ssid)))
                {
                    snprintf(settingType, sizeof(settingType), "char[%d]", sizeof(settings.wifiNetworks[0].ssid));
                    snprintf(settingName, sizeof(settingName), "%s%dSSID", rtkSettingsEntries[i].name, x);
                    getSettingValue(inCommands, settingName, settingValue);
                    commandSendExecuteListResponse(settingName, settingType, settingValue);
                }
            }
        }
        break;
        case tNSCEn: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                if (!commandSettingChanged(&settings.ntripServer_CasterEnabled[x], sizeof(settings.ntripServer_CasterEnabled[x])))
                    continue;

                snprintf(settingName, sizeof(settingName), "%s%d", rtkSettingsEntries[i].name, x);

                getSettingValue(inCommands, settingName, settingValue);
                commandSendExecuteListResponse(settingName, "bool", settingValue);
            }
        }
        break;
        case tNSCHost: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                if (!commandSettingChanged(settings.ntripServer_CasterHost[x], sizeof(settings.ntripServer_CasterHost[x])))
                    continue;

                snprintf(settingType, sizeof(settingType), "char[%d]", sizeof(settings.ntripServer_CasterHost[x]));
                snprintf(settingName, sizeof(settingName), "%s%d", rtkSettingsEntries[i].name, x);

                getSettingValue(inCommands, settingName, settingValue);
                commandSendExecuteListResponse(settingName, settingType, settingValue);
            }
        }
        break;
        case tNSCPort: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                if (!commandSettingChanged(&settings.ntripServer_CasterPort[x], sizeof(settings.ntripServer_CasterPort[x])))
                    continue;

                snprintf(settingName, sizeof(settingName), "%s%d", rtkSettingsEntries[i].name, x);

                getSettingValue(inCommands, settingName, settingValue);
                commandSendExecuteListResponse(settingName, "uint16_t", settingValue);
            }
        }
        break;
        case tNSCUser: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                if (!commandSettingChanged(settings.ntripServer_CasterUser[x], sizeof(settings.ntripServer_CasterUser[x])))
                    continue;

                snprintf(settingType, sizeof(settingType), "char[%d]", sizeof(settings.ntripServer_CasterUser[x]));
                snprintf(settingName, sizeof(settingName), "%s%d", rtkSettingsEntries[i].name, x);

                getSettingValue(inCommands, settingName, settingValue);
                commandSendExecuteListResponse(settingName, settingType, settingValue);
            }
        }
        break;
        case tNSCUsrPw: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                if (!commandSettingChanged(settings.ntripServer_CasterUserPW[x], sizeof(settings.ntripServer_CasterUserPW[x])))
                    continue;

                snprintf(settingType, sizeof(settingType), "char[%d]", sizeof(settings.ntripServer_CasterUserPW[x]));
                snprintf(settingName, sizeof(settingName), "%s%d", rtkSettingsEntries[i].name, x);

                getSettingValue(inCommands, settingName, settingValue);
                commandSendExecuteListResponse(settingName, settingType, settingValue);
            }
        }
        break;
        case tNSMtPt: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                if (!commandSettingChanged(settings.ntripServer_MountPoint[x], sizeof(settings.ntripServer_MountPoint[x])))
                    continue;

                snprintf(settingType, sizeof(settingType), "char[%d]", sizeof(settings.ntripServer_MountPoint[x]));
                snprintf(settingName, sizeof(settingName), "%s%d", rtkSettingsEntries[i].name, x);

                getSettingValue(inCommands, settingName, settingValue);
                commandSendExecuteListResponse(settingName, settingType, settingValue);
            }
        }
        break;
        case tNSMtPtPw: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                if (!commandSettingChanged(settings.ntripServer_MountPointPW[x], sizeof(settings.ntripServer_MountPointPW[x])))
                    continue;

                snprintf(settingType, sizeof(settingType), "char[%d]", sizeof(settings.ntripServer_MountPointPW[x]));
                snprintf(settingName, sizeof(settingName), "%s%d", rtkSettingsEntries[i].name, x);

                getSettingValue(inCommands, settingName, settingValue);
                commandSendExecuteListResponse(settingName, settingType, settingValue);
            }
        }
        break;

        case tCorrSPri: {
            // Record corrections priorities
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                if (!commandSettingChanged(&settings.correctionsSourcesPriority[x], sizeof(settings.correctionsSourcesPriority[x])))
                    continue;

                snprintf(settingName, sizeof(settingName), "%s%s", rtkSettingsEntries[i].name, correctionGetName(x));

                getSettingValue(inCommands, settingName, settingValue);
                commandSendExecuteListResponse(settingName, "int", settingValue);
            }
        }
        break;

        case tGnssReceiver: {
            getSettingValue(inCommands, rtkSettingsEntries[i].name, settingValue);
            commandSendExecuteListResponse(rtkSettingsEntries[i].name, "gnssReceiverType_e", settingValue);
        }
        break;
        }
    }

    rtkFree(settingValue, "LIST value");
}

const char *commandGetName(int stringIndex, int rtkIndex)
{
    int number;
    static char temp[2][16];

    // Display the command from rtkSettingsEntries
    if (rtkIndex >= 0)
        return rtkSettingsEntries[rtkIndex].name;

    // Display the profile name - used in Profiles
    else if (rtkIndex >= -MAX_PROFILE_COUNT)
    {
        number = -rtkIndex - 1;
        snprintf(&temp[stringIndex][0], sizeof(temp[0]), "profile%dName", number);
        return &temp[stringIndex][0];
    }

    // Display the current Profile Number - used in Profiles
    else if (rtkIndex == COMMAND_PROFILE_NUMBER)
        return "profileNumber";

    // Display the current firmware version number
    else if (rtkIndex == COMMAND_FIRMWARE_VERSION)
        return "espFirmwareVersion";

    // Connect to the internet and retrieve the remote firmware version
    else if (rtkIndex == COMMAND_REMOTE_FIRMWARE_VERSION)
        return "espNewFirmwareVersion";

    // Enable the use of release candidate firmware
    else if (rtkIndex == COMMAND_ENABLE_RC_FIRMWARE)
        return "enableRcFirmware";

    // Display the current GNSS firmware version number
    else if (rtkIndex == COMMAND_GNSS_MODULE_INFO)
        return "gnssModuleInfo";

    // Display the current battery level as a percent
    else if (rtkIndex == COMMAND_BATTERY_LEVEL_PERCENT)
        return "batteryLevelPercent";

    // Display the current battery level as a percent
    else if (rtkIndex == COMMAND_BATTERY_VOLTAGE)
        return "batteryVoltage";

    // Display the current battery charging percent per hour
    else if (rtkIndex == COMMAND_BATTERY_CHARGING_PERCENT)
        return "batteryChargingPercentPerHour";

    // Display the last four characters of the Bluetooth MAC address
    else if (rtkIndex == COMMAND_BLUETOOTH_ID)
        return "bluetoothId";

    // Display the device Name
    else if (rtkIndex == COMMAND_DEVICE_NAME)
        return "deviceName";

    // Display the device ID
    else if (rtkIndex == COMMAND_DEVICE_ID)
        return "deviceId";

    // Display the tilt sensor state
    else if (rtkIndex == COMMAND_TILT_STATE)
        return "tiltState";

    // Display the microSD logging state
    else if (rtkIndex == COMMAND_LOGGING_STATE)
        return "loggingState";

    // Display the pole angle from vertical
    else if (rtkIndex == COMMAND_TILT_ANGLE)
        return "tiltAngle";

    // Display whether positions are tilt compensated
    else if (rtkIndex == COMMAND_TILT_COMPENSATING)
        return "tiltCompensating";

    systemPrintf("commandGetName Error: Uncaught command type, stringIndex: %d, rtkIndex: %d\r\n", stringIndex,
                 rtkIndex);
    return "unknown";
}

// Determine if the setting is available on this platform
bool settingAvailableOnPlatform(int i)
{
    do
    {
        // Verify that the command is available on the platform
        if ((productVariant == RTK_EVK) && rtkSettingsEntries[i].platEvk)
            break;
        if ((productVariant == RTK_FACET_MOSAIC) && rtkSettingsEntries[i].platFacetMosaic)
            break;
        if ((productVariant == RTK_TORCH) && rtkSettingsEntries[i].platTorch)
            break;
        if ((productVariant == RTK_POSTCARD) && rtkSettingsEntries[i].platPostcard)
            break;
        if (productVariant == RTK_FACET_FP)
        {
            // TODO: check if we need to tighten up the logic here
            // Maybe settings.detectedGnssReceiver and Facet_FP_Variant should be amalgamated somehow?
            if (rtkSettingsEntries[i].platFacetFP == ALL) // All
                break;
            if ((rtkSettingsEntries[i].platFacetFP == L29) && (settings.detectedGnssReceiver == GNSS_RECEIVER_LG290P))
                break;
            if ((rtkSettingsEntries[i].platFacetFP == MX5) &&
                (settings.detectedGnssReceiver == GNSS_RECEIVER_MOSAIC_X5))
                break;
            if ((rtkSettingsEntries[i].platFacetFP == ZED) && ((settings.detectedGnssReceiver == GNSS_RECEIVER_F9P) ||
                                                               (settings.detectedGnssReceiver == GNSS_RECEIVER_X20P)))
                break;
            if ((rtkSettingsEntries[i].platFacetFP == ZF9) && (settings.detectedGnssReceiver == GNSS_RECEIVER_F9P))
                break;
            if ((rtkSettingsEntries[i].platFacetFP == ZX2) && (settings.detectedGnssReceiver == GNSS_RECEIVER_X20P))
                break;
            if (rtkSettingsEntries[i].platFacetFP == HAS)
            {
                if (settings.detectedGnssReceiver == GNSS_RECEIVER_LG290P)
                    break;
                if (settings.detectedGnssReceiver == GNSS_RECEIVER_X20P)
                    // Note: we can't use present.pppCapable here, because that gets set by gnss->begin()
                    //       which is called after commandIndexFillActual()
                    break;
            }
            if (rtkSettingsEntries[i].platFacetFP == R33)
            {
                if (settings.detectedGnssReceiver == GNSS_RECEIVER_LG290P)
                    break;
                if (settings.detectedGnssReceiver == GNSS_RECEIVER_MOSAIC_X5)
                    break;
                if (settings.detectedGnssReceiver == GNSS_RECEIVER_UM980)
                    break; // Possible future product
            }
        }
        if ((productVariant == RTK_TORCH_X2) && rtkSettingsEntries[i].platTorchX2)
            break;
        return false;
    } while (0);
    return true;
}

// Determine if the named setting is available on this platform
// Note: this does a simple 1:1 comparison of settingName and
//       rtkSettingsEntries[].name. It doesn't handle suffixes.
bool namedSettingAvailableOnPlatform(const char *settingName)
{
    // Loop through the settings entries
    int rtkIndex;
    for (rtkIndex = 0; rtkIndex < numRtkSettingsEntries; rtkIndex++)
    {
        const char *command = rtkSettingsEntries[rtkIndex].name;

        if (strcmp(command, settingName) == 0) // match found
            break;
    }

    if (rtkIndex == numRtkSettingsEntries)
        return false; // Not found

    return settingAvailableOnPlatform(rtkIndex);
}

// Determine if the setting is possible on this platform
bool settingPossibleOnPlatform(int i)
{
    do
    {
        // Verify that the command is available on the platform
        if ((productVariant == RTK_EVK) && rtkSettingsEntries[i].platEvk)
            break;
        if ((productVariant == RTK_FACET_MOSAIC) && rtkSettingsEntries[i].platFacetMosaic)
            break;
        if ((productVariant == RTK_TORCH) && rtkSettingsEntries[i].platTorch)
            break;
        if ((productVariant == RTK_POSTCARD) && rtkSettingsEntries[i].platPostcard)
            break;
        if ((productVariant == RTK_FACET_FP) && (rtkSettingsEntries[i].platFacetFP > NON))
            break;
        if ((productVariant == RTK_TORCH_X2) && rtkSettingsEntries[i].platTorchX2)
            break;
        return false;
    } while (0);
    return true;
}

int findEndOfPrioritySettings()
{
    // Find "endOfPrioritySettings"
    int prioritySettingsEnd = 0;
    for (int i = 0; i < numRtkSettingsEntries; i++)
    {
        if (strcmp(rtkSettingsEntries[i].name, "endOfPrioritySettings") == 0)
        {
            prioritySettingsEnd = i;
            break;
        }
    }
    // If "endOfPrioritySettings" is not found, prioritySettingsEnd will be zero
    return prioritySettingsEnd;
}

int adjustEndOfPrioritySettings(int prioritySettingsEnd)
{
    // If prioritySettingsEnd is zero, don't adjust
    if (prioritySettingsEnd == 0)
        return 0;

    int adjustedPrioritySettingsEnd = prioritySettingsEnd;

    // Check which of the priority settings are possible on this platform
    // Deduct the ones which are not
    for (int i = 0; i < prioritySettingsEnd; i++)
    {
        if (!settingPossibleOnPlatform(i))
            adjustedPrioritySettingsEnd--;
    }

    return adjustedPrioritySettingsEnd;
}

// Allocate and fill the commandIndex table
bool commandIndexFillPossible()
{
    return commandIndexFill(true);
}
bool commandIndexFillActual()
{
    return commandIndexFill(false);
}
bool commandIndexFill(bool usePossibleSettings)
{
    savePossibleSettings = usePossibleSettings; // Update savePossibleSettings

    int i;
    const char *iCommandName;
    int j;
    const char *jCommandName;
    int length;
    int16_t temp;

    // Count the commands
    commandCount = 0;
    for (i = 0; i < numRtkSettingsEntries; i++)
    {
        if (usePossibleSettings)
        {
            // commandIndexFill is called after identifyBoard. On Facet FP, we don't yet know
            // the detectedGnssReceiver, so we have to use settingPossibleOnPlatform
            if (settingPossibleOnPlatform(i))
                commandCount += 1;
        }
        else
        {
            if (settingAvailableOnPlatform(i))
                commandCount += 1;
        }
    }
    commandCount += COMMAND_COUNT - 1;

    // Allocate the command array. Never freed
    length = commandCount * sizeof(*commandIndex);

    if (commandIndex)
        rtkFree(commandIndex, "Command index array (commandIndex)");
    commandIndex = (int16_t *)rtkMalloc(length, "Command index array (commandIndex)");

    // systemPrintf("commandIndexFill%s: commandCount %d. Allocating %d bytes at address %p\r\n",
    //     usePossibleSettings ? "Possible" : "Actual", commandCount, length, commandIndex);

    if (!commandIndex)
    {
        // Failed to allocate the commandIndex
        systemPrintln("ERROR: Failed to allocate commandIndex!");
        return false;
    }

    // Initialize commandIndex with index values into rtkSettingsEntries
    commandCount = 0;
    for (i = 0; i < numRtkSettingsEntries; i++)
    {
        if (usePossibleSettings)
        {
            if (settingPossibleOnPlatform(i))
                commandIndex[commandCount++] = i;
        }
        else
        {
            if (settingAvailableOnPlatform(i))
                commandIndex[commandCount++] = i;
        }
    }

    // Add the human-machine-interface commands to the list
    for (i = 1; i < COMMAND_COUNT; i++)
        commandIndex[commandCount++] = -i;

    // Find "endOfPrioritySettings"
    int prioritySettingsEnd = findEndOfPrioritySettings();
    // If "endOfPrioritySettings" is not found, prioritySettingsEnd will be zero
    // and all settings will be sorted. Just like the good old days...

    // Adjust prioritySettingsEnd if needed - depending on platform type
    prioritySettingsEnd = adjustEndOfPrioritySettings(prioritySettingsEnd);

    if (settings.debugSettings || settings.debugCLI)
    {
        systemPrintf("commandCount %d\r\n", commandCount);

        if (prioritySettingsEnd > 0)
            systemPrintf("endOfPrioritySettings found at entry %d\r\n", prioritySettingsEnd);
        else
            systemPrintln("endOfPrioritySettings not found!");
    }

    // Sort the commands - starting at prioritySettingsEnd
    for (i = prioritySettingsEnd; i < commandCount - 1; i++)
    {
        iCommandName = commandGetName(0, commandIndex[i]);
        for (j = i + 1; j < commandCount; j++)
        {
            jCommandName = commandGetName(1, commandIndex[j]);

            // Determine if the commands are out of order
            if (strncasecmp(iCommandName, jCommandName, strlen(iCommandName) + 1) > 0)
            {
                // Out of order, switch the two entries
                temp = commandIndex[i];
                commandIndex[i] = commandIndex[j];
                commandIndex[j] = temp;

                // Get the updated names
                iCommandName = commandGetName(0, commandIndex[i]);
                jCommandName = commandGetName(1, commandIndex[j]);
            }
        }
    }
    return true;
}

void printSettingsCommandTypes()
{
    String json;
    createCommandTypesJson(json);
    commandSendResponseUnbuffered("$SPCTY,", json.c_str());
}

// List available settings, their type in CSV, and value
void printAvailableSettings()
{
    // Print the command types JSON blob
    printSettingsCommandTypes();

    // Display the commands
    for (int i = 0; i < commandCount; i++)
    {
        // Display the command from rtkSettingsEntries
        if (commandIndex[i] >= 0)
        {
            // Only display setting supported by the command processor
            if (rtkSettingsEntries[commandIndex[i]].inCommands)
                commandList(false, commandIndex[i]);
        }

        // Below are commands formed specifically for the Human-Machine-Interface
        // Display the profile name - used in Profiles
        else if (commandIndex[i] >= -MAX_PROFILE_COUNT)
        {
            int index;
            const char *settingName;
            char settingType[100];

            settingName = commandGetName(0, commandIndex[i]);
            index = -commandIndex[i] - 1;
            snprintf(settingType, sizeof(settingType), "char[%d]", sizeof(profileNames[0]));
            commandSendExecuteListResponse(settingName, settingType, profileNames[index]);
        }

        // Display the current Profile Number - used in Profiles
        else if (commandIndex[i] == COMMAND_PROFILE_NUMBER)
        {
            char settingValue[100];
            snprintf(settingValue, sizeof(settingValue), "%d", profileNumber);
            commandSendExecuteListResponse("profileNumber", "uint8_t", settingValue);
        }

        // Display the current RTK Firmware version
        else if (commandIndex[i] == COMMAND_FIRMWARE_VERSION)
        {
            // Create the settingType based on the length of the firmware version
            char settingType[100];
            snprintf(settingType, sizeof(settingType), "char[%d]", strlen(printEspFirmwareVersion()));

            commandSendExecuteListResponse("espFirmwareVersion", settingType, printEspFirmwareVersion());
        }

        // Display the latest remote RTK Firmware version
        else if (commandIndex[i] == COMMAND_REMOTE_FIRMWARE_VERSION)
        {
            // Report the available command but without data. That requires the user issue separate SPGET.
            commandSendExecuteListResponse("espNewFirmwareVersion", "char[21]", "NotYetRetrieved");
        }

        // Display the GNSS receiver info
        else if (commandIndex[i] == COMMAND_GNSS_MODULE_INFO)
        {
            // Create the settingType based on the length of the firmware version
            char settingType[100];
            snprintf(settingType, sizeof(settingType), "char[%d]", strlen(printGnssModuleInfo()));

            commandSendExecuteListResponse("gnssModuleInfo", settingType, printGnssModuleInfo());
        }

        // Display the current battery level as a percent
        else if (commandIndex[i] == COMMAND_BATTERY_LEVEL_PERCENT)
        {
            checkBatteryLevels();

            // Convert int to string
            char batteryLvlStr[4] = {0}; // 104
            snprintf(batteryLvlStr, sizeof(batteryLvlStr), "%d", batteryLevelPercent);

            // Create the settingType based on the length of the firmware version
            char settingType[100];
            snprintf(settingType, sizeof(settingType), "char[%d]", strlen(batteryLvlStr));

            commandSendExecuteListResponse("batteryLevelPercent", settingType, batteryLvlStr);
        }

        // Display the current battery voltage
        else if (commandIndex[i] == COMMAND_BATTERY_VOLTAGE)
        {
            checkBatteryLevels();

            // Convert int to string
            char batteryVoltageStr[6] = {0}; // 11.25
            snprintf(batteryVoltageStr, sizeof(batteryVoltageStr), "%0.2f", batteryVoltage);

            // Create the settingType based on the length of the firmware version
            char settingType[100];
            snprintf(settingType, sizeof(settingType), "char[%d]", strlen(batteryVoltageStr));

            commandSendExecuteListResponse("batteryVoltage", settingType, batteryVoltageStr);
        }

        // Display the current battery charging percent per hour
        else if (commandIndex[i] == COMMAND_BATTERY_CHARGING_PERCENT)
        {
            checkBatteryLevels();

            // Convert int to string
            char batteryChargingPercentStr[3] = {0}; // 45
            snprintf(batteryChargingPercentStr, sizeof(batteryChargingPercentStr), "%0.0f",
                     batteryChargingPercentPerHour);

            // Create the settingType based on the length of the firmware version
            char settingType[100];
            snprintf(settingType, sizeof(settingType), "char[%d]", strlen(batteryChargingPercentStr));

            commandSendExecuteListResponse("batteryChargingPercentPerHour", settingType, batteryChargingPercentStr);
        }

        // Display the last four characters of the Bluetooth MAC plus the productVariant
        else if (commandIndex[i] == COMMAND_BLUETOOTH_ID)
        {
            // Create the settingType based on the length of the MAC
            char settingType[100];
            snprintf(settingType, sizeof(settingType), "char[%d]", strlen(serialNumber));

            commandSendExecuteListResponse("bluetoothId", settingType, serialNumber);
        }

        // Display the device name
        else if (commandIndex[i] == COMMAND_DEVICE_NAME)
        {
            char settingType[100];
            snprintf(settingType, sizeof(settingType), "char[%d]", strlen(platformPrefix));
            commandSendExecuteListResponse("deviceName", settingType, platformPrefix);
        }

        // Display the device ID
        else if (commandIndex[i] == COMMAND_DEVICE_ID)
        {
            char settingType[100];
            snprintf(settingType, sizeof(settingType), "char[%d]", strlen(printDeviceId()));
            commandSendExecuteListResponse("deviceId", settingType, printDeviceId());
        }

        // Display the tilt sensor state
        else if (commandIndex[i] == COMMAND_TILT_STATE)
        {
            char tiltStateString[4];
            snprintf(tiltStateString, sizeof(tiltStateString), "%d", (int)tiltState);
            commandSendExecuteListResponse("tiltState", "TiltState", tiltStateString);
        }

        // Display the microSD logging state
        else if (commandIndex[i] == COMMAND_LOGGING_STATE)
        {
            char loggingStateString[4];
            snprintf(loggingStateString, sizeof(loggingStateString), "%d", (int)commandGetLoggingState());
            commandSendExecuteListResponse("loggingState", "LoggingState", loggingStateString);
        }

        // Display the pole angle from vertical
        else if (commandIndex[i] == COMMAND_TILT_ANGLE)
        {
            char tiltAngleString[10];
            snprintf(tiltAngleString, sizeof(tiltAngleString), "%0.1f", tiltGetPoleAngle());
            commandSendExecuteListResponse("tiltAngle", "float", tiltAngleString);
        }

        // Display whether positions are tilt compensated
        else if (commandIndex[i] == COMMAND_TILT_COMPENSATING)
        {
            commandSendExecuteListResponse("tiltCompensating", "bool", tiltIsCompensating() ? "true" : "false");
        }
    }
}

void createCommandTypesJson(String &output)
{
    JsonDocument doc(&jsonPsramAllocator);

    JsonArray command_types = doc["command types"].to<JsonArray>();

    // Add the GNSS specific types
    gnssCommandTypeJson(command_types);

    doc.shrinkToFit(); // optional

    // serializeJsonPretty(doc, output); // Pretty formatting - useful for testing
    serializeJson(doc, output); // Standard JSON format
}
