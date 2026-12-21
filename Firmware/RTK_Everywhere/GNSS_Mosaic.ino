/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
GNSS_Mosaic.ino

  Class implementation and data for the Mosaic GNSS receiver
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#ifdef COMPILE_MOSAICX5

#include "GNSS_Mosaic.h"

//==============================================================================
// Notes about Septentrio log file formats:
// Files are stored in directory "SSN/GRB0051"
// Files are stored in daily sub-directories:
//   the first two digits are the year;
//   the next three digits are the day of year.
//   E.g. 24253 is 2024, September 9th
// Filenames follow the IGS/RINEX2.11 naming convention:
//   the first 4 characters are the station identifier (default is "sept" for Septentrio);
//   the next three digits are the day of year;
//   the next character represents the starting hour in UTC (a is 00:00, b is 01:00, ..., x is 23:00);
//   "0" represents a 24-hour data set;
//   the first two digits of the suffix are the year;
//   the final character of the suffix represents the file type.
//   File type "_" is Septentrio SBF binary containing e.g. ExtEvent data
//   File type "o" is a GNSS observation file (RINEX format)
//   File type "p" is GNSS navigation data (RINEX format)
//   File type "1" is NMEA
//==============================================================================

void printMosaicCardSpace()
{
    // mosaicSdCardSize and mosaicSdFreeSpace are updated via the SBF 4059 (storeBlock4059)
    if (present.mosaicMicroSd)
    {
        // DiskStatus reports a size only when a card is mounted
        if (mosaicSdCardSize == 0)
        {
            systemPrintln("No microSD card is detected");
            return;
        }

        char sdCardSizeChar[20];
        String cardSize;
        stringHumanReadableSize(cardSize, mosaicSdCardSize);
        cardSize.toCharArray(sdCardSizeChar, sizeof(sdCardSizeChar));
        char sdFreeSpaceChar[20];
        String freeSpace;
        stringHumanReadableSize(freeSpace, mosaicSdFreeSpace);
        freeSpace.toCharArray(sdFreeSpaceChar, sizeof(sdFreeSpaceChar));

        // On Facet mosaic, the SD is connected directly to the X5 and is accessible
        // On Flex mosaic-X5, the internal mosaic SD card is not accessible
        char myString[70];
        snprintf(myString, sizeof(myString), "SD card size: %s / Free space: %s", sdCardSizeChar, sdFreeSpaceChar);
        systemPrintln(myString);
    }
}

//----------------------------------------
// Control the messages that get logged to SD
//----------------------------------------

#ifdef COMPILE_MENU_LOGGING

void menuLogMosaic()
{
    if (present.mosaicMicroSd == false) // This may be needed for the G5 P3 ?
    {
        return;
    }

    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: Mosaic Logging");
        systemPrintln();

        printMosaicCardSpace();
        systemPrintln();

        systemPrint("1) Log NMEA to microSD: ");
        if (settings.enableLogging == true)
            systemPrintln("Enabled");
        else
            systemPrintln("Disabled");

        systemPrint("2) Log RINEX to microSD: ");
        if (settings.enableLoggingRINEX == true)
            systemPrintln("Enabled");
        else
            systemPrintln("Disabled");

        if (settings.enableLoggingRINEX == true)
        {
            systemPrint("3) Set RINEX file duration: ");
            systemPrintln(mosaicFileDurations[settings.RINEXFileDuration].humanName);

            systemPrint("4) Set RINEX observation interval: ");
            systemPrintln(mosaicObsIntervals[settings.RINEXObsInterval].humanName);
        }

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming == 1)
        {
            settings.enableLogging ^= 1;
            gnssConfigure(GNSS_CONFIG_LOGGING); // Request receiver to use new settings
        }
        else if (incoming == 2)
        {
            settings.enableLoggingRINEX ^= 1;
            gnssConfigure(GNSS_CONFIG_LOGGING); // Request receiver to use new settings
        }
        else if (incoming == 3 && settings.enableLoggingRINEX == true)
        {
            systemPrintln("Select RINEX file duration:\r\n");

            for (int y = 0; y < MAX_MOSAIC_FILE_DURATIONS; y++)
                systemPrintf("%d) %s\r\n", y + 1, mosaicFileDurations[y].humanName);

            systemPrintln("x) Abort");

            int duration = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

            if (duration >= 1 && duration <= MAX_MOSAIC_FILE_DURATIONS)
            {
                settings.RINEXFileDuration = duration - 1;
                gnssConfigure(GNSS_CONFIG_LOGGING); // Request receiver to use new settings
            }
        }
        else if (incoming == 4 && settings.enableLoggingRINEX == true)
        {
            systemPrintln("Select RINEX observation interval:\r\n");

            for (int y = 0; y < MAX_MOSAIC_OBS_INTERVALS; y++)
                systemPrintf("%d) %s\r\n", y + 1, mosaicObsIntervals[y].humanName);

            systemPrintln("x) Abort");

            int interval = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

            if (interval >= 1 && interval <= MAX_MOSAIC_OBS_INTERVALS)
            {
                settings.RINEXObsInterval = interval - 1;
                gnssConfigure(GNSS_CONFIG_LOGGING); // Request receiver to use new settings
            }
        }
        else if (incoming == 'x')
            break;
        else if (incoming == INPUT_RESPONSE_GETNUMBER_EXIT)
            break;
        else if (incoming == INPUT_RESPONSE_GETNUMBER_TIMEOUT)
            break;
        else
            printUnknown(incoming);
    }

    clearBuffer(); // Empty buffer of any newline chars
}

#endif // COMPILE_MENU_LOGGING

//==========================================================================
// GNSS_MOSAIC class implementation
//==========================================================================

//----------------------------------------
// If we have decryption keys, configure module
//----------------------------------------
void GNSS_MOSAIC::applyPointPerfectKeys()
{
    // This receiver cannot decrypt PointPerfect corrections. Nothing to do.
}

//----------------------------------------
// Set RTCM for base mode to defaults (1005/MSM4 1Hz & 1033 0.1Hz)
//----------------------------------------
void GNSS_MOSAIC::baseRtcmDefault()
{
    // Reset RTCM intervals to defaults
    for (int x = 0; x < MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS; x++)
        settings.mosaicMessageIntervalsRTCMv3Base[x] = mosaicRTCMv3MsgIntervalGroups[x].defaultInterval;

    // Reset RTCM enabled to defaults
    for (int x = 0; x < MAX_MOSAIC_RTCM_V3_MSG; x++)
        settings.mosaicMessageEnabledRTCMv3Base[x] = mosaicMessagesRTCMv3[x].defaultEnabled;
}

//----------------------------------------
// Reset to Low Bandwidth Link (MSM4 0.5Hz & 1005/1033 0.1Hz)
//----------------------------------------
void GNSS_MOSAIC::baseRtcmLowDataRate()
{
    // Reset RTCM intervals to defaults
    for (int x = 0; x < MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS; x++)
        settings.mosaicMessageIntervalsRTCMv3Base[x] = mosaicRTCMv3MsgIntervalGroups[x].defaultInterval;

    // Reset RTCM enabled to defaults
    for (int x = 0; x < MAX_MOSAIC_RTCM_V3_MSG; x++)
        settings.mosaicMessageEnabledRTCMv3Base[x] = mosaicMessagesRTCMv3[x].defaultEnabled;

    // Now update intervals and enabled for the selected messages
    int msg = getRtcmMessageNumberByName("RTCM1005");
    settings.mosaicMessageEnabledRTCMv3Base[msg] = 1;
    settings.mosaicMessageIntervalsRTCMv3Base[mosaicMessagesRTCMv3[msg].intervalGroup] =
        10.0; // Interval = 10.0s = 0.1Hz

    msg = getRtcmMessageNumberByName("MSM4");
    settings.mosaicMessageEnabledRTCMv3Base[msg] = 1;
    settings.mosaicMessageIntervalsRTCMv3Base[mosaicMessagesRTCMv3[msg].intervalGroup] = 2.0; // Interval = 2.0s = 0.5Hz

    msg = getRtcmMessageNumberByName("RTCM1033");
    settings.mosaicMessageEnabledRTCMv3Base[msg] = 1;
    settings.mosaicMessageIntervalsRTCMv3Base[mosaicMessagesRTCMv3[msg].intervalGroup] =
        10.0; // Interval = 10.0s = 0.1Hz
}

//----------------------------------------
// Connect to GNSS and identify particulars
//----------------------------------------
void GNSS_MOSAIC::begin()
{
    // On Facet mosaic (X5):
    //   COM1 is connected to the ESP32 for: Encapsulated RTCMv3 + SBF + NMEA, plus L-Band
    //   COM2 is connected to the RADIO port
    //   COM3 is connected to the DATA port
    //   COM4 is connected to the ESP32 for config
    //   (The comments on the schematic are out of date)

    // On Flex (X5 without IMU, with Ethernet):
    //   COM1 is connected to the ESP32 UART1 for: Encapsulated RTCMv3 + SBF + NMEA
    //   COM2 is connected to LoRa or 4-pin JST (switched by SW4)
    //   COM3 can be connected to ESP32 UART2 (switched by SW3)
    //   COM4 can be connected to ESP32 UART0 (switched by SW2)
    // We need to do everything through COM1: configure, transfer RTCM, receive NMEA
    // We need to Encapsulate RTCMv3 and NMEA in SBF format. Both SBF and NMEA messages start with "$".
    // The alternative would be to add a 'hybrid' parser to the SEMP which can disambiguate SBF and NMEA

    // On Flex (X5 with IMU):
    //   COM1 is connected to the ESP32 UART1 for: Encapsulated RTCMv3 + SBF + NMEA
    //   COM2 is connected to LoRa or 4-pin JST (switched by SW4)
    //   COM3 is N/C (ESP32 UART2 is connected to the IMU)
    //   COM4 TX provides data to the IMU - configured by setTilt

    // On Flex G5 P3 - with or without tilt - we have some big challenges to solve...
    // The G5 P3 has only two accessible UARTs:
    //   COM2 is dedicated to Radio
    //   We need to use COM1 for everything else
    // On Flex G5 P3 with Tilt: UART1 TX is connected to IM19 UART2 RX
    //   So we need to output GGA, GST and RMC at 5Hz on COM1 at 115200 baud
    //   and hope that the IM19 can tolerate any other enabled messages.
    //   It won't be a great user experience...
    // Adding support for G5 P3 is TODO

    if (productVariant == RTK_FACET_MOSAIC)
    {
        if (serial2GNSS == nullptr)
        {
            systemPrintln("GNSS UART 2 not started");
            return;
        }

        if (isPresent() == false) // Detect if the module is present
            return;

        int retries = 0;
        int retryLimit = 3;

        // Set COM1 baud rate. X5 defaults to 115200. Settings default to 230400bps
        while (!setBaudRateComm(settings.dataPortBaud))
        {
            if (retries == retryLimit)
                break;
            retries++;
            sendWithResponse(serial2GNSS, "SSSSSSSSSSSSSSSSSSSS\n\r", "COM4>"); // Send escape sequence
        }

        if (retries == retryLimit)
        {
            systemPrintln("Could not set mosaic-X5 COM1 baud!");
            return;
        }

        updateSD(); // Check card size and free space

        _receiverSetupSeen = false;

        // Request the ReceiverSetup SBF block using a esoc (exeSBFOnce) command on COM4
        String request = "esoc,COM4,ReceiverSetup\n\r";
        serial2GNSS->write(request.c_str(), request.length());

        // Wait for up to 5 seconds for the Receiver Setup
        waitSBFReceiverSetup(serial2GNSS, 5000);

        if (_receiverSetupSeen) // Check 5902 ReceiverSetup was seen
        {
            systemPrintln("GNSS mosaic-X5 online");

            // Check firmware version and print info
            printModuleInfo();
            online.gnss = true;
        }
        else
            systemPrintln("GNSS mosaic-X5 offline!");
    }
    else if (productVariant == RTK_FACET_FP)
    {
        if (serialGNSS == nullptr)
        {
            systemPrintln("GNSS UART not started");
            return;
        }

        if (isPresent() == false) // Detect if the module is present
            return;

        // Set COM2 (Radio) protocol(s) is handled by correctionUpdateSource()

        updateSD(); // Check card size and free space

        _receiverSetupSeen = false;

        _isBlocking = true; // Suspend the GNSS read task

        // Request the ReceiverSetup SBF block using a esoc (exeSBFOnce) command on COM1
        String request = "esoc,COM1,ReceiverSetup\n\r";
        serialGNSS->write(request.c_str(), request.length());

        // Wait for up to 5 seconds for the Receiver Setup
        waitSBFReceiverSetup(serialGNSS, 5000);

        _isBlocking = false;

        if (_receiverSetupSeen) // Check 5902 ReceiverSetup was seen
        {
            systemPrintln("GNSS mosaic-X5 online");

            // Check firmware version and print info
            printModuleInfo();
            online.gnss = true;
        }
        else
            systemPrintln("GNSS mosaic-X5 offline!");
    }
    else
        systemPrintln("MOSAIC begin: Uncaught platform");
}

//----------------------------------------
// Setup TM2 time stamp input as need
// Outputs:
//   Returns true when an external event occurs and false if no event
//----------------------------------------
bool GNSS_MOSAIC::beginExternalEvent()
{
    // sep (Set Event Parameters) sets polarity
    // SBF ExtEvent contains the event timing
    // SBF ExtEventPVTCartesian contains the position at the time of the event
    // ExtEvent+ExtEventPVTCartesian gets its own logging stream (MOSAIC_SBF_EXTEVENT_STREAM)
    // TODO : make delay configurable

    // Note: You can't disable events via sep. Event cannot be set to "none"...
    //       All you can do is disable the ExtEvent stream

    if (settings.dataPortChannel != MUX_PPS_EVENTTRIGGER)
        return (true); // No need to configure PPS if port is not selected

    String setting;
    if (settings.externalEventPolarity == false)
        setting = String("sep,EventA,Low2High,0\n\r");
    else
        setting = String("sep,EventA,High2Low,0\n\r");

    return sendWithResponse(setting, "EventParameters");
}

//----------------------------------------
// Setup the timepulse output on the PPS pin for external triggering
// Outputs
//   Returns true if the pin was successfully setup and false upon
//   failure
//----------------------------------------
bool GNSS_MOSAIC::setPPS()
{
    if ((productVariant == RTK_FACET_MOSAIC) && (settings.dataPortChannel != MUX_PPS_EVENTTRIGGER))
        return (true); // No need to configure PPS if port is not selected

    // Call setPPSParameters

    // Note: on Facet FP, we should probably always enable PPS as it is linked to the green LED.
    // But, for now, only enable it if needed.

    // Are pulses enabled / needed?
    if (settings.enableExternalPulse || settings.enableTiltCompensation) // IM19 needs PPS
    {
        // Find the current pulse Interval
        int i;
        for (i = 0; i < MAX_MOSAIC_PPS_INTERVALS; i++)
        {
            if (settings.externalPulseTimeBetweenPulse_us == mosaicPPSIntervals[i].interval_us)
                break;
        }

        if (i == MAX_MOSAIC_PPS_INTERVALS) // pulse interval not found!
        {
            settings.externalPulseTimeBetweenPulse_us =
                mosaicPPSIntervals[MOSAIC_PPS_INTERVAL_SEC1].interval_us; // Default to sec1
            i = MOSAIC_PPS_INTERVAL_SEC1;
        }

        String interval = String(mosaicPPSIntervals[i].name);
        String polarity = (settings.externalPulsePolarity ? String("Low2High") : String("High2Low"));
        String width = String(((float)settings.externalPulseLength_us) / 1000.0);
        String setting = String("spps," + interval + "," + polarity + ",0.0,UTC,60," + width + "\n\r");
        return (sendWithResponse(setting, "PPSParameters"));
    }

    // Pulses are disabled
    return (sendWithResponse("spps,off\n\r", "PPSParameters"));
}

//----------------------------------------
bool GNSS_MOSAIC::checkNMEARates()
{
    return (isNMEAMessageEnabled("GGA") && isNMEAMessageEnabled("GSA") && isNMEAMessageEnabled("GST") &&
            isNMEAMessageEnabled("GSV") && isNMEAMessageEnabled("RMC"));
}

//----------------------------------------
bool GNSS_MOSAIC::checkPPPRates()
{
    if (settings.enableLoggingRINEX)
        return true;

    // Determine which state we are in
    // Rover: PPP logging enables RTCM1019/1020/1042/1046/MSM4 (see menuMessages() options 11/12)
    // Base: PPP logging relies on the base station's RTCM1019/1020/1046 messages
    return (getActiveRtcmMessageCount() == (inRoverMode() ? 5 : 3));
}

// Enable / disable RINEX logging
//----------------------------------------
bool GNSS_MOSAIC::setLogging()
{
    bool response = true;
    String setting;

    // Configure logging
    if ((settings.enableLogging == true) || (settings.enableLoggingRINEX == true))
    {
        // Stop logging if the disk is full
        response &= sendWithResponse("sdfa,DSK1,StopLogging\n\r", "DiskFullAction");
        setting = String("sfn,DSK1," + String(mosaicFileDurations[settings.RINEXFileDuration].namingType) + "\n\r");
        response &= sendWithResponse(setting, "FileNaming");
        response &= sendWithResponse("suoc,off\n\r", "MSDOnConnect");
        response &= sendWithResponse("emd,DSK1,Mount\n\r", "ManageDisk");
    }

    if (settings.enableLoggingRINEX)
    {
        setting = String("srxl,DSK1," + String(mosaicFileDurations[settings.RINEXFileDuration].name) + "," +
                         String(mosaicObsIntervals[settings.RINEXObsInterval].name) + ",all\n\r");
        response &= sendWithResponse(setting, "RINEXLogging", 1000, 100);
    }
    else
    {
        // Disable the DSK1 NMEA streams if settings.enableLogging is not enabled
        setting = String("srxl,DSK1,none\n\r");
        response &= sendWithResponse(setting, "RINEXLogging");
    }

    if (settings.enableExternalHardwareEventLogging)
    {
        setting = String("sso,Stream" + String(MOSAIC_SBF_EXTEVENT_STREAM) +
                         ",DSK1,ExtEvent+ExtEventPVTCartesian,OnChange\n\r");
        response &= sendWithResponse(setting, "SBFOutput");
    }
    else
    {
        // Disable the ExtEvent stream if settings.enableExternalHardwareEventLogging is not enabled
        setting = String("sso,Stream" + String(MOSAIC_SBF_EXTEVENT_STREAM) + ",none,none,off\n\r");
        response &= sendWithResponse(setting, "SBFOutput");
    }

    return response;
}

// On platforms that support / need it (i.e. mosaic-X5), refresh the
// COM port by sending an escape sequence or similar to make the
// GNSS snap out of it...
// Outputs:
//   Returns true if successful and false upon failure
bool GNSS_MOSAIC::comPortRefresh()
{
    if (productVariant == RTK_FACET_MOSAIC)
    {
        if (serial2GNSS)
        {
            return sendWithResponse(serial2GNSS, "SSSSSSSSSSSSSSSSSSSS\n\r", "COM4>"); // Send escape sequence
        }
    }
    else if (productVariant == RTK_FACET_FP)
    {
        if (serialGNSS)
        {
            return sendWithResponse(serialGNSS, "SSSSSSSSSSSSSSSSSSSS\n\r", "COM1>"); // Send escape sequence
        }
    }
    else
        systemPrintln("comPortRefresh: Uncaught platform");
    return true;
}

//----------------------------------------
// Configure specific aspects of the receiver for NTP mode
//----------------------------------------
bool GNSS_MOSAIC::configureNtpMode()
{
    return false;
}

//----------------------------------------
// Configure mosaic-X5 COM1 for Encapsulated RTCMv3 + SBF + NMEA
//----------------------------------------
bool GNSS_MOSAIC::configureGNSSCOM()
{
    // Configure COM1. NMEA and RTCMv3 will be encapsulated in SBF format.
    // Older firmware could add the raw L-Band beam (LBandBeam1) to COM1. Setting the full list removes it.
    String setting = String("sdio,COM1,auto,RTCMv3+SBF+NMEA+Encapsulate\n\r");
    bool result = sendWithResponse(setting, "DataInOut");

    // Older firmware could leave the L-Band demodulator running. Turn it off.
    result &= sendWithResponse("slsm,off\n\r", "LBandSelectMode");
    return result;
}

//----------------------------------------
// Setup the general configuration of the GNSS
// Not Rover or Base specific (ie, baud rates)
// Outputs:
//   Returns true if successfully configured and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::configure()
{
    // Attempt 3 tries on MOSAICX5 config
    for (int x = 0; x < 3; x++)
    {
        if (configureOnce() == true)
            return (true);
    }

    systemPrintln("mosaic-X5 failed to configure");
    return (false);
}

//----------------------------------------
// Configure the Base
// Outputs:
//   Returns true if successfully configured and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::configureBase()
{
    if (settings.fixedBase == false && gnssInBaseSurveyInMode())
        return (true); // No changes needed

    if (settings.fixedBase == true)
    {
        // 0 - Unknown, 1 - Rover, 2 - Base Survey In, 3 - Base Fixed Geodetic, 4 - Base Fixed Cartesian
        int currentMode = getMode();
        if (currentMode == 3 && settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
            return (true); // No changes needed
        if (currentMode == 4 && settings.fixedBaseCoordinateType == COORD_TYPE_ECEF)
            return (true); // No changes needed
    }

    // Assume we are changing from Rover to Base, request any additional config changes

    bool response = true;

    // Set the model to static for Base mode
    response &= setModel(MOSAIC_DYN_MODEL_STATIC);

    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE);

    if (response == false)
    {
        systemPrintln("mosaic-X5 Base failed to configure");
    }

    return (response);
}

