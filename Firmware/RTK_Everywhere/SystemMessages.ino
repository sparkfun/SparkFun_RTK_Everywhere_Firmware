/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
SystemMessages.ino

  System messages are proprietary NMEA sentences ($PSPNxxx) that report the state
  of the device. They are added to the GNSS ring buffer, so they reach every
  consumer of the GNSS data: Bluetooth, TCP and UDP clients, USB and the microSD
  log. With an iPhone connected through the Apple Accessory (MFi), which does
  not receive the ring buffer over SPP, they also go to the EA Session.

  Each periodic message has a rate setting (systemMessageRate_PSPNxxx): the
  number of seconds between reports, 0 = off. Fractions are allowed down to 0.1
  (10 Hz). $PSPNDEV is sent once each time a
  client connects or a log file is opened (systemMessageDeviceOnConnect).

      $PSPNDEV,[device ID],[platform],[firmware version]*CS
      $PSPNBAT,[battery %],[voltage],[charge rate %/hour]*CS
      $PSPNTLT,[tilt state],[pole length m]*CS
      $PSPNANT,[UTC],[lat],[N/S],[lon],[E/W],[fix quality],[satellites],[HDOP],[altitude]*CS
      $PSPNATT,[roll deg],[pitch deg],[heading deg],[magnetic heading deg],[compass calibrated]*CS
      $PSPNCOR,[source in use],[seconds since last seen],[active sources]*CS
      $PSPNSYS,[mode],[system state],[logging state]*CS

  $PSPNANT is the antenna position from the GGA before tilt compensation. It is
  sent only while tilt compensation is active, directly after the compensated
  GGA of the same fix. Its rate is applied to the UTC time of the fix, so it
  can't be faster than the GGA rate.

  $PSPNATT is the tilt sensor attitude. Roll and pitch are reported from power
  on, without a GNSS fix. The heading is empty until the tilt sensor filter is
  initialized (RTK Fix and rocking the pole). The magnetic heading comes from the
  tilt sensor's magnetometer, relative to magnetic north, and needs no fix or
  motion. Compass calibrated is 1 once the compass has been calibrated
  (Instrument Setup menu), otherwise 0: calibrate for the best results.
  The fields are all empty when the sensor has no current attitude. A $PSPNATT rate keeps the tilt sensor running
  when tilt compensation is off, for roll and pitch only.

  Only gnssReadTask adds messages to the ring buffer (ringBufferAddMessage), so a
  system message never lands inside another message. Other tasks request
  $PSPNDEV with systemMessagesRequestDevice().

  The messages are built from values the main loop already maintains. This code
  does not access the fuel gauge or the tilt sensor, which other tasks own: the
  attitude comes from the copy tiltUpdate() publishes (tiltAttitudeGet).

=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

// The NMEA 0183 limit, including the $ and the CR LF
#define SYSTEM_MESSAGE_MAX_LENGTH 82

// Fastest report rate of the timed messages (10 Hz)
#define SYSTEM_MESSAGE_MIN_INTERVAL_MSEC 100

// Periodic system messages
enum
{
    SYSTEM_MESSAGE_ATT = 0,
    SYSTEM_MESSAGE_BAT,
    SYSTEM_MESSAGE_TLT,
    SYSTEM_MESSAGE_COR,
    SYSTEM_MESSAGE_SYS,
    SYSTEM_MESSAGE_PERIODIC_COUNT,
};

static volatile bool systemMessageDeviceRequested; // Send $PSPNDEV from gnssReadTask
static uint32_t systemMessageLastMsec[SYSTEM_MESSAGE_PERIODIC_COUNT]; // Time of the last report
static uint32_t systemMessageAntLastMsec;                            // Time of the last $PSPNANT
static int32_t systemMessageAntLastSlot = -1;                        // Interval number of the last $PSPNANT