//----------------------------------------
// Perform the GNSS configuration
// Outputs:
//   Returns true if successfully configured and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::configureOnce()
{
    /*
    Configure COM1
    Set minCN0
    Set elevationAngle
    Set Constellations

    NMEA Messages are enabled by enableNMEA
    RTCMv3 messages are enabled by setMessagesRTCMRover / setMessagesRTCMBase
    */

    bool response = true;

    // Configure COM1. NMEA and RTCMv3 will be encapsulated in SBF format
    response &= configureGNSSCOM();

    // COM2 is configured by setExternalCorrections

    // Configure USB1 for NMEA and RTCMv3. No L-Band. Not encapsulated.
    response &= sendWithResponse("sdio,USB1,auto,RTCMv3+NMEA\n\r", "DataInOut");

    // Output SBF PVTGeodetic and ReceiverTime on their own stream - on COM1 only
    // TODO : make the interval adjustable
    // TODO : do we need to enable SBF LBandTrackerStatus so we can get CN0 ?
    String setting =
        String("sso,Stream" + String(MOSAIC_SBF_PVT_STREAM) + ",COM1,PVTGeodetic+ReceiverTime,msec500\n\r");
    response &= sendWithResponse(setting, "SBFOutput");

    // Output SBF InputLink on its own stream - at 1Hz - on COM1 only
    setting = String("sso,Stream" + String(MOSAIC_SBF_INPUTLINK_STREAM) + ",COM1,InputLink,sec1\n\r");
    response &= sendWithResponse(setting, "SBFOutput");

    // Output SBF ChannelStatus, ReceiverStatus and DiskStatus on their own stream - at 0.5Hz - on COM1 only
    // For ChannelStatus: OnChange is too often. The message is typically 1000 bytes in size.
    // For DiskStatus: DiskUsage is slow to update. 0.5Hz is plenty fast enough.
    setting = String("sso,Stream" + String(MOSAIC_SBF_STATUS_STREAM) +
                     ",COM1,ChannelStatus+ReceiverStatus+DiskStatus,sec2\n\r");
    response &= sendWithResponse(setting, "SBFOutput");

    // Mark L5 as healthy
    response &= sendWithResponse("shm,Tracking,off\n\r", "HealthMask");
    response &= sendWithResponse("shm,PVT,off\n\r", "HealthMask");
    response &= sendWithResponse("snt,+GPSL5\n\r", "SignalTracking", 1000, 200);
    response &= sendWithResponse("snu,+GPSL5,+GPSL5\n\r", "SignalUsage", 1000, 200);

    // Increase NMEA lat + lon precision : 3 NrExtraDigits = 8 decimal places
    response &= sendWithResponse("snp,3\n\r", "NMEAPrecision");

    if (response == true)
    {
        online.gnss = true; // If we failed before, mark as online now

        systemPrintln("mosaic-X5 configuration updated");
    }
    else
        online.gnss = false; // Take it offline

    return (response);
}

//----------------------------------------
// Configure the Rover
// Outputs:
//   Returns true if successfully configured and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::configureRover()
{
    _surveyInAveraging = false; // Leaving survey-in

    if (gnssInRoverMode())
        return (true); // No changes needed

    // Assume we are changing from Base to Rover, request any additional config changes

    bool response = true;

    response &= sendWithResponse("spm,Rover,all,auto\n\r", "PVTMode");

    gnssConfigure(GNSS_CONFIG_FIX_RATE);
    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA);
    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER);

    if (response == false)
        systemPrintln("mosaic-X5 Rover failed to configure");

    return (response);
}

//----------------------------------------
// Configure the RTCM 1033 Antenna Description
//----------------------------------------
bool GNSS_MOSAIC::configureRtcm1033()
{
    if (present.rtcm1033AntennaDescription)
    {
        String setting =
            String("sao,Main,,,,\"" + String(settings.rtcm1033AntennaDescriptor) + "\",\"" +
                   String(settings.rtcm1033AntennaSerialNr) + "\"," + String(settings.rtcm1033AntennaSetupID) + "\n\r");
        return sendWithResponse(setting, "AntennaOffset");
    }

    return true; // Return true to clear configuration
}

//----------------------------------------
// Responds with the messages supported on this platform
// Inputs:
//   returnText: String to receive message names
// Returns message names in the returnText string
//----------------------------------------
void GNSS_MOSAIC::createMessageList(String &returnText)
{
    for (int messageNumber = 0; messageNumber < MAX_MOSAIC_NMEA_MSG; messageNumber++)
    {
        returnText += "messageStreamNMEA_" + String(mosaicMessagesNMEA[messageNumber].msgTextName) + "," +
                      String(settings.mosaicMessageStreamNMEA[messageNumber]) + ",";
    }
    for (int stream = 0; stream < MOSAIC_NUM_NMEA_STREAMS; stream++)
    {
        returnText +=
            "streamIntervalNMEA_" + String(stream) + "," + String(settings.mosaicStreamIntervalsNMEA[stream]) + ",";
    }
    for (int messageNumber = 0; messageNumber < MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS; messageNumber++)
    {
        returnText += "messageIntervalRTCMRover_" + String(mosaicRTCMv3MsgIntervalGroups[messageNumber].name) + "," +
                      String(settings.mosaicMessageIntervalsRTCMv3Rover[messageNumber]) + ",";
    }
    for (int messageNumber = 0; messageNumber < MAX_MOSAIC_RTCM_V3_MSG; messageNumber++)
    {
        returnText += "messageEnabledRTCMRover_" + String(mosaicMessagesRTCMv3[messageNumber].name) + "," +
                      (settings.mosaicMessageEnabledRTCMv3Rover[messageNumber] ? "true" : "false") + ",";
    }
}

//----------------------------------------
// Responds with the RTCM/Base messages supported on this platform
// Inputs:
//   returnText: String to receive message names
// Returns message names in the returnText string
//----------------------------------------
void GNSS_MOSAIC::createMessageListBase(String &returnText)
{
    for (int messageNumber = 0; messageNumber < MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS; messageNumber++)
    {
        returnText += "messageIntervalRTCMBase_" + String(mosaicRTCMv3MsgIntervalGroups[messageNumber].name) + "," +
                      String(settings.mosaicMessageIntervalsRTCMv3Base[messageNumber]) + ",";
    }
    for (int messageNumber = 0; messageNumber < MAX_MOSAIC_RTCM_V3_MSG; messageNumber++)
    {
        returnText += "messageEnabledRTCMBase_" + String(mosaicMessagesRTCMv3[messageNumber].name) + "," +
                      (settings.mosaicMessageEnabledRTCMv3Base[messageNumber] ? "true" : "false") + ",";
    }
}

//----------------------------------------
void GNSS_MOSAIC::debuggingDisable()
{
    // TODO
}

//----------------------------------------
void GNSS_MOSAIC::debuggingEnable()
{
    // TODO
}

//----------------------------------------
// Restore the GNSS to the factory settings
//----------------------------------------
void GNSS_MOSAIC::factoryReset()
{
    unsigned long start = millis();
    bool result = sendWithResponse("eccf,RxDefault,Boot\n\r", "CopyConfigFile", 5000);
    if (settings.debugGnss)
        systemPrintf("factoryReset: sendWithResponse eccf,RxDefault,Boot returned %s after %d ms\r\n",
                     result ? "true" : "false", millis() - start);

    start = millis();
    result = sendWithResponse("eccf,RxDefault,Current\n\r", "CopyConfigFile", 5000);
    if (settings.debugGnss)
        systemPrintf("factoryReset: sendWithResponse eccf,RxDefault,Current returned %s after %d ms\r\n",
                     result ? "true" : "false", millis() - start);
}

//----------------------------------------
uint16_t GNSS_MOSAIC::fileBufferAvailable()
{
    // TODO
    return 0;
}

//----------------------------------------
uint16_t GNSS_MOSAIC::fileBufferExtractData(uint8_t *fileBuffer, int fileBytesToRead)
{
    // TODO
    return 0;
}

//----------------------------------------
// Start the base using fixed coordinates
// Outputs:
//   Returns true if successfully started and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::fixedBaseStart()
{
    _surveyInAveraging = false; // Leaving survey-in

    // If we are already in the appropriate base mode, using the current coordinates, no changes needed
    // 0 - Unknown, 1 - Rover, 2 - Base Survey In, 3 - Base Fixed Geodetic, 4 - Base Fixed Cartesian
    int currentMode = getMode();
    bool modeMatches = (currentMode == 3 && settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC) ||
                       (currentMode == 4 && settings.fixedBaseCoordinateType == COORD_TYPE_ECEF);
    if (modeMatches && gnssFixedBaseCoordinatesApplied())
        return (true); // No changes needed

    bool response = true;

    // TODO: support alternate Datums (ETRS89, NAD83, NAD83_PA, NAD83_MA, GDA94, GDA2020)
    if (settings.fixedBaseCoordinateType == COORD_TYPE_ECEF)
    {
        char pos[100];
        snprintf(pos, sizeof(pos), "sspc,Cartesian1,%.4f,%.4f,%.4f,WGS84\n\r", settings.fixedEcefX, settings.fixedEcefY,
                 settings.fixedEcefZ);
        response &= sendWithResponse(pos, "StaticPosCartesian");
        response &= sendWithResponse("spm,Static,,Cartesian1\n\r", "PVTMode");
    }
    else if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
    {
        // Add height of instrument (HI) to fixed altitude
        // https://www.e-education.psu.edu/geog862/node/1853
        // For example, if HAE is at 100.0m, + 2m stick + 73mm APC = 102.073
        float totalFixedAltitude =
            settings.fixedAltitude + ((settings.antennaHeight_mm + settings.antennaPhaseCenter_mm) / 1000.0);
        char pos[100];
        snprintf(pos, sizeof(pos), "sspg,Geodetic1,%.8f,%.8f,%.4f,WGS84\n\r", settings.fixedLat, settings.fixedLong,
                 totalFixedAltitude);
        response &= sendWithResponse(pos, "StaticPosGeodetic");
        response &= sendWithResponse("spm,Static,,Geodetic1\n\r", "PVTMode");
    }

    if (response == false)
        systemPrintln("Fixed base start failed");

    return (response);
}

//----------------------------------------
// Check if given GNSS fix rate is allowed
// Rates are expressed in ms between fixes.
//----------------------------------------

bool GNSS_MOSAIC::fixRateIsAllowed(uint32_t fixRateMs)
{
    // TODO
    if (fixRateMs != 1000)
        return (false);
    return (true);
}

// Return minimum in milliseconds
uint32_t GNSS_MOSAIC::fixRateGetMinimumMs()
{
    // TODO
    return (1000);
}

// Return maximum in milliseconds
uint32_t GNSS_MOSAIC::fixRateGetMaximumMs()
{
    // TODO
    return (1000);
}

//----------------------------------------
// Return the number of active/enabled messages
//----------------------------------------
uint8_t GNSS_MOSAIC::getActiveMessageCount()
{
    uint8_t count = 0;

    for (int x = 0; x < MAX_MOSAIC_NMEA_MSG; x++)
        if (settings.mosaicMessageStreamNMEA[x] > 0)
            count++;

    count += getActiveRtcmMessageCount();

    return (count);
}
uint8_t GNSS_MOSAIC::getActiveRtcmMessageCount()
{
    uint8_t count = 0;

    // Determine which state we are in
    if (inRoverMode() == true)
    {
        for (int x = 0; x < MAX_MOSAIC_RTCM_V3_MSG; x++)
            if (settings.mosaicMessageEnabledRTCMv3Rover[x] > 0)
                count++;
    }
    else
    {
        for (int x = 0; x < MAX_MOSAIC_RTCM_V3_MSG; x++)
            if (settings.mosaicMessageEnabledRTCMv3Base[x] > 0)
                count++;
    }

    return (count);
}

//----------------------------------------
// Get the altitude
// Outputs:
//   Returns the altitude in meters or zero if the GNSS is offline
//----------------------------------------
double GNSS_MOSAIC::getAltitude()
{
    // _altitude contains the Ellipsoidal height (meters) from SBF Block 4007
    // We don't need to adjust for the Geoidal Separation (Undulation)
    return _altitude;
}

//----------------------------------------
// Returns the carrier solution or zero if not online
//----------------------------------------
uint8_t GNSS_MOSAIC::getCarrierSolution()
{
    // Bits 0-3: type of PVT solution:
    //     0: No GNSS PVT available
    //     1: Stand-Alone PVT
    //     2: Differential PVT
    //     3: Fixed location
    //     4: RTK with fixed ambiguities
    //     5: RTK with float ambiguities
    //     6: SBAS aided PVT
    //     7: moving-base RTK with fixed ambiguities
    //     8: moving-base RTK with float ambiguities
    //     9: Reserved
    //     10: Precise Point Positioning (PPP)
    //     12: Reserved

    if (_fixType == 4)
        return 2; // RTK Fix
    if (_fixType == 5)
        return 1; // RTK Float
    return 0;
}

//----------------------------------------
// Get the COM port baud rate
// Outputs:
//   Returns 0 if the get fails
// (mosaic COM2 is connected to the Radio connector)
//----------------------------------------
uint32_t GNSS_MOSAIC::getCOMBaudRate(uint8_t port) // returns 0 if the get fails
{
    char response[40];
    String setting = "gcs,COM" + String(port) + "\n\r";
    if (!sendWithResponse(setting, "COMSettings", 1000, 25, &response[0], sizeof(response)))
        return 0;
    int baud = 0;
    char *ptr = strstr(response, ", baud");
    if (ptr == nullptr)
        return 0;
    ptr += strlen(", baud");
    sscanf(ptr, "%d,", &baud);
    return (uint32_t)baud;
}

//----------------------------------------
// On Facet Mosaic: COM3 is connected to the Data connector - via the multiplexer
// Outputs:
//   Returns 0 if the get fails
//----------------------------------------
uint32_t GNSS_MOSAIC::getDataBaudRate()
{
    return getCOMBaudRate(3);
}

//----------------------------------------
// Returns the day number or zero if not online
//----------------------------------------
uint8_t GNSS_MOSAIC::getDay()
{
    return _day;
}

//----------------------------------------
// Return the number of milliseconds since GNSS data was last updated
//----------------------------------------
uint16_t GNSS_MOSAIC::getFixAgeMilliseconds()
{
    return (millis() - _pvtArrivalMillis);
}

//----------------------------------------
// Returns the fix type or zero if not online
//----------------------------------------
uint8_t GNSS_MOSAIC::getFixType()
{
    // Bits 0-3: type of PVT solution:
    //     0: No GNSS PVT available
    //     1: Stand-Alone PVT
    //     2: Differential PVT
    //     3: Fixed location
    //     4: RTK with fixed ambiguities
    //     5: RTK with float ambiguities
    //     6: SBAS aided PVT
    //     7: moving-base RTK with fixed ambiguities
    //     8: moving-base RTK with float ambiguities
    //     9: Reserved
    //     10: Precise Point Positioning (PPP)
    //     12: Reserved
    return _fixType;
}

//----------------------------------------
// Returns the geoidal separation in meters or zero if the GNSS is offline
//----------------------------------------
double GNSS_MOSAIC::getGeoidalSeparation()
{
    return _geoidalSeparation;
}

//----------------------------------------
// Returns the hours of 24 hour clock or zero if not online
//----------------------------------------
uint8_t GNSS_MOSAIC::getHour()
{
    return _hour;
}

//----------------------------------------
// Get the horizontal position accuracy
// Outputs:
//   Returns the horizontal position accuracy or zero if offline
//----------------------------------------
float GNSS_MOSAIC::getHorizontalAccuracy()
{
    // Return the lower of the two Lat/Long deviations
    if ((_latStdDev > 999.0) || (_lonStdDev > 999.0))
        return _horizontalAccuracy;
    if (_latStdDev < _lonStdDev)
        return _latStdDev;
    return _lonStdDev;
}

//----------------------------------------
const char *GNSS_MOSAIC::getId()
{
    return gnssUniqueId;
}

//----------------------------------------
// Get the latitude value
// Outputs:
//   Returns the latitude value or zero if not online
//----------------------------------------
double GNSS_MOSAIC::getLatitude()
{
    return _latitude;
}

//----------------------------------------
// Query GNSS for current leap seconds
//----------------------------------------
uint8_t GNSS_MOSAIC::getLeapSeconds()
{
    return _leapSeconds;
}

//----------------------------------------
// Return the type of logging that matches the enabled messages - drives the logging icon
//----------------------------------------
uint8_t GNSS_MOSAIC::getLoggingType()
{
    LoggingType logType = LOGGING_CUSTOM;

    int messageCount = getActiveMessageCount();
    if (messageCount == 5 || messageCount == 8 || messageCount == 10) // NMEA 5. Base RTCM 3. Rover PPP RTCM 5.
    {
        if (checkNMEARates())
        {
            logType = LOGGING_STANDARD;

            if (checkPPPRates())
                logType = LOGGING_PPP;
        }
    }

    return ((uint8_t)logType);
}

//----------------------------------------
// Get the longitude value
// Outputs:
//   Returns the longitude value or zero if not online
//----------------------------------------
double GNSS_MOSAIC::getLongitude()
{
    return _longitude;
}

//----------------------------------------
// Returns two digits of milliseconds or zero if not online
//----------------------------------------
uint8_t GNSS_MOSAIC::getMillisecond()
{
    return _millisecond;
}

//----------------------------------------
// Returns minutes or zero if not online
//----------------------------------------
uint8_t GNSS_MOSAIC::getMinute()
{
    return _minute;
}

//----------------------------------------
// Returns the current mode: Base/Rover/etc
// 0 - Unknown, 1 - Rover, 2 - Base Survey In, 3 - Base Fixed Geodetic, 4 - Base Fixed Cartesian
//----------------------------------------
uint8_t GNSS_MOSAIC::getMode()
{
    // Example responses to gpm:
    // PVTMode, Rover, StandAlone+SBAS+DGNSS+RTKFloat+RTKFixed, auto
    // PVTMode, Static, StandAlone+SBAS+DGNSS+RTKFloat+RTKFixed, auto
    // PVTMode, Static, StandAlone+SBAS+DGNSS+RTKFloat+RTKFixed, Geodetic1
    // PVTMode, Static, StandAlone+SBAS+DGNSS+RTKFloat+RTKFixed, Cartesian1

    char receiverResponse[500];
    // Send gpm, look for correct PVTMode response, and store the entire response for searching later
    if (sendWithResponse("gpm\n\r", "PVTMode", 1000, 25, receiverResponse, sizeof(receiverResponse)) == true)
    {
        if (strnstr(receiverResponse, "Cartesian", sizeof(receiverResponse)) != nullptr) // Found
        {
            Serial.println("Mode: Base fixed Cartesian");
            return (4);
        }
        if (strnstr(receiverResponse, "Geodetic", sizeof(receiverResponse)) != nullptr) // Found
        {
            Serial.println("Mode: Base fixed Geodetic");
            return (3);
        }
        if (strnstr(receiverResponse, "Static", sizeof(receiverResponse)) != nullptr) // Found
        {
            Serial.println("Mode: Base survey-in");
            return (2);
        }
        if (strnstr(receiverResponse, "Rover", sizeof(receiverResponse)) != nullptr) // Found
        {
            Serial.println("Mode: Rover");
            return (1);
        }
    }

    return 0; // Unknown
}

//----------------------------------------
// Returns month number or zero if not online
//----------------------------------------
uint8_t GNSS_MOSAIC::getMonth()
{
    return _month;
}

//----------------------------------------
// Returns nanoseconds or zero if not online
//----------------------------------------
uint32_t GNSS_MOSAIC::getNanosecond()
{
    // mosaicX5 does not have nanosecond, but it does have millisecond (from ToW)
    return _millisecond * 1000000L; // Convert to ns
}

//----------------------------------------
// Given the name of a message, return the array number
//----------------------------------------
int GNSS_MOSAIC::getNMEAMessageNumberByName(const char *msgName)
{
    for (int x = 0; x < MAX_MOSAIC_NMEA_MSG; x++)
    {
        if (strcmp(mosaicMessagesNMEA[x].msgTextName, msgName) == 0)
            return (x);
    }

    systemPrintf("getNMEAMessageNumberByName: %s not found\r\n", msgName);
    return (0);
}

//----------------------------------------
// Mosaic COM2 is connected to the Radio connector
// Outputs:
//   Returns 0 if the get fails
//----------------------------------------
uint32_t GNSS_MOSAIC::getRadioBaudRate()
{
    return (getCOMBaudRate(2));
}

//----------------------------------------
// Returns the seconds between solutions
//----------------------------------------
double GNSS_MOSAIC::getRateS()
{
    // The intervals of NMEA and RTCM can be set independently
    // What value should we return?
    // TODO!
    return (1.0);
}

//----------------------------------------
const char *GNSS_MOSAIC::getRtcmDefaultString()
{
    return ((char *)"1005/MSM4 1Hz & 1033 0.1Hz");
}

//----------------------------------------
const char *GNSS_MOSAIC::getRtcmLowDataRateString()
{
    return ((char *)"MSM4 0.5Hz & 1005/1033 0.1Hz");
}

//----------------------------------------
// Given the name of a message, return the array number
//----------------------------------------
int GNSS_MOSAIC::getRtcmMessageNumberByName(const char *msgName)
{
    for (int x = 0; x < MAX_MOSAIC_RTCM_V3_MSG; x++)
    {
        if (strcmp(mosaicMessagesRTCMv3[x].name, msgName) == 0)
            return (x);
    }

    systemPrintf("getRtcmMessageNumberByName: %s not found\r\n", msgName);
    return (0);
}

//----------------------------------------
// Returns the number of satellites in view or zero if offline
//----------------------------------------
uint8_t GNSS_MOSAIC::getSatellitesInView()
{
    return _satellitesInView;
}

//----------------------------------------
// Returns seconds or zero if not online
//----------------------------------------
uint8_t GNSS_MOSAIC::getSecond()
{
    return _second;
}

//----------------------------------------
// Get the survey-in mean accuracy
// Outputs:
//   Returns the mean accuracy or zero (0)
//----------------------------------------
float GNSS_MOSAIC::getSurveyInMeanAccuracy()
{
    // Not supported on the mosaicX5
    // Return the current HPA instead
    return _horizontalAccuracy;
}

//----------------------------------------
// Return the number of seconds the survey-in process has been running
//----------------------------------------
int GNSS_MOSAIC::getSurveyInObservationTime()
{
    int elapsedSeconds = (millis() - _autoBaseStartTimer) / 1000;
    return (elapsedSeconds);
}

//----------------------------------------
// Returns timing accuracy or zero if not online
//----------------------------------------
uint32_t GNSS_MOSAIC::getTimeAccuracy()
{
    // Standard deviation of the receiver clock offset
    // Return ns in uint32_t form
    // Note the RxClkBias will be a sawtooth unless clock steering is enabled
    // See setTimingSystem
    // Note : only relevant for NTP with TP interrupts
    uint32_t nanos = (uint32_t)fabs(_clkBias_ms * 1000000.0);
    return nanos;
}

//----------------------------------------
// Sets the pieces of the version number
//----------------------------------------
bool GNSS_MOSAIC::getVersion(uint16_t &major, uint8_t &minor, uint8_t &patch, uint8_t &revision)
{
    if (online.gnss)
    {
        major = _versionMajor;
        minor = _versionMinor;
        patch = _versionPatch;
        revision = _versionRevision;
        return (true);
    }
    return (false);
}

//----------------------------------------
// Returns full year, ie 2023, not 23.
//----------------------------------------
uint16_t GNSS_MOSAIC::getYear()
{
    return _year;
}

//----------------------------------------
// Returns true if the device is in Base Fixed mode
//----------------------------------------
bool GNSS_MOSAIC::gnssInBaseFixedMode()
{
    // 0 - Unknown, 1 - Rover, 2 - Base Survey In, 3 - Base Fixed Geodetic, 4 - Base Fixed Cartesian
    int currentMode = getMode();
    if (currentMode == 3 || currentMode == 4)
        return (true);
    return (false);
}
//----------------------------------------
// Returns true if the device is in Base Survey In mode
//----------------------------------------
bool GNSS_MOSAIC::gnssInBaseSurveyInMode()
{
    // 0 - Unknown, 1 - Rover, 2 - Base Survey In, 3 - Base Fixed Geodetic, 4 - Base Fixed Cartesian
    if (getMode() == 2)
        return (true);
    return (false);
}
//----------------------------------------
// Returns true if the device is in Rover mode
//----------------------------------------
bool GNSS_MOSAIC::gnssInRoverMode()
{
    // 0 - Unknown, 1 - Rover, 2 - Base Survey In, 3 - Base Fixed Geodetic, 4 - Base Fixed Cartesian
    if (getMode() == 1)
        return (true);
    return (false);
}

//----------------------------------------
// Returns true if the antenna is shorted
//----------------------------------------
bool GNSS_MOSAIC::isAntennaShorted()
{
    return _antennaIsShorted;
}

//----------------------------------------
// Returns true if the antenna is shorted
//----------------------------------------
bool GNSS_MOSAIC::isAntennaOpen()
{
    return _antennaIsOpen;
}

//----------------------------------------
bool GNSS_MOSAIC::isBlocking()
{
    // Facet mosaic is non-blocking. It has exclusive access to COM4
    // Facet FP (mosaic) is blocking. Suspend the GNSS read task only if needed
    return _isBlocking && (productVariant == RTK_FACET_FP);
}

//----------------------------------------
// Date is confirmed once we have GNSS fix
//----------------------------------------
bool GNSS_MOSAIC::isConfirmedDate()
{
    // UM980 doesn't have this feature. Check for valid date.
    return _validDate;
}

//----------------------------------------
// Date is confirmed once we have GNSS fix
//----------------------------------------
bool GNSS_MOSAIC::isConfirmedTime()
{
    // UM980 doesn't have this feature. Check for valid time.
    return _validTime;
}

//----------------------------------------
// Return true if GNSS receiver has a higher quality DGPS fix than 3D
//----------------------------------------
bool GNSS_MOSAIC::isDgpsFixed()
{
    // 2: Differential PVT
    // 6: SBAS aided PVT
    if ((_fixType == 2) || (_fixType == 6))
        return (true);
    return (false);
}

//----------------------------------------
// Returns 0 if corrections can not be arriving on the selected port
// Returns 2 if corrections truly are arriving on the selected port
//----------------------------------------
int GNSS_MOSAIC::isExternalCorrectionActive(uint8_t port)
{
    // FPM and Facet mosaic only support corrections on COM2
    // Ignore port
    if (_externalCorrectionsEnabled < 1)
        return 0;

    if (_radioExtBytesReceived_millis > 0) // Avoid a false positive
    {
        // Return true if _radioExtBytesReceived_millis increased
        // in the last settings.correctionsSourcesLifetime_s
        if ((millis() - _radioExtBytesReceived_millis) < (settings.correctionsSourcesLifetime_s * 1000))
            return 2;
    }

    return 0;
}

//----------------------------------------
// Some functions merely need to know if we have an RTK Float.
// This function checks to see if the given platform has reached sufficient
// fix type to be considered valid.
//----------------------------------------
bool GNSS_MOSAIC::isFixed()
{
    // Bits 0-3: type of PVT solution:
    // 0: No GNSS PVT available
    // 1: Stand-Alone PVT
    // 2: Differential PVT
    // 3: Fixed location
    // 4: RTK with fixed ambiguities
    // 5: RTK with float ambiguities
    // 6: SBAS aided PVT
    // 7: moving-base RTK with fixed ambiguities
    // 8: moving-base RTK with float ambiguities
    // 9: Reserved
    // 10: Precise Point Positioning (PPP)
    // 12: Reserved
    return (_fixType > 0);
}

//----------------------------------------
// Used in tpISR() for time pulse synchronization
//----------------------------------------
bool GNSS_MOSAIC::isFullyResolved()
{
    return _fullyResolved; // PVT FINETIME
}

//----------------------------------------
bool GNSS_MOSAIC::isNMEAMessageEnabled(const char *msgName)
{
    int msg = getNMEAMessageNumberByName(msgName);
    return (settings.mosaicMessageStreamNMEA[msg] > 0);
}

//----------------------------------------
bool GNSS_MOSAIC::isPppConverged()
{
    // 10: Precise Point Positioning (PPP) ? Is this what we want? TODO
    return (_fixType == 10);
}

//----------------------------------------
bool GNSS_MOSAIC::isPppConverging()
{
    // 10: Precise Point Positioning (PPP) ? Is this what we want? TODO
    return (_fixType == 10);
}

//----------------------------------------
// Some functions merely need to know if we have an RTK Float.
// This function checks to see if the given platform has reached sufficient
// fix type to be considered valid.
//----------------------------------------
bool GNSS_MOSAIC::isRTKFix()
{
    // 4: RTK with fixed ambiguities
    return (_fixType == 4);
}

//----------------------------------------
// Some functions merely need to know if we have an RTK Float.
// This function checks to see if the given platform has reached sufficient
// fix type to be considered valid.
//----------------------------------------
bool GNSS_MOSAIC::isRTKFloat()
{
    // 5: RTK with float ambiguities
    return (_fixType == 5);
}

//----------------------------------------
// Determine if the survey-in operation is complete
// Outputs:
//   Returns true if the survey-in operation is complete and false
//   if the operation is still running
//----------------------------------------
bool GNSS_MOSAIC::isSurveyInComplete()
{
    if (_surveyInAveraging == false)
        return (true); // Not averaging: nothing left to wait for

    // Wait for the observation time and the accuracy, as the other receivers do
    if ((getSurveyInObservationTime() < settings.observationSeconds) || (_surveyInSamples == 0))
        return (false);
    if ((_horizontalAccuracy <= 0.0) || (_horizontalAccuracy > settings.observationPositionAccuracy))
        return (false);

    // Use the mean position as the static base position. The receiver's own "auto" static mode
    // (spm,Static,,auto) fixes its position within a second, so it can't be used to average.
    double x = _surveyInSumX / _surveyInSamples;
    double y = _surveyInSumY / _surveyInSamples;
    double z = _surveyInSumZ / _surveyInSamples;
    char pos[100];
    snprintf(pos, sizeof(pos), "sspc,Cartesian1,%.4f,%.4f,%.4f,WGS84\n\r", x, y, z);
    bool response = sendWithResponse(pos, "StaticPosCartesian");
    response &= sendWithResponse("spm,Static,,Cartesian1\n\r", "PVTMode");
    if (response == false)
    {
        systemPrintln("Survey-in: failed to set the base position, retrying");
        return (false);
    }

    systemPrintf("Survey-in: mean of %d positions: %.4f, %.4f, %.4f (ECEF)\r\n", _surveyInSamples, x, y, z);
    _surveyInAveraging = false;
    return (true);
}

//----------------------------------------
// Date will be valid if the RTC is reporting (regardless of GNSS fix)
//----------------------------------------
bool GNSS_MOSAIC::isValidDate()
{
    return _validDate;
}

//----------------------------------------
// Time will be valid if the RTC is reporting (regardless of GNSS fix)
//----------------------------------------
bool GNSS_MOSAIC::isValidTime()
{
    return _validTime;
}

//----------------------------------------
// Controls the constellations that are used to generate a fix and logged
//----------------------------------------
void GNSS_MOSAIC::menuConstellations()
{
    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: Constellations");

        for (int x = 0; x < MAX_MOSAIC_CONSTELLATIONS; x++)
        {
            const char *ptr = mosaicSignalConstellations[x].configName;
            systemPrintf("%d) Constellation %s: ", x + 1, ptr);
            if (settings.mosaicConstellations[x] > 0)
                systemPrint("Enabled");
            else
                systemPrint("Disabled");
            systemPrintln();
        }

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming >= 1 && incoming <= MAX_MOSAIC_CONSTELLATIONS)
        {
            incoming--; // Align choice to constellation array of 0 to 5

            settings.mosaicConstellations[incoming] ^= 1;
            gnssConfigure(GNSS_CONFIG_CONSTELLATION); // Request receiver to use new settings
        }
        else if (incoming == INPUT_RESPONSE_GETNUMBER_EXIT)
            break;
        else if (incoming == INPUT_RESPONSE_GETNUMBER_TIMEOUT)
            break;
        else
            printUnknown(incoming);
    }

    clearBuffer(); // Empty buffer of any newline chars
}

//----------------------------------------
void GNSS_MOSAIC::menuMessageBaseRtcm()
{
    menuMessagesRTCM(false);
}

//----------------------------------------
void GNSS_MOSAIC::menuMessagesNMEA()
{
    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: Message NMEA\r\n");

        for (int x = 0; x < MAX_MOSAIC_NMEA_MSG; x++)
        {
            if (settings.mosaicMessageStreamNMEA[x] > 0)
                systemPrintf("%d) Message %s : Stream%d\r\n", x + 1, mosaicMessagesNMEA[x].msgTextName,
                             settings.mosaicMessageStreamNMEA[x]);
            else
                systemPrintf("%d) Message %s : Off\r\n", x + 1, mosaicMessagesNMEA[x].msgTextName);
        }

        systemPrintln();

        for (int x = 0; x < MOSAIC_NUM_NMEA_STREAMS; x++)
            systemPrintf("%d) Stream%d : Interval %s\r\n", x + MAX_MOSAIC_NMEA_MSG + 1, x + 1,
                         mosaicMsgRates[settings.mosaicStreamIntervalsNMEA[x]].humanName);

        systemPrintln();

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming >= 1 && incoming <= MAX_MOSAIC_NMEA_MSG) // Message Streams
        {
            // Adjust incoming to match array start of 0
            incoming--;

            settings.mosaicMessageStreamNMEA[incoming] += 1;
            if (settings.mosaicMessageStreamNMEA[incoming] > MOSAIC_NUM_NMEA_STREAMS)
                settings.mosaicMessageStreamNMEA[incoming] = 0; // Wrap around

            gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA); // Request receiver to use new settings
        }
        else if (incoming > MAX_MOSAIC_NMEA_MSG &&
                 incoming <= (MAX_MOSAIC_NMEA_MSG + MOSAIC_NUM_NMEA_STREAMS)) // Stream intervals
        {
            incoming--;
            incoming -= MAX_MOSAIC_NMEA_MSG;
            systemPrintf("Select interval for Stream%d:\r\n\r\n", incoming + 1);

            for (int y = 0; y < MAX_MOSAIC_MSG_RATES; y++)
                systemPrintf("%d) %s\r\n", y + 1, mosaicMsgRates[y].humanName);

            systemPrintln("x) Abort");

            int interval = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

            if (interval >= 1 && interval <= MAX_MOSAIC_MSG_RATES)
            {
                settings.mosaicStreamIntervalsNMEA[incoming] = interval - 1;
                gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA); // Request receiver to use new settings
            }
        }
        else if (incoming == INPUT_RESPONSE_GETNUMBER_EXIT)
            break;
        else if (incoming == INPUT_RESPONSE_GETNUMBER_TIMEOUT)
            break;
        else
            printUnknown(incoming);
    }

    clearBuffer(); // Empty buffer of any newline chars
}

//----------------------------------------
void GNSS_MOSAIC::menuMessagesRTCM(bool rover)
{
    while (1)
    {
        systemPrintln();
        systemPrintf("Menu: Message RTCM %s\r\n\r\n", rover ? "Rover" : "Base");

        float *intervalPtr;
        if (rover)
            intervalPtr = settings.mosaicMessageIntervalsRTCMv3Rover;
        else
            intervalPtr = settings.mosaicMessageIntervalsRTCMv3Base;

        uint8_t *enabledPtr;
        if (rover)
            enabledPtr = settings.mosaicMessageEnabledRTCMv3Rover;
        else
            enabledPtr = settings.mosaicMessageEnabledRTCMv3Base;

        for (int x = 0; x < MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS; x++)
            systemPrintf("%d) Message Group %s: Interval %.1f\r\n", x + 1, mosaicRTCMv3MsgIntervalGroups[x].name,
                         intervalPtr[x]);

        systemPrintln();

        for (int x = 0; x < MAX_MOSAIC_RTCM_V3_MSG; x++)
            systemPrintf("%d) Message %s: %s\r\n", x + MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS + 1,
                         mosaicMessagesRTCMv3[x].name, enabledPtr[x] ? "Enabled" : "Disabled");

        systemPrintln();

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming >= 1 && incoming <= MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS)
        {
            incoming--;

            systemPrintf("Enter interval for %s:\r\n", mosaicRTCMv3MsgIntervalGroups[incoming].name);

            double interval;
            if (getUserInputDouble(&interval) == INPUT_RESPONSE_VALID) // Returns EXIT, TIMEOUT, or long
            {
                if ((interval >= 0.1) && (interval <= 600.0))
                {
                    intervalPtr[incoming] = interval;
                    if (inBaseMode())                                      // If the system state is Base mode
                        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE); // Request receiver to use new settings
                    else
                        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER); // Request receiver to use new settings
                }
                else
                    systemPrintln("Invalid interval: Min 0.1; Max 600.0");
            }
        }
        else if (incoming > MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS &&
                 incoming <= (MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS + MAX_MOSAIC_RTCM_V3_MSG))
        {
            incoming--;
            incoming -= MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS;
            enabledPtr[incoming] ^= 1;

            if (inBaseMode())                                      // If the system state is Base mode
                gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE); // Request receiver to use new settings
            else
                gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER); // Request receiver to use new settings
        }
        else if (incoming == INPUT_RESPONSE_GETNUMBER_EXIT)
            break;
        else if (incoming == INPUT_RESPONSE_GETNUMBER_TIMEOUT)
            break;
        else
            printUnknown(incoming);
    }

    clearBuffer(); // Empty buffer of any newline chars
}

//----------------------------------------
// Control the messages that get broadcast over Bluetooth and logged (if enabled)
//----------------------------------------
void GNSS_MOSAIC::menuMessages()
{
    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: GNSS Messages");

        systemPrintf("Active messages: %d\r\n", getActiveMessageCount());

        systemPrintln("1) Set NMEA Messages");
        systemPrintln("2) Set Rover RTCM Messages");
        systemPrintln("3) Set Base RTCM Messages");

        systemPrintln("10) Reset to Defaults");
        systemPrintln("11) Reset to PPP Logging (NMEAx5 / RTCMx5 - 30 second decimation)");
        systemPrintln("12) Reset to High-rate PPP Logging (NMEAx5 / RTCMx5 - 1Hz)");

        systemPrintln("20) Set System Messages");

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming == 20)
            menuMessagesSystem();
        else if (incoming == 1)
            menuMessagesNMEA();
        else if (incoming == 2)
            menuMessagesRTCM(true);
        else if (incoming == 3)
            menuMessagesRTCM(false);
        else if (incoming == 10 || incoming == 11 || incoming == 12)
        {
            // Reset NMEA intervals to default
            uint8_t mosaicStreamIntervalsNMEA[MOSAIC_NUM_NMEA_STREAMS] = MOSAIC_DEFAULT_NMEA_STREAM_INTERVALS;
            memcpy(settings.mosaicStreamIntervalsNMEA, mosaicStreamIntervalsNMEA, sizeof(mosaicStreamIntervalsNMEA));

            // Reset NMEA streams to defaults
            for (int x = 0; x < MAX_MOSAIC_NMEA_MSG; x++)
                settings.mosaicMessageStreamNMEA[x] = mosaicMessagesNMEA[x].msgDefaultStream;

            // Reset RTCMv3 intervals
            for (int x = 0; x < MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS; x++)
                settings.mosaicMessageIntervalsRTCMv3Rover[x] = mosaicRTCMv3MsgIntervalGroups[x].defaultInterval;

            for (int x = 0; x < MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS; x++)
                settings.mosaicMessageIntervalsRTCMv3Base[x] = mosaicRTCMv3MsgIntervalGroups[x].defaultInterval;

            // Reset RTCMv3 messages
            for (int x = 0; x < MAX_MOSAIC_RTCM_V3_MSG; x++)
                settings.mosaicMessageEnabledRTCMv3Rover[x] = 0;

            for (int x = 0; x < MAX_MOSAIC_RTCM_V3_MSG; x++)
                settings.mosaicMessageEnabledRTCMv3Base[x] = mosaicMessagesRTCMv3[x].defaultEnabled;

            gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA);          // Request receiver to use new settings
            if (inBaseMode())                                      // If the system state is Base mode
                gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE); // Request receiver to use new settings
            else
                gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER); // Request receiver to use new settings

            if (incoming == 10)
                systemPrintln("Reset to Defaults");

            else if (incoming == 11 || incoming == 12)
            {
                // Option 11 decimates to once every 30s (good for long logging sessions)
                // Option 12 runs MSM4 at 1Hz and RTCM 19/20/42/46 at 0.2Hz for high-rate PPP logging
                float rtcmInterval = (incoming == 11) ? 30.0 : 5.0;

                // Enable the messages needed for PPP logging: RTCM1019, RTCM1020, RTCM1042, RTCM1046, MSM4
                const char *pppMessages[] = {"RTCM1019", "RTCM1020", "RTCM1042", "RTCM1046", "MSM4"};
                for (int x = 0; x < 5; x++)
                {
                    int msg = getRtcmMessageNumberByName(pppMessages[x]);
                    settings.mosaicMessageEnabledRTCMv3Rover[msg] = 1;
                }

                // Set RTCM1019, RTCM1020, RTCM1042 and RTCM1046 to the desired interval
                // Option 11 also slows MSM4 to the same 30s interval; option 12 leaves MSM4 at its default (1.0s = 1Hz)
                const char *slowMessages4[] = {"RTCM1019", "RTCM1020", "RTCM1042", "RTCM1046"};
                const char *slowMessages5[] = {"RTCM1019", "RTCM1020", "RTCM1042", "RTCM1046", "MSM4"};
                const char **slowMessages = (incoming == 11) ? slowMessages5 : slowMessages4;
                int numSlowMessages = (incoming == 11) ? 5 : 4;
                for (int x = 0; x < numSlowMessages; x++)
                {
                    int msg = getRtcmMessageNumberByName(slowMessages[x]);
                    settings.mosaicMessageIntervalsRTCMv3Rover[mosaicMessagesRTCMv3[msg].intervalGroup] = rtcmInterval;
                }

                gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER); // Request receiver to use new settings

                if (incoming == 12)
                    systemPrintln("Reset to High-rate PPP Logging (RTCM1019/1020/1042/1046 @ 5.0s, MSM4 @ 1Hz)");
                else
                    systemPrintln("Reset to PPP Logging (RTCM1019/1020/1042/1046/MSM4 @ 30.0s)");
            }
        }

        else if (incoming == INPUT_RESPONSE_GETNUMBER_EXIT)
            break;
        else if (incoming == INPUT_RESPONSE_GETNUMBER_TIMEOUT)
            break;
        else
            printUnknown(incoming);
    }

    clearBuffer(); // Empty buffer of any newline chars
}

//----------------------------------------
// Print the module type and firmware version
//----------------------------------------
void GNSS_MOSAIC::printModuleInfo()
{
    systemPrintf("mosaic-X5 firmware: %s\r\n", gnssFirmwareVersion);
}

//----------------------------------------
// Send correction data to the GNSS
// Inputs:
//   dataToSend: Address of a buffer containing the data
//   dataLength: The number of valid data bytes in the buffer
// Outputs:
//   Returns the number of correction data bytes written
//----------------------------------------
int GNSS_MOSAIC::pushRawData(uint8_t *dataToSend, int dataLength)
{
    // Send data directly from ESP GNSS UART1 to mosaic-X5 COM1
    return (serialGNSS->write(dataToSend, dataLength));
}

//----------------------------------------
uint16_t GNSS_MOSAIC::rtcmBufferAvailable()
{
    // TODO
    return 0;
}

//----------------------------------------
// Hardware or software reset the GNSS receiver
//----------------------------------------
bool GNSS_MOSAIC::reset()
{
    // gnss->reset is never called on the X5
    return false;
}

//----------------------------------------
// If LBand is being used, ignore any RTCM that may come in from the GNSS
//----------------------------------------
void GNSS_MOSAIC::rtcmOnGnssDisable()
{
    // TODO: is this needed?
}

//----------------------------------------
// If L-Band is available, but encrypted, allow RTCM through other sources (radio, ESP-NOW) to GNSS receiver
//----------------------------------------
void GNSS_MOSAIC::rtcmOnGnssEnable()
{
    // TODO: is this needed?
}

//----------------------------------------
uint16_t GNSS_MOSAIC::rtcmRead(uint8_t *rtcmBuffer, int rtcmBytesToRead)
{
    // TODO
    return 0;
}

//----------------------------------------
// Save the current configuration
// Outputs:
//   Returns true when the configuration was saved and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::saveConfiguration()
{
    unsigned long start = millis();
    bool result = sendWithResponse("eccf,Current,Boot\n\r", "CopyConfigFile", 5000);
    if (settings.debugGnss)
        systemPrintf("saveConfiguration: sendWithResponse returned %s after %d ms\r\n", result ? "true" : "false",
                     millis() - start);
    return result;
}