// Antenna position fields of the latest GGA, captured before tilt compensation
static char systemMessageAntFields[SYSTEM_MESSAGE_MAX_LENGTH];
static bool systemMessageAntFieldsValid;
static int32_t systemMessageAntUtcMsec; // UTC time of the GGA in milliseconds since midnight, -1 = none

//----------------------------------------
// Request a $PSPNDEV sentence. Called when a client connects or a log file opens.
//----------------------------------------
void systemMessagesRequestDevice()
{
    if (settings.systemMessageDeviceOnConnect)
        systemMessageDeviceRequested = true;
}

//----------------------------------------
// Add the $, checksum and CR LF to the sentence body, then add the sentence to
// the ring buffer
// Inputs:
//    body: Sentence without the $ or checksum, e.g. "PSPNBAT,85,4.02,-3.1"
//----------------------------------------
void systemMessageSend(const char *body)
{
    char sentence[SYSTEM_MESSAGE_MAX_LENGTH + 1];

    // NTRIP Caster clients must receive only RTCM (see processUart1Message)
    if (tcpServerInCasterMode && online.tcpServer)
        return;

    // Leave room for the $, *CS and CR LF
    size_t bodyLength = strlen(body);
    if (bodyLength > (SYSTEM_MESSAGE_MAX_LENGTH - 6))
    {
        if (settings.debugGnss && !inMainMenu)
            systemPrintf("System message too long (%d bytes): %s\r\n", bodyLength, body);
        return;
    }

    uint8_t checksum = 0;
    for (size_t index = 0; index < bodyLength; index++)
        checksum ^= body[index];

    int length = snprintf(sentence, sizeof(sentence), "$%s*%02X\r\n", body, checksum);
    ringBufferAddMessage((const uint8_t *)sentence, length);

    // An iPhone connected through the Apple Accessory gets the sentence through the EA Session
    accessoryAddEASessionData(sentence, length);
}

//----------------------------------------
// Determine if a periodic message is due
// Inputs:
//    rate: Seconds between reports, 0 = off
//    lastMsec: Address of the time of the last report, updated when due
// Outputs:
//    Returns true when the message should be sent now
//----------------------------------------
bool systemMessageDue(float rate, uint32_t *lastMsec)
{
    if (rate <= 0)
        return false;

    uint32_t intervalMsec = lroundf(rate * MILLISECONDS_IN_A_SECOND);
    if (intervalMsec < SYSTEM_MESSAGE_MIN_INTERVAL_MSEC)
        intervalMsec = SYSTEM_MESSAGE_MIN_INTERVAL_MSEC;

    uint32_t currentMsec = millis();
    uint32_t elapsedMsec = currentMsec - *lastMsec;
    if ((*lastMsec != 0) && (elapsedMsec < intervalMsec))
        return false;

    // Advance by whole intervals so the period does not drift. Start over after
    // the first report or a long gap (rate change, menu, etc.)
    if ((*lastMsec != 0) && (elapsedMsec < (2 * intervalMsec)))
        *lastMsec += intervalMsec;
    else
        *lastMsec = currentMsec;
    if (*lastMsec == 0)
        *lastMsec = 1; // 0 means never sent
    return true;
}

//----------------------------------------
// $PSPNDEV,[device ID],[platform],[firmware version]
//----------------------------------------
void systemMessageSendDevice()
{
    char version[86];
    espFirmwareVersionGet(version, sizeof(version), firmwareCheckForRcBuild());

    char body[SYSTEM_MESSAGE_MAX_LENGTH];
    snprintf(body, sizeof(body), "PSPNDEV,%s,%s,%s", printDeviceId(), platformPrefix, version);
    systemMessageSend(body);
}

//----------------------------------------
// $PSPNBAT,[battery %],[voltage],[charge rate %/hour]
// Values are those last read by checkBatteryLevels() in the main loop
//----------------------------------------
void systemMessageSendBattery()
{
    if (online.batteryFuelGauge == false)
        return;

    char body[SYSTEM_MESSAGE_MAX_LENGTH];
    snprintf(body, sizeof(body), "PSPNBAT,%d,%0.2f,%0.1f", batteryLevelPercent, batteryVoltage,
             batteryChargingPercentPerHour);
    systemMessageSend(body);
}