//----------------------------------------
// Send message. Wait for up to timeout millis for reply to arrive
// If the reply is received, keep reading bytes until the serial port has
// been idle for idle millis
// If response is defined, copy up to responseSize bytes
// Inputs:
//   message: Zero terminated string of characters containing the message
//            to send to the GNSS
//   reply: String containing the first portion of the expected response
//   timeout: Number of milliseconds to wat for the reply to arrive
//   idle: Number of milliseconds to wait after last reply character is received
//   response: Address of buffer to receive the response
//   responseSize: Maximum number of bytes to copy
// Outputs:
//   Returns true if the response was received and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::sendAndWaitForIdle(const char *message, const char *reply, unsigned long timeout, unsigned long wait,
                                     char *response, size_t responseSize, bool debug)
{
    if (productVariant == RTK_FACET_MOSAIC)
        return sendAndWaitForIdle(serial2GNSS, message, reply, timeout, wait, response, responseSize, debug);
    else
        return sendAndWaitForIdle(serialGNSS, message, reply, timeout, wait, response, responseSize, debug);
}
bool GNSS_MOSAIC::sendAndWaitForIdle(HardwareSerial *serialPort, const char *message, const char *reply,
                                     unsigned long timeout, unsigned long idle, char *response, size_t responseSize,
                                     bool debug)
{
    if (strlen(reply) == 0) // Reply can't be zero-length
        return false;

    _isBlocking = true; // Suspend the GNSS read task

    if (debug && (settings.debugGnss == true) && (!inMainMenu))
        systemPrintf("sendAndWaitForIdle: sending %s\r\n", message);

    if (strlen(message) > 0)
        serialPort->write(message, strlen(message)); // Send the message

    unsigned long startTime = millis();
    size_t replySeen = 0;

    while (((millis() - startTime) < timeout) && (replySeen < strlen(reply))) // While not timed out and reply not seen
    {
        if (serialPort->available()) // If a char is available
        {
            uint8_t c = serialPort->read(); // Read it
            // if (debug && (settings.debugGnss == true) && (!inMainMenu))
            //     systemPrintf("%c", (char)c);
            if (c == *(reply + replySeen)) // Is it a char from reply?
            {
                if (response && (replySeen < (responseSize - 1)))
                {
                    *(response + replySeen) = c;
                    *(response + replySeen + 1) = 0;
                }
                replySeen++;
            }
            else
                replySeen = 0; // Reset replySeen on an unexpected char
        }
    }

    if (replySeen == strlen(reply)) // If the reply was seen
    {
        startTime = millis();
        while ((millis() - startTime) < idle)
        {
            if (serialPort->available())
            {
                uint8_t c = serialPort->read();
                // if (debug && (settings.debugGnss == true) && (!inMainMenu))
                //     systemPrintf("%c", (char)c);
                if (response && (replySeen < (responseSize - 1)))
                {
                    *(response + replySeen) = c;
                    *(response + replySeen + 1) = 0;
                }
                replySeen++;
                startTime = millis();
            }
        }

        _isBlocking = false;

        return true;
    }

    _isBlocking = false;

    return false;
}

//----------------------------------------
// Send message. Wait for up to timeout millis for reply to arrive
// If the reply is received, keep reading bytes until the serial port has
// been idle for idle millis
// If response is defined, copy up to responseSize bytes
// Inputs:
//   message: String containing the message to send to the GNSS
//   reply: String containing the first portion of the expected response
//   timeout: Number of milliseconds to wat for the reply to arrive
//   idle: Number of milliseconds to wait after last reply character is received
//   response: Address of buffer to receive the response
//   responseSize: Maximum number of bytes to copy
// Outputs:
//   Returns true if the response was received and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::sendAndWaitForIdle(String message, const char *reply, unsigned long timeout, unsigned long idle,
                                     char *response, size_t responseSize, bool debug)
{
    return sendAndWaitForIdle(message.c_str(), reply, timeout, idle, response, responseSize, debug);
}

//----------------------------------------
// Send message. Wait for up to timeout millis for reply to arrive
// If the reply has started to be received when timeout is reached, wait for a further wait millis
// If the reply is seen, wait for a further wait millis
// During wait, keep reading incoming serial. If response is defined, copy up to responseSize bytes
// Inputs:
//   message: Zero terminated string of characters containing the message
//            to send to the GNSS
//   reply: String containing the first portion of the expected response
//   timeout: Number of milliseconds to wat for the reply to arrive
//   wait: Number of additional milliseconds if the reply is detected
//   response: Address of buffer to receive the response
//   responseSize: Maximum number of bytes to copy
// Outputs:
//   Returns true if the response was received and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::sendWithResponse(const char *message, const char *reply, unsigned long timeout, unsigned long wait,
                                   char *response, size_t responseSize)
{
    if (productVariant == RTK_FACET_MOSAIC)
        return sendWithResponse(serial2GNSS, message, reply, timeout, wait, response, responseSize);
    else
        return sendWithResponse(serialGNSS, message, reply, timeout, wait, response, responseSize);
}
bool GNSS_MOSAIC::sendWithResponse(HardwareSerial *serialPort, const char *message, const char *reply,
                                   unsigned long timeout, unsigned long wait, char *response, size_t responseSize)
{
    if (strlen(reply) == 0) // Reply can't be zero-length
        return false;

    _isBlocking = true; // Suspend the GNSS read task

    if ((settings.debugGnss == true) && (!inMainMenu))
        systemPrintf("sendWithResponse: sending %s\r\n", message);

    if (strlen(message) > 0)
        serialPort->write(message, strlen(message)); // Send the message

    unsigned long startTime = millis();
    size_t replySeen = 0;
    bool keepGoing = true;

    while ((keepGoing) && (replySeen < strlen(reply))) // While not timed out and reply not seen
    {
        if (serialPort->available()) // If a char is available
        {
            uint8_t c = serialPort->read(); // Read it
            // if ((settings.debugGnss == true) && (!inMainMenu))
            //     systemPrintf("%c", (char)c);
            if (c == *(reply + replySeen)) // Is it a char from reply?
            {
                if (response && (replySeen < (responseSize - 1)))
                {
                    *(response + replySeen) = c;
                    *(response + replySeen + 1) = 0;
                }
                replySeen++;
            }
            else
                replySeen = 0; // Reset replySeen on an unexpected char
        }

        // If the reply has started to arrive at the timeout, allow extra time
        if ((millis() - startTime) > timeout) // Have we timed out?
            if (replySeen == 0)               // If replySeen is zero, don't keepGoing
                keepGoing = false;

        if ((millis() - startTime) > (timeout + wait)) // Have we really timed out?
            keepGoing = false;                         // Don't keepGoing
    }

    if (replySeen == strlen(reply)) // If the reply was seen
    {
        startTime = millis();
        while ((millis() - startTime) < wait)
        {
            if (serialPort->available())
            {
                uint8_t c = serialPort->read();
                if ((settings.debugGnss == true) && (!inMainMenu))
                    systemPrintf("%c", (char)c);
                if (response && (replySeen < (responseSize - 1)))
                {
                    *(response + replySeen) = c;
                    *(response + replySeen + 1) = 0;
                }
                replySeen++;
            }
        }

        _isBlocking = false;

        return true;
    }

    _isBlocking = false;

    return false;
}

//----------------------------------------
// Send message. Wait for up to timeout millis for reply to arrive
// If the reply has started to be received when timeout is reached, wait for a further wait millis
// If the reply is seen, wait for a further wait millis
// During wait, keep reading incoming serial. If response is defined, copy up to responseSize bytes
// Inputs:
//   message: String containing the message to send to the GNSS
//   reply: String containing the first portion of the expected response
//   timeout: Number of milliseconds to wat for the reply to arrive
//   wait: Number of additional milliseconds if the reply is detected
//   response: Address of buffer to receive the response
//   responseSize: Maximum number of bytes to copy
// Outputs:
//   Returns true if the response was received and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::sendWithResponse(String message, const char *reply, unsigned long timeout, unsigned long wait,
                                   char *response, size_t responseSize)
{
    return sendWithResponse(message.c_str(), reply, timeout, wait, response, responseSize);
}

//----------------------------------------
// Set the baud rate of mosaic-X5 COMn - from the super class
// Inputs:
//   port: COM port number
//   baudRate: New baud rate for the COM port
// Outputs:
//   Returns true if the baud rate was set and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::setBaudRate(uint8_t port, uint32_t baudRate)
{
    if (port < 1 || port > 4)
    {
        systemPrintln("setBaudRate error: out of range");
        return (false);
    }

    return setBaudRateCOM(port, baudRate);
}

bool GNSS_MOSAIC::setBaudRateComm(uint32_t baud)
{
    return setBaudRateCOM(1, baud);
}

bool GNSS_MOSAIC::setBaudRateData(uint32_t baud)
{
    return setBaudRateCOM(3, baud);
}

bool GNSS_MOSAIC::setBaudRateRadio(uint32_t baud)
{
    return setBaudRateCOM(2, baud);
}

//----------------------------------------
// Set the baud rate of mosaic-X5 COM1
// This is used during the Bluetooth test
// Inputs:
//   port: COM port number
//   baudRate: New baud rate for the COM port
// Outputs:
//   Returns true if the baud rate was set and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::setBaudRateCOM(uint8_t port, uint32_t baudRate)
{
    for (int i = 0; i < MAX_MOSAIC_COM_RATES; i++)
    {
        if (baudRate == mosaicComRates[i].rate)
        {
            String setting =
                String("scs,COM" + String(port) + "," + String(mosaicComRates[i].name) + ",bits8,No,bit1,none\n\r");
            return (sendWithResponse(setting, "COMSettings"));
        }
    }

    return false; // Invalid baud
}

//----------------------------------------
// Enable all the valid constellations and bands for this platform
//----------------------------------------
bool GNSS_MOSAIC::setConstellations()
{
    String enabledConstellations = "";

    for (int constellation = 0; constellation < MAX_MOSAIC_CONSTELLATIONS; constellation++)
    {
        if (settings.mosaicConstellations[constellation] > 0) // == true
        {
            if (enabledConstellations.length() > 0)
                enabledConstellations += String("+");
            enabledConstellations += String(mosaicSignalConstellations[constellation].name);
        }
    }

    if (enabledConstellations.length() == 0)
        enabledConstellations = String("none");

    String setting = String("sst," + enabledConstellations + "\n\r");
    return (sendWithResponse(setting, "SatelliteTracking", 1000, 200));
}

// Enable / disable external corrections protocol(s) on the chosen port
// Always update if force is true. Otherwise, only update if enable has changed state
// Notes:
//   NrBytesReceived is reset when sdio,COM2 is sent. This causes  NrBytesReceived to
//   be less than previousNrBytesReceived, which in turn causes a corrections timeout.
//   So, we need to reset previousNrBytesReceived and firstTimeNrBytesReceived here.
bool GNSS_MOSAIC::setExternalCorrections(uint8_t port, bool enable, bool force, const char *debug)
{
    // mosaic has UARTs 1-4, but we will only ever use 2 for corrections
    if ((port < 2) || (port > 2))
    {
        systemPrintf("setExternalCorrections: invalid port %d\r\n", port);
        return false;
    }

    if (online.gnss)
    {
        // Someday, read/modify/write setPortInputProtocols

        if (force || (enable != _externalCorrectionsEnabled))
        {
            String setting = String("sdio,COM2,");
            if (enable)
                setting += String("RTCMv3,");
            else
                setting += String("none,");
            // Configure COM2 for NMEA and RTCMv3 output. No L-Band. Not encapsulated.
            setting += String("RTCMv3+NMEA\n\r");

            if (sendWithResponse(setting, "DataInOut"))
            {
                if ((settings.debugCorrections == true) && !inMainMenu)
                {
                    systemPrintf("setExternalCorrections: %s -> %s%s%s%s%s\r\n",
                                 _externalCorrectionsEnabled == -1 ? "not set"
                                 : _externalCorrectionsEnabled     ? "enabled"
                                                                   : "disabled",
                                 enable ? "enabled" : "disabled", force ? " (Forced)" : "", debug ? " (" : "",
                                 debug ? debug : "", debug ? ")" : "");
                }

                _externalCorrectionsEnabled = enable;
                previousNrBytesReceived = 0;
                firstTimeNrBytesReceived = true;
                return true;
            }
            else
            {
                if (!inMainMenu)
                {
                    systemPrintf("setExternalCorrections FAILED: %s -> %s%s%s%s%s\r\n",
                                 _externalCorrectionsEnabled == -1 ? "not set"
                                 : _externalCorrectionsEnabled     ? "enabled"
                                                                   : "disabled",
                                 enable ? "enabled" : "disabled", force ? " (Forced)" : "", debug ? " (" : "",
                                 debug ? debug : "", debug ? ")" : "");
                }
            }
        }
    }

    return false;
}

//----------------------------------------
// Set the elevation in degrees
// Inputs:
//   elevationDegrees: The elevation value in degrees
// Notes:
//   mosaic supports negative elevations, but our firmware only support 0-90
//----------------------------------------
bool GNSS_MOSAIC::setElevation(uint8_t elevationDegrees)
{
    if (elevationDegrees > 90)
        elevationDegrees = 90;
    String elev = String(elevationDegrees);
    String setting = String("sem,PVT," + elev + "\n\r");
    return (sendWithResponse(setting, "ElevationMask"));
}

//----------------------------------------
// Control whether HAS E6 is used in location fixes or not
//----------------------------------------
bool GNSS_MOSAIC::setPppService()
{
    // Not yet supported on this platform
    return (true); // Return true to clear gnssConfigure test
}

//----------------------------------------
// Set the minimum satellite signal level for navigation.
//----------------------------------------
bool GNSS_MOSAIC::setMinCN0(uint8_t cnoValue)
{
    if (cnoValue > 60)
        cnoValue = 60;
    String cn0 = String(cnoValue);
    String setting = String("scm,all," + cn0 + "\n\r");
    return (sendWithResponse(setting, "CN0Mask", 1000, 200));
}

//----------------------------------------
// Turn on all the enabled NMEA messages on COM1
//----------------------------------------
bool GNSS_MOSAIC::setMessagesNMEA()
{
    bool gpggaEnabled = false;
    bool gpgstEnabled = false;

    String streams[MOSAIC_NUM_NMEA_STREAMS]; // Build a string for each stream

    for (int messageNumber = 0; messageNumber < MAX_MOSAIC_NMEA_MSG; messageNumber++) // For each NMEA message
    {
        int stream = settings.mosaicMessageStreamNMEA[messageNumber];
        if (stream > 0)
        {
            stream--;

            if (streams[stream].length() > 0)
                streams[stream] += String("+");
            streams[stream] += String(mosaicMessagesNMEA[messageNumber].msgTextName);

            if (strcmp(mosaicMessagesNMEA[messageNumber].msgTextName, "GST") == 0)
                gpgstEnabled = true;
        }
    }

    // Record if any messages are enabled by settings, before we add GGA, ZDA, GST
    bool somethingEnabled[MOSAIC_NUM_NMEA_STREAMS];
    for (int stream = 0; stream < MOSAIC_NUM_NMEA_STREAMS; stream++)
    {
        somethingEnabled[stream] = (streams[stream].length() > 0);
    }

    if (settings.ntripClient_TransmitGGA == true && settings.enableNtripClient == true)
    {
        // Force on GGA if needed for NTRIP
        if (gpggaEnabled == false)
        {
            if (streams[0].length() > 0)
                streams[0] += String("+");
            streams[0] += String("GGA");
            gpggaEnabled = true;
        }
    }

    // Force GST on so we can extract the lat and lon standard deviations
    if (gpgstEnabled == false)
    {
        if (streams[0].length() > 0)
            streams[0] += String("+");
        streams[0] += String("GST");
        gpgstEnabled = true;
    }

    bool response = true;

    for (int stream = 0; stream < MOSAIC_NUM_NMEA_STREAMS; stream++)
    {
        if (streams[stream].length() == 0)
            streams[stream] = String("none");

        String setting = String("sno,Stream" + String(stream + 1) + ",COM1," + streams[stream] + "," +
                                String(mosaicMsgRates[settings.mosaicStreamIntervalsNMEA[stream]].name) + "\n\r");
        response &= sendWithResponse(setting, "NMEAOutput");

        if (settings.enableNmeaOnRadio && (settings.enableLora == false) &&
            somethingEnabled[stream]) // Ignore GGA, ZDA, GST if they were added for COM1
            setting = String("sno,Stream" + String(stream + MOSAIC_NUM_NMEA_STREAMS + 1) + ",COM2," + streams[stream] +
                             "," + String(mosaicMsgRates[settings.mosaicStreamIntervalsNMEA[stream]].name) + "\n\r");
        else
            setting = String("sno,Stream" + String(stream + MOSAIC_NUM_NMEA_STREAMS + 1) + ",COM2,none,off\n\r");
        response &= sendWithResponse(setting, "NMEAOutput");

        if (settings.enableGnssToUsbSerial &&
            somethingEnabled[stream]) // Ignore GGA, ZDA, GST if they were added for COM1
            setting =
                String("sno,Stream" + String(stream + (2 * MOSAIC_NUM_NMEA_STREAMS) + 1) + ",USB1," + streams[stream] +
                       "," + String(mosaicMsgRates[settings.mosaicStreamIntervalsNMEA[stream]].name) + "\n\r");
        else
            // Disable the USB1 NMEA streams if settings.enableGnssToUsbSerial is not enabled
            setting = String("sno,Stream" + String(stream + (2 * MOSAIC_NUM_NMEA_STREAMS) + 1) + ",USB1,none,off\n\r");
        response &= sendWithResponse(setting, "NMEAOutput");

        if (settings.enableLogging && somethingEnabled[stream]) // Ignore GGA, ZDA, GST if they were added for COM1
            setting =
                String("sno,Stream" + String(stream + (3 * MOSAIC_NUM_NMEA_STREAMS) + 1) + ",DSK1," + streams[stream] +
                       "," + String(mosaicMsgRates[settings.mosaicStreamIntervalsNMEA[stream]].name) + "\n\r");
        else
            // Disable the DSK1 NMEA streams if settings.enableLogging is not enabled
            setting = String("sno,Stream" + String(stream + (3 * MOSAIC_NUM_NMEA_STREAMS) + 1) + ",DSK1,none,off\n\r");
        response &= sendWithResponse(setting, "NMEAOutput");
    }

    return (response);
}

//----------------------------------------
// Turn on all the enabled RTCM Base messages on COM1, COM2 and USB1 (if enabled)
//----------------------------------------
bool GNSS_MOSAIC::setMessagesRTCMBase()
{
    bool response = true;

    // Set RTCMv3 Intervals
    for (int group = 0; group < MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS; group++)
    {
        char flt[10];
        snprintf(flt, sizeof(flt), "%.1f", settings.mosaicMessageIntervalsRTCMv3Base[group]);
        String setting =
            String("sr3i," + String(mosaicRTCMv3MsgIntervalGroups[group].name) + "," + String(flt) + "\n\r");
        response &= sendWithResponse(setting, "RTCMv3Interval");
    }

    // Enable RTCMv3
    String messages = String("");
    for (int message = 0; message < MAX_MOSAIC_RTCM_V3_MSG; message++)
    {
        if (settings.mosaicMessageEnabledRTCMv3Base[message])
        {
            if (messages.length() > 0)
                messages += String("+");
            messages += String(mosaicMessagesRTCMv3[message].name);
        }
    }

    if (messages.length() == 0)
        messages = String("none");

    String setting = String("sr3o,COM1+COM2");
    if (settings.enableGnssToUsbSerial)
        setting += String("+USB1");
    setting += String("," + messages + "\n\r");
    response &= sendWithResponse(setting, "RTCMv3Output");

    if (!settings.enableGnssToUsbSerial)
    {
        response &= sendWithResponse("sr3o,USB1,none\n\r", "RTCMv3Output");
    }

    return (response);
}

//----------------------------------------
// Turn on all the enabled RTCM Rover messages on COM1, COM2 and USB1 (if enabled)
//----------------------------------------
bool GNSS_MOSAIC::setMessagesRTCMRover()
{
    bool response = true;

    // Set RTCMv3 Intervals
    for (int group = 0; group < MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS; group++)
    {
        char flt[10];
        snprintf(flt, sizeof(flt), "%.1f", settings.mosaicMessageIntervalsRTCMv3Rover[group]);
        String setting =
            String("sr3i," + String(mosaicRTCMv3MsgIntervalGroups[group].name) + "," + String(flt) + "\n\r");
        response &= sendWithResponse(setting, "RTCMv3Interval");
    }

    // Enable RTCMv3
    String messages = String("");
    for (int message = 0; message < MAX_MOSAIC_RTCM_V3_MSG; message++)
    {
        if (settings.mosaicMessageEnabledRTCMv3Rover[message])
        {
            if (messages.length() > 0)
                messages += String("+");
            messages += String(mosaicMessagesRTCMv3[message].name);
        }
    }

    if (messages.length() == 0)
        messages = String("none");

    String setting = String("sr3o,COM1+COM2");
    if (settings.enableGnssToUsbSerial)
        setting += String("+USB1");
    setting += String("," + messages + "\n\r");
    response &= sendWithResponse(setting, "RTCMv3Output");

    if (!settings.enableGnssToUsbSerial)
    {
        response &= sendWithResponse("sr3o,USB1,none\n\r", "RTCMv3Output");
    }

    return (response);
}

//----------------------------------------
// Enable/disable any extra messages according to the various extra arrays
//----------------------------------------
bool GNSS_MOSAIC::setMessagesOther()
{
    return (true);
}

//----------------------------------------
// Set the dynamic model to use for RTK
// Inputs:
//   modelNumber: Number of the model to use, provided by radio library
//----------------------------------------
bool GNSS_MOSAIC::setModel(uint8_t modelNumber)
{
    if (modelNumber >= MOSAIC_NUM_DYN_MODELS)
    {
        systemPrintf("Invalid dynamic model %d\r\n", modelNumber);
        return false;
    }

    // TODO : support different Levels (Max, High, Moderate, Low)
    String setting = String("srd,Moderate," + String(mosaicReceiverDynamics[modelNumber].name) + "\n\r");

    return (sendWithResponse(setting, "ReceiverDynamics"));
}

//----------------------------------------
// Select the built-in geoid model or a custom geoid separation
//----------------------------------------
bool GNSS_MOSAIC::setGeoidSeparation(bool enableCustom, double separation)
{
    // setGeoidUndulation, Mode, Undulation
    // Mode auto: built-in geoid model, manual: use Undulation. Undulation range: -250 to 250 meters.
    // At most 3 decimal places: a fourth is rejected as an invalid argument.
    char command[40];
    if (enableCustom)
        snprintf(command, sizeof(command), "sgu,manual,%0.3f\n\r", separation);
    else
        snprintf(command, sizeof(command), "sgu,auto,0\n\r");

    if (sendWithResponse(command, "GeoidUndulation") == false)
    {
        systemPrintln("Geoid separation failed to set");
        return (false);
    }

    if (enableCustom)
        systemPrintf("Geoid separation set to %0.4f m\r\n", separation);
    else
        systemPrintln("Geoid separation: built-in model");
    return (true);
}

//----------------------------------------
// Configure multipath mitigation
//----------------------------------------
bool GNSS_MOSAIC::setMultipathMitigation(bool enableMultipathMitigation)
{
    // Does not exist on this platform
    return true;
}

// Given the name of a message, find it, and set the rate
bool GNSS_MOSAIC::setNmeaMessageRateByName(const char *msgName, uint8_t msgRate)
{
    // TODO
    return (false);
}

//----------------------------------------
// Specify the interval between solutions
// Inputs:
//   secondsBetweenSolutions: Number of seconds between solutions
// Outputs:
//   Returns true if the rate was successfully set and false upon
//   failure
//----------------------------------------
bool GNSS_MOSAIC::setRate(double secondsBetweenSolutions)
{
    // The mosaic-X5 does not have a rate setting.
    // Instead the NMEA and RTCM messages are set to the desired interval
    // NMEA messages are allocated to streams Stream1 or Stream2
    // The interval of each stream can be adjusted from msec10 to min60
    // RTCMv3 messages have their own intervals
    // The interval of each message or 'group' can be adjusted from 0.1s to 600s
    // RTCMv3 messages are enabled separately
    return true;
}

//----------------------------------------
// Enable/disable any output needed for tilt compensation
//----------------------------------------
bool GNSS_MOSAIC::setTilt()
{
    // Only supported on Facet FP
    // We need to output NMEA GGA+GST+RMC at 5Hz on COM3 at 115200 baud

    bool response = true; // Default to true to clear gnssConfigure test

    if (variantHousingProperties->tiltPossible == true && present.imu_im19 == true)
    {
        if (settings.enableTiltCompensation == true)
        {
            // Configure COM4 for NMEA output only. Not encapsulated.
            // Disable input on COM4, just in case. COM4 RX is not connected though
            response &= sendWithResponse("sdio,COM4,none,NMEA\n\r", "DataInOut");

            // Configure COM4 for 115200 baud
            response &= sendWithResponse("scs,COM4,baud115200,bits8,No,bit1,none\n\r", "COMSettings");

            // Configure Stream9 for GGA+GST+RMC at 5Hz on COM4
            String setting = String("sno,Stream" + String(MOSAIC_TILT_NMEA_STREAM) + ",COM4,GGA+GST+RMC,msec200\n\r");
            response &= sendWithResponse(setting, "NMEAOutput");
        }
        else
        {
            String setting = String("sno,Stream" + String(MOSAIC_TILT_NMEA_STREAM) + ",COM4,none,off\n\r");
            response &= sendWithResponse(setting, "NMEAOutput");
        }

        // I'm seeing RTCM 1006,1074,1084,1094,1124,1230 becoming enabled on COM4 at 1Hz
        // I don't know how that is happening. sr3o should be limited to COM1+COM2+USB1
        // Ensure RTCMv3 output is disabled on COM4
        response &= sendWithResponse("sr3o,COM4,none\n\r", "RTCMv3Output");
    }

    return (response);
}

//----------------------------------------
bool GNSS_MOSAIC::standby()
{
    return sendWithResponse("epwm,Standby\n\r", "PowerMode");
}

//----------------------------------------
// Save the data from the SBF Block 4007
//----------------------------------------
void GNSS_MOSAIC::storeBlock4007(SEMP_PARSE_STATE *parse)
{
    _latitude = sempSbfGetF8(parse, 16) * 180.0 / PI; // Convert from radians to degrees
    _longitude = sempSbfGetF8(parse, 24) * 180.0 / PI;
    _altitude = sempSbfGetF8(parse, 32);                            // Ellipsoidal height
    _geoidalSeparation = (double)sempSbfGetF4(parse, 40);           // Geoid undulation
    _horizontalAccuracy = ((float)sempSbfGetU2(parse, 90)) / 100.0; // Convert from cm to m

    // NrSV is the total number of satellites used in the PVT computation.
    //_satellitesInView = sempSbfGetU1(parse, 74);
    // if (_satellitesInView == 255) // 255 indicates "Do-Not-Use"
    //    _satellitesInView = 0;

    _fixType = sempSbfGetU1(parse, 14) & 0x0F;
    _pvtError = sempSbfGetU1(parse, 15);
    _determiningFixedPosition = (sempSbfGetU1(parse, 14) >> 6) & 0x01;
    _clkBias_ms = sempSbfGetF8(parse, 60);

    // Survey-in: average the rover positions. Mode 0 is no PVT, mode 3 is a fixed (static) position.
    if (_surveyInAveraging && (_fixType != 0) && (_fixType != 3))
    {
        double x, y, z;
        geodeticToEcef(_latitude, _longitude, _altitude, &x, &y, &z);
        _surveyInSumX += x;
        _surveyInSumY += y;
        _surveyInSumZ += z;
        _surveyInSamples++;
    }
    _pvtArrivalMillis = millis();
    _pvtUpdated = true;
}

//----------------------------------------
// Save the data from the SBF Block 4013
//----------------------------------------
void GNSS_MOSAIC::storeBlock4013(SEMP_PARSE_STATE *parse)
{
    uint16_t N = (uint16_t)sempSbfGetU1(parse, 14);
    uint16_t SB1Length = (uint16_t)sempSbfGetU1(parse, 15);
    uint16_t SB2Length = (uint16_t)sempSbfGetU1(parse, 16);
    uint16_t ChannelInfoBytes = 0;
    for (uint16_t i = 0; i < N; i++)
    {
        uint8_t SVID = sempSbfGetU1(parse, 20 + ChannelInfoBytes + 0);

        uint16_t N2 = (uint16_t)sempSbfGetU1(parse, 20 + ChannelInfoBytes + 9);

        for (uint16_t j = 0; j < N2; j++)
        {
            uint16_t TrackingStatus = sempSbfGetU2(parse, 20 + ChannelInfoBytes + SB1Length + (j * SB2Length) + 2);

            bool Tracking = false;
            for (uint16_t shift = 0; shift < 16; shift += 2) // Step through each 2-bit status field
            {
                if ((TrackingStatus & (0x0003 << shift)) == (0x0003 << shift)) // 3 : Tracking
                {
                    Tracking = true;
                }
            }

            if (Tracking)
            {
                // SV is being tracked
                std::vector<svTracking_t>::iterator pos =
                    std::find_if(svInTracking.begin(), svInTracking.end(), find_sv(SVID));
                if (pos == svInTracking.end()) // If it is not in svInTracking, add it
                    svInTracking.push_back({SVID, millis()});
                else // Update lastSeen
                {
                    svTracking_t sv = *pos;
                    sv.lastSeen = millis();
                    *pos = sv;
                }
            }
            else
            {
                // SV is not being tracked. If it is in svInTracking, remove it
                std::vector<svTracking_t>::iterator pos =
                    std::find_if(svInTracking.begin(), svInTracking.end(), find_sv(SVID));
                if (pos != svInTracking.end())
                    svInTracking.erase(pos);
            }
        }

        ChannelInfoBytes += SB1Length + (N2 * SB2Length);
    }

    // Erase stale SVs
    bool keepGoing = true;
    while (keepGoing)
    {
        std::vector<svTracking_t>::iterator pos =
            std::find_if(svInTracking.begin(), svInTracking.end(), find_stale_sv(millis()));
        if (pos != svInTracking.end())
            svInTracking.erase(pos);
        else
            keepGoing = false;
    }

    _satellitesInView = (uint8_t)std::distance(svInTracking.begin(), svInTracking.end());
    _channelStatusArrivalMillis = millis();

    // if (settings.debugGnss && !inMainMenu)
    //     systemPrintf("ChannelStatus: InTracking %d\r\n", _satellitesInView);
}

//----------------------------------------
// Save the data from the SBF Block 4014
//----------------------------------------
void GNSS_MOSAIC::storeBlock4014(SEMP_PARSE_STATE *parse)
{
    uint16_t N = (uint16_t)sempSbfGetU1(parse, 14);
    uint32_t RxState = (uint16_t)sempSbfGetU4(parse, 20);
    uint32_t RxError = (uint16_t)sempSbfGetU4(parse, 24);

    _antennaIsShorted = ((RxError >> 5) & 0x1) == 0x1;
    if (_antennaIsShorted)
        _antennaIsOpen = false; // Shorted has priority
    else
        _antennaIsOpen = ((RxState >> 1) & 0x1) == 0x0;
}

//----------------------------------------
// Save the data from the SBF Block 4059
//----------------------------------------
void GNSS_MOSAIC::storeBlock4059(SEMP_PARSE_STATE *parse)
{
    if (!present.mosaicMicroSd)
        return;

    if (sempSbfGetU1(parse, 14) < 1) // Check N is at least 1
        return;

    if (sempSbfGetU1(parse, 20 + 0) != 1) // Check DiskID is 1
        return;

    uint64_t diskUsageMSB = sempSbfGetU2(parse, 20 + 2); // DiskUsageMSB
    uint64_t diskUsageLSB = sempSbfGetU4(parse, 20 + 4); // DiskUsageLSB

    if ((diskUsageMSB == 65535) && (diskUsageLSB == 4294967295)) // Do-Not-Use
        return;

    uint64_t diskSizeMB = sempSbfGetU4(parse, 20 + 8); // DiskSize in megabytes

    if (diskSizeMB == 0) // Do-Not-Use
        return;

    uint64_t diskUsage = (diskUsageMSB * 4294967296) + diskUsageLSB;

    mosaicSdCardSize = diskSizeMB * 1048576; // Convert to bytes

    mosaicSdFreeSpace = mosaicSdCardSize - diskUsage;

    _diskStatusSeen = true;
}

//----------------------------------------
// Save the data from the SBF Block 4090
//----------------------------------------
void GNSS_MOSAIC::storeBlock4090(SEMP_PARSE_STATE *parse)
{
    uint16_t N = (uint16_t)sempSbfGetU1(parse, 14);
    uint16_t SBLength = (uint16_t)sempSbfGetU1(parse, 15);
    for (uint16_t i = 0; i < N; i++)
    {
        uint8_t CD = sempSbfGetU1(parse, 16 + (i * SBLength) + 0);
        if (CD == 2) // COM2
        {
            uint32_t NrBytesReceived = sempSbfGetU4(parse, 16 + (i * SBLength) + 4);
            _com2BytesReceived = NrBytesReceived;

            // if (settings.debugCorrections && !inMainMenu)
            //     systemPrintf("Radio Ext (COM2) NrBytesReceived is %d\r\n", NrBytesReceived);

            if (firstTimeNrBytesReceived) // Avoid a false positive from historic NrBytesReceived
            {
                previousNrBytesReceived = NrBytesReceived;
                firstTimeNrBytesReceived = false;
            }

            if (NrBytesReceived > previousNrBytesReceived)
            {
                previousNrBytesReceived = NrBytesReceived;
                _radioExtBytesReceived_millis = millis();
            }
            break;
        }
    }
}

//----------------------------------------
// Save the data from the SBF Block 5914
//----------------------------------------
void GNSS_MOSAIC::storeBlock5914(SEMP_PARSE_STATE *parse)
{
    _day = sempSbfGetU1(parse, 16);
    _month = sempSbfGetU1(parse, 15);
    _year = (uint16_t)sempSbfGetU1(parse, 14) + 2000;
    _hour = sempSbfGetU1(parse, 17);
    _minute = sempSbfGetU1(parse, 18);
    _second = sempSbfGetU1(parse, 19);
    _millisecond = sempSbfGetU4(parse, 8) % 1000;
    _validDate = sempSbfGetU1(parse, 21) & 0x01;
    _validTime = (sempSbfGetU1(parse, 21) >> 1) & 0x01;
    _fullyResolved = (sempSbfGetU1(parse, 21) >> 2) & 0x01;
    _leapSeconds = sempSbfGetU1(parse, 20);
}

// Antenna Short / Open detection
bool GNSS_MOSAIC::supportsAntennaShortOpen()
{
    return true;
}

//----------------------------------------
// Reset the survey-in operation
// Outputs:
//   Returns true if the survey-in operation was reset successfully
//   and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::surveyInReset()
{
    return configureRover();
}

//----------------------------------------
// Start the survey-in operation
// Outputs:
//   Return true if successful and false upon failure
//----------------------------------------
bool GNSS_MOSAIC::surveyInStart()
{
    // The receiver computes a position every epoch in rover mode (with the static dynamic model set by
    // configureBase()). storeBlock4007() averages those positions and isSurveyInComplete() sets the mean as
    // the base position.
    if (gnssInRoverMode() == false)
    {
        if (sendWithResponse("spm,Rover,all,auto\n\r", "PVTMode") == false)
        {
            systemPrintln("Survey start failed");
            return (false);
        }
    }

    _surveyInSumX = 0;
    _surveyInSumY = 0;
    _surveyInSumZ = 0;
    _surveyInSamples = 0;
    _surveyInAveraging = true;
    _autoBaseStartTimer = millis(); // Stamp when averaging began
    return (true);
}

//----------------------------------------
// Poll routine to update the GNSS state
// We don't check serial data here; the gnssReadTask takes care of serial consumption
//----------------------------------------
void GNSS_MOSAIC::update()
{
    reportSbfHealth();

    // The mosaic-X5 supports microSD logging. But the microSD is connected directly to the X5, not the ESP32.
    // present.microSd is false, but present.microSdCardDetectLow is true.
    // If the microSD card is not inserted at power-on, the X5 does not recognise it if it is inserted later.
    // The only way to get the X5 to recognise the card seems to be to perform a soft reset.
    // Where should we perform the soft reset? updateSD seems the best place...

    // Update the SD card size, free space and logMosaicIncreasing
    static unsigned long sdCardSizeLastCheck = 0;
    const unsigned long sdCardSizeCheckInterval = 5000;   // Matches the interval in logUpdate
    static unsigned long sdCardLastFreeChange = millis(); // X5 is slow to update free. Seems to be about every ~20s?
    static uint64_t previousMosaicFreeSpace = 0;
    if ((millis() - sdCardSizeLastCheck) > sdCardSizeCheckInterval)
    {
        updateSD(); // Check if the card has been removed / inserted

        if (_diskStatusSeen) // Check if the DiskStatus SBF message has been seen
        {
            // If previousMosaicFreeSpace hasn't been initialized, initialize it
            if (previousMosaicFreeSpace == 0)
                previousMosaicFreeSpace = mosaicSdFreeSpace;

            if (mosaicSdFreeSpace < previousMosaicFreeSpace)
            {
                // The free space is decreasing, so set logMosaicIncreasing to true
                previousMosaicFreeSpace = mosaicSdFreeSpace;
                logMosaicIncreasing = true;
                sdCardLastFreeChange = millis();
            }
            else if (mosaicSdFreeSpace == previousMosaicFreeSpace)
            {
                // The free space has not changed
                // X5 is slow to update free. Seems to be about every ~20s?
                // So only set logMosaicIncreasing to false after 30s
                if ((millis() - sdCardLastFreeChange) > 30000)
                {
                    if (settings.enablePrintLogFileMessages)
                        systemPrintln("mosaic-X5 update: log not increasing, _diskStatusSeen");
                    logMosaicIncreasing = false;
                }
            }
            else // if (mosaicSdFreeSpace > previousMosaicFreeSpace)
            {
                // User must have inserted a new SD card?
                previousMosaicFreeSpace = mosaicSdFreeSpace;
            }
        }
        else
        {
            // Disk status not seen
            // (Unmounting the SD card will prevent _diskStatusSeen from going true)
            if (settings.enablePrintLogFileMessages)
                systemPrintln("mosaic-X5 update: log not increasing, !_diskStatusSeen");
            logMosaicIncreasing = false;
        }

        sdCardSizeLastCheck = millis(); // Update the timer
        _diskStatusSeen = false;        // Clear the flag
    }
}

//----------------------------------------
// Report the SBF blocks the fix, position and satellite count depend on. If PVTGeodetic or ChannelStatus stop
// arriving, the display and the CLI keep their last values (or zero) while the receiver itself may be fine, so
// say so. With debugGnss, also print the PVT mode and error, the block ages, the COM2 (radio / LoRa) byte count
// and the number of SBF blocks rejected by the ID and length checks.
//----------------------------------------
void GNSS_MOSAIC::reportSbfHealth()
{
    static const char *const pvtErrors[] = {
        "none",
        "not enough measurements",
        "not enough ephemerides",
        "DOP too large",
        "residuals too large",
        "no convergence",
        "not enough measurements after outlier rejection",
        "export laws",
        "not enough differential corrections",
        "base station coordinates unavailable",
        "ambiguities not fixed and fixed-only output requested",
    };
    static uint32_t lastReport = 0;

    // Allow time for the receiver to start and be configured
    if ((online.gnss == false) || (millis() < 60000) || inMainMenu)
        return;
    if ((millis() - lastReport) < 10000)
        return;
    lastReport = millis();

    uint32_t pvtAge = millis() - _pvtArrivalMillis;
    uint32_t channelAge = millis() - _channelStatusArrivalMillis;
    bool pvtStale = (_pvtArrivalMillis == 0) || (pvtAge > 5000);       // Expected every 500 ms
    bool channelStale = (_channelStatusArrivalMillis == 0) || (channelAge > 10000); // Expected every 2 s

    if (pvtStale)
    {
        if (_pvtArrivalMillis == 0)
            systemPrintln("mosaic-X5: no SBF PVTGeodetic received: fix and position are not being updated");
        else
            systemPrintf("mosaic-X5: no SBF PVTGeodetic for %d s: fix and position are not being updated\r\n",
                         pvtAge / 1000);
    }
    if (channelStale)
    {
        if (_channelStatusArrivalMillis == 0)
            systemPrintln("mosaic-X5: no SBF ChannelStatus received: satellites in view is not being updated");
        else
            systemPrintf("mosaic-X5: no SBF ChannelStatus for %d s: satellites in view is not being updated\r\n",
                         channelAge / 1000);
    }

    if (settings.debugGnss)
    {
        const char *errorText =
            (_pvtError < (sizeof(pvtErrors) / sizeof(pvtErrors[0]))) ? pvtErrors[_pvtError] : "unknown";
        systemPrintf("mosaic-X5 SBF: PVT mode %d error %d (%s), PVTGeodetic %ld ms ago, ChannelStatus %ld ms ago, "
                     "SIV %d, COM2 received %lu bytes, SBF blocks rejected %lu\r\n",
                     _fixType, _pvtError, errorText, (_pvtArrivalMillis == 0) ? -1L : (long)pvtAge,
                     (_channelStatusArrivalMillis == 0) ? -1L : (long)channelAge, _satellitesInView,
                     (unsigned long)_com2BytesReceived, (unsigned long)_sbfBlocksRejected);
    }
}

//----------------------------------------
void GNSS_MOSAIC::updateSD()
{
    // See comments in update() above
    // updateSD() is probably the best place to check if an SD card has been inserted / removed
    static bool previousCardPresent = sdCardPresent(); // This only gets called once

    // Check if card has been inserted / removed
    // In both cases, perform a soft reset
    // The X5 is not good at recognizing if a card is inserted after power-on, or was present but has been removed
    if (previousCardPresent != sdCardPresent())
    {
        previousCardPresent = sdCardPresent();

        systemPrint("microSD card has been ");
        systemPrint(previousCardPresent ? "inserted" : "removed");
        systemPrintln(". Performing a soft reset...");

        sendWithResponse("erst,soft,none\n\r", "ResetReceiver");

        // Allow many retries
        int retries = 0;
        int retryLimit = 30;

        // If the card has been removed, the soft reset takes extra time. Allow more retries
        if (!previousCardPresent)
            retryLimit = 40;

        // Set COM4 to: CMD input (only), SBF output (only) on Facet mosaic
        if (productVariant == RTK_FACET_MOSAIC)
        {
            while (!sendWithResponse("sdio,COM4,CMD,SBF\n\r", "DataInOut"))
            {
                if (retries == retryLimit)
                    break;
                retries++;
                sendWithResponse("SSSSSSSSSSSSSSSSSSSS\n\r", "COM4>"); // Send escape sequence
            }
        }

        if (retries == retryLimit)
        {
            systemPrintln("Soft reset failed!");
        }
    }
}

//----------------------------------------
void GNSS_MOSAIC::waitSBFReceiverSetup(HardwareSerial *serialPort, unsigned long timeout)
{
    uint8_t *buffer;
    size_t bufferLength;

    // Note: _isBlocking should be set externally - if needed

    const SEMP_PARSER_DESCRIPTION *sbfParserTable[] = {&sempSbfParserDescription};
    const int sbfParserCount = sizeof(sbfParserTable) / sizeof(sbfParserTable[0]);
    SEMP_PARSE_STATE *sbfParse;

    // Initialize the SBF parser for the mosaic-X5
    bufferLength = sempGetBufferLength(sbfParserTable, sbfParserCount, 500);
    buffer = (uint8_t *)rtkMalloc(bufferLength, "Sbf Buffer");
    sbfParse = sempBeginParser("Sbf", sbfParserTable, sbfParserCount, buffer, bufferLength, // Buffer length
                               processSBFReceiverSetup,                                     // eom Call Back
                               output); // Routine to output an error character
    if (!sbfParse)
        reportFatalError("Failed to initialize the SBF parser");

    unsigned long startTime = millis();
    while (((millis() - startTime) < timeout) && (_receiverSetupSeen == false))
    {
        if (serialPort->available())
        {
            // Update the parser state based on the incoming byte
            sempParseNextByte(sbfParse, serialPort->read());
        }
    }

    rtkFree(buffer, "Sbf Buffer");
}

//----------------------------------------
// Check if given baud rate is allowed
//----------------------------------------
bool GNSS_MOSAIC::baudIsAllowed(uint32_t baudRate)
{
    for (int x = 0; x < MAX_MOSAIC_COM_RATES; x++)
        if (mosaicComRates[x].rate == baudRate)
            return (true);
    return (false);
}

uint32_t GNSS_MOSAIC::baudGetMinimum()
{
    return (mosaicComRates[0].rate);
}

uint32_t GNSS_MOSAIC::baudGetMaximum()
{
    return (mosaicComRates[MAX_MOSAIC_COM_RATES - 1].rate);
}