//----------------------------------------
// $PSPNTLT,[tilt state],[pole length m]
// The tilt state is the TiltState value, as reported by $SPGET,tiltState
//----------------------------------------
void systemMessageSendTilt()
{
    if (present.imu_im19 == false)
        return;

    char body[SYSTEM_MESSAGE_MAX_LENGTH];
    snprintf(body, sizeof(body), "PSPNTLT,%d,%0.3f", (int)tiltState, settings.antennaHeight_mm / 1000.0);
    systemMessageSend(body);
}

//----------------------------------------
// $PSPNATT,[roll deg],[pitch deg],[heading deg],[magnetic heading deg],[compass calibrated]
// The heading is empty until the tilt sensor filter is initialized. Compass
// calibrated is 1 or 0. All the fields are empty when the tilt sensor has no
// current attitude.
//----------------------------------------
void systemMessageSendAttitude()
{
    if (present.imu_im19 == false)
        return;

    float roll;
    float pitch;
    float heading;
    bool headingValid;
    char body[SYSTEM_MESSAGE_MAX_LENGTH];
    float magHeading;
    bool compassCalibrated;
    char headingText[10] = "";
    char magHeadingText[10] = "";
    if (tiltAttitudeGet(&roll, &pitch, &heading, &headingValid) == false)
        snprintf(body, sizeof(body), "PSPNATT,,,,,");
    else
    {
        if (headingValid)
            snprintf(headingText, sizeof(headingText), "%0.2f", heading);
        if (tiltMagHeadingGet(&magHeading, &compassCalibrated))
            snprintf(magHeadingText, sizeof(magHeadingText), "%0.1f", magHeading);
        snprintf(body, sizeof(body), "PSPNATT,%0.2f,%0.2f,%s,%s,%d", roll, pitch, headingText, magHeadingText,
                 compassCalibrated ? 1 : 0);
    }
    systemMessageSend(body);
}

//----------------------------------------
// $PSPNCOR,[source in use],[seconds since last seen],[active sources]
// The source is the name shown by the corrections menu, or None
//----------------------------------------
void systemMessageSendCorrections()
{
    if (correctionPriorityTableIsValid() == false)
        return;

    CORRECTION_STATUS_T status[CORR_NUM];
    correctionGetStatus(status);

    const char *name = "None";
    uint32_t ageMsec = 0;
    int activeSources = 0;
    for (CORRECTION_ID_T priority = 0; priority < CORR_NUM; priority++)
    {
        if (status[priority].active)
            activeSources++;
        if (status[priority].inUse)
        {
            name = correctionsSourceNames[status[priority].id];
            ageMsec = status[priority].ageMsec;
        }
    }

    char body[SYSTEM_MESSAGE_MAX_LENGTH];
    if (activeSources)
        snprintf(body, sizeof(body), "PSPNCOR,%s,%lu.%03lu,%d", name,
                 (unsigned long)(ageMsec / MILLISECONDS_IN_A_SECOND),
                 (unsigned long)(ageMsec % MILLISECONDS_IN_A_SECOND), activeSources);
    else
        snprintf(body, sizeof(body), "PSPNCOR,None,,0");
    systemMessageSend(body);
}

//----------------------------------------
// $PSPNSYS,[mode],[system state],[logging state]
// mode is the $SPGET,setState value (-1 during setup, pairing, etc.)
// logging state is the $SPGET,loggingState value
//----------------------------------------
void systemMessageSendSystem()
{
    char body[SYSTEM_MESSAGE_MAX_LENGTH];
    snprintf(body, sizeof(body), "PSPNSYS,%d,%d,%d", commandGetState(), (int)systemState,
             (int)commandGetLoggingState());
    systemMessageSend(body);
}

//----------------------------------------
// Send a requested $PSPNDEV. Called by gnssReadTask before each GNSS message
// enters the ring buffer, so a new client gets $PSPNDEV first even when the
// GNSS UART stays busy for a long time.
//----------------------------------------
void systemMessagesServiceDevice()
{
    if (systemMessageDeviceRequested && (ringBuffer != nullptr))
    {
        systemMessageDeviceRequested = false;
        systemMessageSendDevice();
    }
}

//----------------------------------------
// Send the system messages that are due. Called by gnssReadTask between
// messages, so it runs even when no GNSS data is arriving.
//----------------------------------------
void systemMessagesService()
{
    // Don't add messages before the ring buffer exists
    if (ringBuffer == nullptr)
        return;

    systemMessagesServiceDevice();

    if (systemMessageDue(settings.systemMessageRate_PSPNATT, &systemMessageLastMsec[SYSTEM_MESSAGE_ATT]))
        systemMessageSendAttitude();
    if (systemMessageDue(settings.systemMessageRate_PSPNBAT, &systemMessageLastMsec[SYSTEM_MESSAGE_BAT]))
        systemMessageSendBattery();
    if (systemMessageDue(settings.systemMessageRate_PSPNTLT, &systemMessageLastMsec[SYSTEM_MESSAGE_TLT]))
        systemMessageSendTilt();
    if (systemMessageDue(settings.systemMessageRate_PSPNCOR, &systemMessageLastMsec[SYSTEM_MESSAGE_COR]))
        systemMessageSendCorrections();
    if (systemMessageDue(settings.systemMessageRate_PSPNSYS, &systemMessageLastMsec[SYSTEM_MESSAGE_SYS]))
        systemMessageSendSystem();
}

//----------------------------------------
// Save the antenna position fields of a GGA before tilt compensation changes them
// Inputs:
//    gga: GGA sentence, e.g. $GNGGA,213441.00,4005.41769994,N,10507.40740734,W,1,12,99.99,1602.348,M,...
//    length: Number of bytes in the sentence
//----------------------------------------
void systemMessagesCaptureGga(const char *gga, int length)
{
    systemMessageAntFieldsValid = false;
    systemMessageAntUtcMsec = -1;
    if ((settings.systemMessageRate_PSPNANT <= 0) || (tiltIsCorrecting() == false))
        return;

    // Copy the fields after the sentence name, up to the comma after the altitude (field 9)
    int commas = 0;
    int start = 0;
    int end = 0;
    for (int index = 0; index < length; index++)
    {
        if (gga[index] == '*')
            break;
        if (gga[index] == ',')
        {
            commas++;
            if (commas == 1)
                start = index + 1;
            else if (commas == 10)
            {
                end = index;
                break;
            }
        }
    }

    int fieldsLength = end - start;
    if ((end == 0) || (fieldsLength >= (int)sizeof(systemMessageAntFields)))
        return;

    memcpy(systemMessageAntFields, &gga[start], fieldsLength);
    systemMessageAntFields[fieldsLength] = 0;
    systemMessageAntFieldsValid = true;

    // Get the UTC time of the fix (hhmmss.sss) in milliseconds since midnight
    const char *utc = systemMessageAntFields;
    for (int index = 0; index < 6; index++)
        if ((utc[index] < '0') || (utc[index] > '9'))
            return;
    int32_t msec = ((((utc[0] - '0') * 10 + (utc[1] - '0')) * 60 + ((utc[2] - '0') * 10 + (utc[3] - '0'))) * 60 +
                    ((utc[4] - '0') * 10 + (utc[5] - '0'))) *
                   MILLISECONDS_IN_A_SECOND;
    if (utc[6] == '.')
    {
        int scale = 100;
        for (int index = 7; (scale > 0) && (utc[index] >= '0') && (utc[index] <= '9'); index++)
        {
            msec += (utc[index] - '0') * scale;
            scale /= 10;
        }
    }
    systemMessageAntUtcMsec = msec;
}