// Return true if the receiver is detected
bool GNSS_MOSAIC::isPresent()
{
    systemPrintln("Starting communication with mosaic-X5");
    paintMosaicBooting();

    if (productVariant == RTK_FACET_MOSAIC)
    {
        // Set COM4 to: CMD input (only), SBF output (only)
        // The module is already confirmed to be a mosaic-X5 here, so poll patiently while it
        // boots (documented as ~10 seconds typical, but can run longer) instead of soft-resetting
        // it. A soft reset issued mid-boot restarts the boot process, turning a merely slow boot
        // into a guaranteed failure.
        // COM4 stays silent until much later in the boot than the FP series' COM1, so this
        // platform needs longer per-attempt timeouts
        return isPresentOnSerial(serial2GNSS, "sdio,COM4,CMD,SBF\n\r", "DataInOut", "COM4>", 25, false, 2000, 500);
    }
    else if (productVariant == RTK_FACET_FP)
    {
        // Set COM1 to: auto input, RTCMv3+SBF+NMEA+Encapsulate output
        // See comment above - no soft reset here either, the module is already known to be a mosaic-X5
        return isPresentOnSerial(serialGNSS, "sdio,COM1,auto,RTCMv3+SBF+NMEA+Encapsulate\n\r", "DataInOut", "COM1>", 25,
                                 false);
    }
    else
        systemPrintln("MOSAIC isPresent: Uncaught platform");

    return false;
}

// Return true if the receiver is detected
bool GNSS_MOSAIC::isPresentOnSerial(HardwareSerial *serialPort, const char *command, const char *response,
                                    const char *console, int retryLimit, bool attemptSoftReset,
                                    unsigned long commandTimeout, unsigned long consoleTimeout)
{
    // Mosaic could still be starting up, so allow many retries
    for (int retries = 0; retries <= retryLimit; retries++)
    {
        if (sendWithResponse(serialPort, command, response, commandTimeout))
            return (true);
        sendWithResponse(serialPort, "SSSSSSSSSSSSSSSSSSSS\n\r", console, consoleTimeout); // Send escape sequence
    }

    if (!attemptSoftReset)
    {
        systemPrintln("Could not communicate with mosaic-X5 at selected baud rate");
        return (false);
    }

    systemPrintln("Could not communicate with mosaic-X5 at selected baud rate. Attempting a soft reset...");

    sendWithResponse(serialPort, "erst,soft,none\n\r", "ResetReceiver", 100);

    for (int retries = 0; retries <= retryLimit; retries++)
    {
        if (sendWithResponse(serialPort, command, response, commandTimeout))
            return (true);
        sendWithResponse(serialPort, "SSSSSSSSSSSSSSSSSSSS\n\r", console, 1000); // Send escape sequence
    }

    systemPrintln("Could not communicate with mosaic-X5 at selected baud rate");
    return (false);
}

//==========================================================================
// Parser support routines
//==========================================================================

void nmeaExtractStdDeviations(char *nmeaSentence, int sentenceLength)
{
    // Identify sentence type
    char sentenceType[strlen("GST") + 1] = {0};
    strncpy(sentenceType, &nmeaSentence[3],
            3); // Copy three letters, starting in spot 3. Null terminated from array initializer.

    // Look for GST
    if (strncmp(sentenceType, "GST", sizeof(sentenceType)) == 0)
    {
        const int latitudeComma = 6;
        const int longitudeComma = 7;

        uint8_t latitudeStart = 0;
        uint8_t latitudeStop = 0;
        uint8_t longitudeStart = 0;
        uint8_t longitudeStop = 0;

        int commaCount = 0;
        for (int x = 0; x < strnlen(nmeaSentence, sentenceLength); x++) // Assumes sentence is null terminated
        {
            if (nmeaSentence[x] == ',')
            {
                commaCount++;
                if (commaCount == latitudeComma)
                    latitudeStart = x + 1;
                if (commaCount == latitudeComma + 1)
                    latitudeStop = x;
                if (commaCount == longitudeComma)
                    longitudeStart = x + 1;
                if (commaCount == longitudeComma + 1)
                    longitudeStop = x;
            }
            if (nmeaSentence[x] == '*')
            {
                break;
            }
        }

        if (latitudeStart == 0 || latitudeStop == 0 || longitudeStart == 0 || longitudeStop == 0)
        {
            return;
        }

        // Extract the latitude std. dev.
        char stdDev[strlen("-10000.000") + 1]; // 3 decimals
        strncpy(stdDev, &nmeaSentence[latitudeStart], latitudeStop - latitudeStart);
        GNSS_MOSAIC *mosaic = (GNSS_MOSAIC *)gnss;
        mosaic->_latStdDev = (float)atof(stdDev);

        // Extract the longitude std. dev.
        strncpy(stdDev, &nmeaSentence[longitudeStart], longitudeStop - longitudeStart);
        mosaic->_lonStdDev = (float)atof(stdDev);
    }
}

//----------------------------------------
void processSBFReceiverSetup(SEMP_PARSE_STATE *parse, uint16_t type)
{
    // If this is ReceiverSetup, extract some data
    if (sempSbfGetBlockNumber(parse) == 5902)
    {
        snprintf(gnssUniqueId, sizeof(gnssUniqueId), "%s", sempSbfGetString(parse, 156)); // Extract RxSerialNumber

        snprintf(gnssFirmwareVersion, sizeof(gnssFirmwareVersion), "%s",
                 sempSbfGetString(parse, 196)); // Extract RXVersion

        // gnssFirmwareVersion is 4.14.4, 4.14.10.1, etc.
        // Create gnssFirmwareVersionInt from the first two fields only, so it will fit on the OLED
        int versionMajor = 0;
        int versionMinor = 0;
        int versionPatch = 0;
        int versionRevision = 0;
        int versionFields =
            sscanf(gnssFirmwareVersion, "%d.%d.%d.%d", &versionMajor, &versionMinor, &versionPatch, &versionRevision);
        if (versionFields >= 2)
        {
            _versionMajor = versionMajor;
            _versionMinor = versionMinor;
            _versionPatch = (versionFields >= 3) ? versionPatch : 0;
            _versionRevision = (versionFields >= 4) ? versionRevision : 0;
            gnssFirmwareVersionInt = (_versionMajor * 100) + _versionMinor;
        }

        GNSS_MOSAIC *mosaic = (GNSS_MOSAIC *)gnss;
        mosaic->_receiverSetupSeen = true;
    }
}

//----------------------------------------
// Call back from within the SBF parser, for end of valid message
// Process a complete message incoming from parser
// The data is SBF. It could be:
//   PVTGeodetic
//   ReceiverTime
//   Encapsulated NMEA
//   Encapsulated RTCMv3
//----------------------------------------
void processUart1SBF(SEMP_PARSE_STATE *parse, uint16_t type)
{
    GNSS_MOSAIC *mosaic = (GNSS_MOSAIC *)gnss;

    // if (((settings.debugGnss == true) || PERIODIC_DISPLAY(PD_GNSS_DATA_RX)) && !inMainMenu)
    // {
    //     // Don't call PERIODIC_CLEAR(PD_GNSS_DATA_RX); here. Let processUart1Message do it via rtkParse
    //     systemPrintf("Processing SBF Block %d (%d bytes) from mosaic-X5\r\n", sempSbfGetBlockNumber(parse),
    //     parse->length);
    // }

    // If this is PVTGeodetic, extract some data
    if (sempSbfGetBlockNumber(parse) == 4007)
        mosaic->storeBlock4007(parse);

    // If this is ChannelStatus, extract some data
    if (sempSbfGetBlockNumber(parse) == 4013)
        mosaic->storeBlock4013(parse);

    // If this is ReceiverStatus, extract some data
    if (sempSbfGetBlockNumber(parse) == 4014)
        mosaic->storeBlock4014(parse);

    // If this is DiskStatus, extract some data
    if (sempSbfGetBlockNumber(parse) == 4059)
        mosaic->storeBlock4059(parse);

    // If this is InputLink, extract some data
    if (sempSbfGetBlockNumber(parse) == 4090)
        mosaic->storeBlock4090(parse);

    // If this is ReceiverTime, extract some data
    if (sempSbfGetBlockNumber(parse) == 5914)
        mosaic->storeBlock5914(parse);

    // If this is encapsulated NMEA or RTCMv3, pass it to the main parser
    if (sempSbfIsEncapsulatedNMEA(parse) || sempSbfIsEncapsulatedRTCMv3(parse))
    {
        uint16_t len = sempSbfGetEncapsulatedPayloadLength(parse);
        const uint8_t *ptr = sempSbfGetEncapsulatedPayload(parse);
        for (uint16_t i = 0; i < len; i++)
            sempParseNextByte(rtkParse, *ptr++);
    }
}

//==========================================================================
// Boot Time Verification
//==========================================================================

//----------------------------------------
// Verify tables and index into the tables have the same lengths
// This routine is called during boot and only continues execution when
// the table lengths match
//----------------------------------------
void mosaicVerifyTables()
{
    // Verify the table lengths
    if (MOSAIC_NUM_FILE_DURATIONS != MAX_MOSAIC_FILE_DURATIONS)
        reportFatalError("Fix mosaicFileDuration_e to match mosaicFileDurations");
    if (MOSAIC_NUM_OBS_INTERVALS != MAX_MOSAIC_OBS_INTERVALS)
        reportFatalError("Fix mosaicObsInterval_e to match mosaicObsIntervals");
    if (MOSAIC_NUM_COM_RATES != MAX_MOSAIC_COM_RATES)
        reportFatalError("Fix mosaicCOMBaud to match mosaicComRates");
    if (MOSAIC_NUM_PPS_INTERVALS != MAX_MOSAIC_PPS_INTERVALS)
        reportFatalError("Fix mosaicPpsIntervals to match mosaicPPSIntervals");
    if (MOSAIC_NUM_SIGNAL_CONSTELLATIONS != MAX_MOSAIC_CONSTELLATIONS)
        reportFatalError("Fix mosaicConstellations to match mosaicSignalConstellations");
    if (MOSAIC_NUM_MSG_RATES != MAX_MOSAIC_MSG_RATES)
        reportFatalError("Fix mosaicMessageRates to match mosaicMsgRates");
    if (MOSAIC_NUM_RTCM_V3_INTERVAL_GROUPS != MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS)
        reportFatalError("Fix mosaicRTCMv3IntervalGroups to match mosaicRTCMv3MsgIntervalGroups");
    if (MOSAIC_NUM_DYN_MODELS != MAX_MOSAIC_RX_DYNAMICS)
        reportFatalError("Fix mosaic_Dynamics to match mosaicReceiverDynamics");
}

//==========================================================================

/*
void mosaicX5flushRX(unsigned long timeout)
{
    if (timeout > 0)
    {
        unsigned long startTime = millis();
        while ((millis() - startTime) < timeout)
        {
            if (serial2GNSS->available())
            {
                uint8_t c = serial2GNSS->read();
                if ((settings.debugGnss == true) && (!inMainMenu))
                    systemPrintf("%c", (char)c);
            }
        }
    }
    else
    {
        while (serial2GNSS->available())
        {
            uint8_t c = serial2GNSS->read();
            if ((settings.debugGnss == true) && (!inMainMenu))
                systemPrintf("%c", (char)c);
        }
    }
}

bool mosaicX5waitCR(unsigned long timeout)
{
    unsigned long startTime = millis();
    while ((millis() - startTime) < timeout)
    {
        if (serial2GNSS->available())
        {
            uint8_t c = serial2GNSS->read();
            if ((settings.debugGnss == true) && (!inMainMenu))
                systemPrintf("%c", (char)c);
            if (c == '\r')
                return true;
        }
    }
    return false;
}
*/

//----------------------------------------
// List available settings, their type in CSV, and value
//----------------------------------------
bool mosaicCommandList(RTK_Settings_Types type, int settingsIndex, bool inCommands, int qualifier, char *settingName,
                       size_t settingNameSize, char *settingValue)
{
    switch (type)
    {
    default:
        return false;

    case tMosaicConst: {
        // Record Mosaic Constellations
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            if (!commandSettingChanged(&settings.mosaicConstellations[x], sizeof(settings.mosaicConstellations[x])))
                continue;

            snprintf(settingName, settingNameSize, "%s%s", rtkSettingsEntries[settingsIndex].name,
                     mosaicSignalConstellations[x].configName);

            getSettingValue(inCommands, settingName, settingValue);
            commandSendExecuteListResponse(settingName, "tMosaicConst", settingValue);
        }
    }
    break;
    case tMosaicMSNmea: {
        // Record Mosaic NMEA message streams
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            if (!commandSettingChanged(&settings.mosaicMessageStreamNMEA[x],
                                       sizeof(settings.mosaicMessageStreamNMEA[x])))
                continue;

            snprintf(settingName, settingNameSize, "%s%s", rtkSettingsEntries[settingsIndex].name,
                     mosaicMessagesNMEA[x].msgTextName);

            getSettingValue(inCommands, settingName, settingValue);
            commandSendExecuteListResponse(settingName, "tMosaicMSNmea", settingValue);
        }
    }
    break;
    case tMosaicSINmea: {
        // Record Mosaic NMEA stream intervals
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            if (!commandSettingChanged(&settings.mosaicStreamIntervalsNMEA[x],
                                       sizeof(settings.mosaicStreamIntervalsNMEA[x])))
                continue;

            snprintf(settingName, settingNameSize, "%s%d", rtkSettingsEntries[settingsIndex].name, x);

            getSettingValue(inCommands, settingName, settingValue);
            commandSendExecuteListResponse(settingName, "tMosaicSINmea", settingValue);
        }
    }
    break;
    case tMosaicMIRvRT: {
        // Record Mosaic Rover RTCM intervals
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            if (!commandSettingChanged(&settings.mosaicMessageIntervalsRTCMv3Rover[x],
                                       sizeof(settings.mosaicMessageIntervalsRTCMv3Rover[x])))
                continue;

            snprintf(settingName, settingNameSize, "%s%s", rtkSettingsEntries[settingsIndex].name,
                     mosaicRTCMv3MsgIntervalGroups[x].name);

            getSettingValue(inCommands, settingName, settingValue);
            commandSendExecuteListResponse(settingName, "tMosaicMIRvRT", settingValue);
        }
    }
    break;
    case tMosaicMIBaRT: {
        // Record Mosaic Base RTCM intervals
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            if (!commandSettingChanged(&settings.mosaicMessageIntervalsRTCMv3Base[x],
                                       sizeof(settings.mosaicMessageIntervalsRTCMv3Base[x])))
                continue;

            snprintf(settingName, settingNameSize, "%s%s", rtkSettingsEntries[settingsIndex].name,
                     mosaicRTCMv3MsgIntervalGroups[x].name);

            getSettingValue(inCommands, settingName, settingValue);
            commandSendExecuteListResponse(settingName, "tMosaicMIBaRT", settingValue);
        }
    }
    break;
    case tMosaicMERvRT: {
        // Record Mosaic Rover RTCM enabled
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            if (!commandSettingChanged(&settings.mosaicMessageEnabledRTCMv3Rover[x],
                                       sizeof(settings.mosaicMessageEnabledRTCMv3Rover[x])))
                continue;

            snprintf(settingName, settingNameSize, "%s%s", rtkSettingsEntries[settingsIndex].name,
                     mosaicMessagesRTCMv3[x].name);

            getSettingValue(inCommands, settingName, settingValue);
            commandSendExecuteListResponse(settingName, "tMosaicMERvRT", settingValue);
        }
    }
    break;
    case tMosaicMEBaRT: {
        // Record Mosaic Base RTCM enabled
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            if (!commandSettingChanged(&settings.mosaicMessageEnabledRTCMv3Base[x],
                                       sizeof(settings.mosaicMessageEnabledRTCMv3Base[x])))
                continue;

            snprintf(settingName, settingNameSize, "%s%s", rtkSettingsEntries[settingsIndex].name,
                     mosaicMessagesRTCMv3[x].name);

            getSettingValue(inCommands, settingName, settingValue);
            commandSendExecuteListResponse(settingName, "tMosaicMEBaRT", settingValue);
        }
    }
    break;
    }
    return true;
}

//----------------------------------------
// Add types to a JSON array
//----------------------------------------
void mosaicCommandTypeJson(JsonArray &command_types)
{
    JsonObject command_types_tMosaicConst = command_types.add<JsonObject>();
    command_types_tMosaicConst["name"] = "tMosaicConst";
    command_types_tMosaicConst["description"] = "mosaic-X5 GNSS constellations";
    command_types_tMosaicConst["instruction"] = "Enable / disable each GNSS constellation";
    command_types_tMosaicConst["prefix"] = "constellation_";
    JsonArray command_types_tMosaicConst_keys = command_types_tMosaicConst["keys"].to<JsonArray>();
    for (int x = 0; x < MAX_MOSAIC_CONSTELLATIONS; x++)
        command_types_tMosaicConst_keys.add(mosaicSignalConstellations[x].configName);
    JsonArray command_types_tMosaicConst_values = command_types_tMosaicConst["values"].to<JsonArray>();
    command_types_tMosaicConst_values.add("0");
    command_types_tMosaicConst_values.add("1");

    JsonObject command_types_tMosaicMSNmea = command_types.add<JsonObject>();
    command_types_tMosaicMSNmea["name"] = "tMosaicMSNmea";
    command_types_tMosaicMSNmea["description"] = "mosaic-X5 message stream for NMEA";
    command_types_tMosaicMSNmea["instruction"] = "Select the message stream for each NMEA message (0 = Off)";
    command_types_tMosaicMSNmea["prefix"] = "messageStreamNMEA_";
    JsonArray command_types_tMosaicMSNmea_keys = command_types_tMosaicMSNmea["keys"].to<JsonArray>();
    for (int x = 0; x < MAX_MOSAIC_NMEA_MSG; x++)
        command_types_tMosaicMSNmea_keys.add(mosaicMessagesNMEA[x].msgTextName);
    JsonArray command_types_tMosaicMSNmea_values = command_types_tMosaicMSNmea["values"].to<JsonArray>();
    command_types_tMosaicMSNmea_values.add("0");
    command_types_tMosaicMSNmea_values.add("1");
    command_types_tMosaicMSNmea_values.add("2");

    JsonObject command_types_tMosaicSINmea = command_types.add<JsonObject>();
    command_types_tMosaicSINmea["name"] = "tMosaicSINmea";
    command_types_tMosaicSINmea["description"] = "mosaic-X5 NMEA message intervals";
    command_types_tMosaicSINmea["instruction"] = "Set the interval for each NMEA stream";
    command_types_tMosaicSINmea["prefix"] = "streamIntervalNMEA_";
    JsonArray command_types_tMosaicSINmea_keys = command_types_tMosaicSINmea["keys"].to<JsonArray>();
    command_types_tMosaicSINmea_keys.add("1");
    command_types_tMosaicSINmea_keys.add("2");
    JsonArray command_types_tMosaicSINmea_values = command_types_tMosaicSINmea["values"].to<JsonArray>();
    for (int y = 0; y < MAX_MOSAIC_MSG_RATES; y++)
        command_types_tMosaicSINmea_values.add(mosaicMsgRates[y].humanName);

    JsonObject command_types_tMosaicMIRvRT = command_types.add<JsonObject>();
    command_types_tMosaicMIRvRT["name"] = "tMosaicMIRvRT";
    command_types_tMosaicMIRvRT["description"] = "mosaic-X5 RTCM message intervals - Rover";
    command_types_tMosaicMIRvRT["instruction"] = "Set the RTCM message interval in seconds for Rover";
    command_types_tMosaicMIRvRT["prefix"] = "messageIntervalRTCMRover_";
    JsonArray command_types_tMosaicMIRvRT_keys = command_types_tMosaicMIRvRT["keys"].to<JsonArray>();
    for (int y = 0; y < MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS; y++)
        command_types_tMosaicMIRvRT_keys.add(mosaicRTCMv3MsgIntervalGroups[y].name);
    command_types_tMosaicMIRvRT["type"] = "float";
    command_types_tMosaicMIRvRT["value min"] = 0.1;
    command_types_tMosaicMIRvRT["value max"] = 600.0;

    JsonObject command_types_tMosaicMIBaRT = command_types.add<JsonObject>();
    command_types_tMosaicMIBaRT["name"] = "tMosaicMIBaRT";
    command_types_tMosaicMIBaRT["description"] = "mosaic-X5 RTCM message intervals - Base";
    command_types_tMosaicMIBaRT["instruction"] = "Set the RTCM message interval in seconds for Base";
    command_types_tMosaicMIBaRT["prefix"] = "messageIntervalRTCMBase_";
    JsonArray command_types_tMosaicMIBaRT_keys = command_types_tMosaicMIBaRT["keys"].to<JsonArray>();
    for (int y = 0; y < MAX_MOSAIC_RTCM_V3_INTERVAL_GROUPS; y++)
        command_types_tMosaicMIBaRT_keys.add(mosaicRTCMv3MsgIntervalGroups[y].name);
    command_types_tMosaicMIBaRT["type"] = "float";
    command_types_tMosaicMIBaRT["value min"] = 0.1;
    command_types_tMosaicMIBaRT["value max"] = 600.0;

    JsonObject command_types_tMosaicMERvRT = command_types.add<JsonObject>();
    command_types_tMosaicMERvRT["name"] = "tMosaicMERvRT";
    command_types_tMosaicMERvRT["description"] = "mosaic-X5 RTCM message enabled - Rover";
    command_types_tMosaicMERvRT["instruction"] = "Enable / disable Rover RTCM messages";
    command_types_tMosaicMERvRT["prefix"] = "messageEnabledRTCMRover_";
    JsonArray command_types_tMosaicMERvRT_keys = command_types_tMosaicMERvRT["keys"].to<JsonArray>();
    for (int y = 0; y < MAX_MOSAIC_RTCM_V3_MSG; y++)
        command_types_tMosaicMERvRT_keys.add(mosaicMessagesRTCMv3[y].name);
    JsonArray command_types_tMosaicMERvRT_values = command_types_tMosaicMERvRT["values"].to<JsonArray>();
    command_types_tMosaicMERvRT_values.add("0");
    command_types_tMosaicMERvRT_values.add("1");

    JsonObject command_types_tMosaicMEBaRT = command_types.add<JsonObject>();
    command_types_tMosaicMEBaRT["name"] = "tMosaicMEBaRT";
    command_types_tMosaicMEBaRT["description"] = "mosaic-X5 RTCM message enabled - Base";
    command_types_tMosaicMEBaRT["instruction"] = "Enable / disable Base RTCM messages";
    command_types_tMosaicMEBaRT["prefix"] = "messageEnabledRTCMBase_";
    JsonArray command_types_tMosaicMEBaRT_keys = command_types_tMosaicMEBaRT["keys"].to<JsonArray>();
    for (int y = 0; y < MAX_MOSAIC_RTCM_V3_MSG; y++)
        command_types_tMosaicMEBaRT_keys.add(mosaicMessagesRTCMv3[y].name);
    JsonArray command_types_tMosaicMEBaRT_values = command_types_tMosaicMEBaRT["values"].to<JsonArray>();
    command_types_tMosaicMEBaRT_values.add("0");
    command_types_tMosaicMEBaRT_values.add("1");
}