//----------------------------------------
// Called after a GGA is added to the ring buffer: send $PSPNANT with the antenna
// position from the same fix when it is due
//----------------------------------------
void systemMessagesAfterGga()
{
    if (systemMessageAntFieldsValid == false)
        return;
    systemMessageAntFieldsValid = false;

    // Use the time of the fix rather than the arrival time, so serial and task
    // delays don't skip a fix. At 5 Hz with a rate of 1, every fix on a whole
    // second gets a report. Reports can't be faster than the GGA rate.
    if (systemMessageAntUtcMsec >= 0)
    {
        int32_t intervalMsec = lroundf(settings.systemMessageRate_PSPNANT * MILLISECONDS_IN_A_SECOND);
        if (intervalMsec < 1)
            intervalMsec = 1;
        int32_t slot = systemMessageAntUtcMsec / intervalMsec;
        if (slot == systemMessageAntLastSlot)
            return;
        systemMessageAntLastSlot = slot;
    }
    else if (systemMessageDue(settings.systemMessageRate_PSPNANT, &systemMessageAntLastMsec) == false)
        return;

    char body[SYSTEM_MESSAGE_MAX_LENGTH];
    snprintf(body, sizeof(body), "PSPNANT,%s", systemMessageAntFields);
    systemMessageSend(body);
}

//----------------------------------------
// Serial menu for the system message rates
//----------------------------------------
void menuMessagesSystem()
{
    struct
    {
        const char *name;
        const char *description;
        float *rate;
    } const entries[] = {
        {"PSPNBAT", "Battery", &settings.systemMessageRate_PSPNBAT},
        {"PSPNTLT", "Tilt sensor state", &settings.systemMessageRate_PSPNTLT},
        {"PSPNANT", "Antenna position before tilt compensation", &settings.systemMessageRate_PSPNANT},
        {"PSPNATT", "Tilt sensor roll, pitch, heading and magnetic heading", &settings.systemMessageRate_PSPNATT},
        {"PSPNCOR", "Correction source", &settings.systemMessageRate_PSPNCOR},
        {"PSPNSYS", "System mode and logging state", &settings.systemMessageRate_PSPNSYS},
    };
    const int entryCount = sizeof(entries) / sizeof(entries[0]);

    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: System Messages");
        systemPrintln("Seconds between reports, 0 = off");

        // Number only the messages available on this platform
        int menuIndex[entryCount];
        int menuCount = 0;
        for (int x = 0; x < entryCount; x++)
        {
            char settingName[40];
            snprintf(settingName, sizeof(settingName), "systemMessageRate_%s", entries[x].name);
            if (namedSettingAvailableOnPlatform(settingName) == false)
                continue;
            menuIndex[menuCount++] = x;
            systemPrintf("%d) $%s (%s): %0.1f\r\n", menuCount, entries[x].name, entries[x].description,
                         *entries[x].rate);
        }
        systemPrintf("%d) Send $PSPNDEV when a client connects: %s\r\n", menuCount + 1,
                     settings.systemMessageDeviceOnConnect ? "Enabled" : "Disabled");
        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if ((incoming >= 1) && (incoming <= menuCount))
        {
            int x = menuIndex[incoming - 1];
            systemPrintf("Enter seconds between $%s reports (0 to 3600, 0 = off): ", entries[x].name);
            double rate;
            if (getUserInputDouble(&rate) == INPUT_RESPONSE_VALID)
            {
                if ((rate >= 0) && (rate <= 3600))
                    *entries[x].rate = rate;
                else
                    printUnknown((int)rate);
            }
        }
        else if (incoming == (menuCount + 1))
            settings.systemMessageDeviceOnConnect ^= 1;
        else if (incoming == INPUT_RESPONSE_GETNUMBER_EXIT)
            break;
        else if (incoming == INPUT_RESPONSE_GETNUMBER_TIMEOUT)
            break;
        else
            printUnknown(incoming);
    }

    clearBuffer(); // Empty buffer of any newline chars
}