//----------------------------------------
// Called by gnssCreateString to build settings file string
//----------------------------------------
bool mosaicCreateString(RTK_Settings_Types type, int settingsIndex, char *newSettings)
{
    switch (type)
    {
    default:
        return false;

    case tMosaicConst: {
        // Record Mosaic Constellations
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            char tempString[50];
            snprintf(tempString, sizeof(tempString), "%s%s,%s,", rtkSettingsEntries[settingsIndex].name,
                     mosaicSignalConstellations[x].configName,
                     ((settings.mosaicConstellations[x] == 0) ? "false" : "true"));
            stringRecord(newSettings, tempString);
        }
    }
    break;
    case tMosaicMSNmea: {
        // Record Mosaic NMEA message streams
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            char tempString[50]; // messageRateNMEA_GGA,1,
            snprintf(tempString, sizeof(tempString), "%s%s,%0d,", rtkSettingsEntries[settingsIndex].name,
                     mosaicMessagesNMEA[x].msgTextName, settings.mosaicMessageStreamNMEA[x]);
            stringRecord(newSettings, tempString);
        }
    }
    break;
    case tMosaicSINmea: {
        // Record Mosaic NMEA stream intervals
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            char tempString[50]; // streamIntervalNMEA_1,10,
            snprintf(tempString, sizeof(tempString), "%s%d,%0d,", rtkSettingsEntries[settingsIndex].name, x,
                     settings.mosaicStreamIntervalsNMEA[x]);
            stringRecord(newSettings, tempString);
        }
    }
    break;
    case tMosaicMIRvRT: {
        // Record Mosaic Rover RTCM intervals
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            char tempString[50];
            snprintf(tempString, sizeof(tempString), "%s%s,%0.2f,", rtkSettingsEntries[settingsIndex].name,
                     mosaicRTCMv3MsgIntervalGroups[x].name, settings.mosaicMessageIntervalsRTCMv3Rover[x]);
            stringRecord(newSettings, tempString);
        }
    }
    break;
    case tMosaicMIBaRT: {
        // Record Mosaic Base RTCM intervals
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            char tempString[50];
            snprintf(tempString, sizeof(tempString), "%s%s,%0.2f,", rtkSettingsEntries[settingsIndex].name,
                     mosaicRTCMv3MsgIntervalGroups[x].name, settings.mosaicMessageIntervalsRTCMv3Base[x]);
            stringRecord(newSettings, tempString);
        }
    }
    break;
    case tMosaicMERvRT: {
        // Record Mosaic Rover RTCM enabled
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            char tempString[50];
            snprintf(tempString, sizeof(tempString), "%s%s,%s,", rtkSettingsEntries[settingsIndex].name,
                     mosaicMessagesRTCMv3[x].name, settings.mosaicMessageEnabledRTCMv3Rover[x] == 0 ? "false" : "true");
            stringRecord(newSettings, tempString);
        }
    }
    break;
    case tMosaicMEBaRT: {
        // Record Mosaic Base RTCM enabled
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            char tempString[50];
            snprintf(tempString, sizeof(tempString), "%s%s,%s,", rtkSettingsEntries[settingsIndex].name,
                     mosaicMessagesRTCMv3[x].name, settings.mosaicMessageEnabledRTCMv3Base[x] == 0 ? "false" : "true");
            stringRecord(newSettings, tempString);
        }
    }
    break;
    }
    return true;
}

//----------------------------------------
// Return setting value as a string
//----------------------------------------
bool mosaicGetSettingValue(RTK_Settings_Types type, const char *suffix, int settingsIndex, int qualifier,
                           char *settingValueStr)
{
    switch (type)
    {
    case tMosaicConst: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == mosaicSignalConstellations[x].configName[0]) &&
                (strcmp(suffix, mosaicSignalConstellations[x].configName) == 0))
            {
                writeToString(settingValueStr, settings.mosaicConstellations[x]);
                return true;
            }
        }
    }
    break;
    case tMosaicMSNmea: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == mosaicMessagesNMEA[x].msgTextName[0]) &&
                (strcmp(suffix, mosaicMessagesNMEA[x].msgTextName) == 0))
            {
                writeToString(settingValueStr, settings.mosaicMessageStreamNMEA[x]);
                return true;
            }
        }
    }
    break;
    case tMosaicSINmea: {
        int stream;
        if (commandSuffixIndex(suffix, "%d", qualifier, &stream))
        {
            // The interval name ("500ms"), as LIST shows it. SET accepts the name or the index.
            uint8_t interval = settings.mosaicStreamIntervalsNMEA[stream];
            if (interval < MAX_MOSAIC_MSG_RATES)
                writeToString(settingValueStr, (char *)mosaicMsgRates[interval].humanName);
            else
                writeToString(settingValueStr, interval);
            return true;
        }
    }
    break;
    case tMosaicMIRvRT: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == mosaicRTCMv3MsgIntervalGroups[x].name[0]) &&
                (strcmp(suffix, mosaicRTCMv3MsgIntervalGroups[x].name) == 0))
            {
                writeToString(settingValueStr, settings.mosaicMessageIntervalsRTCMv3Rover[x]);
                return true;
            }
        }
    }
    break;
    case tMosaicMIBaRT: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == mosaicRTCMv3MsgIntervalGroups[x].name[0]) &&
                (strcmp(suffix, mosaicRTCMv3MsgIntervalGroups[x].name) == 0))
            {
                writeToString(settingValueStr, settings.mosaicMessageIntervalsRTCMv3Base[x]);
                return true;
            }
        }
    }
    break;
    case tMosaicMERvRT: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == mosaicMessagesRTCMv3[x].name[0]) && (strcmp(suffix, mosaicMessagesRTCMv3[x].name) == 0))
            {
                writeToString(settingValueStr, settings.mosaicMessageEnabledRTCMv3Rover[x]);
                return true;
            }
        }
    }
    break;
    case tMosaicMEBaRT: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == mosaicMessagesRTCMv3[x].name[0]) && (strcmp(suffix, mosaicMessagesRTCMv3[x].name) == 0))
            {
                writeToString(settingValueStr, settings.mosaicMessageEnabledRTCMv3Base[x]);
                return true;
            }
        }
    }
    break;
    }
    return false;
}

//----------------------------------------
// Test for mosaic on UART1 of the ESP32 on Facet FP
//----------------------------------------
bool mosaicIsPresentOnFacetFP()
{
    // Locally instantiate the hardware and library so it will release on exit
    HardwareSerial serialTestGNSS(2);
    GNSS_MOSAIC mosaic;

    // Check with 115200 initially. If that succeeds, increase to 460800
    serialTestGNSS.begin(115200, SERIAL_8N1, pin_GnssUart_RX, pin_GnssUart_TX);

    // With 3 retries:
    //   With X5 firmware 4.14.4:    isPresentOnSerial detects the GNSS - just
    //   With X5 firmware 4.14.10.1: isPresentOnSerial fails to detect the GNSS
    // With 5 retries:
    //   With X5 firmware 4.14.10.1: isPresentOnSerial detects the GNSS

    // Only try 5 times. LG290P detection will have been done first. X5 should have booted. Baud rate could be wrong.
    if (mosaic.isPresentOnSerial(&serialTestGNSS, "sdio,COM1,auto,RTCMv3+SBF+NMEA+Encapsulate\n\r", "DataInOut",
                                 "COM1>", 5) == true)
    {
        if (settings.debugGnss)
            systemPrintln("mosaic-X5 detected at 115200 baud");
    }
    else
    {
        if (settings.debugGnss)
            systemPrintln("mosaic-X5 not detected at 115200 baud. Trying 460800");
    }

    // Now increase the baud rate to 460800
    // The baud rate change is immediate. The response is returned at the new baud rate
    serialTestGNSS.write("scs,COM1,baud460800,bits8,No,bit1,none\n\r");

    delay(1000);
    serialTestGNSS.end();
    serialTestGNSS.begin(460800, SERIAL_8N1, pin_GnssUart_RX, pin_GnssUart_TX);

    // Only try 5 times, so we fail and pass on to the next Facet GNSS detection
    if (mosaic.isPresentOnSerial(&serialTestGNSS, "sdio,COM1,auto,RTCMv3+SBF+NMEA+Encapsulate\n\r", "DataInOut",
                                 "COM1>", 5) == true)
    {
        // serialGNSS and serial2GNSS have not yet been begun. We need to saveConfiguration manually
        unsigned long start = millis();
        bool result = mosaic.sendWithResponse(&serialTestGNSS, "eccf,Current,Boot\n\r", "CopyConfigFile", 5000);
        if (settings.debugGnss)
            systemPrintf("saveConfiguration: sendWithResponse returned %s after %d ms\r\n", result ? "true" : "false",
                         millis() - start);
        if (settings.debugGnss)
            systemPrintf("mosaic-X5 baud rate %supdated\r\n", result ? "" : "NOT ");
        serialTestGNSS.end();
        return result;
    }

    serialTestGNSS.end();
    return false;
}

//----------------------------------------
// Called by gnssDetectReceiverType to create the GNSS_MOSAIC class instance
//----------------------------------------
void mosaicNewClass()
{
    gnss = (GNSS *)new GNSS_MOSAIC();

    present.gnss_mosaicX5 = true;
    present.minCN0 = true;
    present.minElevation = true;
    present.dynamicModel = true;
    present.mosaicMicroSd = true;
    present.rtcm1033AntennaDescription = true;
}

#ifdef COMPILE_FIRMWARE_UPDATE
//----------------------------------------
// mosaic-X5 firmware update support
//----------------------------------------

#define MOSAIC_FW_UPDATE_TRIGGER_CMD "exeResetReceiver, Upgrade, none\n\r"
#define MOSAIC_SUF_READY_TEXT "Ready for SUF download"
#define MOSAIC_ESCAPE_SEQUENCE "SSSSSSSSSSSSSSSSSSSS\n\r"
#define MOSAIC_PROMPT "COM1>"
#define MOSAIC_TIMEOUT_POLL 1000UL
#define MOSAIC_TIMEOUT_BOOTLOADER_ENTRY 45000UL
#define MOSAIC_TIMEOUT_POST_UPDATE_BOOT 30000UL
#define MOSAIC_NORMAL_BAUD 460800UL

static const uint32_t mosaicBaudCandidates[] = {460800, 921600, 115200, 230400, 9600};
static const uint32_t mosaicUpgradeBaudCandidates[] = {4000000, 3000000, 921600};
static uint32_t mosaicKnownBaud = 0;

// Facet FP only. mosaic-X5 OTA firmware updates are not currently supported on Facet
// mosaic - raising COM1's baud (needed to stream the .suf file at a usable rate) has been
// observed on real hardware to leave the receiver transmitting something on COM1 that never
// decodes as the expected reply, at every baud rate tried, and it never recovers - most
// likely COM1's Base-mode RTCM output (sr3o,COM1+COM2,...) surviving the baud change even
// though sdio,COM1,CMD,None silences it beforehand (sdio is a port-level TxDataType filter;
// sr3o is an independent, per-port output assignment sdio doesn't touch). Facet FP isn't
// affected - see mosaicFirmwareUpdate(), which reports this the same way OTA.ino's dispatch
// loop reports a subsystem with no update support at all (e.g. UM980, ZED-F9P).
static HardwareSerial *mosaicFirmwareUpdatePort()
{
    if (productVariant == RTK_FACET_FP)
        return serialGNSS;

    if (productVariant == RTK_FACET_MOSAIC)
        systemPrintln("mosaic-X5 firmware update over WiFi is not yet supported on Facet mosaic - see\r\n"
                     "mosaicFirmwareUpdatePort()'s comment. Use Test Sketches/Flash_Update/Mosaic_Update\r\n"
                     "connected directly to this unit, or the mosaic-X5's own web page over USB-C\r\n"
                     "(docs/firmware_update_mosaicX5.md), instead.");
    else
        systemPrintln("mosaic-X5 firmware update is not supported on this platform");

    return nullptr;
}

static bool mosaicWaitForPrompt(HardwareSerial &serialPort, const char *prompt, uint32_t timeoutMs)
{
    size_t promptLen = strlen(prompt);
    char window[32];
    size_t windowLen = 0;
    uint32_t deadline = millis() + timeoutMs;

    if ((promptLen == 0) || (promptLen >= sizeof(window)))
        return false;

    while ((int32_t)(millis() - deadline) < 0)
    {
        if (!serialPort.available())
        {
            yield();
            continue;
        }

        char character = (char)serialPort.read();
        if (windowLen < promptLen)
            window[windowLen++] = character;
        else
        {
            memmove(window, window + 1, promptLen - 1);
            window[promptLen - 1] = character;
        }

        if ((windowLen == promptLen) && (strncmp(window, prompt, promptLen) == 0))
            return true;
    }
    return false;
}

static bool mosaicTryBaud(HardwareSerial &serialPort, uint32_t baud)
{
    serialPort.updateBaudRate(baud);
    delay(10);

    for (uint8_t attempt = 0; attempt < 3; attempt++)
    {
        while (serialPort.available())
            serialPort.read();

        serialPort.print(MOSAIC_ESCAPE_SEQUENCE);
        if (mosaicWaitForPrompt(serialPort, MOSAIC_PROMPT, MOSAIC_TIMEOUT_POLL))
            return true;
    }
    return false;
}

static bool mosaicFindCommandPrompt(HardwareSerial &serialPort)
{
    if (mosaicKnownBaud != 0)
    {
        if (mosaicTryBaud(serialPort, mosaicKnownBaud))
            return true;
        systemPrintf("No response at previously-known %d baud, rescanning...\r\n", mosaicKnownBaud);
    }

    for (uint8_t index = 0; index < (sizeof(mosaicBaudCandidates) / sizeof(mosaicBaudCandidates[0])); index++)
    {
        systemPrintf("Checking communication at %d...\r\n", mosaicBaudCandidates[index]);
        if (mosaicTryBaud(serialPort, mosaicBaudCandidates[index]))
        {
            systemPrintf("  OK at %d baud.\r\n", mosaicBaudCandidates[index]);
            mosaicKnownBaud = mosaicBaudCandidates[index];
            return true;
        }
        systemPrintf("  No response at %d baud.\r\n", mosaicBaudCandidates[index]);
    }
    return false;
}

static bool mosaicTrySetBaud(HardwareSerial &serialPort, uint32_t baud)
{
    char command[48];
    snprintf(command, sizeof(command), "scs,COM1,baud%lu,bits8,No,bit1,none\n\r", (unsigned long)baud);

    systemPrintf("Attempting to raise COM1 to %lu baud...\r\n", (unsigned long)baud);
    while (serialPort.available())
        serialPort.read();
    serialPort.print(command);

    bool confirmed = mosaicWaitForPrompt(serialPort, "COMSettings", MOSAIC_TIMEOUT_POLL);
    bool responding = false;
    for (uint8_t attempt = 0; attempt < 5 && !responding; attempt++)
        responding = mosaicTryBaud(serialPort, baud);

    if (responding)
    {
        systemPrintf("  COM1 now running at %lu baud.\r\n", (unsigned long)baud);
        mosaicKnownBaud = baud;
        return true;
    }

    systemPrintf("  %lu baud not usable (%s) - reconnecting at a known rate...\r\n", (unsigned long)baud,
                 confirmed ? "no response after switch" : "change not confirmed");
    mosaicFindCommandPrompt(serialPort);
    return false;
}

static bool mosaicRaiseBaud(HardwareSerial &serialPort)
{
    for (uint8_t index = 0; index < (sizeof(mosaicUpgradeBaudCandidates) / sizeof(mosaicUpgradeBaudCandidates[0])); index++)
    {
        uint32_t baud = mosaicUpgradeBaudCandidates[index];
        if (baud <= mosaicKnownBaud)
            break;

        if (mosaicTrySetBaud(serialPort, baud))
            return true;
    }
    return false;
}

static bool mosaicEnterBootloaderMode(HardwareSerial &serialPort)
{
    if (mosaicFindCommandPrompt(serialPort) == false)
        return false;

    uint32_t baudBeforeRaise = mosaicKnownBaud;
    bool raised = mosaicRaiseBaud(serialPort);
    uint32_t raisedBaud = mosaicKnownBaud;

    systemPrintln("Requesting mosaic-X5 firmware upgrade mode...");
    serialPort.print(MOSAIC_FW_UPDATE_TRIGGER_CMD);

    if (mosaicWaitForPrompt(serialPort, MOSAIC_SUF_READY_TEXT, MOSAIC_TIMEOUT_BOOTLOADER_ENTRY) == false)
    {
        if (!raised)
        {
            systemPrintln("  ERROR: receiver did not report ready for SUF download.");
            return false;
        }

        systemPrintf("  No response at %lu after upgrade trigger - retrying at %lu...\r\n", (unsigned long)raisedBaud,
                     (unsigned long)baudBeforeRaise);
        serialPort.updateBaudRate(baudBeforeRaise);
        mosaicKnownBaud = baudBeforeRaise;
        delay(10);

        if (mosaicWaitForPrompt(serialPort, MOSAIC_SUF_READY_TEXT, MOSAIC_TIMEOUT_BOOTLOADER_ENTRY) == false)
        {
            systemPrintln("  ERROR: receiver did not report ready for SUF download.");
            return false;
        }
    }

    systemPrintln("  Receiver is ready for SUF download.");
    return true;
}

static bool mosaicUpdateFirmware(HardwareSerial &serialPort, const uint8_t *data, uint32_t bytesToWrite)
{
    return serialPort.write(data, bytesToWrite) == bytesToWrite;
}

static void mosaicFinishUpdate(HardwareSerial &serialPort)
{
    uint8_t maxPolls = MOSAIC_TIMEOUT_POST_UPDATE_BOOT / MOSAIC_TIMEOUT_POLL;

    firmwareUpdateStatusWebsocket("gnssOtaFirmwareStatus", "Waiting for device to reboot...");

    systemPrintf("Polling for mosaic-X5 at %lu baud (once per second, up to %lu seconds)...\r\n",
                 (unsigned long)MOSAIC_NORMAL_BAUD, (unsigned long)(MOSAIC_TIMEOUT_POST_UPDATE_BOOT / 1000));

    serialPort.updateBaudRate(MOSAIC_NORMAL_BAUD);
    delay(10);

    bool reconnected = false;
    for (uint8_t attempt = 1; attempt <= maxPolls && !reconnected; attempt++)
    {
        while (serialPort.available())
            serialPort.read();
        serialPort.print(MOSAIC_ESCAPE_SEQUENCE);

        reconnected = mosaicWaitForPrompt(serialPort, MOSAIC_PROMPT, MOSAIC_TIMEOUT_POLL);
        systemPrintf("  Poll %d/%d: %s\r\n", attempt, maxPolls, reconnected ? "responded" : "no response");
    }

    if (reconnected)
    {
        mosaicKnownBaud = MOSAIC_NORMAL_BAUD;
        firmwareUpdateStatusWebsocket("gnssOtaFirmwareStatus", "100");
    }
    else
        mosaicFindCommandPrompt(serialPort);
}

//----------------------------------------
// Reads packetBytes from an already-open HTTP stream and feeds them to the device,
// reporting progress as it goes.
//
// The generic process is:
// 1) Call the mosaicEnterBootloaderMode function to increase the baudrate
//    and request firmware upload mode
// 2) Call firmwareUpdateProgressReset to initialize the progress bar and set
//    the file size
// 3) Loop reading firmware from the stream and writing it to the device, call
//    firmwareUpdateProgressCallback to update the progress bar
// 4) Call the mosaicFinishUpdate function to complete the flash write operation
// 5) Display any error message
// 6) Return the flash update success status (true/false) to the flash update
//    routine
// 7) The flash update routine display the final flash update operation status
//----------------------------------------
bool mosaicStreamFirmware(const char * subsystem,
                          const char * chip,
                          NetworkClient * stream,
                          size_t fileBytes,
                          uint32_t expectedCrc,
                          uint8_t * buffer,
                          size_t packetBytes)
{
    HardwareSerial * serialPort;
    size_t remainingBytes;
    bool success;

    do
    {
        remainingBytes = fileBytes;
        success = false;

        // Display the parameters
        if (settings.debugFirmwareUpdate && otaDebugVerbose)
        {
            systemPrintf("fileBytes: %d\r\n", fileBytes);
            systemPrintf("packetBytes: %d\r\n", packetBytes);
        }

        // mosaicFirmwareUpdatePort() returns nullptr for any platform the update sequence isn't
        // supported on - currently Facet mosaic (see its comment) plus anything else that isn't
        // Facet FP. Report it the same way OTA.ino's dispatch loop reports a subsystem with no
        // _firmwareUpdate/_streamFirmware at all (e.g. UM980, ZED-F9P): "Not currently available"
        // on the web config page (green - isFirmwareStatusError() only flags "failed" and "not
        // yet supported", so this text doesn't read as an error), and return false so the caller
        // moves on to other subsystems (e.g. the SOC) without starting anything here.
        serialPort = mosaicFirmwareUpdatePort();
        if (serialPort == nullptr)
        {
            firmwareUpdateStatusWebsocket("gnssOtaFirmwareStatus", "Not currently available");
            break;
        }

        // Initialize the progress bar
        firmwareUpdateProgressReset(fileBytes);

        systemPrintf("Starting %s (%s) firmware update...\r\n", subsystem, chip);
        if (mosaicEnterBootloaderMode(*serialPort) == false)
        {
            systemPrintln("Failed to enter mosaic-X5 upgrade mode.");
            break;
        }
        systemPrintf("%s (%s) is in upgrade mode.\r\n", subsystem, chip);

        // Compute the CRC across the entire file
        uint32_t crc = 0;

        // Loop until all data has been transferred or another error occurs.
        // HTTPS conections remain open even after the data has been transferred
        // and HTTP connections close after data has been transferred but some
        // may still be available.  Only test the network connection when no
        // data is available.
        systemPrintf("Streaming .suf file at %lu baud...\r\n", (unsigned long)mosaicKnownBaud);
        unsigned long lastDataTime = millis();
        size_t validData = 0;
        while (remainingBytes > 0)
        {
            // Wait until some data is available
            size_t availableBytes = stream->available();
            if (availableBytes == 0)
            {
                // Verify network connection
                if (stream->connected() == false)
                {
                    systemPrintln("ERROR: lost connection to network server");
                    break;
                }

                // Check for network timeout
                if ((millis() - lastDataTime) > OTA_DATA_TIMEOUT)
                {
                    systemPrintln("ERROR: Timed out waiting for mosaic-X5 firmware data");
                    break;
                }
                yield();
                continue;
            }
            if (settings.debugFirmwareUpdate && otaDebugVerbose)
                systemPrintf("availableBytes: %d\r\n", availableBytes);

            // Read the received data
            size_t bytesToRead = min(availableBytes, packetBytes - validData);
            int bytesRead = stream->readBytes(&buffer[validData], bytesToRead);
            if (settings.debugFirmwareUpdate && otaDebugVerbose)
                systemPrintf("bytesRead: %d\r\n", bytesRead);
            if (bytesRead <= 0)
            {
                systemPrintln("ERROR: Failed reading data from network");
                break;
            }
            validData += bytesRead;

            // Fill the packet
//            if ((validData < packetBytes) && (validData != remainingBytes))
//                continue;

            // Compute the CRC
            crc = crc32Compute(crc, buffer, validData);

            // Validate the computed CRC matches the expected CRC
            if ((validData >= remainingBytes) && (crc != expectedCrc))
            {
                systemPrintf("Expected CRC: 0x%08x, File CRC: 0x%08x\r\n", expectedCrc, crc);
                systemPrintln("ERROR: File has changed, CRC does not match!");
                break;
            }

            // Update this portion of the firmware
            if (mosaicUpdateFirmware(*serialPort, buffer, validData) == false)
            {
                systemPrintf("%s (%s) firmware update failed during write\r\n", subsystem, chip);
                break;
            }

            // Display the progress
            firmwareUpdateProgressCallback(subsystem, chip, (uint16_t)validData);

            // Account for this data
            remainingBytes -= validData;
            lastDataTime = millis();
            validData = 0;
        }
        if (remainingBytes)
            break;

        mosaicFinishUpdate(*serialPort);
        success = true;
    } while (0);

    // Display the number of bytes remaining
    if (remainingBytes && settings.debugFirmwareUpdate)
        systemPrintf("remainingBytes: %d\r\n", remainingBytes);

    return success;
}

bool mosaicFirmwareUpdate(const char * subsystem,
                          const char * chip,
                          const char * url,
                          const OTA_TARGET * target,
                          const OTA_SUBSYSTEM_INFO * subsystemInfo,
                          uint8_t * buffer,
                          size_t packetBytes)
{
    (void)subsystemInfo;

    size_t fileBytes;
    uint32_t expectedCrc;
    HTTPClient https;
    size_t remainingBytes;
    NetworkClientSecure secureClient;
    HardwareSerial * serialPort;
    NetworkClient * stream;
    uint32_t startMsec;
    bool success = false;

    // mosaicFirmwareUpdatePort() returns nullptr for any platform the update sequence isn't
    // supported on - currently Facet mosaic (see its comment) plus anything else that isn't
    // Facet FP. Report it the same way OTA.ino's dispatch loop reports a subsystem with no
    // _firmwareUpdate/_streamFirmware at all (e.g. UM980, ZED-F9P): "Not currently available"
    // on the web config page (green - isFirmwareStatusError() only flags "failed" and "not
    // yet supported", so this text doesn't read as an error), and return false so the caller
    // moves on to other subsystems (e.g. the SOC) without starting anything here.
    serialPort = mosaicFirmwareUpdatePort();
    if (serialPort == nullptr)
    {
        firmwareUpdateStatusWebsocket("gnssOtaFirmwareStatus", "Not currently available");
        return false;
    }

    do
    {
        expectedCrc = target->_crc;
        remainingBytes = target->_fileBytes;

        if (settings.debugFirmwareUpdate && otaDebugVerbose)
            systemPrintf("packetBytes: %d\r\n", packetBytes);

        // Initialize the progress bar
        firmwareUpdateProgressReset(target->_fileBytes);

        systemPrintf("Starting %s (%s) firmware update...\r\n", subsystem, chip);
        if (mosaicEnterBootloaderMode(*serialPort) == false)
        {
            systemPrintln("Failed to enter mosaic-X5 upgrade mode.");
            break;
        }
        systemPrintf("%s (%s) is in upgrade mode.\r\n", subsystem, chip);

        // Connect to the web server and get the file size and stream
        if (serverConnectUsingUrl(subsystem,
                                  chip,
                                  url,
                                  secureClient,
                                  stream,
                                  https,
                                  nullptr,
                                  HTTP_CODE_OK,
                                  fileBytes) == false)
        {
            break;
        }

        // Verify the file size
        if (fileBytes != target->_fileBytes)
        {
            systemPrintf("ERROR: URL file size (%d) is different than CSV file size (%d)!\r\n", fileBytes,
                         target->_fileBytes);
            break;
        }

        // Compute the CRC across the entire file
        uint32_t crc = 0;

        // Loop until all data has been transferred or another error occurs.
        // HTTPS conections remain open even after the data has been transferred
        // and HTTP connections close after data has been transferred but some
        // may still be available.  Only test the network connection when no
        // data is available.
        systemPrintf("Streaming .suf file at %lu baud...\r\n", (unsigned long)mosaicKnownBaud);
        unsigned long lastDataTime = millis();
        size_t validData = 0;
        while (remainingBytes > 0)
        {
            // Wait until some data is available
            size_t availableBytes = stream->available();
            if (availableBytes == 0)
            {
                // Verify network connection
                if (stream->connected() == false)
                {
                    systemPrintln("ERROR: lost connection to network server");
                    break;
                }

                // Check for network timeout
                if ((millis() - lastDataTime) > OTA_DATA_TIMEOUT)
                {
                    systemPrintln("ERROR: Timed out waiting for mosaic-X5 firmware data");
                    break;
                }
                yield();
                continue;
            }
            if (settings.debugFirmwareUpdate && otaDebugVerbose)
                systemPrintf("availableBytes: %d\r\n", availableBytes);

            // Read the received data
            size_t bytesToRead = min(availableBytes, packetBytes - validData);
            int bytesRead = stream->readBytes(&buffer[validData], bytesToRead);
            if (settings.debugFirmwareUpdate && otaDebugVerbose)
                systemPrintf("bytesRead: %d\r\n", bytesRead);
            if (bytesRead <= 0)
            {
                systemPrintln("ERROR: Failed reading data from network");
                break;
            }
            validData += bytesRead;

            // Fill the packet
            if ((validData < packetBytes) && (validData != remainingBytes))
                continue;

            // Compute the CRC
            crc = crc32Compute(crc, buffer, validData);

            // Validate the computed CRC matches the expected CRC
            if ((validData >= remainingBytes) && (crc != expectedCrc))
            {
                systemPrintf("Expected CRC: 0x%08x, File CRC: 0x%08x\r\n", target->_crc, crc);
                systemPrintln("ERROR: File has changed, CRC does not match!");
                break;
            }

            // Update this portion of the firmware
            if (mosaicUpdateFirmware(*serialPort, buffer, validData) == false)
            {
                systemPrintf("%s (%s) firmware update failed during write\r\n", subsystem, chip);
                break;
            }

            // Display the progress
            firmwareUpdateProgressCallback(subsystem, chip, (uint16_t)validData);

            // Account for this data
            remainingBytes -= validData;
            lastDataTime = millis();
            validData = 0;
        }
        if (remainingBytes)
            break;

        mosaicFinishUpdate(*serialPort);
        success = true;
    } while (0);

    // Display the number of bytes remaining
    if (remainingBytes && settings.debugFirmwareUpdate)
        systemPrintf("remainingBytes: %d\r\n", remainingBytes);

    systemPrintln(otaEqualSigns);
    if (success)
        systemPrintf("%s (%s) update successfully streamed.\r\n", subsystem, chip);
    else
        systemPrintf("%s (%s) firmware update failed.\r\n", subsystem, chip);
    systemPrintln(otaEqualSigns);

    // Release the connection - previously leaked the secure client and its open socket
    https.end();
    return success;
}
//----------------------------------------
// mosaic-X5 4.16 and later refuse to install over a failsafe older than 20.0.6, and once 4.16 is
// installed the receiver blocks any downgrade. Field units on 4.14.x carry an older failsafe, so
// the failsafe .suf from the same release (same folder, "-failsafe" added to the file name) is
// installed first.
//----------------------------------------
#define MOSAIC_FAILSAFE_NEEDED_FROM 416 // Firmware version (major * 100 + minor) that needs the newer failsafe
static const int mosaicFailsafeMinimum[3] = {20, 0, 6};
#define MOSAIC_IDENTIFICATION_BYTES 4096
#define MOSAIC_RESTART_SETTLE_MSEC 30000 // Wait after a failsafe update before the firmware upgrade request
#define MOSAIC_TIMEOUT_IDENTIFICATION 60000UL // Allows for the receiver to finish booting after an upgrade

// Returns true when version a is older than version b
static bool mosaicVersionOlder(const int *a, const int *b, int fields)
{
    for (int index = 0; index < fields; index++)
    {
        if (a[index] != b[index])
            return a[index] < b[index];
    }
    return false;
}

// Read the firmware and failsafe versions with "lif, Identification"
// Outputs:
//   firmware: major, minor, patch, revision (missing fields are zero)
//   failsafe: major, minor, patch
//   Returns true when both versions were read
static bool mosaicReadVersions(HardwareSerial &serialPort, int firmware[4], int failsafe[3])
{
    char *reply = (char *)rtkMalloc(MOSAIC_IDENTIFICATION_BYTES, "mosaic-X5 identification");
    if (reply == nullptr)
        return false;

    bool found = false;
    uint32_t startMsec = millis();
    while ((!found) && ((millis() - startMsec) < MOSAIC_TIMEOUT_IDENTIFICATION))
    {
        if (mosaicFindCommandPrompt(serialPort) == false)
            continue;

        while (serialPort.available())
            serialPort.read();
        serialPort.print("lif, Identification\n\r");

        // Collect the reply until the end of the XML or a timeout
        size_t length = 0;
        uint32_t readMsec = millis();
        while (((millis() - readMsec) < 5000) && (length < (MOSAIC_IDENTIFICATION_BYTES - 1)))
        {
            if (!serialPort.available())
            {
                yield();
                continue;
            }
            reply[length++] = (char)serialPort.read();
            reply[length] = 0;
            if ((reply[length - 1] == '>') && strstr(reply, "</rxproduct>"))
                break;
        }

        const char *firmwareText = strstr(reply, "<firmware version=\"");
        const char *failsafeText = strstr(reply, "<failsafe version=\"");
        if (firmwareText && failsafeText)
        {
            memset(firmware, 0, 4 * sizeof(int));
            memset(failsafe, 0, 3 * sizeof(int));
            found = (sscanf(firmwareText + strlen("<firmware version=\""), "%d.%d.%d.%d", &firmware[0],
                            &firmware[1], &firmware[2], &firmware[3]) >= 2) &&
                    (sscanf(failsafeText + strlen("<failsafe version=\""), "%d.%d.%d", &failsafe[0], &failsafe[1],
                            &failsafe[2]) == 3);
        }
    }
    rtkFree(reply, "mosaic-X5 identification");

    if (found)
        systemPrintf("mosaic-X5 firmware %d.%d.%d.%d, failsafe %d.%d.%d\r\n", firmware[0], firmware[1], firmware[2],
                     firmware[3], failsafe[0], failsafe[1], failsafe[2]);
    else
        systemPrintln("mosaic-X5 firmware and failsafe versions not read");
    return found;
}

//----------------------------------------
// OTA update of the mosaic-X5: install the newer failsafe first when the new firmware needs it, stream
// the firmware, then confirm the receiver runs the new version. The receiver checks the .suf after it
// is streamed and keeps its current firmware when it refuses the file, so a completed stream alone does
// not mean the update was installed.
//----------------------------------------
bool mosaicOtaUpdate(const char *subsystem,
                     const char *chip,
                     const char *url,
                     const OTA_TARGET *target,
                     const OTA_SUBSYSTEM_INFO *subsystemInfo,
                     uint8_t *buffer,
                     size_t packetBytes)
{
    int failsafe[3];
    int firmware[4];

    HardwareSerial *serialPort = mosaicFirmwareUpdatePort();
    if (serialPort == nullptr)
    {
        firmwareUpdateStatusWebsocket("gnssOtaFirmwareStatus", "Not currently available");
        return false;
    }

    bool failsafeUpdated = false;

    // Determine if the failsafe must be updated first
    bool versionsKnown = mosaicReadVersions(*serialPort, firmware, failsafe);
    int newVersion = (target->_remoteVersion[0] * 100) + target->_remoteVersion[1];
    if ((newVersion >= MOSAIC_FAILSAFE_NEEDED_FROM) &&
        ((versionsKnown == false) || mosaicVersionOlder(failsafe, mosaicFailsafeMinimum, 3)))
    {
        // Use the failsafe line in the CSV file. Without one (local updates, older CSV files), use the
        // firmware file name with "-failsafe" added: name.suf -> name-failsafe.suf
        String failsafeUrl;
        OTA_TARGET failsafeTarget = *target;
        bool failsafeListed = (target->_failsafeUrl && target->_failsafeBytes);
        if (failsafeListed)
        {
            failsafeUrl = target->_failsafeUrl;
            failsafeTarget._fileBytes = target->_failsafeBytes;
            failsafeTarget._crc = target->_failsafeCrc;
        }
        else
        {
            size_t urlLength = url ? strlen(url) : 0;
            if ((urlLength < 4) || (strcmp(&url[urlLength - 4], ".suf") != 0))
            {
                systemPrintf("ERROR: mosaic-X5 firmware URL does not end in .suf: %s\r\n", url ? url : "");
                return false;
            }
            failsafeUrl = String(url).substring(0, urlLength - 4) + "-failsafe.suf";
        }
        failsafeTarget._url = (char *)failsafeUrl.c_str();

        systemPrintf("mosaic-X5 %d.%d needs failsafe %d.%d.%d or newer, installing %s first\r\n",
                     target->_remoteVersion[0], target->_remoteVersion[1], mosaicFailsafeMinimum[0],
                     mosaicFailsafeMinimum[1], mosaicFailsafeMinimum[2], failsafeUrl.c_str());

        // Without a CSV line, download the failsafe file once to get its size and CRC
        if ((failsafeListed == false) &&
            (otaComputeCrc(failsafeTarget._url, failsafeTarget._fileBytes, failsafeTarget._crc, buffer,
                           packetBytes) == false))
        {
            systemPrintln("ERROR: mosaic-X5 failsafe file not available");
            return false;
        }

        // The time left includes the pause and the firmware that follow the failsafe
        uint32_t laterSeconds = firmwareUpdateEstimateSeconds(chip, target->_fileBytes);
        if (laterSeconds != FIRMWARE_UPDATE_TIME_UNKNOWN)
            laterSeconds += MOSAIC_RESTART_SETTLE_MSEC / 1000;
        else
            laterSeconds = 0;
        if (otaFirmwareUpdate(subsystem, chip, failsafeTarget._url, &failsafeTarget, subsystemInfo, buffer,
                              packetBytes, laterSeconds) == false)
            return false;

        if ((mosaicReadVersions(*serialPort, firmware, failsafe) == false) ||
            mosaicVersionOlder(failsafe, mosaicFailsafeMinimum, 3))
        {
            systemPrintln("ERROR: mosaic-X5 failsafe was not updated");
            return false;
        }
        failsafeUpdated = true;
    }

    // Install the firmware. After a failsafe update the receiver answers commands before it accepts the
    // upgrade request, so pause first and try a second time after another pause.
    bool installed = false;
    for (int attempt = 1; (attempt <= 2) && (installed == false); attempt++)
    {
        if (failsafeUpdated || (attempt > 1))
        {
            systemPrintf("Waiting %d seconds for the mosaic-X5 to finish starting\r\n", MOSAIC_RESTART_SETTLE_MSEC / 1000);
            delay(MOSAIC_RESTART_SETTLE_MSEC);
        }
        installed = otaFirmwareUpdate(subsystem, chip, url, target, subsystemInfo, buffer, packetBytes, 0);
    }
    if (installed == false)
        return false;

    // Confirm the receiver accepted the firmware
    if (mosaicReadVersions(*serialPort, firmware, failsafe) == false)
    {
        systemPrintln("ERROR: mosaic-X5 version not read after the update");
        return false;
    }
    if (mosaicVersionOlder(firmware, target->_remoteVersion, 4) || mosaicVersionOlder(target->_remoteVersion, firmware, 4))
    {
        systemPrintf("ERROR: mosaic-X5 refused the update, still running %d.%d.%d.%d\r\n", firmware[0], firmware[1],
                     firmware[2], firmware[3]);
        return false;
    }
    return true;
}

#endif // COMPILE_FIRMWARE_UPDATE

//----------------------------------------
// Called by gnssNewSettingValue to save a mosaic specific setting
//----------------------------------------
bool mosaicNewSettingValue(struct Settings *tempSettings, RTK_Settings_Types type, const char *suffix, int qualifier,
                           double d)
{
    switch (type)
    {
    case tCmnCnst:
        for (int x = 0; x < MAX_MOSAIC_CONSTELLATIONS; x++)
        {
            if ((suffix[0] == mosaicSignalConstellations[x].configName[0]) &&
                (strcmp(suffix, mosaicSignalConstellations[x].configName) == 0))
            {
                tempSettings->mosaicConstellations[x] = d;
                return true;
            }
        }
        break;
    case tMosaicConst:
        // Covered by tCmnCnst
        break;
    case tMosaicMSNmea: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == mosaicMessagesNMEA[x].msgTextName[0]) &&
                (strcmp(suffix, mosaicMessagesNMEA[x].msgTextName) == 0))
            {
                tempSettings->mosaicMessageStreamNMEA[x] = d;
                return true;
            }
        }
    }
    break;
    case tMosaicSINmea: {
        int stream;
        if (commandSuffixIndex(suffix, "%d", qualifier, &stream))
        {
            tempSettings->mosaicStreamIntervalsNMEA[stream] = d;
            return true;
        }
    }
    break;
    case tMosaicMIRvRT: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == mosaicRTCMv3MsgIntervalGroups[x].name[0]) &&
                (strcmp(suffix, mosaicRTCMv3MsgIntervalGroups[x].name) == 0))
            {
                tempSettings->mosaicMessageIntervalsRTCMv3Rover[x] = d;
                return true;
            }
        }
    }
    break;
    case tMosaicMIBaRT: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == mosaicRTCMv3MsgIntervalGroups[x].name[0]) &&
                (strcmp(suffix, mosaicRTCMv3MsgIntervalGroups[x].name) == 0))
            {
                tempSettings->mosaicMessageIntervalsRTCMv3Base[x] = d;
                return true;
            }
        }
    }
    break;
    case tMosaicMERvRT: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == mosaicMessagesRTCMv3[x].name[0]) && (strcmp(suffix, mosaicMessagesRTCMv3[x].name) == 0))
            {
                tempSettings->mosaicMessageEnabledRTCMv3Rover[x] = d;
                return true;
            }
        }
    }
    break;
    case tMosaicMEBaRT: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == mosaicMessagesRTCMv3[x].name[0]) && (strcmp(suffix, mosaicMessagesRTCMv3[x].name) == 0))
            {
                tempSettings->mosaicMessageEnabledRTCMv3Base[x] = d;
                return true;
            }
        }
    }
    break;
    }
    return false;
}

//----------------------------------------
// Called by gnssSettingsToFile to save mosaic specific settings
//----------------------------------------
bool mosaicSettingsToFile(char *line, size_t lineSize, RTK_Settings_Types type, int settingsIndex)
{
    switch (type)
    {
    default:
        return false;

    case tMosaicConst: {
        // Record Mosaic Constellations
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            // constellation_GLONASS=1
            snprintf(line, lineSize, "%s%s=%0d\r\n", rtkSettingsEntries[settingsIndex].name,
                     mosaicSignalConstellations[x].configName, settings.mosaicConstellations[x]);
            nvmRecordStringToFile(line);
        }
    }
    break;
    case tMosaicMSNmea: {
        // Record Mosaic NMEA message streams
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            // messageStreamNMEA_GGA=1
            snprintf(line, lineSize, "%s%s=%0d\r\n", rtkSettingsEntries[settingsIndex].name,
                     mosaicMessagesNMEA[x].msgTextName, settings.mosaicMessageStreamNMEA[x]);
            nvmRecordStringToFile(line);
        }
    }
    break;
    case tMosaicSINmea: {
        // Record Mosaic NMEA stream intervals
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            // streamIntervalNMEA_1=1
            snprintf(line, lineSize, "%s%d=%0d\r\n", rtkSettingsEntries[settingsIndex].name, x,
                     settings.mosaicStreamIntervalsNMEA[x]);
            nvmRecordStringToFile(line);
        }
    }
    break;
    case tMosaicMIRvRT: {
        // Record Mosaic Rover RTCM intervals
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            // messageIntervalRTCMRover_RTCM1001=0.2
            snprintf(line, lineSize, "%s%s=%0.2f\r\n", rtkSettingsEntries[settingsIndex].name,
                     mosaicRTCMv3MsgIntervalGroups[x].name, settings.mosaicMessageIntervalsRTCMv3Rover[x]);
            nvmRecordStringToFile(line);
        }
    }
    break;
    case tMosaicMIBaRT: {
        // Record Mosaic Base RTCM intervals
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            // messageIntervalRTCMBase_RTCM1001=0.2
            snprintf(line, lineSize, "%s%s=%0.2f\r\n", rtkSettingsEntries[settingsIndex].name,
                     mosaicRTCMv3MsgIntervalGroups[x].name, settings.mosaicMessageIntervalsRTCMv3Base[x]);
            nvmRecordStringToFile(line);
        }
    }
    break;
    case tMosaicMERvRT: {
        // Record Mosaic Rover RTCM enabled
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            // messageEnabledRTCMRover_RTCM1001=0
            snprintf(line, lineSize, "%s%s=%0d\r\n", rtkSettingsEntries[settingsIndex].name,
                     mosaicMessagesRTCMv3[x].name, settings.mosaicMessageEnabledRTCMv3Rover[x]);
            nvmRecordStringToFile(line);
        }
    }
    break;
    case tMosaicMEBaRT: {
        // Record Mosaic Base RTCM enabled
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            // messageEnabledRTCMBase_RTCM1001=0
            snprintf(line, lineSize, "%s%s=%0d\r\n", rtkSettingsEntries[settingsIndex].name,
                     mosaicMessagesRTCMv3[x].name, settings.mosaicMessageEnabledRTCMv3Base[x]);
            nvmRecordStringToFile(line);
        }
    }
    break;
    }
    return true;
}

#endif // COMPILE_MOSAICX5
