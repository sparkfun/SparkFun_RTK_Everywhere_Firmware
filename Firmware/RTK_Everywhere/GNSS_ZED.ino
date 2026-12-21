/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
GNSS_ZED.ino

  Implementation of the GNSS_ZED class
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#ifdef COMPILE_ZED

#include "GNSS_ZED.h"

//----------------------------------------
// If we have decryption keys, configure module
//----------------------------------------
void GNSS_ZED::applyPointPerfectKeys()
{
    if (online.gnss == false)
    {
        if (settings.debugCorrections)
            systemPrintln("ZED-F9P not available");
        return;
    }

    if (strlen(settings.pointPerfectNextKey) > 0)
    {
        const uint8_t currentKeyLengthBytes = 16;
        const uint8_t nextKeyLengthBytes = 16;

        uint16_t currentKeyGPSWeek;
        uint32_t currentKeyGPSToW;
        long long epoch = thingstreamEpochToGPSEpoch(settings.pointPerfectCurrentKeyStart);
        epochToWeekToW(epoch, &currentKeyGPSWeek, &currentKeyGPSToW);

        uint16_t nextKeyGPSWeek;
        uint32_t nextKeyGPSToW;
        epoch = thingstreamEpochToGPSEpoch(settings.pointPerfectNextKeyStart);
        epochToWeekToW(epoch, &nextKeyGPSWeek, &nextKeyGPSToW);

        // If we are on a L-Band-only or L-Band+IP, set the SOURCE to 1 (L-Band)
        // Else set the SOURCE to 0 (IP)
        // If we are on L-Band+IP and IP corrections start to arrive, the corrections
        // priority code will change SOURCE to match
        if (strstr(settings.pointPerfectKeyDistributionTopic, "/Lb") != nullptr)
        {
            updateCorrectionsSource(1); // Set SOURCE to 1 (L-Band) if needed
        }
        else
        {
            updateCorrectionsSource(0); // Set SOURCE to 0 (IP) if needed
        }

        _zed->setVal8(UBLOX_CFG_MSGOUT_UBX_RXM_COR_I2C, 1, VAL_LAYER_ALL); // Enable UBX-RXM-COR messages on I2C

        _zed->setVal8(UBLOX_CFG_NAVHPG_DGNSSMODE, 3,
                      VAL_LAYER_ALL); // Set the differential mode - ambiguities are fixed whenever possible

        bool response = _zed->setDynamicSPARTNKeys(currentKeyLengthBytes, currentKeyGPSWeek, currentKeyGPSToW,
                                                   settings.pointPerfectCurrentKey, nextKeyLengthBytes, nextKeyGPSWeek,
                                                   nextKeyGPSToW, settings.pointPerfectNextKey);

        if (response == false)
            systemPrintln("setDynamicSPARTNKeys failed");
        else
        {
            if (settings.debugCorrections)
                systemPrintln("PointPerfect keys applied");

            online.pointPerfectKeysApplied = true;
        }
    }
    else
    {
        if (settings.debugCorrections)
            systemPrintln("No PointPerfect keys available");
    }
}

//----------------------------------------
// Set RTCM for base mode to defaults (1005/1074/1084/1094/1124 1Hz & 1230 0.1Hz)
//----------------------------------------
void GNSS_ZED::baseRtcmDefault()
{
    int firstRTCMRecord = getMessageNumberByName("RTCM_1005");
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1005") - firstRTCMRecord] = 1; // 1105
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1074") - firstRTCMRecord] = 1; // 1074
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1077") - firstRTCMRecord] = 0; // 1077
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1084") - firstRTCMRecord] = 1; // 1084
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1087") - firstRTCMRecord] = 0; // 1087

    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1094") - firstRTCMRecord] = 1;  // 1094
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1097") - firstRTCMRecord] = 0;  // 1097
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1124") - firstRTCMRecord] = 1;  // 1124
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1127") - firstRTCMRecord] = 0;  // 1127
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1230") - firstRTCMRecord] = 10; // 1230

    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_4072_0") - firstRTCMRecord] = 0; // 4072_0
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_4072_1") - firstRTCMRecord] = 0; // 4072_1
}

//----------------------------------------
// Reset to Low Bandwidth Link (1074/1084/1094/1124 0.5Hz & 1005/1230 0.1Hz)
//----------------------------------------
void GNSS_ZED::baseRtcmLowDataRate()
{
    int firstRTCMRecord = getMessageNumberByName("RTCM_1005");
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1005") - firstRTCMRecord] = 10; // 1105 0.1Hz
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1074") - firstRTCMRecord] = 2;  // 1074 0.5Hz
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1077") - firstRTCMRecord] = 0;  // 1077
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1084") - firstRTCMRecord] = 2;  // 1084 0.5Hz
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1087") - firstRTCMRecord] = 0;  // 1087

    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1094") - firstRTCMRecord] = 2;  // 1094 0.5Hz
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1097") - firstRTCMRecord] = 0;  // 1097
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1124") - firstRTCMRecord] = 2;  // 1124 0.5Hz
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1127") - firstRTCMRecord] = 0;  // 1127
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_1230") - firstRTCMRecord] = 10; // 1230 0.1Hz

    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_4072_0") - firstRTCMRecord] = 0; // 4072_0
    settings.ubxMessageRatesBase[getMessageNumberByName("RTCM_4072_1") - firstRTCMRecord] = 0; // 4072_1
}

//----------------------------------------
// Connect to GNSS and identify particulars
//----------------------------------------
void GNSS_ZED::begin()
{
    // Instantiate the library
    if (_zed == nullptr)
        _zed = new SFE_UBLOX_GNSS_SUPER();

    _zed->setPacketCfgPayloadSize(320); // Fix for X20P sending 9 MON VER extensions
    if (_zed->begin(*i2c_0) == false)
    {
        systemPrintln("GNSS ZED failed to begin. Trying again.");

        // Try again with power on delay
        delay(1000); // Wait for ZED-F9P to power up before it can respond to ACK
        if (_zed->begin(*i2c_0) == false)
        {
            systemPrintln("GNSS ZED offline");
            displayGNSSFail(1000);
            return;
        }
    }

    // Turn on debug messages if needed
    if (settings.debugGnss)
        debuggingEnable();

    // Increase transactions to reduce transfer time
    _zed->i2cTransactionSize = 128;

    // Auto-send Valset messages before the buffer is completely full
    _zed->autoSendCfgValsetAtSpaceRemaining(16);

    // Check the firmware version of the ZED-F9P. Based on Example21_ModuleInfo.
    if (_zed->getModuleInfo(1100)) // Try to get the module info
    {
        // Reconstruct the firmware version
        snprintf(gnssFirmwareVersion, sizeof(gnssFirmwareVersion), "%s %d.%02d", _zed->getFirmwareType(),
                 _zed->getFirmwareVersionHigh(), _zed->getFirmwareVersionLow());

        gnssFirmwareVersionInt = (_zed->getFirmwareVersionHigh() * 100) + _zed->getFirmwareVersionLow();

        // Check if this is known firmware
        //"1.20" - Mostly for F9R HPS 1.20, but also F9P HPG v1.20
        //"1.21" - F9R HPS v1.21
        //"1.30" - ZED-F9P (HPG) released Dec, 2021. Also ZED-F9R (HPS) released Sept, 2022
        //"1.32" - ZED-F9P released May, 2022
        //"1.50" - ZED-F9P released July, 2024
        //"1.51" - ZED-F9P released November, 2024
        //"2.00" - ZED-X20P released May, 2025
        //"2.02" - ZED-X20P released July, 2025
        //"2.10" - ZED-X20P released May, 2026

        const uint8_t knownFirmwareVersions[] = {100, 112, 113, 120, 121, 130, 132, 150, 151, 200, 202, 210};
        bool knownFirmware = false;
        for (uint8_t i = 0; i < (sizeof(knownFirmwareVersions) / sizeof(knownFirmwareVersions[0])); i++)
        {
            if (gnssFirmwareVersionInt == knownFirmwareVersions[i])
                knownFirmware = true;
        }

        if (!knownFirmware)
        {
            systemPrintf("Unknown firmware version: %s\r\n", gnssFirmwareVersion);
            gnssFirmwareVersionInt = 99; // 0.99 invalid firmware version
        }

        // Determine if we have a ZED-F9P or an ZED-X20P
        if (strstr(_zed->getModuleName(), "ZED-F9P") == nullptr) // If it's not a ZED-F9P
            systemPrintf("ZED module: %s\r\n", _zed->getModuleName());

        if (strcmp(_zed->getFirmwareType(), "HPG") == 0)
            if ((_zed->getFirmwareVersionHigh() == 1) && (_zed->getFirmwareVersionLow() < 30))
            {
                systemPrintln(
                    "ZED-F9P module is running old firmware which does not support SPARTN. Please upgrade: "
                    "https://docs.sparkfun.com/SparkFun_RTK_Firmware/firmware_update/#updating-u-blox-firmware");
                displayUpdateZEDF9P(3000);
            }

        if (strcmp(_zed->getFirmwareType(), "HPS") == 0)
            if ((_zed->getFirmwareVersionHigh() == 1) && (_zed->getFirmwareVersionLow() < 21))
            {
                systemPrintln(
                    "ZED-F9R module is running old firmware which does not support SPARTN. Please upgrade: "
                    "https://docs.sparkfun.com/SparkFun_RTK_Firmware/firmware_update/#updating-u-blox-firmware");
                displayUpdateZEDF9R(3000);
            }

        // v2.10 officially supports E6 HAS
        if (gnssFirmwareVersionInt >= 210)
        {
            present.pppCapable = true;
        }

        printModuleInfo(); // Print module type and firmware version

        UBX_SEC_UNIQID_data_t chipID;
        if (_zed->getUniqueChipId(&chipID))
        {
            snprintf(gnssUniqueId, sizeof(gnssUniqueId), "%s", _zed->getUniqueChipIdStr(&chipID));

            // Callbacks are volatile and must be set after each reset
            registerCallbacks();

            systemPrintln("GNSS ZED online");

            online.gnss = true;

            present.dynamicModel = true; // EVK and FPX ZED modules support dynamic model configuration

            // On Facet FP: UART2 (Radio) protocol(s) are set by correctionUpdateSource()

            return;
        }
    }

    systemPrintln("GNSS ZED offline");
    displayGNSSFail(1000);
}

//----------------------------------------
// Setup the timepulse output on the PPS pin for external triggering.
// Setup TM2 time stamp input as need.
// Allow this to be called multiple times so that the callback can be
// set or cleared as needed.
// This will be called once by setup and possibly multiple times by
// menuPortsMultiplexed.
//----------------------------------------
bool GNSS_ZED::beginExternalEvent()
{
    if (online.gnss == false)
        return (false);

    bool response = true;

    // Assumes EXTINT is always routed through the multiplexer...
    if (settings.enableExternalHardwareEventLogging && (settings.dataPortChannel == MUX_PPS_EVENTTRIGGER))
    {
        response &= _zed->setAutoTIMTM2callbackPtr(
            &eventTriggerReceived,
            VAL_LAYER_ALL); // Enable automatic TIM TM2 messages with callback to eventTriggerReceived
    }
    else
    {
        response &= _zed->setAutoTIMTM2callbackPtr(nullptr, VAL_LAYER_ALL);
    }

    if (response == false)
        systemPrintln("beginExternalEvent failed");

    return (response);
}

//----------------------------------------
// Setup the timepulse output on the PPS pin for external triggering
// Allow this to be called multiple times.
// This will be called once by setup and possibly multiple times by
// menuPortsMultiplexed.
//----------------------------------------
bool GNSS_ZED::setPPS()
{
    if (online.gnss == false)
        return (false);

    bool response = true;

    // Assumes PPS is always routed through the multiplexer...
    if (settings.dataPortChannel == MUX_PPS_EVENTTRIGGER)
    {
        response &= _zed->newCfgValset(VAL_LAYER_ALL);
        response &= _zed->addCfgValset(UBLOX_CFG_TP_PULSE_DEF, 0);        // Time pulse definition is a period (in us)
        response &= _zed->addCfgValset(UBLOX_CFG_TP_PULSE_LENGTH_DEF, 1); // Define timepulse by length (not ratio)
        response &=
            _zed->addCfgValset(UBLOX_CFG_TP_USE_LOCKED_TP1,
                               1); // Use CFG-TP-PERIOD_LOCK_TP1 and CFG-TP-LEN_LOCK_TP1 as soon as GNSS time is valid
        response &= _zed->addCfgValset(UBLOX_CFG_TP_TP1_ENA, settings.enableExternalPulse); // Enable/disable timepulse
        response &=
            _zed->addCfgValset(UBLOX_CFG_TP_POL_TP1, settings.externalPulsePolarity); // 0 = falling, 1 = rising edge

        // While the module is _locking_ to GNSS time, turn off pulse
        response &= _zed->addCfgValset(UBLOX_CFG_TP_PERIOD_TP1, 1000000); // Set the period between pulses in us
        response &= _zed->addCfgValset(UBLOX_CFG_TP_LEN_TP1, 0);          // Set the pulse length in us

        // When the module is _locked_ to GNSS time, make it generate 1Hz (Default is 100ms high, 900ms low)
        response &=
            _zed->addCfgValset(UBLOX_CFG_TP_PERIOD_LOCK_TP1,
                               settings.externalPulseTimeBetweenPulse_us); // Set the period between pulses is us
        response &= _zed->addCfgValset(UBLOX_CFG_TP_LEN_LOCK_TP1,
                                       settings.externalPulseLength_us); // Set the pulse length in us
        response &= _zed->sendCfgValset();
    }

    if (response == false)
        systemPrintln("setPPS failed");

    return (response);
}

//----------------------------------------
// Returns true if the 5 'standard' messages are enabled
//----------------------------------------
bool GNSS_ZED::checkNMEARates()
{
    if (online.gnss)
        return (getMessageRateByName("NMEA_GGA") > 0 && getMessageRateByName("NMEA_GSA") > 0 &&
                getMessageRateByName("NMEA_GST") > 0 && getMessageRateByName("NMEA_GSV") > 0 &&
                getMessageRateByName("NMEA_RMC") > 0);
    return false;
}

//----------------------------------------
bool GNSS_ZED::checkPPPRates()
{
    if (online.gnss)
        return (getMessageRateByName("RXM_RAWX") > 0 && getMessageRateByName("RXM_SFRBX") > 0);
    return false;
}

//----------------------------------------
// Setup the u-blox module for any setup (base or rover)
// This gets run once after a factory reset, and is called until it completes successfully.
// In general we check if the setting is incorrect before writing it. Otherwise, the set commands have, on rare
// occasion, become corrupt. The worst is when the I2C port gets turned off or the I2C address gets borked.
//----------------------------------------
bool GNSS_ZED::configure()
{
    if (online.gnss == false)
        return (false);

    bool response = true;

    // // Wait for initial report from module
    // int maxWait = 2000;
    // startTime = millis();
    // while (_pvtUpdated == false)
    // {
    //     update(); // Regularly poll to get latest data

    //     delay(10);
    //     if ((millis() - startTime) > maxWait)
    //     {
    //         systemPrintln("PVT Update failed");
    //         break;
    //     }
    // }

    response &= _zed->newCfgValset(VAL_LAYER_ALL);

    response &= _zed->addCfgValset(UBLOX_CFG_HW_ANT_CFG_SHORTDET, 1); // Enable antenna short detection
    response &= _zed->addCfgValset(UBLOX_CFG_HW_ANT_CFG_OPENDET, 1);  // Enable antenna open detection

    // UART1 will primarily be used to pass NMEA and UBX from ZED to ESP32 (eventually to cell phone)
    // but the phone can also provide RTCM data and a user may want to configure the ZED over Bluetooth.
    // So let's be sure to enable UBX+NMEA+RTCM on the input
    response &= _zed->addCfgValset(UBLOX_CFG_UART1OUTPROT_UBX, 1);
    response &= _zed->addCfgValset(UBLOX_CFG_UART1OUTPROT_NMEA, 1);
    if (commandSupported(UBLOX_CFG_UART1OUTPROT_RTCM3X))
        response &= _zed->addCfgValset(UBLOX_CFG_UART1OUTPROT_RTCM3X, 1);
    response &= _zed->addCfgValset(UBLOX_CFG_UART1INPROT_UBX, 1);
    response &= _zed->addCfgValset(UBLOX_CFG_UART1INPROT_NMEA, 1);
    response &= _zed->addCfgValset(UBLOX_CFG_UART1INPROT_RTCM3X, 1);
    if (commandSupported(UBLOX_CFG_UART1INPROT_SPARTN))
        response &= _zed->addCfgValset(UBLOX_CFG_UART1INPROT_SPARTN, 0);

    // Disable SPI port - This is just to remove some overhead by ZED
    response &= _zed->addCfgValset(UBLOX_CFG_SPIOUTPROT_UBX, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_SPIOUTPROT_NMEA, 0);
    if (commandSupported(UBLOX_CFG_SPIOUTPROT_RTCM3X))
        response &= _zed->addCfgValset(UBLOX_CFG_SPIOUTPROT_RTCM3X, 0);

    response &= _zed->addCfgValset(UBLOX_CFG_SPIINPROT_UBX, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_SPIINPROT_NMEA, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_SPIINPROT_RTCM3X, 0);
    if (commandSupported(UBLOX_CFG_SPIINPROT_SPARTN))
        response &= _zed->addCfgValset(UBLOX_CFG_SPIINPROT_SPARTN, 0);

    // Set the UART2 to only do RTCM (in case this device goes into base mode)
    response &= _zed->addCfgValset(UBLOX_CFG_UART2OUTPROT_UBX, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_UART2OUTPROT_NMEA, 0);
    if (commandSupported(UBLOX_CFG_UART2OUTPROT_RTCM3X))
        response &= _zed->addCfgValset(UBLOX_CFG_UART2OUTPROT_RTCM3X, 1);

    // UART2INPROT is set by setExternalCorrections

    // We don't want NMEA over I2C, but we will want to deliver RTCM, and UBX+RTCM is not an option
    response &= _zed->addCfgValset(UBLOX_CFG_I2COUTPROT_UBX, 1);
    response &= _zed->addCfgValset(UBLOX_CFG_I2COUTPROT_NMEA, 1);
    if (commandSupported(UBLOX_CFG_I2COUTPROT_RTCM3X))
        response &= _zed->addCfgValset(UBLOX_CFG_I2COUTPROT_RTCM3X, 1);

    response &= _zed->addCfgValset(UBLOX_CFG_I2CINPROT_UBX, 1);
    response &= _zed->addCfgValset(UBLOX_CFG_I2CINPROT_NMEA, 1);
    response &= _zed->addCfgValset(UBLOX_CFG_I2CINPROT_RTCM3X, 1);

    // The USB port on the ZED may be used for RTCM to/from the computer (as an NTRIP caster or client)
    // So let's be sure all protocols are on for the USB port
    response &= _zed->addCfgValset(UBLOX_CFG_USBOUTPROT_UBX, 1);
    response &= _zed->addCfgValset(UBLOX_CFG_USBOUTPROT_NMEA, 1);
    if (commandSupported(UBLOX_CFG_USBOUTPROT_RTCM3X))
        response &= _zed->addCfgValset(UBLOX_CFG_USBOUTPROT_RTCM3X, 1);
    response &= _zed->addCfgValset(UBLOX_CFG_USBINPROT_UBX, 1);
    response &= _zed->addCfgValset(UBLOX_CFG_USBINPROT_NMEA, 1);
    response &= _zed->addCfgValset(UBLOX_CFG_USBINPROT_RTCM3X, 1);
    if (commandSupported(UBLOX_CFG_USBINPROT_SPARTN))
        response &= _zed->addCfgValset(UBLOX_CFG_USBINPROT_SPARTN, 0);

    if (commandSupported(UBLOX_CFG_NAV2_OUT_ENABLED))
    {
        // Count NAV2 messages and enable NAV2 as needed.
        if (getNAV2MessageCount() > 0)
        {
            response &= _zed->addCfgValset(
                UBLOX_CFG_NAV2_OUT_ENABLED,
                1); // Enable NAV2 messages. This has the side effect of causing RTCM to generate twice as fast.
        }
        else
            response &= _zed->addCfgValset(UBLOX_CFG_NAV2_OUT_ENABLED, 0); // Disable NAV2 messages
    }

    response &= _zed->addCfgValset(UBLOX_CFG_NMEA_HIGHPREC, 1);    // Enable high precision NMEA
    response &= _zed->addCfgValset(UBLOX_CFG_NMEA_SVNUMBERING, 1); // Enable extended satellite numbering

    response &= _zed->sendCfgValset();

    if (response == false)
        systemPrintln("Module failed config block 0");

    // Disable NMEA messages on all but UART1
    response &= _zed->newCfgValset(VAL_LAYER_ALL);

    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GGA_I2C, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GSA_I2C, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GSV_I2C, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_RMC_I2C, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GST_I2C, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GLL_I2C, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_VTG_I2C, 0);

    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GGA_UART2, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GSA_UART2, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GSV_UART2, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_RMC_UART2, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GST_UART2, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GLL_UART2, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_VTG_UART2, 0);

    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GGA_SPI, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GSA_SPI, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GSV_SPI, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_RMC_SPI, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GST_SPI, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_GLL_SPI, 0);
    response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_NMEA_ID_VTG_SPI, 0);

    response &= _zed->sendCfgValset();

    if (response == false)
        systemPrintln("Module failed config block 1");

    // Enable RTCM3 if needed on UART2 - handled by setExternalCorrections

    if (response)
    {
        if (present.gnss_zedf9p)
            systemPrintln("ZED-F9P configured");
        else if (present.gnss_zedx20p)
            systemPrintln("ZED-X20P configured");
        else
            systemPrintln("Unknown ZED configured"); // This should never happen...
    }

    return (response);
}

//----------------------------------------
// Configure specific aspects of the receiver for base mode
//----------------------------------------
bool GNSS_ZED::configureBase()
{
    // If we are already in the appropriate base mode, no changes needed

    // We may have been in a previous survey-in. We want to restart a survey-in regardless.
    // If we are already in the appropriate base mode, no changes needed
    // if (settings.fixedBase == false && gnssInBaseSurveyInMode())
    //     return (true); // No changes needed

    if (settings.fixedBase == true)
    {
        // 0 - Rover, 1 - Base Survey-In, 2 - Base Fixed ECEF, 3 - Base Fixed LLH
        int currentMode = getMode();
        if (currentMode == 2 && settings.fixedBaseCoordinateType == COORD_TYPE_ECEF)
            return (true); // No changes needed
        if (currentMode == 3 && settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
            return (true); // No changes needed
    }

    // Assume we are changing from Rover to Base, request any additional config changes

    bool response = true;

    if (settings.fixedBase == false)
    {
        // If we are doing a Survey-In (temporary) style Base, change to Rover Mode so our location can settle
        // Base config resumes at the end of startSurveyIn()
        response &= _zed->setVal8(UBLOX_CFG_TMODE_MODE, 0); // Change to Rover Mode
        gnssConfigure(GNSS_CONFIG_FIX_RATE);
        gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER);
    }
    else
    {
        // If we are doing a Fixed Base, config occurs in fixedBaseStart()
    }

    if (response == false)
        systemPrintln("Base config fail");

    return (response);
}

//----------------------------------------
// Configure specific aspects of the receiver for NTP mode
//----------------------------------------
bool GNSS_ZED::configureNtpMode()
{
    bool success = false;

    // This is only called by STATE_NTPSERVER_NOT_STARTED
    // I guess it is OK to always do the configuration?
    // stateUpdate clear the Base and Rover configuration flags
    // to ensure the configuration is re-applied when we exit this mode

    update(); // Regularly poll to get latest data

    int tryNo = -1;

    // Try up to MAX_SET_MESSAGES_RETRIES times to configure the GNSS
    // This corrects occasional failures seen on the Reference Station where the GNSS is connected via SPI
    // instead of I2C and UART1. I believe the SETVAL ACK is occasionally missed due to the level of messages being
    // processed.
    while ((++tryNo < MAX_SET_MESSAGES_RETRIES) && !success)
    {
        bool response = true;

        // In NTP mode we force 1Hz
        response &= _zed->newCfgValset(VAL_LAYER_ALL);
        response &= _zed->addCfgValset(UBLOX_CFG_RATE_MEAS, 1000);
        response &= _zed->addCfgValset(UBLOX_CFG_RATE_NAV, 1);

        // Survey mode is only available on ZED-F9P modules
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_MODE, 0); // Disable survey-in mode

        // Set dynamic model to stationary
        response &= _zed->addCfgValset(UBLOX_CFG_NAVSPG_DYNMODEL, DYN_MODEL_STATIONARY); // Set dynamic model

        // Set time pulse to 1Hz (100:900)
        response &= _zed->addCfgValset(UBLOX_CFG_TP_PULSE_DEF, 0);        // Time pulse definition is a period (in us)
        response &= _zed->addCfgValset(UBLOX_CFG_TP_PULSE_LENGTH_DEF, 1); // Define timepulse by length (not ratio)
        response &=
            _zed->addCfgValset(UBLOX_CFG_TP_USE_LOCKED_TP1,
                               1); // Use CFG-TP-PERIOD_LOCK_TP1 and CFG-TP-LEN_LOCK_TP1 as soon as GNSS time is valid
        response &= _zed->addCfgValset(UBLOX_CFG_TP_TP1_ENA, 1); // Enable timepulse
        response &= _zed->addCfgValset(UBLOX_CFG_TP_POL_TP1, 1); // 1 = rising edge

        // While the module is _locking_ to GNSS time, turn off pulse
        response &= _zed->addCfgValset(UBLOX_CFG_TP_PERIOD_TP1, 1000000); // Set the period between pulses in us
        response &= _zed->addCfgValset(UBLOX_CFG_TP_LEN_TP1, 0);          // Set the pulse length in us

        // When the module is _locked_ to GNSS time, make it generate 1Hz (100ms high, 900ms low)
        response &= _zed->addCfgValset(UBLOX_CFG_TP_PERIOD_LOCK_TP1, 1000000); // Set the period between pulses is us
        response &= _zed->addCfgValset(UBLOX_CFG_TP_LEN_LOCK_TP1, 100000);     // Set the pulse length in us

        // Ensure pulse is aligned to top-of-second. This is the default. Set it here just to make sure.
        response &= _zed->addCfgValset(UBLOX_CFG_TP_ALIGN_TO_TOW_TP1, 1);

        // Set the time grid to UTC. This is the default. Set it here just to make sure.
        response &= _zed->addCfgValset(UBLOX_CFG_TP_TIMEGRID_TP1, 0); // 0=UTC; 1=GPS

        // Sync to GNSS. This is the default. Set it here just to make sure.
        response &= _zed->addCfgValset(UBLOX_CFG_TP_SYNC_GNSS_TP1, 1);

        response &= _zed->addCfgValset(UBLOX_CFG_NAVSPG_INFIL_MINELEV, settings.minElev); // Set minimum elevation

        // Ensure PVT, HPPOSLLH and TP messages are being output at 1Hz on the correct port
        response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_PVT_I2C, 1);
        response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_HPPOSLLH_I2C, 1);
        response &= _zed->addCfgValset(UBLOX_CFG_MSGOUT_UBX_TIM_TP_I2C, 1);

        response &= _zed->sendCfgValset(); // Closing value

        if (response)
            success = true;
    }

    if (!success)
        systemPrintln("NTP config fail");

    // The configuration should be saved to RAM+BBR+FLASH. No need to saveConfiguration here.

    return (success);
}

//----------------------------------------
// Configure specific aspects of the receiver for rover mode
//----------------------------------------
bool GNSS_ZED::configureRover()
{
    // Always confirm the measurement rate: setRate() reads the receiver and writes only if it differs. A receiver
    // already in rover mode can still hold the 1Hz base rate (ie, saved to flash by an earlier base).
    gnssConfigure(GNSS_CONFIG_FIX_RATE);

    if (gnssInRoverMode())
    {
        if (settings.debugGnssConfig)
            systemPrintln("Skipping Rover configuration");
        return (true); // No changes needed
    }

    // Assume we are changing from Base to Rover, request any additional config changes

    bool response = true;

    gnssConfigure(GNSS_CONFIG_FIX_RATE);
    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER);

    response &= _zed->setVal8(UBLOX_CFG_TMODE_MODE, 0); // Switch to Rover mode

    if (response == false)
        systemPrintln("Rover config fail");

    return (response);
}

//----------------------------------------
// Responds with the messages supported on this platform
// Inputs:
//   returnText: String to receive message names
// Returns message names in the returnText string
//----------------------------------------
void GNSS_ZED::createMessageList(String &returnText)
{
    for (int messageNumber = 0; messageNumber < MAX_UBX_MSG; messageNumber++)
    {
        if (messageSupported(messageNumber) == true)
            returnText += "ubxMessageRate_" + String(ubxMessages[messageNumber].msgTextName) + "," +
                          String(settings.ubxMessageRates[messageNumber]) + ",";
    }
}

//----------------------------------------
// Responds with the RTCM/Base messages supported on this platform
// Inputs:
//   returnText: String to receive message names
// Returns message names in the returnText string
//----------------------------------------
void GNSS_ZED::createMessageListBase(String &returnText)
{
    GNSS_ZED *zed = (GNSS_ZED *)gnss;
    int firstRTCMRecord = zed->getMessageNumberByName("RTCM_1005");

    for (int messageNumber = 0; messageNumber < MAX_UBX_MSG_RTCM; messageNumber++)
    {
        if (messageSupported(firstRTCMRecord + messageNumber) == true)
            returnText += "ubxMessageRateBase_" + String(ubxMessages[messageNumber + firstRTCMRecord].msgTextName) +
                          "," + String(settings.ubxMessageRatesBase[messageNumber]) + ","; // UBX_RTCM_1074Base,4,
    }
}

//----------------------------------------
void GNSS_ZED::debuggingDisable()
{
    if (online.gnss)
        _zed->disableDebugging();
}

//----------------------------------------
void GNSS_ZED::debuggingEnable()
{
    if (online.gnss)
        // Enable only the critical debug messages over Serial
        _zed->enableDebugging(Serial, true);
}

//----------------------------------------
// Restore the GNSS to the factory settings
//----------------------------------------
void GNSS_ZED::factoryReset()
{
    if (online.gnss)
    {
        // Set the clearMask and loadMask to 0xFFFF. Set deviceMask to devBBR | devFlash
        uint8_t clearAndLoadMask[] = {0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0x03};
        _zed->cfgCfg(clearAndLoadMask, 13);

        delay(2000);

        // Set the saveMask to 0xFFFF. Set deviceMask to devBBR | devFlash
        uint8_t saveMask[] = {0, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0x03};
        _zed->cfgCfg(saveMask, 13);

        _zed->hardReset(); // Perform a reset leading to a cold start (zero info start-up)
    }
}

//----------------------------------------
uint16_t GNSS_ZED::fileBufferAvailable()
{
    if (online.gnss)
        return (_zed->fileBufferAvailable());
    return (0);
}

//----------------------------------------
uint16_t GNSS_ZED::fileBufferExtractData(uint8_t *fileBuffer, int fileBytesToRead)
{
    if (online.gnss)
    {
        _zed->extractFileBufferData(fileBuffer,
                                    fileBytesToRead); // TODO Does extractFileBufferData not return the bytes read?
        return (1);
    }
    return (0);
}

//----------------------------------------
// Start the base using fixed coordinates
//----------------------------------------
bool GNSS_ZED::fixedBaseStart()
{
    bool response = true;

    if (online.gnss == false)
        return (false);

    // If we are already in the appropriate base mode, using the current coordinates, no changes needed

    // 0 - Rover, 1 - Base Survey-In, 2 - Base Fixed ECEF, 3 - Base Fixed LLH
    int currentMode = getMode();
    bool modeMatches = (currentMode == 2 && settings.fixedBaseCoordinateType == COORD_TYPE_ECEF) ||
                       (currentMode == 3 && settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC);
    if (modeMatches && gnssFixedBaseCoordinatesApplied())
        return (true); // No changes needed

    // If a previous Survey-In left the receiver's TMODE survey state active/valid, switching
    // straight to Fixed mode (a single VALSET below) does not clear it. surveyInStart() always
    // clears this state first (see needSurveyReset there); fixedBaseStart() never has, so a unit
    // that was ever surveyed-in can get stuck with TMODE_MODE correctly set to Fixed but RTCM
    // output suppressed. Clear it here the same way surveyInReset() does.
    if (_zed->getSurveyInActive(100) || _zed->getSurveyInValid(100))
    {
        systemPrintln("Clearing previous survey-in state before starting Fixed Base");
        surveyInReset();
    }

    if (settings.fixedBaseCoordinateType == COORD_TYPE_ECEF)
    {
        // Break ECEF into main and high precision parts
        // The type casting should not effect rounding of original double cast coordinate
        long majorEcefX = floor((settings.fixedEcefX * 100.0) + 0.5);
        long minorEcefX = floor((((settings.fixedEcefX * 100.0) - majorEcefX) * 100.0) + 0.5);
        long majorEcefY = floor((settings.fixedEcefY * 100) + 0.5);
        long minorEcefY = floor((((settings.fixedEcefY * 100.0) - majorEcefY) * 100.0) + 0.5);
        long majorEcefZ = floor((settings.fixedEcefZ * 100) + 0.5);
        long minorEcefZ = floor((((settings.fixedEcefZ * 100.0) - majorEcefZ) * 100.0) + 0.5);

        //    systemPrintf("fixedEcefY (should be -4716808.5807): %0.04f\r\n", settings.fixedEcefY);
        //    systemPrintf("major (should be -471680858): %ld\r\n", majorEcefY);
        //    systemPrintf("minor (should be -7): %ld\r\n", minorEcefY);

        // Units are cm with a high precision extension so -1234.5678 should be called: (-123456, -78)
        //-1280208.308,-4716803.847,4086665.811 is SparkFun HQ so...

        response &= _zed->newCfgValset(VAL_LAYER_ALL);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_MODE, 2);     // Switch to Fixed Base mode
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_POS_TYPE, 0); // Position in ECEF
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_ECEF_X, majorEcefX);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_ECEF_X_HP, minorEcefX);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_ECEF_Y, majorEcefY);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_ECEF_Y_HP, minorEcefY);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_ECEF_Z, majorEcefZ);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_ECEF_Z_HP, minorEcefZ);
        response &= _zed->sendCfgValset();
    }
    else if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
    {
        // Add height of instrument (HI) to fixed altitude
        // https://www.e-education.psu.edu/geog862/node/1853
        // For example, if HAE is at 100.0m, + 2m stick + 73mm ARP = 102.073
        float totalFixedAltitude =
            settings.fixedAltitude + ((settings.antennaHeight_mm + settings.antennaPhaseCenter_mm) / 1000.0);

        // Break coordinates into main and high precision parts
        // The type casting should not effect rounding of original double cast coordinate
        int64_t majorLat = settings.fixedLat * 10000000;
        int64_t minorLat = ((settings.fixedLat * 10000000) - majorLat) * 100;
        int64_t majorLong = settings.fixedLong * 10000000;
        int64_t minorLong = ((settings.fixedLong * 10000000) - majorLong) * 100;
        int32_t majorAlt = totalFixedAltitude * 100;
        int32_t minorAlt = ((totalFixedAltitude * 100) - majorAlt) * 100;

        //    systemPrintf("fixedLong (should be -105.184774720): %0.09f\r\n", settings.fixedLong);
        //    systemPrintf("major (should be -1051847747): %lld\r\n", majorLat);
        //    systemPrintf("minor (should be -20): %lld\r\n", minorLat);
        //
        //    systemPrintf("fixedLat (should be 40.090335429): %0.09f\r\n", settings.fixedLat);
        //    systemPrintf("major (should be 400903354): %lld\r\n", majorLong);
        //    systemPrintf("minor (should be 29): %lld\r\n", minorLong);
        //
        //    systemPrintf("fixedAlt (should be 1560.2284): %0.04f\r\n", settings.fixedAltitude);
        //    systemPrintf("major (should be 156022): %ld\r\n", majorAlt);
        //    systemPrintf("minor (should be 84): %ld\r\n", minorAlt);

        response &= _zed->newCfgValset(VAL_LAYER_ALL);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_MODE, 2);     // Switch to Fixed Base mode
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_POS_TYPE, 1); // Position in LLH
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_LAT, majorLat);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_LAT_HP, minorLat);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_LON, majorLong);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_LON_HP, minorLong);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_HEIGHT, majorAlt);
        response &= _zed->addCfgValset(UBLOX_CFG_TMODE_HEIGHT_HP, minorAlt);
        response &= _zed->sendCfgValset();
    }

    // Now that the module is set to base mode, complete the base config.
    gnssConfigure(GNSS_CONFIG_FIX_RATE);
    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE);

    return (response);
}

//----------------------------------------
// Check if given GNSS fix rate is allowed
// Rates are expressed in ms between fixes.
//----------------------------------------
const float f9pMinRateHz = 0.00012; // Limit of 127 (navRate) * 65000ms (measRate) = 137 minute limit.
const float f9pMaxRateHz = 20.0;    // 20Hz

bool GNSS_ZED::fixRateIsAllowed(uint32_t fixRateMs)
{
    if (fixRateMs >= fixRateGetMinimumMs() && fixRateMs <= fixRateGetMaximumMs())
        return (true);
    return (false);
}

// Return minimum in milliseconds
uint32_t GNSS_ZED::fixRateGetMinimumMs()
{
    return (1000.0 / f9pMaxRateHz); // Max Hz is min ms
}

// Return maximum in milliseconds
uint32_t GNSS_ZED::fixRateGetMaximumMs()
{
    return (1000.0 / f9pMinRateHz); // Min Hz is max ms
}

//----------------------------------------
// Return the number of active/enabled messages
//----------------------------------------
uint8_t GNSS_ZED::getActiveMessageCount()
{
    uint8_t count = 0;

    for (int x = 0; x < MAX_UBX_MSG; x++)
        if (settings.ubxMessageRates[x] > 0)
            count++;
    return (count);
}

//----------------------------------------
// Return the number of active/enabled RTCM messages
//----------------------------------------
uint8_t GNSS_ZED::getActiveRtcmMessageCount()
{
    uint8_t count = 0;

    for (int x = 0; x < MAX_UBX_MSG_RTCM; x++)
        if (settings.ubxMessageRatesBase[x] > 0)
            count++;
    return (count);
}

//----------------------------------------
//   Returns the altitude in meters or zero if the GNSS is offline
//----------------------------------------
double GNSS_ZED::getAltitude()
{
    // _altitude contains the Height above ellipsoid from NAV-PVT height
    // We don't need to adjust for the Geoidal Separation (Undulation)
    return _altitude;
}

//----------------------------------------
// Returns the carrier solution or zero if not online
// 0 = No RTK, 1 = RTK Float, 2 = RTK Fix
//----------------------------------------
uint8_t GNSS_ZED::getCarrierSolution()
{
    return (_carrierSolution);
}

//----------------------------------------
uint32_t GNSS_ZED::getDataBaudRate()
{
    if (online.gnss)
        return _zed->getVal32(UBLOX_CFG_UART1_BAUDRATE);
    return (0);
}

//----------------------------------------
// Returns the day number or zero if not online
//----------------------------------------
uint8_t GNSS_ZED::getDay()
{
    return (_day);
}

//----------------------------------------
// Return the number of milliseconds since GNSS data was last updated
//----------------------------------------
uint16_t GNSS_ZED::getFixAgeMilliseconds()
{
    return (millis() - _pvtArrivalMillis);
}

//----------------------------------------
// Returns the fix type or zero if not online
//----------------------------------------
uint8_t GNSS_ZED::getFixType()
{
    return (_fixType);
}

//----------------------------------------
// Returns the geoidal separation in meters or zero if the GNSS is offline
//----------------------------------------
double GNSS_ZED::getGeoidalSeparation()
{
    return _geoidalSeparation;
}

//----------------------------------------
// Get the horizontal position accuracy
// Returns the horizontal position accuracy or zero if offline
//----------------------------------------
float GNSS_ZED::getHorizontalAccuracy()
{
    bool usingCovariance;
    return getHorizontalAccuracy(usingCovariance);
}

float GNSS_ZED::getHorizontalAccuracy(bool &usingCovariance)
{
    portENTER_CRITICAL(&accuracyMux);
    const NavCov sample = covariance;
    const float hAcc = _horizontalAccuracy;
    const uint32_t epoch = hpTow;
    portEXIT_CRITICAL(&accuracyMux);

    usingCovariance = present.gnss_zedf9p && inRoverMode() && isRTKFix() && sample.fresh(millis(), epoch);
    return usingCovariance ? sample.rms : hAcc;
}

// Called by the UART task after the message parser verifies the UBX checksum.
// Return true only for internal messages which should not reach the log or clients.
bool GNSS_ZED::captureNavCov(const uint8_t *frame, size_t length)
{
    if (length < 8 || frame[2] != UBX_CLASS_NAV || frame[3] != UBX_NAV_COV)
        return false;

    const NavCov sample = NavCov::decode(frame + 6, length - 8, millis());
    portENTER_CRITICAL(&accuracyMux);
    covariance = sample; // An invalid packet immediately retires the previous estimate.
    portEXIT_CRITICAL(&accuracyMux);
    return getMessageRateByName("NAV_COV") == 0;
}

//----------------------------------------
// Returns the hours of 24 hour clock or zero if not online
//----------------------------------------
uint8_t GNSS_ZED::getHour()
{
    return (_hour);
}

//----------------------------------------
const char *GNSS_ZED::getId()
{
    if (online.gnss)
        return (gnssUniqueId);
    return ((char *)"\0");
}

//----------------------------------------
// Get the latitude value
// Returns the latitude value or zero if not online
//----------------------------------------
double GNSS_ZED::getLatitude()
{
    return (_latitude);
}

//----------------------------------------
// Query GNSS for current leap seconds
//----------------------------------------
uint8_t GNSS_ZED::getLeapSeconds()
{
    if (online.gnss)
    {
        sfe_ublox_ls_src_e leapSecSource;
        _leapSeconds = _zed->getCurrentLeapSeconds(leapSecSource);
        return (_leapSeconds);
    }
    return (18); // Default to 18 if GNSS is offline
}

//----------------------------------------
// Return the type of logging that matches the enabled messages - drives the logging icon
//----------------------------------------
uint8_t GNSS_ZED::getLoggingType()
{
    LoggingType logType = LOGGING_CUSTOM;

    int messageCount = getActiveMessageCount();
    if (messageCount == 5 || messageCount == 7)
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
// Returns the longitude value or zero if not online
//----------------------------------------
double GNSS_ZED::getLongitude()
{
    return (_longitude);
}

//----------------------------------------
// Given the name of a message, return the array number
//----------------------------------------
uint8_t GNSS_ZED::getMessageNumberByName(const char *msgName)
{
    return getMessageNumberByName(msgName, false);
}
uint8_t GNSS_ZED::getMessageNumberByNameSkipChecks(const char *msgName)
{
    return getMessageNumberByName(msgName, true);
}
uint8_t GNSS_ZED::getMessageNumberByName(const char *msgName, bool skipPlatformChecks)
{
    if (skipPlatformChecks || present.gnss_zedf9p || present.gnss_zedx20p)
    {
        for (int x = 0; x < MAX_UBX_MSG; x++)
        {
            if (strcmp(ubxMessages[x].msgTextName, msgName) == 0)
                return (x);
        }
    }
    else if (settings.debugSettings)
        systemPrintln("getMessageNumberByName() Platform not supported");

    if (settings.debugSettings)
        systemPrintf("getMessageNumberByName: %s not found\r\n", msgName);
    return (0);
}

//----------------------------------------
// Given the name of a message, find it, and return the rate
//----------------------------------------
uint8_t GNSS_ZED::getMessageRateByName(const char *msgName)
{
    return (settings.ubxMessageRates[getMessageNumberByName(msgName)]);
}

//----------------------------------------
// Returns two digits of milliseconds or zero if not online
//----------------------------------------
uint8_t GNSS_ZED::getMillisecond()
{
    return (_millisecond);
}

//----------------------------------------
// Returns minutes or zero if not online
//----------------------------------------
uint8_t GNSS_ZED::getMinute()
{
    return (_minute);
}

//----------------------------------------
// Returns the current mode
// 0 - Rover, 1 - Base Survey-In, 2 - Base Fixed ECEF, 3 - Base Fixed LLH
//----------------------------------------
uint8_t GNSS_ZED::getMode()
{
    if (online.gnss)
    {
        // Survey mode is only available on ZED-F9P modules
        if (commandSupported(UBLOX_CFG_TMODE_MODE))
        {
            int currentMode = _zed->getVal8(UBLOX_CFG_TMODE_MODE);

            if (currentMode == 0) // Rover
                return (0);
            if (currentMode == 1) // Survey-in
                return (1);
            if (currentMode == 2) // Fixed
            {
                int baseType = _zed->getVal8(UBLOX_CFG_TMODE_POS_TYPE);
                if (baseType == 0) // ECEF
                    return (2);    // Base Fixed ECEF
                if (baseType == 1) // LLH
                    return (3);    // Base Fixed LLH
            }
        }
    }

    return (0); // Rover
}

//----------------------------------------
// Returns month number or zero if not online
//----------------------------------------
uint8_t GNSS_ZED::getMonth()
{
    return (_month);
}

//----------------------------------------
// Returns nanoseconds or zero if not online
//----------------------------------------
uint32_t GNSS_ZED::getNanosecond()
{
    return (_nanosecond);
}

//----------------------------------------
// Count the number of NAV2 messages with rates more than 0. Used for determining if we need the enable
// the global NAV2 feature.
//----------------------------------------
uint8_t GNSS_ZED::getNAV2MessageCount()
{
    int enabledMessages = 0;
    int startOfBlock = 0;
    int endOfBlock = 0;

    setMessageOffsets(&ubxMessages[0], "NAV2_", startOfBlock,
                      endOfBlock); // Find start and stop of given messageType in message array

    for (int x = 0; x < (endOfBlock - startOfBlock); x++)
    {
        if (settings.ubxMessageRates[x + startOfBlock] > 0)
            enabledMessages++;
    }

    setMessageOffsets(&ubxMessages[0], "NMEANAV2_", startOfBlock,
                      endOfBlock); // Find start and stop of given messageType in message array

    for (int x = 0; x < (endOfBlock - startOfBlock); x++)
    {
        if (settings.ubxMessageRates[x + startOfBlock] > 0)
            enabledMessages++;
    }

    return (enabledMessages);
}

//----------------------------------------
uint32_t GNSS_ZED::getRadioBaudRate()
{
    if (online.gnss)
        return _zed->getVal32(UBLOX_CFG_UART2_BAUDRATE);
    return (0);
}

//----------------------------------------
// Returns the seconds between measurements
//----------------------------------------
double GNSS_ZED::getRateS()
{
    // Because we may be in base mode, do not get freq from module, use settings instead
    float measurementFrequency = (1000.0 / settings.measurementRateMs);
    double measurementRateS = 1.0 / measurementFrequency; // 1 / 4Hz = 0.25s

    return (measurementRateS);
}

//----------------------------------------
const char *GNSS_ZED::getRtcmDefaultString()
{
    return ((char *)"1005/1074/1084/1094/1124 1Hz & 1230 0.1Hz");
}

//----------------------------------------
const char *GNSS_ZED::getRtcmLowDataRateString()
{
    return ((char *)"1074/1084/1094/1124 0.5Hz & 1005/1230 0.1Hz");
}

//----------------------------------------
// Returns the number of satellites in view or zero if offline
//----------------------------------------
uint8_t GNSS_ZED::getSatellitesInView()
{
    return (_satellitesInView);
}

//----------------------------------------
// Returns seconds or zero if not online
//----------------------------------------
uint8_t GNSS_ZED::getSecond()
{
    return (_second);
}

//----------------------------------------
// Get the survey-in mean accuracy
//----------------------------------------
float GNSS_ZED::getSurveyInMeanAccuracy()
{
    static float svinMeanAccuracy = 0;
    static unsigned long lastCheck = 0;

    if (online.gnss == false)
        return (0);

    // Use a local static so we don't have to request these values multiple times (ZED takes many ms to respond
    // to this command)
    if ((millis() - lastCheck) > 1000)
    {
        lastCheck = millis();
        svinMeanAccuracy = _zed->getSurveyInMeanAccuracy(50);
    }
    return (svinMeanAccuracy);
}

//----------------------------------------
// Return the number of seconds the survey-in process has been running
//----------------------------------------
int GNSS_ZED::getSurveyInObservationTime()
{
    static uint16_t svinObservationTime = 0;
    static unsigned long lastCheck = 0;

    if (online.gnss == false)
        return (0);

    if (gnssConfigureComplete() == false)
        return (0);

    // Use a local static so we don't have to request these values multiple times (ZED takes many ms to respond
    // to this command)
    if ((millis() - lastCheck) > 1000)
    {
        lastCheck = millis();
        svinObservationTime = _zed->getSurveyInObservationTime(50);
    }
    return (svinObservationTime);
}

//----------------------------------------
// Returns timing accuracy or zero if not online
//----------------------------------------
uint32_t GNSS_ZED::getTimeAccuracy()
{
    return (_tAcc);
}

//----------------------------------------
// Sets the pieces of the version number
//----------------------------------------
bool GNSS_ZED::getVersion(uint16_t &major, uint8_t &minor, uint8_t &patch, uint8_t &revision)
{
    if (online.gnss)
    {
        major = _zed->getFirmwareVersionHigh();
        minor = _zed->getFirmwareVersionLow();
        patch = 0;
        revision = 0;
        return (true);
    }

    return (false);
}

//----------------------------------------
// Returns full year, ie 2023, not 23.
//----------------------------------------
uint16_t GNSS_ZED::getYear()
{
    return (_year);
}

//----------------------------------------
// Returns true if the GNSS receiver is in Base Fixed mode
//----------------------------------------
bool GNSS_ZED::gnssInBaseFixedMode()
{
    if (getMode() == 2 || getMode() == 3) // 0 - Rover, 1 - Base Survey-In, 2 - Base Fixed ECEF, 3 - Base Fixed LLH
        return (true);

    return (false);
}

//----------------------------------------
// Returns true if the GNSS receiver is in Base Survey-in mode
//----------------------------------------
bool GNSS_ZED::gnssInBaseSurveyInMode()
{
    if (getMode() == 1) // 0 - Rover, 1 - Base Survey-In, 2 - Base Fixed ECEF, 3 - Base Fixed LLH
        return (true);

    return (false);
}

//----------------------------------------
// Returns true if the GNSS receiver is in Rover mode
//----------------------------------------
bool GNSS_ZED::gnssInRoverMode()
{
    if (getMode() == 0) // 0 - Rover, 1 - Base Survey-In, 2 - Base Fixed
        return (true);

    return (false);
}

//----------------------------------------
// Returns true if the antenna is shorted
//----------------------------------------
bool GNSS_ZED::isAntennaShorted()
{
    return (aStatus == SFE_UBLOX_ANTENNA_STATUS_SHORT);
}

//----------------------------------------
// Returns true if the antenna is shorted
//----------------------------------------
bool GNSS_ZED::isAntennaOpen()
{
    return (aStatus == SFE_UBLOX_ANTENNA_STATUS_OPEN);
}

//----------------------------------------
bool GNSS_ZED::isBlocking()
{
    return (false);
}

//----------------------------------------
// Date is confirmed once we have GNSS fix
//----------------------------------------
bool GNSS_ZED::isConfirmedDate()
{
    return (_confirmedDate);
}

//----------------------------------------
// Time is confirmed once we have GNSS fix
//----------------------------------------
bool GNSS_ZED::isConfirmedTime()
{
    return (_confirmedTime);
}

//----------------------------------------
// Return true if GNSS receiver has a higher quality DGPS fix than 3D
//----------------------------------------
bool GNSS_ZED::isDgpsFixed()
{
    // Not supported
    return (false);
}

//----------------------------------------
// Returns 0 if corrections can not be arriving on the selected port
// Returns 2 if corrections truly are arriving on the selected port
//----------------------------------------
int GNSS_ZED::isExternalCorrectionActive(uint8_t port)
{
    // ZED only supports corrections on UART2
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
bool GNSS_ZED::isFixed()
{
    // 0 = no fix
    // 1 = dead reckoning only
    // 2 = 2D-fix
    // 3 = 3D-fix
    // 4 = GNSS + dead reckoning combined
    // 5 = time only fix
    return (_fixType >= 3);
}

//----------------------------------------
// Used in tpISR() for time pulse synchronization
//----------------------------------------
bool GNSS_ZED::isFullyResolved()
{
    return (_fullyResolved);
}

//----------------------------------------
bool GNSS_ZED::isPppConverged()
{
    if (present.pppCapable == false)
        return (false);

    // Is this the best we can do? TODO...
    return ((settings.pppMode == PPP_MODE_HAS) && (_carrierSolution == 1));
}

//----------------------------------------
bool GNSS_ZED::isPppConverging()
{
    if (present.pppCapable == false)
        return (false);

    return (settings.pppMode == PPP_MODE_HAS);
}

//----------------------------------------
// Some functions merely need to know if we have an RTK Float.
// This function checks to see if the given platform has reached sufficient
// fix type to be considered valid.
//----------------------------------------
bool GNSS_ZED::isRTKFix()
{
    // 0 = No RTK
    // 1 = RTK Float
    // 2 = RTK Fix
    return (_carrierSolution == 2);
}

//----------------------------------------
// Some functions merely need to know if we have an RTK Float.
// This function checks to see if the given platform has reached sufficient
// fix type to be considered valid.
//----------------------------------------
bool GNSS_ZED::isRTKFloat()
{
    // 0 = No RTK
    // 1 = RTK Float
    // 2 = RTK Fix
    return (_carrierSolution == 1);
}

//----------------------------------------
// Determine if the survey-in operation is complete
//----------------------------------------
bool GNSS_ZED::isSurveyInComplete()
{
    if (online.gnss)
        return (_zed->getSurveyInValid(50));
    return (false);
}

//----------------------------------------
// Date will be valid if the RTC is reporting (regardless of GNSS fix)
//----------------------------------------
bool GNSS_ZED::isValidDate()
{
    return (_validDate);
}

//----------------------------------------
// Time will be valid if the RTC is reporting (regardless of GNSS fix)
//----------------------------------------
bool GNSS_ZED::isValidTime()
{
    return (_validTime);
}

//----------------------------------------
// Disable data output from the NEO
//----------------------------------------
bool GNSS_ZED::lBandCommunicationDisable()
{
    bool response = true;

    return (response);
}

//----------------------------------------
// Enable data output from the NEO
//----------------------------------------
bool GNSS_ZED::lBandCommunicationEnable()
{
    bool response = true;

    return (response);
}

//----------------------------------------
bool GNSS_ZED::lock(void)
{
    if (!iAmLocked)
    {
        iAmLocked = true;
        return true;
    }

    unsigned long startTime = millis();
    while (((millis() - startTime) < 2100) && (iAmLocked))
        delay(1); // Yield

    if (!iAmLocked)
    {
        iAmLocked = true;
        return true;
    }

    return false;
}

//----------------------------------------
bool GNSS_ZED::lockCreate(void)
{
    return true;
}

//----------------------------------------
void GNSS_ZED::lockDelete(void)
{
}

//----------------------------------------
// Controls the constellations that are used to generate a fix and logged
//----------------------------------------
void GNSS_ZED::menuConstellations()
{
    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: Constellations");

        for (int x = 0; x < MAX_UBX_CONSTELLATIONS; x++)
        {
            if (constellationSupported(x) == false)
                continue;
            systemPrintf("%d) Constellation %s: ", x + 1, ubxConstellations[x].textName);
            if (settings.ubxConstellationsEnabled[x])
                systemPrint("Enabled");
            else
                systemPrint("Disabled");
            systemPrintln();
        }

        if (present.pppCapable)
        {
            systemPrintf("%d) PPP Mode: %s\r\n", MAX_UBX_CONSTELLATIONS + 1,
                         settings.pppMode == PPP_MODE_DISABLE ? "Disabled" : "E6/HAS");
        }

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming >= 1 && incoming <= MAX_UBX_CONSTELLATIONS && constellationSupported(incoming - 1))
        {
            incoming--; // Align choice to constellation array of 0 to 5

            settings.ubxConstellationsEnabled[incoming] ^= 1;

            // 3.10.6: To avoid cross-correlation issues, it is recommended that GPS and QZSS are always both enabled or
            // both disabled.
            if (incoming == ubxConstellationIDToIndex(SFE_UBLOX_GNSS_ID_GPS)) // Match QZSS to GPS
            {
                settings.ubxConstellationsEnabled[ubxConstellationIDToIndex(SFE_UBLOX_GNSS_ID_QZSS)] =
                    settings.ubxConstellationsEnabled[incoming];
            }
            if (incoming == ubxConstellationIDToIndex(SFE_UBLOX_GNSS_ID_QZSS)) // Match GPS to QZSS
            {
                settings.ubxConstellationsEnabled[ubxConstellationIDToIndex(SFE_UBLOX_GNSS_ID_GPS)] =
                    settings.ubxConstellationsEnabled[incoming];
            }

            gnssConfigure(GNSS_CONFIG_CONSTELLATION); // Request receiver to use new settings
        }
        else if ((present.pppCapable) && (incoming == MAX_UBX_CONSTELLATIONS + 1))
        {
            if (settings.pppMode == PPP_MODE_DISABLE)
                settings.pppMode = PPP_MODE_HAS;
            else
                settings.pppMode = PPP_MODE_DISABLE;

            gnssConfigure(GNSS_CONFIG_PPP); // Request receiver to use new settings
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
void GNSS_ZED::menuMessageBaseRtcm()
{
    menuMessagesSubtype(settings.ubxMessageRatesBase, "RTCM-Base");
}

//----------------------------------------
// Control the messages that get broadcast over Bluetooth and logged (if enabled)
//----------------------------------------
void GNSS_ZED::menuMessages()
{
    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: GNSS Messages");

        systemPrintf("Active messages: %d\r\n", getActiveMessageCount());

        systemPrintln("1) Set NMEA Messages");
        systemPrintln("2) Set RTCM Messages for Rover Mode");
        systemPrintln("3) Set RXM Messages");
        systemPrintln("4) Set NAV Messages");
        systemPrintln("5) Set NAV2 Messages");
        systemPrintln("6) Set NMEA NAV2 Messages");
        systemPrintln("7) Set MON Messages");
        systemPrintln("8) Set TIM Messages");
        systemPrintln("9) Set PUBX Messages");

        systemPrintln("10) Reset to Surveying Defaults (NMEAx5)");
        systemPrintln("11) Reset to PPP Logging Defaults (NMEAx5 + RXMx2)");
        systemPrintln("12) Turn off all messages");
        systemPrintln("13) Turn on all messages");

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming == 1)
            menuMessagesSubtype(settings.ubxMessageRates,
                                "NMEA_"); // The following _ avoids listing NMEANAV2 messages
        else if (incoming == 2)
            menuMessagesSubtype(settings.ubxMessageRates, "RTCM_");
        else if (incoming == 3)
            menuMessagesSubtype(settings.ubxMessageRates, "RXM_");
        else if (incoming == 4)
            menuMessagesSubtype(settings.ubxMessageRates, "NAV_"); // The following _ avoids listing NAV2 messages
        else if (incoming == 5)
            menuMessagesSubtype(settings.ubxMessageRates, "NAV2_");
        else if (incoming == 6)
            menuMessagesSubtype(settings.ubxMessageRates, "NMEANAV2_");
        else if (incoming == 7)
            menuMessagesSubtype(settings.ubxMessageRates, "MON_");
        else if (incoming == 8)
            menuMessagesSubtype(settings.ubxMessageRates, "TIM_");
        else if (incoming == 9)
            menuMessagesSubtype(settings.ubxMessageRates, "PUBX_");
        else if (incoming == 10)
        {
            setGNSSMessageRates(settings.ubxMessageRates, 0); // Turn off all messages
            setMessageRateByName("NMEA_GGA", 1);
            setMessageRateByName("NMEA_GSA", 1);
            setMessageRateByName("NMEA_GST", 1);

            setMessageRateByName("NMEA_GSV", 1); // Limited to 1Hz when sent to the receiver

            setMessageRateByName("NMEA_RMC", 1);
            systemPrintln("Reset to Surveying Defaults (NMEAx5)");

            gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA); // Request receiver to use new settings
        }
        else if (incoming == 11)
        {
            setGNSSMessageRates(settings.ubxMessageRates, 0); // Turn off all messages
            setMessageRateByName("NMEA_GGA", 1);
            setMessageRateByName("NMEA_GSA", 1);
            setMessageRateByName("NMEA_GST", 1);

            setMessageRateByName("NMEA_GSV", 1); // Limited to 1Hz when sent to the receiver

            setMessageRateByName("NMEA_RMC", 1);

            setMessageRateByName("RXM_RAWX", 1);
            setMessageRateByName("RXM_SFRBX", 1);
            systemPrintln("Reset to PPP Logging Defaults (NMEAx5 + RXMx2)");

            gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA); // Request receiver to use new settings
        }
        else if (incoming == 12)
        {
            setGNSSMessageRates(settings.ubxMessageRates, 0); // Turn off all messages
            systemPrintln("All messages disabled");

            gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA); // Request receiver to use new settings
        }
        else if (incoming == 13)
        {
            setGNSSMessageRates(settings.ubxMessageRates, 1); // Turn on all messages to report once per fix
            systemPrintln("All messages enabled");

            gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA); // Request receiver to use new settings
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

// Given a sub type (ie "RTCM", "NMEA") present menu showing messages with this subtype
// Controls the messages that get broadcast over Bluetooth and logged (if enabled)
void GNSS_ZED::menuMessagesSubtype(uint8_t *localMessageRate, const char *messageType)
{
    // MessageType comes in as 'RTCM_' or 'NMEA_' etc, we want to trim the trailing underscore for ease of display
    char trimmedMessageType[32];
    strncpy(trimmedMessageType, messageType, sizeof(trimmedMessageType) - 1);
    trimmedMessageType[sizeof(trimmedMessageType) - 1] = '\0';
    char *underscore = strchr(trimmedMessageType, '_');
    if (underscore)
        *underscore = '\0';

    // Clearly show RTCM is for Rover
    if (strcmp(trimmedMessageType, "RTCM") == 0)
    {
        strncpy(trimmedMessageType, "RTCM-Rover", sizeof(trimmedMessageType) - 1);
    }

    while (1)
    {
        systemPrintln();
        systemPrintf("Menu: Message %s\r\n", trimmedMessageType);

        int startOfBlock = 0;
        int endOfBlock = 0;
        int rtcmOffset = 0; // Used to offset messageSupported lookup

        GNSS_ZED *zed = (GNSS_ZED *)gnss;
        if (strcmp(messageType, "RTCM-Base") == 0) // The ubxMessageRatesBase array is 0 to MAX_UBX_MSG_RTCM - 1
        {
            startOfBlock = 0;
            endOfBlock = MAX_UBX_MSG_RTCM;
            rtcmOffset = zed->getMessageNumberByName("RTCM_1005");
        }
        else
            zed->setMessageOffsets(&ubxMessages[0], messageType, startOfBlock,
                                   endOfBlock); // Find start and stop of given messageType in message array

        for (int x = 0; x < (endOfBlock - startOfBlock); x++)
        {
            // Check to see if this ZED platform supports this message
            if (messageSupported(x + startOfBlock + rtcmOffset) == true)
            {
                systemPrintf("%d) Message %s: ", x + 1, ubxMessages[x + startOfBlock + rtcmOffset].msgTextName);
                systemPrintln(localMessageRate[x + startOfBlock]);
            }
        }

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming >= 1 && incoming <= (endOfBlock - startOfBlock))
        {
            // Check to see if this ZED platform supports this message
            int msgNumber = (incoming - 1) + startOfBlock;

            if (messageSupported(msgNumber + rtcmOffset) == true)
            {
                inputMessageRate(localMessageRate[msgNumber], msgNumber + rtcmOffset);

                // Depending on the message type, trigger different config requests
                // Note: anything not handled triggers a NMEA config which runs the whole array including
                // NMEA, RTCM (Rover), RXM, NAV, NAV2, NMEA NAV2, MON, TIM, PUBX
                if (strcmp(messageType, "RTCM") == 0)
                    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_ROVER); // Request receiver to use new settings
                else if (strcmp(messageType, "RTCM-Base") == 0)
                    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE); // Request receiver to use new settings
                else
                    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA); // Request receiver to use new settings
            }
            else
                printUnknown(incoming);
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
void GNSS_ZED::printModuleInfo()
{
    systemPrintf("ZED firmware: %s\r\n", gnssFirmwareVersion);
}

//----------------------------------------
// Send correction data to the GNSS
// Returns the number of correction data bytes written
//----------------------------------------
int GNSS_ZED::pushRawData(uint8_t *dataToSend, int dataLength)
{
    if (online.gnss)
        return (_zed->pushRawData((uint8_t *)dataToSend, dataLength));
    return (0);
}

// These are settings used inside the library, not setting on the GNSS receiver
// so they are not saved to the receiver's NVM We have to re-enable them each time
// Except that the I2C message rates will be saved - to VAL_LAYER_ALL
bool GNSS_ZED::registerCallbacks()
{
    bool response = true;

    // Set up callbacks for PVT / HPPOSLLH / TIM_TP / MON_HW / MON_COMMS
    // setAuto...callbackPtr will enable the message on I2C at a rate / inverval of 1
    // To be kind, we decrease the message rate / interval afterwards

    uint8_t messageRate = 1;
    if (settings.measurementRateMs < 1000)
        messageRate = 1000 / settings.measurementRateMs;

    // Enable automatic NAV PVT messages with callback to storePVTdata
    response &= _zed->setAutoPVTcallbackPtr(&storePVTdata, VAL_LAYER_ALL);
    response &= _zed->setVal8(UBLOX_CFG_MSGOUT_UBX_NAV_PVT_I2C, messageRate, VAL_LAYER_ALL);

    // Enable automatic NAV HPPOSLLH messages with callback to storeHPdata
    response &= _zed->setAutoHPPOSLLHcallbackPtr(&storeHPdata, VAL_LAYER_ALL);
    response &= _zed->setVal8(UBLOX_CFG_MSGOUT_UBX_NAV_HPPOSLLH_I2C, messageRate, VAL_LAYER_ALL);

    // Enable automatic TIM TP messages with callback to storeTIMTPdata
    if (present.timePulseInterrupt)
    {
        response &= _zed->setAutoTIMTPcallbackPtr(&storeTIMTPdata, VAL_LAYER_ALL);
        response &= _zed->setVal8(UBLOX_CFG_MSGOUT_UBX_TIM_TP_I2C, messageRate, VAL_LAYER_ALL);
    }

    // Enable automatic MON HW messages with callback to storeMONHWdata
    if (present.antennaShortOpen)
    {
        response &= _zed->setAutoMONHWcallbackPtr(&storeMONHWdata, VAL_LAYER_ALL);
        response &= _zed->setVal8(UBLOX_CFG_MSGOUT_UBX_MON_HW_I2C, messageRate, VAL_LAYER_ALL);
    }

    // Add a callback for UBX-MON-COMMS
    response &= _zed->setAutoMONCOMMScallbackPtr(&storeMONCOMMSdata, VAL_LAYER_ALL);
    response &= _zed->setVal8(UBLOX_CFG_MSGOUT_UBX_MON_COMMS_I2C, messageRate, VAL_LAYER_ALL);

    return (response);
}

//----------------------------------------
// Hardware or software reset the GNSS receiver
// Hotstart GNSS to try to get RTK lock
//----------------------------------------
bool GNSS_ZED::reset()
{
    if (online.gnss == false)
        return false;
    _zed->softwareResetGNSSOnly();
    return true;
}

//----------------------------------------
uint16_t GNSS_ZED::rtcmBufferAvailable()
{
    if (online.gnss)
        return (_zed->rtcmBufferAvailable());
    return (0);
}

//----------------------------------------
// If LBand is being used, ignore any RTCM that may come in from the GNSS
//----------------------------------------
void GNSS_ZED::rtcmOnGnssDisable()
{
    if (online.gnss)
        _zed->setUART2Input(COM_TYPE_UBX); // Set ZED's UART2 to input UBX (no RTCM)
}

//----------------------------------------
// If L-Band is available, but encrypted, allow RTCM through other sources (radio, ESP-NOW) to GNSS receiver
//----------------------------------------
void GNSS_ZED::rtcmOnGnssEnable()
{
    if (online.gnss)
        _zed->setUART2Input(COM_TYPE_RTCM3); // Set the ZED's UART2 to input RTCM
}

//----------------------------------------
uint16_t GNSS_ZED::rtcmRead(uint8_t *rtcmBuffer, int rtcmBytesToRead)
{
    if (online.gnss)
        return (_zed->extractRTCMBufferData(rtcmBuffer, rtcmBytesToRead));
    return (0);
}

//----------------------------------------
// Set the baud rate of mosaic-X5 COMn - from the super class
// Inputs:
//   port: COM port number
//   baudRate: New baud rate for the COM port
// Outputs:
//   Returns true if the baud rate was set and false upon failure
//----------------------------------------
bool GNSS_ZED::setBaudRate(uint8_t port, uint32_t baudRate)
{
    if (port < 1 || port > 2)
    {
        systemPrintln("setBaudRate error: out of range");
        return (false);
    }

    if (port == 1)
        return setBaudRateData(baudRate);
    else
        return setBaudRateRadio(baudRate);
}

// With ZED modules, configuration communication is done over I2C. No 'Comm' UART exists.
bool GNSS_ZED::setBaudRateComm(uint32_t baudRate)
{
    return false;
}

bool GNSS_ZED::setBaudRateData(uint32_t baudRate)
{
    if (online.gnss)
        return _zed->setVal32(UBLOX_CFG_UART1_BAUDRATE, baudRate, VAL_LAYER_ALL);
    return false;
}

bool GNSS_ZED::setBaudRateRadio(uint32_t baudRate)
{
    // If the I2C bus is busy on Facet FPX, it can take > 1100ms for the VALSET to be ACK'd,
    // causing a timeout. The solution is to gradually increase maxWait on successive attempts.
    static uint16_t maxWait = 1100;
    if (online.gnss)
    {
        // Rewriting the rate restarts UART2. On Facet FP that UART feeds the LoRa radio directly.
        if (getRadioBaudRate() == baudRate)
            return (true);

        bool res = _zed->setVal32(UBLOX_CFG_UART2_BAUDRATE, baudRate, VAL_LAYER_ALL, maxWait);
        if (res)
            maxWait = 1100; // Success - restore maxWait
        if (!res && (maxWait < 5000))
            maxWait += 1000; // Fail - increase maxWait by 1s for the next try
        return res;
    }

    return false;
}
//----------------------------------------
// Save the current configuration
// Returns true when the configuration was saved and false upon failure
//----------------------------------------
bool GNSS_ZED::saveConfiguration()
{
    if (online.gnss == false)
        return false;

    // Rover and message-rate configuration both end here. Remove our RAM override
    // before CFG-CFG copies the current configuration to flash and BBR.
    const bool internalCov = present.gnss_zedf9p && messageSupported(getMessageNumberByName("NAV_COV")) &&
                             getMessageRateByName("NAV_COV") == 0;
    if (internalCovEnabled && internalCov && !_zed->setVal8(UBLOX_CFG_MSGOUT_UBX_NAV_COV_UART1, 0, VAL_LAYER_RAM))
        return false;

    _zed->saveConfiguration();

    // Respect explicit output rates. Otherwise request about 1 Hz for the display.
    // Failure to enable this optional message leaves HPPOSLLH available.
    internalCovEnabled = false;
    if (internalCov && inRoverMode())
    {
        const uint32_t interval = settings.measurementRateMs;
        const uint8_t rate = (interval > 0 && interval < 1000) ? 1000 / interval : 1;
        internalCovEnabled = _zed->setVal8(UBLOX_CFG_MSGOUT_UBX_NAV_COV_UART1, rate, VAL_LAYER_RAM);
    }
    return true;
}

//----------------------------------------
// Enable all the valid constellations and bands for this platform
// Band support varies between platforms and firmware versions
// We open/close a complete set of 19 messages
//----------------------------------------
bool GNSS_ZED::setConstellations()
{
    if (online.gnss == false)
        return (false);

    bool overallResponse = true;
    bool enableMe = false;

    // Step through each constellation enabling the constellation and any signals as needed
    for (int gnssIndex = 0; gnssIndex < MAX_UBX_CONSTELLATIONS; gnssIndex++)
    {
        if (constellationSupported(gnssIndex))
        {
            enableMe = settings.ubxConstellationsEnabled[gnssIndex];

            // Start a cfgValset, enable or disable the constellation.
            bool response = _zed->newCfgValset(VAL_LAYER_ALL);
            response &= _zed->addCfgValset(ubxConstellations[gnssIndex].configKey, enableMe);

            // Add any constellation specific signals
            for (int c = 0; c < MAX_UBX_CONSTELLATION_SIGNALS; c++)
            {
                if (ubxConstellations[gnssIndex].CONSTELLATION_SIGNAL[c] > 0)
                    response &= _zed->addCfgValset(ubxConstellations[gnssIndex].CONSTELLATION_SIGNAL[c], enableMe);
            }

            // Send it
            response &= _zed->sendCfgValset();

            if (response == false)
            {
                if (settings.debugGnssConfig == true && !inMainMenu)
                    systemPrintf("Failed to set %s constellation\r\n", ubxConstellations[gnssIndex].textName);
                overallResponse = false;
            }
        }
    }

    return (overallResponse);
}

// Enable / disable external corrections protocol(s) on the chosen port
// Always update if force is true. Otherwise, only update if enable has changed state
bool GNSS_ZED::setExternalCorrections(uint8_t port, bool enable, bool force, const char *debug)
{
    // ZED has UARTs 1-2, but we will only ever use 2 for corrections
    if ((port < 2) || (port > 2))
    {
        systemPrintf("setExternalCorrections: invalid port %d\r\n", port);
        return false;
    }

    if (online.gnss)
    {
        // Someday, read/modify/write UART2INPROT

        if (force || (enable != _externalCorrectionsEnabled))
        {
            bool response = _zed->newCfgValset(VAL_LAYER_ALL);

            // Leave NMEA IN (poll requests) enabled so MON-COMMS skipped keeps updating
            response &= _zed->addCfgValset(UBLOX_CFG_UART2INPROT_NMEA, enable ? 0 : 1);

            response &= _zed->addCfgValset(UBLOX_CFG_UART2INPROT_UBX, enable ? 1 : 0);
            response &= _zed->addCfgValset(UBLOX_CFG_UART2INPROT_RTCM3X, enable ? 1 : 0);
            if (commandSupported(UBLOX_CFG_UART2INPROT_SPARTN))
                response &= _zed->addCfgValset(UBLOX_CFG_UART2INPROT_SPARTN, enable ? 1 : 0);

            response &= _zed->sendCfgValset(); // Closing

            if (response)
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
//----------------------------------------
bool GNSS_ZED::setElevation(uint8_t elevationDegrees)
{
    if (online.gnss)
    {
        _zed->setVal8(UBLOX_CFG_NAVSPG_INFIL_MINELEV, elevationDegrees, VAL_LAYER_ALL); // Set minimum elevation
        return true;
    }
    return false;
}

//----------------------------------------
// Control whether HAS E6 is used in location fixes or not
//----------------------------------------
bool GNSS_ZED::setPppService()
{
    if (present.pppCapable)
    {
        bool setValueSuccess = true;
        setValueSuccess &= _zed->newCfgValset(VAL_LAYER_ALL);
        setValueSuccess &=
            _zed->addCfgValset(UBLOX_CFG_NAVCOR_ENABLE_HOST,
                               (settings.pppMode == PPP_MODE_DISABLE) ? 1 : 0); // Enable/Disable HOST corrections
        setValueSuccess &= _zed->addCfgValset(
            UBLOX_CFG_NAVCOR_ENABLE_GAL_HAS,
            (settings.pppMode == PPP_MODE_DISABLE) ? 0 : 1); // Disable/Enable Galileo HAS corrections
        setValueSuccess &= _zed->sendCfgValset();
        return setValueSuccess;
    }
    return true; // Return true to clear gnssConfigure test
}

//----------------------------------------
// Configure device-direct logging. Currently mosaic-X5 specific.
//----------------------------------------
bool GNSS_ZED::setLogging()
{
    // Not supported on this platform
    return (true); // Return true to clear gnssConfigure test
}

//----------------------------------------
// Given a unique string, find first and last records containing that string in message array
//----------------------------------------
void GNSS_ZED::setMessageOffsets(const ubxMsg *localMessage, const char *messageType, int &startOfBlock,
                                 int &endOfBlock)
{
    // Find the first occurrence of a message name which starts with messageType
    for (startOfBlock = 0; startOfBlock < MAX_UBX_MSG; startOfBlock++)
    {
        if (strstr(localMessage[startOfBlock].msgTextName, messageType) == localMessage[startOfBlock].msgTextName)
            break;
    }
    if (startOfBlock == MAX_UBX_MSG)
    {
        // Error out
        startOfBlock = 0;
        endOfBlock = 0;
        return;
    }

    // Find the last occurrence
    for (endOfBlock = startOfBlock + 1; endOfBlock < MAX_UBX_MSG; endOfBlock++)
    {
        if (strstr(localMessage[endOfBlock].msgTextName, messageType) != localMessage[endOfBlock].msgTextName)
            break;
    }
}

//----------------------------------------
// Given the name of a message, find it, and set the rate
//----------------------------------------
bool GNSS_ZED::setMessageRateByName(const char *msgName, uint8_t msgRate)
{
    for (int x = 0; x < MAX_UBX_MSG; x++)
    {
        if (strcmp(ubxMessages[x].msgTextName, msgName) == 0)
        {
            settings.ubxMessageRates[x] = msgRate;
            return (true);
        }
    }
    systemPrintf("setMessageRateByName: %s not found\r\n", msgName);
    return (false);
}

// Given the name of a message, find it, and set the rate
bool GNSS_ZED::setNmeaMessageRateByName(const char *msgName, uint8_t msgRate)
{
    // TODO
    return (false);
}

//----------------------------------------
// Set the rate for all messages
// The ZED has a lot more messages than just NMEA in ubxMessageRates[], but other platforms generally just have NMEA and
// RTCM. There are many messages so split into batches. VALSET is limited to 64 per batch. Uses dummy newCfg and
// sendCfg values to be sure we open/close a complete set.
//----------------------------------------
bool GNSS_ZED::setMessagesNMEA()
{
    int maxRetries = MAX_SET_MESSAGES_RETRIES;

    bool gpggaEnabled = false;
    bool gpgstEnabled = false;
    bool gprmcEnabled = false;

    bool success = true;

    bool response = true;
    int messageNumber = 0;
    int previousMessageNumber = 0;
    int numRetries = 3;

    // Send the VALSET messages in batches by Class
    int groupMessageClass = -1;
    int thisMessageClass;
    const bool sendIndividually = false; // Set true to send each VALSET individually. Useful for debug

    // GSV no faster than 1Hz. Base and NTP modes run at 1Hz. Read the mode here: a getVal while a VALSET is being
    // built discards the VALSET.
    const int gsvRecordNumber = getMessageNumberByName("NMEA_GSV");
    const uint32_t msBetweenSolutions =
        (gnssInBaseSurveyInMode() || gnssInBaseFixedMode() || inNtpMode()) ? 1000 : settings.measurementRateMs;

    while (messageNumber < MAX_UBX_MSG)
    {
        response &= _zed->newCfgValset(VAL_LAYER_ALL);

        do
        {
            thisMessageClass = (int)ubxMessages[messageNumber].msgClass;

            if (groupMessageClass != thisMessageClass)
                groupMessageClass = thisMessageClass;

            // RTCM output rates are exclusively owned by setMessagesRTCMBase() (Base mode) and
            // setMessagesRTCMRover() (Rover mode), using settings.ubxMessageRatesBase[].
            // settings.ubxMessageRates[] is deliberately zero for RTCM messages (see the
            // defaults reset in menuSupport.ino), so without this skip, running this loop
            // while in Base mode (eg triggered by GNSS_CONFIG_MESSAGE_RATE_NMEA, which is
            // requested whenever LoRa is toggled) would silently zero out RTCM on UART1.
            if (messageSupported(messageNumber) && ubxMessages[messageNumber].msgClass != UBX_RTCM_MSB)
            {
                uint8_t rate = settings.ubxMessageRates[messageNumber];

                if (messageNumber == gsvRecordNumber)
                    rate = gnssLimitGsvRate(rate, msBetweenSolutions);

                // Set NMEA messages to user's settings on UART1 interface
                response &= _zed->addCfgValset(ubxMessages[messageNumber].msgConfigKey,
                                               rate); // msgConfigKey defaults to UART1

                // Disable NMEA on I2C : UBLOX_CFG UART1 - 1 = I2C
                if (ubxMessages[messageNumber].msgClass == UBX_CLASS_NMEA)
                    response &= _zed->addCfgValset(ubxMessages[messageNumber].msgConfigKey - 1, 0);

                // Mark messages needed for other services (NTRIP Client, PointPerfect, etc) as enabled if rate
                // > 0
                if (settings.ubxMessageRates[messageNumber] > 0)
                {
                    if (strcmp(ubxMessages[messageNumber].msgTextName, "NMEA_GGA") == 0)
                        gpggaEnabled = true;
                    if (strcmp(ubxMessages[messageNumber].msgTextName, "NMEA_GST") == 0)
                        gpgstEnabled = true;
                    if (strcmp(ubxMessages[messageNumber].msgTextName, "NMEA_RMC") == 0)
                        gprmcEnabled = true;
                }
            }

            messageNumber++;

            if (messageNumber < MAX_UBX_MSG)
                thisMessageClass = (int)ubxMessages[messageNumber].msgClass;

        } while ((!sendIndividually) && (messageNumber < MAX_UBX_MSG) &&
                 (groupMessageClass == thisMessageClass)); // Send in batches by Class

        if (_zed->sendCfgValset() == false)
        {
            systemPrintf("sendCfg failed at messageNumber %d %s\r\n", messageNumber - 1,
                         (messageNumber - 1) < MAX_UBX_MSG ? ubxMessages[messageNumber - 1].msgTextName : "");

            if (numRetries > 0)
            {
                numRetries--;
                messageNumber = previousMessageNumber;
                systemPrintf("Retrying sendCfg from messageNumber %d %s\r\n", messageNumber,
                             ubxMessages[messageNumber].msgTextName);
            }
            else
                response &= false; // If any one of the Valset fails, report failure overall
        }
        else
        {
            // Success
            previousMessageNumber = messageNumber;
        }
    }

    // If this is Facet FP, we may need to enable NMEA for Tilt IMU at the full rate
    if (variantHousingProperties->tiltPossible == true)
    {
        if (present.imu_im19 == true && settings.enableTiltCompensation == true)
        {
            // Regardless of user settings, enable GGA, RMC, GST on UART1
            if (gpggaEnabled == false)
            {
                // Enable GGA over UART1. Tell the module to output GGA every interfval
                if (settings.debugGnssConfig)
                    systemPrintln("Enabling GGA for Tilt");
                gpggaEnabled = _zed->setVal8(UBLOX_CFG_MSGOUT_NMEA_ID_GGA_UART1, 1, VAL_LAYER_ALL);
                response &= gpggaEnabled;
            }
            if (gpgstEnabled == false)
            {
                // Enable GST over UART1. Tell the module to output GST every interfval
                if (settings.debugGnssConfig)
                    systemPrintln("Enabling GST for Tilt");
                gpgstEnabled = _zed->setVal8(UBLOX_CFG_MSGOUT_NMEA_ID_GST_UART1, 1, VAL_LAYER_ALL);
                response &= gpgstEnabled;
            }
            if (gprmcEnabled == false)
            {
                // Enable RMC over UART1. Tell the module to output RMC every interfval
                if (settings.debugGnssConfig)
                    systemPrintln("Enabling RMC for Tilt");
                gprmcEnabled = _zed->setVal8(UBLOX_CFG_MSGOUT_NMEA_ID_RMC_UART1, 1, VAL_LAYER_ALL);
                response &= gprmcEnabled;
            }
        }
    }

    // Enable GGA if needed for other services
    if (gpggaEnabled == false)
    {
        // Enable GGA for NTRIP - at reduced rate if necessary
        if (settings.enableNtripClient == true && settings.ntripClient_TransmitGGA == true)
        {
            uint8_t messageRate = 1;
            if (settings.measurementRateMs < 5000)
                messageRate = 5000 / settings.measurementRateMs;
            if (settings.debugGnssConfig)
                systemPrintf("Adjusting GGA setting to %f\r\n", messageRate);
            gpggaEnabled = _zed->setVal8(UBLOX_CFG_MSGOUT_NMEA_ID_GGA_UART1, messageRate,
                                         VAL_LAYER_ALL); // Enable GGA over UART1
            response &= gpggaEnabled;
        }
    }

    return (response);
}

//----------------------------------------
// Configure RTCM Base messages
//----------------------------------------
bool GNSS_ZED::setMessagesRTCMBase()
{
    // RTCM is only available on ZED-F9P modules
    //
    // For the RTK EVK, the GNSS is interfaced via both I2C and UART1. Configuration and PVT/HPPOS messages
    // are configured over I2C. Any messages that need to be logged are output on UART1, and received by this code
    // using serialGNSS->. In base mode the RTK device should output RTCM over all ports:
    // (Primary) UART2 in case the RTK device is connected via radio to rover
    // (Optional) I2C in case user wants the base to connect to WiFi and NTRIP Caster
    // (Secondary) USB in case the RTK device is used as an NTRIP caster connected to SBC or other
    // (Tertiary) UART1 in case RTK device is sending RTCM to a phone that is then NTRIP Caster

    // On Facet FPX:
    //
    // Messages output on UART1 are parsed by the SEMP and logged / forwarded to clients as needed
    // Messages output on UART2 are passed directly to LoRa or the Ext Radio JST connector
    // Messages output on USB could be picked up through the USB Hub
    // Messages output on I2C will be processed by the callbacks:
    //   TIM_TM2 for events
    //   PVT for basic date, time and fix type information
    //   HPPOSLLH for high-precision position information and horizontal accuracy
    //   TIM_TP for time pulse interrupts for NTP
    //   MON_HW for antenna sort / open
    //   MON_COMMS for the UART(2) byte counts
    // Do we need to output RTCM and / or NMEA on I2C? I don't think we do...

    // ubxMessageRatesBase is an array of ~12 uint8_ts
    // ubxMessage is an array of ~80 messages
    // We use firstRTCMRecord as an offset for the keys, but use x as the rate
    // Find first RTCM record in ubxMessage array
    int firstRTCMRecord = getMessageNumberByName("RTCM_1005");

    bool response = true;

    response &= _zed->newCfgValset(VAL_LAYER_ALL);

    // VALSET is limited to 64 per batch
    // Update RTCM message rates for all interfaces. This is 12 * 5 = 60 valsets.
    for (int x = 0; x < MAX_UBX_MSG_RTCM; x++)
    {
        if (messageSupported(firstRTCMRecord + x))
        {
            // Disable RTCM on I2C : UBLOX_CFG UART1 - 1 = I2C
            response &= _zed->addCfgValset(ubxMessages[firstRTCMRecord + x].msgConfigKey - 1, 0);

            response &= _zed->addCfgValset(ubxMessages[firstRTCMRecord + x].msgConfigKey,
                                           settings.ubxMessageRatesBase[x]); // UBLOX_CFG UART1
            response &= _zed->addCfgValset(ubxMessages[firstRTCMRecord + x].msgConfigKey + 1,
                                           settings.ubxMessageRatesBase[x]); // UBLOX_CFG UART1 + 1 = UART2
            response &= _zed->addCfgValset(ubxMessages[firstRTCMRecord + x].msgConfigKey + 2,
                                           settings.ubxMessageRatesBase[x]); // UBLOX_CFG UART1 + 2 = USB
            // Disable messages on SPI
            response &= _zed->addCfgValset(ubxMessages[firstRTCMRecord + x].msgConfigKey + 3,
                                           0); // UBLOX_CFG UART1 + 3 = SPI
        }
    }

    response &= _zed->sendCfgValset(); // Closing value

    return (response);
}

//----------------------------------------
// Configure RTCM Base messages
//----------------------------------------
bool GNSS_ZED::setMessagesRTCMRover()
{
    // RTCM is only available on ZED-F9P modules
    //
    // For the RTK EVK, the GNSS is interfaced via both I2C and UART1. Configuration and PVT/HPPOS messages
    // are configured over I2C. Any messages that need to be logged are output on UART1, and received by using
    // serialGNSS->. So in Rover mode, we want to disable any RTCM messages on I2C (and USB and UART2).

    // Find first RTCM record in ubxMessage array
    int firstRTCMRecord = getMessageNumberByName("RTCM_1005");

    bool response = true;

    response &= _zed->newCfgValset(VAL_LAYER_ALL);

    // VALSET is limited to 64 per batch
    // Update RTCM message rates for all interfaces. This is 12 * 5 = 60 valsets.
    for (int x = 0; x < MAX_UBX_MSG_RTCM; x++)
    {
        if (messageSupported(firstRTCMRecord + x))
        {
            // Disable RTCM on all interfaces but UART1
            response &= _zed->addCfgValset(ubxMessages[firstRTCMRecord + x].msgConfigKey - 1,
                                           0); // UBLOX_CFG UART1 - 1 = I2C
            response &= _zed->addCfgValset(ubxMessages[firstRTCMRecord + x].msgConfigKey,
                                           settings.ubxMessageRates[firstRTCMRecord + x]); // UBLOX_CFG UART1
            response &= _zed->addCfgValset(ubxMessages[firstRTCMRecord + x].msgConfigKey + 1,
                                           0); // UBLOX_CFG UART1 + 1 = UART2
            response &= _zed->addCfgValset(ubxMessages[firstRTCMRecord + x].msgConfigKey + 2,
                                           0); // UBLOX_CFG UART1 + 2 = USB
            response &= _zed->addCfgValset(ubxMessages[firstRTCMRecord + x].msgConfigKey + 3,
                                           0); // UBLOX_CFG UART1 + 3 = SPI
        }
    }

    response &= _zed->sendCfgValset(); // Closing

    return (response);
}

//----------------------------------------
// Enable/disable any extra messages according to the various extra arrays
//----------------------------------------
bool GNSS_ZED::setMessagesOther()
{
    return (true);
}

//----------------------------------------
// Set the minimum satellite signal level for navigation.
//----------------------------------------
bool GNSS_ZED::setMinCN0(uint8_t cnoValue)
{
    if (online.gnss)
    {
        if (commandSupported(UBLOX_CFG_NAVSPG_INFIL_MINCNO))
        {
            if (_zed->setVal8(UBLOX_CFG_NAVSPG_INFIL_MINCNO,
                              settings.minCN0) ==
                false) // Set minimum satellite signal level for navigation - default 6
                return (false);
        }
    }
    return true; // If command not supported, we still need to return true to allow gnssConfigure() to complete
}

//----------------------------------------
// Set the dynamic model to use for RTK
//----------------------------------------
bool GNSS_ZED::setModel(uint8_t modelNumber)
{
    if (online.gnss)
    {
        _zed->setVal8(UBLOX_CFG_NAVSPG_DYNMODEL, (dynModel)modelNumber, VAL_LAYER_ALL); // Set dynamic model
        return true;
    }
    return false;
}

//----------------------------------------
// Configure multipath mitigation
//----------------------------------------
bool GNSS_ZED::setMultipathMitigation(bool enableMultipathMitigation)
{
    // Does not exist on the ZED platform
    return true;
}

//----------------------------------------
// Given the number of seconds between desired solution reports, determine measurementRateMs setting
// We give preference to limiting a measurementRate to 30 or below due to reported problems with measRates above 30.
//----------------------------------------
bool GNSS_ZED::setRate(double secondsBetweenSolutions)
{
    // Calculate these locally and then attempt to apply them to ZED at completion
    uint16_t measRate = 0; // 25 < measRate <= 65535
    uint16_t navRate = 0;  // 1 <= navRate <= 127

    if (online.gnss == false)
        return (false);

    // In Base and NTP modes we force 1Hz (NTP: configureNtpMode()), and avoid overwriting the setting
    bool baseOverride = false;
    if (gnssInBaseSurveyInMode() || gnssInBaseFixedMode() || inNtpMode())
    {
        baseOverride = true;
        secondsBetweenSolutions = 1;
    }

    // If we have more than an hour between readings, increase mesaurementRate to near max of 65,535
    if (secondsBetweenSolutions > 3600.0)
    {
        measRate = 65000;
    }

    // If we have more than 30s, but less than 3600s between readings, use 30s measurement rate
    else if (secondsBetweenSolutions > 30.0)
    {
        measRate = 30000;
    }

    // User wants measurements less than 30s (most common), set measRate to match user request
    // This will make navRate = 1.
    else
    {
        measRate = secondsBetweenSolutions * 1000.0;
    }

    navRate = secondsBetweenSolutions * 1000.0 / measRate; // Set navRate to nearest int value
    measRate = secondsBetweenSolutions * 1000.0 / navRate; // Adjust measurement rate to match actual navRate

    // systemPrintf("measurementRate / navRate: %d / %d\r\n", measRate, navRate);

    // Read, then write only if the receiver differs. Base mode writes 1Hz to all layers (including flash), so a
    // rover can find the receiver still at 1Hz.
    uint16_t currentMeasRate = _zed->getVal16(UBLOX_CFG_RATE_MEAS);
    uint16_t currentNavRate = _zed->getVal16(UBLOX_CFG_RATE_NAV);
    if ((currentMeasRate == measRate) && (currentNavRate == navRate))
    {
        if (settings.debugGnssConfig)
            systemPrintf("setRate: receiver already at %d ms (nav rate %d)\r\n", measRate, navRate);
        if (baseOverride == false)
            settings.measurementRateMs = secondsBetweenSolutions * 1000;
        return (true);
    }
    if (baseOverride == false)
        systemPrintf("GNSS measurement rate was %d ms (nav rate %d), setting %d ms (nav rate %d)\r\n",
                     currentMeasRate, currentNavRate, measRate, navRate);

    bool response = true;
    response &= _zed->newCfgValset(VAL_LAYER_ALL);
    response &= _zed->addCfgValset(UBLOX_CFG_RATE_MEAS, measRate);
    response &= _zed->addCfgValset(UBLOX_CFG_RATE_NAV, navRate);

    int gsvRecordNumber = getMessageNumberByName("NMEA_GSV");

    // GSV is counted in solutions: keep it at or below 1Hz at the new rate
    if (settings.ubxMessageRates[gsvRecordNumber] > 0)
    {
        uint8_t gsvRate = gnssLimitGsvRate(settings.ubxMessageRates[gsvRecordNumber], (uint32_t)measRate * navRate);

        if (settings.debugGnss)
            systemPrintf("GSV output every %d solutions\r\n", gsvRate);

        response &= _zed->addCfgValset(ubxMessages[gsvRecordNumber].msgConfigKey, gsvRate); // Update rate on module
    }

    response &= _zed->sendCfgValset(); // Closing value - max 4 pairs

    // If we successfully set rates, only then record to settings
    if (response)
    {
        if (baseOverride == false)
            settings.measurementRateMs = secondsBetweenSolutions * 1000;
    }
    else
    {
        systemPrintln("Failed to set measurement and navigation rates");
        return (false);
    }

    return (true);
}

//----------------------------------------
// Enable/disable any output needed for tilt compensation
//----------------------------------------
bool GNSS_ZED::setTilt()
{
    if (variantHousingProperties->tiltPossible == false)
        return (true); // No tilt on this platform. Report success to clear request.

    if (present.imu_im19 == false)
        return (true); // No tilt on this platform. Report success to clear request.

    bool response = true;

    // Tilt is present
    if (settings.enableTiltCompensation == true)
    {
        // If enabled, configure GNSS to support the tilt sensor

        // gnss->setTilt() is called by gnssUpdate() from the loop
        // i.e. well after serialGNSS->begin is called
        // serialGNSS could be running

        // Tilt sensor requires 5Hz at a minimum
        if (settings.measurementRateMs > 200)
        {
            systemPrintln("Increasing GNSS measurement rate to 5Hz for tilt support");
            settings.measurementRateMs = 200;
            gnssConfigure(GNSS_CONFIG_FIX_RATE);
        }

        // On the ZED-X20P Tilt Flex module, UART 1 of the GNSS is connected to the IMU UART 1
        // We need to enforce 115200 baud on UART1
        response &= setBaudRateData(115200);

        if (response == false && settings.debugGnssConfig)
            systemPrintln("setTilt: setBaudRateData failed.");
        else
        {
            if (settings.debugGnssConfig)
                systemPrintln("Setting GNSS UART1 to 115200 baud for Tilt");
            serialGNSS->end(); // End serialGNSS so we can change the baud rate
            serialGNSS->begin(115200, SERIAL_8N1, pin_GnssUart_RX, pin_GnssUart_TX);
            settings.dataPortBaud = 115200; // Update settings to match
        }

        // Enable of GGA, RMC, GST for tilt sensor is done in setMessagesNMEA()
        // Do we need to call gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_NMEA); ? TODO

        recordSystemSettings(); // Save modified settings
    }

    return response;
}

//----------------------------------------
bool GNSS_ZED::standby()
{
    return true; // TODO - this would be a perfect place for Save-On-Shutdown
}

//----------------------------------------
// Callback to save the high precision data
// Inputs:
//   ubxDataStruct: Address of an UBX_NAV_HPPOSLLH_data_t structure
//                  containing the high precision position data
//----------------------------------------
void storeHPdata(UBX_NAV_HPPOSLLH_data_t *ubxDataStruct)
{
    GNSS_ZED *zed = (GNSS_ZED *)gnss;

    zed->storeHPdataRadio(ubxDataStruct);
}

//----------------------------------------
// Callback to save the high precision data
//----------------------------------------
void GNSS_ZED::storeHPdataRadio(UBX_NAV_HPPOSLLH_data_t *ubxDataStruct)
{
    double latitude;
    double longitude;

    latitude = ((double)ubxDataStruct->lat) / 10000000.0;
    latitude += ((double)ubxDataStruct->latHp) / 1000000000.0;
    longitude = ((double)ubxDataStruct->lon) / 10000000.0;
    longitude += ((double)ubxDataStruct->lonHp) / 1000000000.0;

    const float hAcc = ubxDataStruct->hAcc * 0.0001f; // 0.1 mm to meters
    portENTER_CRITICAL(&accuracyMux);
    hpTow = ubxDataStruct->iTOW;
    _horizontalAccuracy = hAcc;
    portEXIT_CRITICAL(&accuracyMux);
    _latitude = latitude;
    _longitude = longitude;
}

//----------------------------------------
// Callback to save aStatus
//----------------------------------------
void storeMONHWdata(UBX_MON_HW_data_t *ubxDataStruct)
{
    GNSS_ZED *zed = (GNSS_ZED *)gnss;

    zed->aStatus = ubxDataStruct->aStatus;
}

//----------------------------------------
// Callback to save the PVT data
// Inputs:
//   ubxDataStruct: Address of an UBX_NAV_PVT_data_t structure
//                  containing the time, date and satellite data
//----------------------------------------
void storePVTdata(UBX_NAV_PVT_data_t *ubxDataStruct)
{
    GNSS_ZED *zed = (GNSS_ZED *)gnss;

    zed->storePVTdataRadio(ubxDataStruct);
}

//----------------------------------------
// Callback to save the PVT data
//----------------------------------------
void GNSS_ZED::storePVTdataRadio(UBX_NAV_PVT_data_t *ubxDataStruct)
{
    _altitude = (double)ubxDataStruct->height / 1000.0; // Height above ellipsoid in mm
    _geoidalSeparation = (double)(ubxDataStruct->height - ubxDataStruct->hMSL) / 1000.0;

    _day = ubxDataStruct->day;
    _month = ubxDataStruct->month;
    _year = ubxDataStruct->year;

    _hour = ubxDataStruct->hour;
    _minute = ubxDataStruct->min;
    _second = ubxDataStruct->sec;
    _nanosecond = ubxDataStruct->nano;
    _millisecond = ceil((ubxDataStruct->iTOW % 1000) / 10.0); // Limit to first two digits

    _satellitesInView = ubxDataStruct->numSV;
    _fixType = ubxDataStruct->fixType; // 0 = no fix, 1 = dead reckoning only, 2 = 2D-fix, 3 = 3D-fix, 4 = GNSS +
                                       // dead reckoning combined, 5 = time only fix
    _carrierSolution = ubxDataStruct->flags.bits.carrSoln;

    _validDate = ubxDataStruct->valid.bits.validDate;
    _validTime = ubxDataStruct->valid.bits.validTime;
    _confirmedDate = ubxDataStruct->flags2.bits.confirmedDate;
    _confirmedTime = ubxDataStruct->flags2.bits.confirmedTime;
    _fullyResolved = ubxDataStruct->valid.bits.fullyResolved;
    _tAcc = ubxDataStruct->tAcc; // Nanoseconds

    _pvtArrivalMillis = millis();
    _pvtUpdated = true;
}

//----------------------------------------
// Callback to parse UBX-MON-COMMS data - for UART2 Radio Ext monitoring
// Inputs:
//   ubxDataStruct: Address of an UBX_MON_COMMS_data_t structure
//                  containing the communications port data
//----------------------------------------
void storeMONCOMMSdata(UBX_MON_COMMS_data_t *ubxDataStruct)
{
    GNSS_ZED *zed = (GNSS_ZED *)gnss;

    zed->storeMONCOMMSdataRadio(ubxDataStruct);
}

//----------------------------------------
// Callback to parse the UBX-MON-COMMS data
//----------------------------------------
void GNSS_ZED::storeMONCOMMSdataRadio(UBX_MON_COMMS_data_t *ubxDataStruct)
{
    static uint32_t previousRxBytes;
    static bool firstTime = true;

    for (uint8_t port = 0; port < ubxDataStruct->header.nPorts; port++) // For each port
    {
        // In the GNSS v3 library: COM_PORT_ID_UART2 is 0x0201
        // I added a note: "UBX-18010802 - R15 also documents 0x0101 and 0x0200 - both are "Reserved""
        // On earlier ZED-F9P devices, the UART2 portId was 0x0201
        // But on ZED-X20P (2.02) it is 0x0200
        // Check for the appropriate ID based on variant

        uint16_t portId = COM_PORT_ID_UART2; // For the EVK
        if (present.gnss_zedx20p)
            portId = 0x200; // For the Facet FP

        if (ubxDataStruct->port[port].portId == portId) // If this is the port we are looking for
        {
            uint32_t rxBytes = ubxDataStruct->port[port].rxBytes;

            if (settings.debugCorrections && !inMainMenu)
                systemPrintf("Radio Ext (UART2) rxBytes is %d\r\n", rxBytes);

            if (firstTime) // Avoid a false positive from historic rxBytes
            {
                previousRxBytes = rxBytes;
                firstTime = false;
            }

            if (rxBytes > previousRxBytes)
            {
                previousRxBytes = rxBytes;
                _radioExtBytesReceived_millis = millis();
            }
            break;
        }
    }
}

//----------------------------------------
// The library keeps the first TIM-TP received after the last checkCallbacks() as the callback copy, and holds it
// until the callback runs. Messages read while the main loop is busy (boot, VALSET waits during configuration) only
// update the library's own copy. So the callback can be handed a TIM-TP that is seconds old, and tpISR() would set
// the clock to it. Compare it with the latest TIM-TP the library has read.
bool GNSS_ZED::timTpIsLatest(const UBX_TIM_TP_data_t *ubxDataStruct)
{
    if ((_zed == nullptr) || (_zed->packetUBXTIMTP == nullptr))
        return false;
    return ((ubxDataStruct->towMS == _zed->packetUBXTIMTP->data.towMS) &&
            (ubxDataStruct->week == _zed->packetUBXTIMTP->data.week));
}

//----------------------------------------
void storeTIMTPdata(UBX_TIM_TP_data_t *ubxDataStruct)
{
    GNSS_ZED *zed = (GNSS_ZED *)gnss;

    // An old TIM-TP would set the clock to an earlier second at the next time pulse: wait for a current one
    if (zed->timTpIsLatest(ubxDataStruct) == false)
        return;

    uint32_t tow = ubxDataStruct->week - SFE_UBLOX_JAN_1ST_2020_WEEK; // Calculate the number of weeks since Jan 1st
                                                                      // 2020
    tow *= SFE_UBLOX_SECS_PER_WEEK;                                   // Convert weeks to seconds
    tow += SFE_UBLOX_EPOCH_WEEK_2086;                                 // Add the TOW for Jan 1st 2020
    tow += ubxDataStruct->towMS / 1000;                               // Add the TOW for the next TP

    uint32_t us = ubxDataStruct->towMS % 1000; // Extract the milliseconds
    us *= 1000;                                // Convert to microseconds

    double subMS = ubxDataStruct->towSubMS; // Get towSubMS (ms * 2^-32)
    subMS *= pow(2.0, -32.0);               // Convert to milliseconds
    subMS *= 1000;                          // Convert to microseconds

    us += (uint32_t)subMS; // Add subMS

    timTpEpoch = tow;
    timTpMicros = us;
    timTpArrivalMillis = millis();
    timTpUpdated = true;
}

// Antenna Short / Open detection
bool GNSS_ZED::supportsAntennaShortOpen()
{
    return present.antennaShortOpen;
}

//----------------------------------------
// Slightly modified method for restarting survey-in from:
// https://portal.u-blox.com/s/question/0D52p00009IsVoMCAV/restarting-surveyin-on-an-f9p
//----------------------------------------
bool GNSS_ZED::surveyInReset()
{
    bool response = true;

    if (online.gnss == false)
        return (false);

    // Disable survey-in mode
    response &= _zed->setVal8(UBLOX_CFG_TMODE_MODE, 0, VAL_LAYER_ALL);
    delay(1000);

    // Enable Survey in with bogus values
    response &= _zed->newCfgValset(VAL_LAYER_ALL);
    response &= _zed->addCfgValset(UBLOX_CFG_TMODE_MODE, 1);                    // Survey-in enable
    response &= _zed->addCfgValset(UBLOX_CFG_TMODE_SVIN_ACC_LIMIT, 40 * 10000); // 40.0m
    response &= _zed->addCfgValset(UBLOX_CFG_TMODE_SVIN_MIN_DUR, 1000);         // 1000s
    response &= _zed->sendCfgValset();
    delay(1000);

    // Disable survey-in mode
    response &= _zed->setVal8(UBLOX_CFG_TMODE_MODE, 0, VAL_LAYER_ALL);

    if (response == false)
        return (response);

    // Wait until active and valid becomes false
    long maxTime = 5000;
    long startTime = millis();
    while (_zed->getSurveyInActive(100) || _zed->getSurveyInValid(100))
    {
        delay(100);
        if ((millis() - startTime) > maxTime)
            return (false); // Reset of survey failed
    }

    return (true);
}

//----------------------------------------
// Start the survey-in operation
//----------------------------------------
bool GNSS_ZED::surveyInStart()
{
    if (online.gnss == false)
        return (false);

    // We may have been in a previous survey-in. We want to restart a survey-in regardless.
    // If we are already in the appropriate base mode, no changes needed
    // if (gnssInBaseSurveyInMode())
    //     return (true); // No changes needed

    _zed->setVal8(UBLOX_CFG_TMODE_MODE, 0, VAL_LAYER_ALL); // Disable survey-in mode
    delay(100);

    bool needSurveyReset = false;
    if (_zed->getSurveyInActive(100))
        needSurveyReset = true;
    if (_zed->getSurveyInValid(100))
        needSurveyReset = true;

    if (needSurveyReset)
    {
        systemPrintln("Resetting survey");

        if (surveyInReset() == false)
        {
            systemPrintln("Survey reset failed - attempt 1/3");
            if (surveyInReset() == false)
            {
                systemPrintln("Survey reset failed - attempt 2/3");
                if (surveyInReset() == false)
                {
                    systemPrintln("Survey reset failed - attempt 3/3");
                }
            }
        }
    }

    bool response = true;
    response &= _zed->setVal8(UBLOX_CFG_TMODE_MODE, 1, VAL_LAYER_ALL); // Survey-in enable
    response &=
        _zed->setVal32(UBLOX_CFG_TMODE_SVIN_ACC_LIMIT, settings.observationPositionAccuracy * 10000, VAL_LAYER_ALL);
    response &= _zed->setVal32(UBLOX_CFG_TMODE_SVIN_MIN_DUR, settings.observationSeconds, VAL_LAYER_ALL);

    if (response == false)
    {
        systemPrintln("Survey start failed");
        return (false);
    }

    systemPrintf("Survey started. This will run until %d seconds have passed and less than %0.03f meter accuracy is "
                 "achieved.\r\n",
                 settings.observationSeconds, settings.observationPositionAccuracy);

    // Wait until active becomes true
    long maxTime = 5000;
    long startTime = millis();
    while (_zed->getSurveyInActive(100) == false)
    {
        delay(100);
        if ((millis() - startTime) > maxTime)
            return (false); // Reset of survey failed
    }

    // The ZED-F9P starts a Survey-in in Rover mode to allow the location fix to settle.
    // Once settle is complete, the survey starts.
    // Here we change the fix rate and enable RTCM messages for base mode.
    // Essentially completing the Base configuration.
    gnssConfigure(GNSS_CONFIG_FIX_RATE);
    gnssConfigure(GNSS_CONFIG_MESSAGE_RATE_RTCM_BASE);

    return (true);
}

// Given a library based constellation ID, return the index in the ubxConstellations struct, or -1 if not found
int GNSS_ZED::ubxConstellationIDToIndex(int id)
{
    for (int x = 0; x < MAX_UBX_CONSTELLATIONS; x++)
    {
        if (ubxConstellations[x].gnssID == id)
            return x;
    }

    return -1; // Should never be reached...!
}

//----------------------------------------
void GNSS_ZED::unlock(void)
{
    iAmLocked = false;
}

//----------------------------------------
// Poll routine to update the GNSS state
//----------------------------------------
void GNSS_ZED::update()
{
    if (online.gnss)
    {
        _zed->checkUblox();     // Regularly poll to get latest data and any RTCM
        _zed->checkCallbacks(); // Process any callbacks: ie, eventTriggerReceived
    }
}

//----------------------------------------
void GNSS_ZED::updateCorrectionsSource(uint8_t source)
{
    if (!online.gnss)
        return;

    if (zedCorrectionsSource == source)
        return;

    // This is important. Retry if needed
    int retries = 0;
    while ((!_zed->setVal8(UBLOX_CFG_SPARTN_USE_SOURCE, source, VAL_LAYER_ALL)) && (retries < 3))
        retries++;
    if (retries < 3)
    {
        zedCorrectionsSource = source;
        if (settings.debugCorrections && !inMainMenu)
            systemPrintf("ZED UBLOX_CFG_SPARTN_USE_SOURCE changed to %d\r\n", source);
    }
    else
        systemPrintf("updateZEDCorrectionsSource(%d) failed!\r\n", source);

    //_zed->softwareResetGNSSOnly(); // Restart the GNSS? Not sure if this helps...
}

//----------------------------------------
// Check if given baud rate is allowed
//----------------------------------------
const uint32_t zedAllowedRates[] = {4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600};
const int zedAllowedRatesCount = sizeof(zedAllowedRates) / sizeof(zedAllowedRates[0]);

bool GNSS_ZED::baudIsAllowed(uint32_t baudRate)
{
    for (int x = 0; x < zedAllowedRatesCount; x++)
        if (zedAllowedRates[x] == baudRate)
            return (true);
    return (false);
}

uint32_t GNSS_ZED::baudGetMinimum()
{
    return (zedAllowedRates[0]);
}

uint32_t GNSS_ZED::baudGetMaximum()
{
    return (zedAllowedRates[zedAllowedRatesCount - 1]);
}

// ZED-F9x call back
void eventTriggerReceived(UBX_TIM_TM2_data_t *ubxDataStruct)
{
    // It is the rising edge of the sound event (TRIG) which is important
    // The falling edge is less useful, as it will be "debounced" by the loop code
    if (ubxDataStruct->flags.bits.newRisingEdge) // 1 if a new rising edge was detected
    {
        systemPrintln("Rising Edge Event");

        triggerCount = ubxDataStruct->count;
        triggerTowMsR = ubxDataStruct->towMsR; // Time Of Week of rising edge (ms)
        triggerTowSubMsR =
            ubxDataStruct->towSubMsR;          // Millisecond fraction of Time Of Week of rising edge in nanoseconds
        triggerAccEst = ubxDataStruct->accEst; // Nanosecond accuracy estimate

        newEventToRecord = true;
    }
}

// Given a constellation in ubxConstellations, return true if this constellation is supported on this platform and
// firmware version
bool constellationSupported(int constellationNumber)
{
    bool constellationSupported = false;

    if (present.gnss_zedf9p)
        if (gnssFirmwareVersionInt >= ubxConstellations[constellationNumber].f9pFirmwareVersionSupported)
            constellationSupported = true;

    if (present.gnss_zedx20p)
        if (gnssFirmwareVersionInt >= ubxConstellations[constellationNumber].x20pFirmwareVersionSupported)
            constellationSupported = true;

    return (constellationSupported);
}

// Return true if this constellation is supported by every ZED-F9P and ZED-X20P firmware version.
// generate_settings_defaults_js.py uses the same rule to give these a static Web Config default.
bool constellationAlwaysSupported(int constellationNumber)
{
    return ((ubxConstellations[constellationNumber].f9pFirmwareVersionSupported == 0) &&
            (ubxConstellations[constellationNumber].x20pFirmwareVersionSupported == 0));
}

// Return the index of the first RTCM record (RTCM_1005) in the ubxMessages array.
// Does not depend on the gnss instance or present flags, so it is safe to use while
// settings are loaded or recorded before the receiver type is known.
int zedFirstRtcmRecord()
{
    for (int x = 0; x < MAX_UBX_MSG; x++)
    {
        if (strcmp(ubxMessages[x].msgTextName, "RTCM_1005") == 0)
            return (x);
    }
    return (0);
}

// Given a spot in the ubxMsg array, return true if this message is supported on this platform and firmware version
bool messageSupported(int messageNumber)
{
    bool messageSupported = false;

    if (present.gnss_zedf9p)
        if (gnssFirmwareVersionInt >= ubxMessages[messageNumber].f9pFirmwareVersionSupported)
            messageSupported = true;

    if (present.gnss_zedx20p)
    {
        if (gnssFirmwareVersionInt >= ubxMessages[messageNumber].x20pFirmwareVersionSupported)
        {
            messageSupported = true;
            // If the message is supported, check if it is no longer supported
            // We use 0 to indicate "all versions", so we need to be careful when we use >=
            if ((ubxMessages[messageNumber].x20pFirmwareVersionNotSupported > 0) &&
                (gnssFirmwareVersionInt >= ubxMessages[messageNumber].x20pFirmwareVersionNotSupported))
                messageSupported = false;
        }
    }

    return (messageSupported);
}

// Given a command key, return true if that key is supported on this platform and fimrware version
bool commandSupported(const uint32_t key)
{
    bool commandSupported = false;

    // Locate this key in the known key array
    int commandNumber = 0;
    for (; commandNumber < MAX_UBX_CMD; commandNumber++)
    {
        if (ubxCommands[commandNumber].cmdKey == key)
            break;
    }
    if (commandNumber == MAX_UBX_CMD)
    {
        systemPrintf("commandSupported: Unknown command key 0x%02X\r\n", key);
        commandSupported = false;
    }
    else
    {
        if (present.gnss_zedf9p)
            if (gnssFirmwareVersionInt >= ubxCommands[commandNumber].f9pFirmwareVersionSupported)
                commandSupported = true;

        if (present.gnss_zedx20p)
            if (gnssFirmwareVersionInt >= ubxCommands[commandNumber].x20pFirmwareVersionSupported)
                commandSupported = true;
    }
    return (commandSupported);
}

// Helper method to convert GNSS time and date into Unix Epoch
void convertGnssTimeToEpoch(uint32_t *epochSecs, uint32_t *epochMicros)
{
    uint32_t t = SFE_UBLOX_DAYS_FROM_1970_TO_2020;                    // Jan 1st 2020 as days from Jan 1st 1970
    t += (uint32_t)SFE_UBLOX_DAYS_SINCE_2020[gnss->getYear() - 2020]; // Add on the number of days since 2020
    t += (uint32_t)SFE_UBLOX_DAYS_SINCE_MONTH[gnss->getYear() % 4 == 0 ? 0 : 1]
                                             [gnss->getMonth() - 1]; // Add on the number of days since Jan 1st
    t += (uint32_t)gnss->getDay() - 1; // Add on the number of days since the 1st of the month
    t *= 24;                           // Convert to hours
    t += (uint32_t)gnss->getHour();    // Add on the hour
    t *= 60;                           // Convert to minutes
    t += (uint32_t)gnss->getMinute();  // Add on the minute
    t *= 60;                           // Convert to seconds
    t += (uint32_t)gnss->getSecond();  // Add on the second

    int32_t us = gnss->getNanosecond() / 1000; // Convert nanos to micros
    uint32_t micro;
    // Adjust t if nano is negative
    if (us < 0)
    {
        micro = (uint32_t)(us + 1000000); // Make nano +ve
        t--;                              // Decrement t by 1 second
    }
    else
    {
        micro = us;
    }

    *epochSecs = t;
    *epochMicros = micro;
}

// Set all GNSS message report rates to one value
// Useful for turning on or off all messages for resetting and testing
// We pass in the message array by reference so that we can modify a temp struct
// like a dummy struct for USB message changes (all on/off) for testing
void setGNSSMessageRates(uint8_t *localMessageRate, uint8_t msgRate)
{
    for (int x = 0; x < MAX_UBX_MSG; x++)
        localMessageRate[x] = msgRate;
}

// Prompt the user to enter the message rate for a given message ID
// Assign the given value to the message
void inputMessageRate(uint8_t &localMessageRate, uint8_t messageNumber)
{
    systemPrintf("Enter %s message rate (0 to disable): ", ubxMessages[messageNumber].msgTextName);
    int rate = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

    if (rate == INPUT_RESPONSE_GETNUMBER_TIMEOUT || rate == INPUT_RESPONSE_GETNUMBER_EXIT)
        return;

    while (rate < 0 || rate > 250) // 8 bit limit. Avoid 254!
    {
        systemPrintln("Error: Message rate out of range");
        systemPrintf("Enter %s message rate (0 to disable): ", ubxMessages[messageNumber].msgTextName);
        rate = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (rate == INPUT_RESPONSE_GETNUMBER_TIMEOUT || rate == INPUT_RESPONSE_GETNUMBER_EXIT)
            return; // Give up
    }

    localMessageRate = rate;
}

//----------------------------------------
// List available settings, their type in CSV, and value
//----------------------------------------
bool zedCommandList(RTK_Settings_Types type, int settingsIndex, bool inCommands, int qualifier, char *settingName,
                    size_t settingNameSize, char *settingValue)
{
    switch (type)
    {
    default:
        return false;

    case tUbxConst: {
        // Record constellation settings
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            if (!commandSettingChanged(&settings.ubxConstellationsEnabled[x],
                                       sizeof(settings.ubxConstellationsEnabled[x])))
                continue;

            snprintf(settingName, settingNameSize, "%s%s", rtkSettingsEntries[settingsIndex].name,
                     ubxConstellations[x].textName);

            getSettingValue(inCommands, settingName, settingValue);
            commandSendExecuteListResponse(settingName, "tUbxConst", settingValue);
        }
    }
    break;
    case tUbxMsgRt: {
        // Record message settings
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            if (!commandSettingChanged(&settings.ubxMessageRates[x], sizeof(settings.ubxMessageRates[x])))
                continue;

            snprintf(settingName, settingNameSize, "%s%s", rtkSettingsEntries[settingsIndex].name,
                     ubxMessages[x].msgTextName);

            getSettingValue(inCommands, settingName, settingValue);
            commandSendExecuteListResponse(settingName, "tUbxMsgRt", settingValue);
        }
    }
    break;
    case tUbMsgRtb: {
        // Record message settings
        int firstRTCMRecord = zedFirstRtcmRecord();

        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            if (!commandSettingChanged(&settings.ubxMessageRatesBase[x], sizeof(settings.ubxMessageRatesBase[x])))
                continue;

            snprintf(settingName, settingNameSize, "%s%s", rtkSettingsEntries[settingsIndex].name,
                     ubxMessages[firstRTCMRecord + x].msgTextName);

            getSettingValue(inCommands, settingName, settingValue);
            commandSendExecuteListResponse(settingName, "tUbMsgRtb", settingValue);
        }
    }
    break;
    }
    return true;
}

//----------------------------------------
// Add types to a JSON array
//----------------------------------------
void zedCommandTypeJson(JsonArray &command_types)
{
    JsonObject command_types_tUbxConst = command_types.add<JsonObject>();
    command_types_tUbxConst["name"] = "tUbxConst";
    command_types_tUbxConst["description"] = "ZED GNSS constellations";
    command_types_tUbxConst["instruction"] = "Enable / disable each GNSS constellation";
    command_types_tUbxConst["prefix"] = "constellation_";
    JsonArray command_types_tUbxConst_keys = command_types_tUbxConst["keys"].to<JsonArray>();
    for (int x = 0; x < MAX_UBX_CONSTELLATIONS; x++)
    {
        // Only add constellations which are supported on this platform and firmware version
        if (constellationSupported(x) == true)
            command_types_tUbxConst_keys.add(ubxConstellations[x].textName);
    }

    JsonArray command_types_tUbxConst_values = command_types_tUbxConst["values"].to<JsonArray>();
    command_types_tUbxConst_values.add("0");
    command_types_tUbxConst_values.add("1");

    JsonObject command_types_tUbxMsgRt = command_types.add<JsonObject>();
    command_types_tUbxMsgRt["name"] = "tUbxMsgRt";
    command_types_tUbxMsgRt["description"] = "ZED message rates - Rover";
    command_types_tUbxMsgRt["instruction"] = "Set the message interval in navigation cycles for Rover (0 = Off)";
    command_types_tUbxMsgRt["prefix"] = "ubxMessageRate_";
    JsonArray command_types_tUbxMsgRt_keys = command_types_tUbxMsgRt["keys"].to<JsonArray>();
    for (int x = 0; x < MAX_UBX_MSG; x++)
        command_types_tUbxMsgRt_keys.add(ubxMessages[x].msgTextName);
    command_types_tUbxMsgRt["type"] = "int";
    command_types_tUbxMsgRt["value min"] = 0;
    command_types_tUbxMsgRt["value max"] = 250; // Avoid 254!

    JsonObject command_types_tUbMsgRtb = command_types.add<JsonObject>();
    command_types_tUbMsgRtb["name"] = "tUbMsgRtb";
    command_types_tUbMsgRtb["description"] = "ZED message rates - Base";
    command_types_tUbMsgRtb["instruction"] = "Set the message interval in navigation cycles for Base (0 = Off)";
    command_types_tUbMsgRtb["prefix"] = "ubxMessageRateBase_";
    JsonArray command_types_tUbMsgRtb_keys = command_types_tUbMsgRtb["keys"].to<JsonArray>();
    GNSS_ZED zed;
    int firstRTCMRecord = zed.getMessageNumberByNameSkipChecks("RTCM_1005");
    for (int x = 0; x < MAX_UBX_MSG_RTCM; x++)
        command_types_tUbMsgRtb_keys.add(ubxMessages[firstRTCMRecord + x].msgTextName);
    command_types_tUbMsgRtb["type"] = "int";
    command_types_tUbMsgRtb["value min"] = 0;
    command_types_tUbMsgRtb["value max"] = 250; // Avoid 254!
}

//----------------------------------------
// Called by gnssCreateString to build settings file string
//----------------------------------------
bool zedCreateString(RTK_Settings_Types type, int settingsIndex, char *newSettings)
{
    switch (type)
    {
    default:
        return false;

    case tUbxConst: {
        // Record constellation settings
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            // Constellations supported by every ZED firmware default to enabled, and the browser
            // knows that default (settingsDefaults.js), so omit them when they are enabled.
            // Version-gated constellations are always sent: the browser only shows their
            // checkbox when it receives them.
            if (constellationAlwaysSupported(x) && settings.ubxConstellationsEnabled[x])
                continue;

            // Only report constellations which are supported on this platform and firmware version
            if (constellationSupported(x) == true)
            {
                char tempString[50];
                snprintf(tempString, sizeof(tempString), "%s%s,%s,", rtkSettingsEntries[settingsIndex].name,
                         ubxConstellations[x].textName, settings.ubxConstellationsEnabled[x] ? "true" : "false");
                stringRecord(newSettings, tempString);
            }
        }
    }
    break;
    case tUbxMsgRt: {
        // Record message settings
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            char tempString[50];
            snprintf(tempString, sizeof(tempString), "%s%s,%d,", rtkSettingsEntries[settingsIndex].name,
                     ubxMessages[x].msgTextName, settings.ubxMessageRates[x]);
            stringRecord(newSettings, tempString);
        }
    }
    break;
    case tUbMsgRtb: {
        // Locate the first record
        int firstRTCMRecord = zedFirstRtcmRecord();

        // Record message settings
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            char tempString[50];
            snprintf(tempString, sizeof(tempString), "%s%s,%d,", rtkSettingsEntries[settingsIndex].name,
                     ubxMessages[firstRTCMRecord + x].msgTextName, settings.ubxMessageRatesBase[x]);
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
bool zedGetSettingValue(RTK_Settings_Types type, const char *suffix, int settingsIndex, int qualifier,
                        char *settingValueStr)
{
    switch (type)
    {
    case tUbxConst: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == ubxConstellations[x].textName[0]) && (strcmp(suffix, ubxConstellations[x].textName) == 0))
            {
                writeToString(settingValueStr, settings.ubxConstellationsEnabled[x]);
                return true;
            }
        }
    }
    break;
    case tUbxMsgRt: {
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == ubxMessages[x].msgTextName[0]) && (strcmp(suffix, ubxMessages[x].msgTextName) == 0))
            {
                writeToString(settingValueStr, settings.ubxMessageRates[x]);
                return true;
            }
        }
    }
    break;
    case tUbMsgRtb: {
        int firstRTCMRecord = zedFirstRtcmRecord();

        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == ubxMessages[firstRTCMRecord + x].msgTextName[0]) &&
                (strcmp(suffix, ubxMessages[firstRTCMRecord + x].msgTextName) == 0))
            {
                writeToString(settingValueStr, settings.ubxMessageRatesBase[x]);
                return true;
            }
        }
    }
    break;
    }
    return false;
}

//----------------------------------------
// Called by gnssNewSettingValue to save a ZED specific setting
//----------------------------------------
bool zedNewSettingValue(struct Settings *tempSettings, RTK_Settings_Types type, const char *suffix, int qualifier,
                        double d)
{
    switch (type)
    {
    case tCmnCnst:
        // Settings are parsed before the receiver type and firmware version are known (Facet FP),
        // so accept every ZED constellation name. Support is checked when the setting is applied.
        for (int x = 0; x < MAX_UBX_CONSTELLATIONS; x++)
        {
            if ((suffix[0] == ubxConstellations[x].textName[0]) &&
                (strcmp(suffix, ubxConstellations[x].textName) == 0))
            {
                tempSettings->ubxConstellationsEnabled[x] = d;
                return true;
            }
        }
        break;
    case tUbxConst:
        // Covered by ttCmnCnst
        break;
    case tUbxMsgRt:
        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == ubxMessages[x].msgTextName[0]) && (strcmp(suffix, ubxMessages[x].msgTextName) == 0))
            {
                tempSettings->ubxMessageRates[x] = (uint8_t)d;
                return true;
            }
        }
        break;
    case tUbMsgRtb:
        int firstRTCMRecord = zedFirstRtcmRecord();

        for (int x = 0; x < qualifier; x++)
        {
            if ((suffix[0] == ubxMessages[firstRTCMRecord + x].msgTextName[0]) &&
                (strcmp(suffix, ubxMessages[firstRTCMRecord + x].msgTextName) == 0))
            {
                tempSettings->ubxMessageRatesBase[x] = (uint8_t)d;
                return true;
            }
        }
        break;
    }
    return false;
}

//----------------------------------------
// Called by gnssSettingsToFile to save ZED specific settings
//----------------------------------------
bool zedSettingsToFile(char *line, size_t lineSize, RTK_Settings_Types type, int settingsIndex)
{
    switch (type)
    {
    default:
        return false;

    case tUbxConst: {
        // Record all constellation settings. The settings file may be written before the receiver
        // firmware version is known, so filtering by support here would drop saved values.
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            // constellation_BeiDou=1
            snprintf(line, lineSize, "%s%s=%d\r\n", rtkSettingsEntries[settingsIndex].name,
                     ubxConstellations[x].textName, settings.ubxConstellationsEnabled[x]);
            nvmRecordStringToFile(line);
        }
    }
    break;
    case tUbxMsgRt: {
        // Record message settings
        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            // ubxMessageRate_UBX_NMEA_DTM=5
            snprintf(line, lineSize, "%s%s=%d\r\n", rtkSettingsEntries[settingsIndex].name, ubxMessages[x].msgTextName,
                     settings.ubxMessageRates[x]);
            nvmRecordStringToFile(line);
        }
    }
    break;
    case tUbMsgRtb: {
        // Record message settings

        int firstRTCMRecord = zedFirstRtcmRecord();

        for (int x = 0; x < rtkSettingsEntries[settingsIndex].qualifier; x++)
        {
            // ubxMessageRateBase_UBX_NMEA_DTM=5
            snprintf(line, lineSize, "%s%s=%d\r\n", rtkSettingsEntries[settingsIndex].name,
                     ubxMessages[firstRTCMRecord + x].msgTextName, settings.ubxMessageRatesBase[x]);
            nvmRecordStringToFile(line);
        }
    }
    break;
    }
    return true;
}

//----------------------------------------
// Return true if we detect this receiver type
bool x20pIsPresentOnFacetFP()
{
    // Locally instantiate the hardware and library so it will release on exit
    SFE_UBLOX_GNSS_SUPER zed;

    if (zed.begin(*i2c_0) == false) // .begin will retry 3 times
    {
        if (settings.debugGnss)
            systemPrintln("GNSS ZED-X20P not detected");

        return false;
    }

    // ZED-X20P HPG 2.02 does not report the MOD= module name
    // How do we disambiguate F9P and X20P?
    // The F9P does report the MOD module name. Maybe that's the best we can do?

    return true;
}

//----------------------------------------
// Called by gnssDetectReceiverType to create the GNSS_ZED class instance
//----------------------------------------
void x20pNewClass()
{
    gnss = (GNSS *)new GNSS_ZED();

    present.gnss_zedx20p = true;
    present.minCN0 = true;
}

//----------------------------------------
// Return true if we detect this receiver type
bool f9pIsPresentOnFacetFP()
{
    // Locally instantiate the hardware and library so it will release on exit
    SFE_UBLOX_GNSS_SUPER zed;

    if (zed.begin(*i2c_0) == false) // .begin will retry 3 times
    {
        if (settings.debugGnss)
            systemPrintln("GNSS ZED-F9P not detected");

        return false;
    }

    // Increase transactions to reduce transfer time
    zed.i2cTransactionSize = 128;

    // Check the module name
    // ZED-F9P does report the MOD= module name. So, test for F9P first...
    if (zed.getModuleInfo(1100)) // Try to get the module info
        if (strstr(zed.getModuleName(), "ZED-F9P") != nullptr)
            return true;

    return false;
}

//----------------------------------------
// Called by gnssDetectReceiverType to create the GNSS_ZED class instance
//----------------------------------------
void f9pNewClass()
{
    gnss = (GNSS *)new GNSS_ZED();

    present.gnss_zedf9p = true;
    present.minCN0 = true;
}

// The following functions are for the X20P firmware update process.
//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-

// ==================================================================
//  USER CONFIGURATION
// ==================================================================

// Baud rate used only during the firmware write (reference tool default: 115200).
// #define X20P_FIRMWARE_UPDATE_BAUD 115200u  // Works
#define X20P_FIRMWARE_UPDATE_BAUD 230400u // Works
// #define X20P_FIRMWARE_UPDATE_BAUD 460800u     // Not working
// #define X20P_FIRMWARE_UPDATE_BAUD 921600u

// ==================================================================
//  UBX PROTOCOL CONSTANTS
// ==================================================================

#define UBX_SYNC1 0xB5u
#define UBX_SYNC2 0x62u

// Message classes
#define UBX_CLASS_ACK 0x05u
#define UBX_CLASS_CFG 0x06u
#define UBX_CLASS_UPD 0x09u
#define UBX_CLASS_MON 0x0Au

// CFG message IDs
#define UBX_CFG_VALSET 0x8Au

// CFG-VALSET key IDs for UART1  (from ubxmsg.h in firmwareUpdateTool v26.05)
#define KEY_UART1CFG_DATABITS 0x20520003u
#define KEY_UART1CFG_PARITY 0x20520004u
#define KEY_UART1CFG_INPROT_UBX 0x10730001u
#define KEY_UART1CFG_OUTPROT_UBX 0x10740001u
#define KEY_UART1CFG_BAUDRATE 0x40520001u

// ACK message IDs
#define UBX_ACK_NAK 0x00u
#define UBX_ACK_ACK 0x01u

// MON message IDs
#define UBX_MON_VER 0x04u
#define UBX_MON_VER_SW_BYTES 30
#define UBX_MON_VER_HW_BYTES 10

// ==================================================================
//  TIMING (ms)
//  (from updateCore.h in firmwareUpdateTool v26.05)
// ==================================================================

#define TIMEOUT_POLL 1000UL
#define TIMEOUT_CHIP_ERASE 45000UL
#define TIMEOUT_WRITE 3000UL
#define TIMEOUT_VERIFY 12000UL
#define WRITE_RETRIES 3u

// ==================================================================
//  FLASH LAYOUT
// ==================================================================
//
// Flash address 0x00 : FIS (Flash Information Sector, 72 bytes)
// Flash address 0x48 : Firmware image starts here
//
// For Gen 200, FwBase = sizeof(DRV_SPI_MEM_FIS_t) = 72.
// The device uses these device-relative byte offsets (not the MCU
// memory-mapped FLASH_BASE = 0x00800000, which is only relevant for
// older generations).

#define FIS_SIZE 72u          // sizeof(DRV_SPI_MEM_FIS_t)
#define FW_BASE_ADDR FIS_SIZE // firmware starts at offset 72 in flash

#define PACKET_SIZE 2048u

// ==================================================================
//  STREAMING UPDATE STATE
//  Bytes arrive from WiFi in arbitrarily-sized chunks (see the network
//  read buffer in x20pStreamFirmware) and are accumulated here until a
//  full PACKET_SIZE page is available to flash. Allocated in
//  x20pFirmwareUpdateBegin(), freed in x20pFirmwareUpdateEnd().
// ==================================================================

static uint32_t x20pCurrentAddress = FW_BASE_ADDR; // Next flash address to write; advances as pages are flashed

// Write one byte to ser, updating the running Fletcher-8 checksum.
static inline void x20pWriteByte(HardwareSerial &s, uint8_t v, uint8_t &ca, uint8_t &cb)
{
    ca += v;
    cb += ca;
    s.write(v);
}

// Write a little-endian 32-bit word, updating checksum.
static inline void x20pWriteU32(HardwareSerial &s, uint32_t v, uint8_t &ca, uint8_t &cb)
{
    x20pWriteByte(s, (uint8_t)(v), ca, cb);
    x20pWriteByte(s, (uint8_t)(v >> 8), ca, cb);
    x20pWriteByte(s, (uint8_t)(v >> 16), ca, cb);
    x20pWriteByte(s, (uint8_t)(v >> 24), ca, cb);
}

// Block-read one byte with a millis()-based deadline.
// Returns the byte (0–255) or -1 on timeout.
int x20pReadByte(HardwareSerial &s, uint32_t deadline)
{
    while ((int32_t)(millis() - deadline) < 0)
    {
        if (s.available())
            return (uint8_t)s.read();
        yield();
    }
    return -1;
}

// ==================================================================
//  UBX FRAME TX  (based on UbxCreateMessage / GetUbxChecksumU1)
// ==================================================================

// Send a complete UBX frame.  The Fletcher-8 checksum covers
// [class, id, lenL, lenH, payload…] as per the UBX specification.
// payload may be nullptr when payloadLen == 0.
void x20pSend(HardwareSerial &ser, uint8_t cls, uint8_t id, const uint8_t *payload, uint16_t payloadLen)
{
    uint8_t ca = 0, cb = 0;
    ser.write(UBX_SYNC1);
    ser.write(UBX_SYNC2);
    x20pWriteByte(ser, cls, ca, cb);
    x20pWriteByte(ser, id, ca, cb);
    x20pWriteByte(ser, (uint8_t)(payloadLen), ca, cb);
    x20pWriteByte(ser, (uint8_t)(payloadLen >> 8), ca, cb);
    for (uint16_t i = 0; i < payloadLen; i++)
        x20pWriteByte(ser, payload[i], ca, cb);
    ser.write(ca);
    ser.write(cb);
}

// ==================================================================
//  UBX FRAME RX  (based on UbxSearchMsg / UbxCheckCrc)
// ==================================================================

// Receive and validate one UBX frame, blocking until deadline.
// Returns true on success; populates `out`.
// Only the first X20P_RX_PAYLOAD_MAX payload bytes are stored; the rest
// are consumed from the stream but discarded.
bool x20pReceive(HardwareSerial &ser, UbxMsg &out, uint32_t deadline)
{
    int b;

    // Sliding two-byte window - finds 0xB5 0x62 even in NMEA noise
    int prev = -1;
    while (true)
    {
        if ((b = x20pReadByte(ser, deadline)) < 0)
            return false;
        if (prev == UBX_SYNC1 && b == UBX_SYNC2)
            break;
        prev = b;
    }

    // Header: class(1) id(1) lenL(1) lenH(1)
    uint8_t ca = 0, cb = 0;
    uint8_t hdr[4];
    for (int i = 0; i < 4; i++)
    {
        if ((b = x20pReadByte(ser, deadline)) < 0)
            return false;
        hdr[i] = (uint8_t)b;
        ca += hdr[i];
        cb += ca;
    }
    out.cls = hdr[0];
    out.id = hdr[1];
    out.len = (uint16_t)hdr[2] | ((uint16_t)hdr[3] << 8);

    // Payload (consume all, store up to X20P_RX_PAYLOAD_MAX)
    for (uint16_t i = 0; i < out.len; i++)
    {
        if ((b = x20pReadByte(ser, deadline)) < 0)
            return false;
        if (i < X20P_RX_PAYLOAD_MAX)
            out.payload[i] = (uint8_t)b;
        ca += (uint8_t)b;
        cb += ca;
    }

    // CRC bytes
    int cka, ckb;
    if ((cka = x20pReadByte(ser, deadline)) < 0)
        return false;
    if ((ckb = x20pReadByte(ser, deadline)) < 0)
        return false;

    return (ca == (uint8_t)cka) && (cb == (uint8_t)ckb);
}

// Wait for a UBX message matching class/id (pass -1 to match any).
// Discards non-matching messages received before the timeout.
bool x20pWaitForMsg(HardwareSerial &ser, int wantCls, int wantId, UbxMsg &out, uint32_t timeoutMs)
{
    uint32_t deadline = millis() + timeoutMs;
    while ((int32_t)(millis() - deadline) < 0)
    {
        UbxMsg m;
        if (!x20pReceive(ser, m, deadline))
        {
            // x20pReceive returns false on either a true timeout or a CRC mismatch.
            // Only break on true timeout; on CRC mismatch retry within the window.
            if ((int32_t)(millis() - deadline) >= 0)
                break;
            continue;
        }
        if ((wantCls < 0 || m.cls == (uint8_t)wantCls) && (wantId < 0 || m.id == (uint8_t)wantId))
        {
            out = m;
            return true;
        }
        // Non-matching message - discard and keep waiting
    }
    return false;
}

// Send a message and wait for the standard UBX-ACK-ACK / UBX-ACK-NAK.
// Returns  1 = ACK,  0 = NAK,  -1 = timeout.
int x20pSendAndWaitAck(HardwareSerial &ser, uint8_t cls, uint8_t id, const uint8_t *payload, uint16_t payloadLen,
                       uint32_t timeoutMs)
{
    x20pSend(ser, cls, id, payload, payloadLen);
    uint32_t deadline = millis() + timeoutMs;
    while ((int32_t)(millis() - deadline) < 0)
    {
        UbxMsg m;
        if (!x20pReceive(ser, m, deadline))
            break;
        if (m.cls == UBX_CLASS_ACK && m.len == 2 && m.payload[0] == cls && m.payload[1] == id)
        {
            return (m.id == UBX_ACK_ACK) ? 1 : 0;
        }
    }
    return -1;
}

// Send a poll request and wait for the response with the same class/id.
bool x20pPollMsg(HardwareSerial &ser, uint8_t cls, uint8_t id, const uint8_t *payload, uint16_t payloadLen, UbxMsg &out,
                 uint32_t timeoutMs)
{
    x20pSend(ser, cls, id, payload, payloadLen);
    return x20pWaitForMsg(ser, cls, id, out, timeoutMs);
}

// Poll UBX-MON-VER and print the module's software/hardware version strings.
// Assumes ser is already communicating with the module at the correct baud rate
// (works both in normal application firmware and in the bootloader).
// Returns true if a version response was received and parsed.
bool x20pPrintVersion(const char * subsystem, const char * chip)
{
    UbxMsg monVer;
    if (x20pPollMsg(*serialGNSS, UBX_CLASS_MON, UBX_MON_VER, nullptr, 0, monVer, TIMEOUT_POLL) == false)
    {
        systemPrintln("Firmware version: no response from module.");
        return false;
    }

    if (monVer.len < (UBX_MON_VER_SW_BYTES + UBX_MON_VER_HW_BYTES))
    {
        systemPrintln("Firmware version: response too short to parse.");
        return false;
    }

    char swVersion[UBX_MON_VER_SW_BYTES + 1];
    char hwVersion[UBX_MON_VER_HW_BYTES + 1];
    memcpy(swVersion, monVer.payload, UBX_MON_VER_SW_BYTES);
    swVersion[UBX_MON_VER_SW_BYTES] = '\0';
    memcpy(hwVersion, monVer.payload + UBX_MON_VER_SW_BYTES, UBX_MON_VER_HW_BYTES);
    hwVersion[UBX_MON_VER_HW_BYTES] = '\0';

    systemPrintf("%s (%s) Firmware version: ", subsystem, chip);
    systemPrint(swVersion);
    systemPrint("  Hardware version: ");
    systemPrintln(hwVersion);

    return true;
}

// Verify assumptions
void zedVerifyTables()
{
    if (X20P_RX_PAYLOAD_MAX < (UBX_MON_VER_SW_BYTES + UBX_MON_VER_HW_BYTES))
    {
        systemPrintf("Increase X20P_RX_PAYLOAD_MAX from %d to >= %d\r\n", X20P_RX_PAYLOAD_MAX,
                     UBX_MON_VER_SW_BYTES + UBX_MON_VER_HW_BYTES);
        reportFatalError("Set X20P_RX_PAYLOAD_MAX >= (UBX_MON_VER_SW_BYTES + UBX_MON_VER_HW_BYTES)");
    }
}

#ifdef COMPILE_FIRMWARE_UPDATE
// ==================================================================
//  PUBLIC API
// ==================================================================

// Transmit one frame (does NOT flush).
void x20pSendDataFrame(HardwareSerial &ser, uint32_t address, const uint8_t *chunk, uint16_t chunkLen)
{
    uint16_t payloadLen = 4u + 4u + 4u + chunkLen;
    uint8_t ca = 0, cb = 0;
    ser.write(UBX_SYNC1);
    ser.write(UBX_SYNC2);
    x20pWriteByte(ser, UBX_CLASS_UPD, ca, cb);
    x20pWriteByte(ser, 0x2A, ca, cb); // Write data chunk
    x20pWriteByte(ser, (uint8_t)(payloadLen), ca, cb);
    x20pWriteByte(ser, (uint8_t)(payloadLen >> 8), ca, cb);
    x20pWriteU32(ser, (uint32_t)0, ca, cb); // Data version
    x20pWriteU32(ser, address, ca, cb);
    x20pWriteU32(ser, (uint32_t)chunkLen, ca, cb);
    for (uint16_t i = 0; i < chunkLen; i++)
        x20pWriteByte(ser, chunk[i], ca, cb);
    ser.write(ca);
    ser.write(cb);
}

/*
 * x20pWriteChunk()
 *
 * Send one frame and wait for the device's 5-byte ACK, retrying up to
 * WRITE_RETRIES times on timeout. Assumes the chip erase has already
 * completed (see x20pChipErase()) before the first call, so every
 * write gets the short TIMEOUT_WRITE deadline - no concurrent-erase
 * bookkeeping is needed here.
 */
bool x20pWriteChunk(HardwareSerial &ser, uint32_t address, const uint8_t *chunk, uint16_t chunkLen)
{
    if (chunkLen == 0 || chunkLen > PACKET_SIZE)
        return false;

    for (uint8_t retries = 0; retries <= WRITE_RETRIES; retries++)
    {
        x20pSendDataFrame(ser, address, chunk, chunkLen);
        ser.flush();
        uint32_t deadline = millis() + TIMEOUT_WRITE;

        while ((int32_t)(millis() - deadline) < 0)
        {
            UbxMsg m;
            if (!x20pReceive(ser, m, deadline))
            {
                if ((int32_t)(millis() - deadline) >= 0)
                    break;
                continue; // CRC noise - keep waiting
            }

            if (m.cls == UBX_CLASS_UPD && m.id == 0x2A) // Write data response
            {
                if (m.len != 5)
                {
                    if (settings.debugFirmwareUpdate)
                        systemPrintf("    [DBG] Data ACK wrong length: %d\r\n", m.len);
                    return false;
                }
                if (m.payload[4] != 1)
                {
                    uint32_t devAddr = (uint32_t)m.payload[0] | ((uint32_t)m.payload[1] << 8) |
                                       ((uint32_t)m.payload[2] << 16) | ((uint32_t)m.payload[3] << 24);
                    if (settings.debugFirmwareUpdate)
                        systemPrintf("    [DBG] Data NACK at 0x%08X\r\n", devAddr);
                    return false;
                }
                return true; // success
            }
            // Ignore ACK-ACK/NAK and any other frames while waiting for the data response
        }

        if (retries < WRITE_RETRIES)
        {
            if (settings.debugFirmwareUpdate)
                systemPrintf("    [DBG] write timeout, retry %d\r\n", retries + 1);
        }
    }

    if (settings.debugFirmwareUpdate)
        systemPrintln("    [DBG] write retries exhausted");
    return false;
}

/*
 * x20pUpdateFirmware()
 *
 * Feeds a chunk of firmware bytes (of any length, e.g. one WiFi read)
 * into the page-accumulation buffer, flushing a full PACKET_SIZE
 * (2048-byte) page to flash every time the buffer fills. Call this
 * repeatedly with successive chunks between x20pFirmwareUpdateBegin()
 * and x20pFirmwareUpdateEnd() - it does not know the total image size
 * up front, and does not erase, verify, or reboot; those live in
 * Begin()/End() since they only happen once per update.
 *
 * Parameters:
 *   ser      HardwareSerial wired to ZED-X20P UART1
 *   data     Pointer to this chunk's bytes
 *   numBytes Number of bytes in this chunk
 *
 * Returns true on success (or a no-op success if a prior chunk already failed).
 */
bool x20pUpdateFirmware(const uint8_t *data, uint32_t numBytes)
{
    if (!x20pWriteChunk(*serialGNSS, x20pCurrentAddress, data, numBytes))
    {
        systemPrintf("ERROR: X20P write failed at address 0x%08X\r\n", x20pCurrentAddress);
        return false;
    }
    x20pCurrentAddress += numBytes;
    return true;
}

/*
 * x20pEnterBootloaderMode()
 *
 * Hardware-resets the GNSS, autobauds to find its current comms rate,
 * tells the ROM to start the flash-loader (LDR) task, then switches
 * UART1 to X20P_FIRMWARE_UPDATE_BAUD for faster transfers.
 *
 * Called twice per update: once to reach a loader task for the chip
 * erase, and again afterward - with flash now blank - to force a
 * genuine ROM LDR bootloader boot, which is the only state that
 * accepts write-data commands (see x20pFirmwareUpdateBegin()).
 *
 * Returns true on success.
 */
bool x20pEnterBootloaderMode()
{
    gpioExpanderGnssReset();
    delay(25);
    gpioExpanderGnssBoot();
    delay(250);

    bool foundBaud = false;

    // Candidates sorted in generally most common order.
    const uint32_t baudCandidates[] = {115200, 38400, 9600, 230400, 57600, 460800, 921600};

    for (uint8_t i = 0; i < (sizeof(baudCandidates) / sizeof(baudCandidates[0])); i++)
    {
        if (settings.debugFirmwareUpdate && otaDebugVerbose)
            systemPrintf("Checking communication at %d...\r\n", baudCandidates[i]);

        serialGNSS->updateBaudRate(baudCandidates[i]);

        // The module boots straight into its application firmware and streams NMEA
        // continuously (confirmed via raw-byte capture - it is never silent). A single
        // poll attempt can land mid-sentence and burn its whole TIMEOUT_POLL budget just
        // scanning past NMEA text before ever reaching the real UBX reply, so retry a few
        // times with a fresh drain each time rather than giving up on baud after one try.
        bool gotResponse = false;
        for (uint8_t attempt = 0; attempt < 3 && !gotResponse; attempt++)
        {
            delay(10);
            while (serialGNSS->available())
                serialGNSS->read();

            // Training sequence - helps the module's autobaud lock on
            serialGNSS->write(0x55);
            serialGNSS->write(0x55);
            delay(10);

            // Confirm UBX communication with a MON-VER poll
            UbxMsg monVer;
            gotResponse = x20pPollMsg(*serialGNSS, UBX_CLASS_MON, UBX_MON_VER, nullptr, 0, monVer, TIMEOUT_POLL);
        }

        if (gotResponse)
        {
            if (settings.debugFirmwareUpdate)
                systemPrintf("X20P communication at %d baud.\r\n", baudCandidates[i]);
            foundBaud = true;
            break;
        }
        if (settings.debugFirmwareUpdate && otaDebugVerbose)
            systemPrintf("  No response at %d baud.\r\n", baudCandidates[i]);
    }

    if (!foundBaud)
        return false;

    // ----------------------------------------------------------
    // Start loader task
    //    Payload 0x01 tells the ROM to start the flash-loader
    //    task instead of entering full safeboot.
    // ----------------------------------------------------------
    if (settings.debugFirmwareUpdate)
        systemPrintln("Starting X20P bootloader...");
    const uint8_t startLoaderPayload[] = {0x01};
    int ack = x20pSendAndWaitAck(*serialGNSS, UBX_CLASS_UPD, 0x07, startLoaderPayload, 1,
                                 TIMEOUT_POLL); // Enter safeboot, start loader task
    if (ack == -1)
    {
        if (settings.debugFirmwareUpdate && otaDebugVerbose)
            systemPrintln("  ERROR: timed out");
        return false;
    }
    if (settings.debugFirmwareUpdate && otaDebugVerbose)
        systemPrintf("  Loader %s\r\n", ack ? "ACK" : "NAK (continuing - normal on some ROM versions)");

    // ----------------------------------------------------------
    // Switch UART1 to X20P_FIRMWARE_UPDATE_BAUD for faster transfers.
    //      We wait for the ACK at the old baud rate; the device sends the ACK
    //      then switches. A NAK means the loader rejected the requested rate.
    // ----------------------------------------------------------
    if (settings.debugFirmwareUpdate && otaDebugVerbose)
        systemPrintf("Switching to %d baud...", X20P_FIRMWARE_UPDATE_BAUD);
    {
        const uint32_t nb = X20P_FIRMWARE_UPDATE_BAUD;
        const uint8_t cfgPayload[32] = {0x00,
                                        0x01,
                                        0x00,
                                        0x00,
                                        0x03,
                                        0x00,
                                        0x52,
                                        0x20,
                                        0x00,
                                        0x04,
                                        0x00,
                                        0x52,
                                        0x20,
                                        0x00,
                                        0x01,
                                        0x00,
                                        0x73,
                                        0x10,
                                        0x01,
                                        0x01,
                                        0x00,
                                        0x74,
                                        0x10,
                                        0x01,
                                        0x01,
                                        0x00,
                                        0x52,
                                        0x40,
                                        (uint8_t)(nb),
                                        (uint8_t)(nb >> 8),
                                        (uint8_t)(nb >> 16),
                                        (uint8_t)(nb >> 24)};
        // Wait for ACK at old rate - device sends ACK then applies new baud.
        int cfgAck = x20pSendAndWaitAck(*serialGNSS, UBX_CLASS_CFG, UBX_CFG_VALSET, cfgPayload, sizeof(cfgPayload),
                                        TIMEOUT_POLL);
        if (settings.debugFirmwareUpdate && otaDebugVerbose)
            systemPrintf("  [DBG] CFG-VALSET: %s\r\n", cfgAck == 1 ? "ACK" : cfgAck == 0 ? "NAK" : "no-ACK (timeout)");
        if (cfgAck == 0)
        {
            if (settings.debugFirmwareUpdate)
                systemPrintln("  ERROR: X20P NAK'd baud rate change - rate unsupported in loader");
            return false;
        }
        serialGNSS->flush();
        delay(200); // device applies new rate; ACK arrives at new baud
        // updateBaudRate() changes only the baud divisor - no GPIO re-init, no TX glitch.
        // ser.begin() briefly pulses TX low at high baud rates, causing a framing error on
        // the device (observed: bytes 2-3 of next response corrupted at 460800+).
        serialGNSS->updateBaudRate(X20P_FIRMWARE_UPDATE_BAUD);
        uint32_t drainEnd = millis() + 100; // timed drain catches FIFO stragglers
        while ((int32_t)(millis() - drainEnd) < 0)
        {
            if (serialGNSS->available())
                serialGNSS->read();
        }

        // Raw diagnostic: send MON-VER poll and print first bytes received.
        // "silence" = device didn't switch; garbage = framing error; B5 62 = working.
        x20pSend(*serialGNSS, UBX_CLASS_MON, UBX_MON_VER, nullptr, 0);
        serialGNSS->flush();
        {
            uint32_t rawEnd = millis() + 500;
            uint8_t rawCount = 0;
            if (settings.debugFirmwareUpdate && otaDebugVerbose)
                systemPrint("  [DBG] raw rx:");
            while ((int32_t)(millis() - rawEnd) < 0 && rawCount < 24)
            {
                if (serialGNSS->available())
                {
                    uint8_t b = serialGNSS->read();
                    if (settings.debugFirmwareUpdate && otaDebugVerbose)
                    {
                        systemPrint(b < 0x10 ? " 0" : " ");
                        systemPrint(b, HEX);
                    }
                    rawCount++;
                }
            }
            if (settings.debugFirmwareUpdate && otaDebugVerbose)
                systemPrintln(rawCount ? "" : " (silence)");
            while (serialGNSS->available())
                serialGNSS->read();
        }

        // Retry MON-VER - high baud rates may need a nudge before responding.
        bool baudOk = false;
        for (uint8_t attempt = 0; attempt < 3 && !baudOk; attempt++)
        {
            UbxMsg verCheck;
            if (x20pPollMsg(*serialGNSS, UBX_CLASS_MON, UBX_MON_VER, nullptr, 0, verCheck, TIMEOUT_POLL))
                baudOk = true;
            else if (attempt < 2)
            {
                delay(200);
                while (serialGNSS->available())
                    serialGNSS->read();
            }
        }
        if (!baudOk)
        {
            if (settings.debugFirmwareUpdate)
                systemPrintln("  ERROR: baud rate switch failed - check X20P_FIRMWARE_UPDATE_BAUD");
            return false;
        }
        if (settings.debugFirmwareUpdate && otaDebugVerbose)
            systemPrintln("  Baud switch OK.");
    }

    return true;
}

/*
 * x20pChipErase()
 *
 * Sends UBX-UPD CERASE (full chip erase) and blocks until the device
 * confirms completion (up to TIMEOUT_CHIP_ERASE), unlike the old
 * concurrent-erase path this replaces. Must be called while the
 * device is in the ROM loader task (see x20pEnterBootloaderMode()).
 * This device has no flash-retention footer, so FLASHRET/FLREST are
 * not used.
 *
 * Returns true if the erase completed successfully.
 */
bool x20pChipErase()
{
    if (settings.debugFirmwareUpdate && otaDebugVerbose)
        systemPrintln("Starting chip erase...");
    x20pSend(*serialGNSS, UBX_CLASS_UPD, 0x16, nullptr, 0);

    uint32_t deadline = millis() + TIMEOUT_CHIP_ERASE;
    while ((int32_t)(millis() - deadline) < 0)
    {
        UbxMsg m;
        if (!x20pReceive(*serialGNSS, m, deadline))
        {
            if ((int32_t)(millis() - deadline) >= 0)
                break;
            continue; // CRC noise - keep waiting
        }

        if (m.cls == UBX_CLASS_UPD && m.id == 0x16) // Chip erase response
        {
            if (m.len >= 1 && m.payload[0] == 1)
            {
                if (settings.debugFirmwareUpdate)
                    systemPrintln("  Chip erase complete.");
                return true;
            }
            systemPrintln("  ERROR: X20P chip erase reported failure");
            return false;
        }
        // Ignore stray ACKs/other frames while waiting for the CERASE response
    }

    systemPrintln("  ERROR: X20P chip erase did not complete within 45 s");
    return false;
}

/*
 * x20pFirmwareUpdateBegin()
 *
 * Owns the full pre-write sequence:
 *   1. Enter the bootloader (reset + autobaud + start loader task + baud switch).
 *      When the module was still running full application firmware, this
 *      lands in an app-hosted loader shim: it answers MON-VER and CERASE,
 *      but does not accept the write-data command at all (confirmed on the
 *      bench - writes silently get zero response from that state, every
 *      time, while they succeed immediately from a genuine ROM LDR boot).
 *   2. Perform a full chip erase and wait for it to complete. Flash is now
 *      blank, so the ROM has nothing else to boot into.
 *   3. Reset the module again. With flash blank it can only land in the
 *      real ROM LDR bootloader, which does accept writes.
 *
 * Returns true on success.
 */
bool x20pFirmwareUpdateBegin()
{
    if (settings.debugFirmwareUpdate)
        systemPrintln("Resetting X20P");
    if (x20pEnterBootloaderMode() == false)
        return false;

    if (x20pChipErase() == false)
        return false;

    if (settings.debugFirmwareUpdate)
        systemPrintln("Resetting X20P to guarantee true ROM LDR bootloader...");
    if (x20pEnterBootloaderMode() == false)
        return false;

    return true;
}

/*
 * x20pFirmwareUpdateEnd()
 *
 * Verifies the written image.
 *
 * Returns true only if the upload, flush, and verify all succeeded.
 */
bool x20pFirmwareUpdateEnd()
{
    bool success = true;

    // ----------------------------------------------------------
    // Verify
    //    Verify triggers the device to re-read and
    //    validate the written image in flash, returning ACK/NAK.
    //    Version field in payload must be 0.
    // ----------------------------------------------------------
    if (settings.debugFirmwareUpdate)
        systemPrintln("Verifying image...");
    const uint8_t verPayload[4] = {0, 0, 0, 0};
    int ack = x20pSendAndWaitAck(*serialGNSS, UBX_CLASS_UPD, 0x2B, verPayload, 4, TIMEOUT_VERIFY); // Verify
    if (ack != 1)
    {
        if (settings.debugFirmwareUpdate)
            systemPrintf("  ERROR: verify %s\r\n", ack == 0 ? "NAK" : "timeout");
        success = false;
    }
    else if (settings.debugFirmwareUpdate && otaDebugVerbose)
        systemPrintln("  Verify OK.");
    return success;
}

/*
 * x20pStreamFirmware()
 *
 * Update the X20P firmware
 *
 * Owns the full update sequence: enters bootloader mode, streams the image
 * over WiFi, then verifies/reboots - callers only need to call this one
 * function and do not need to know about Begin()/End().
 *
 * Returns true upon successful firmware update and false upon failure.
 */

//----------------------------------------
// Reads packetBytes from an already-open HTTP stream and feeds them to the device,
// reporting progress as it goes.
//
// The generic process is:
// 1) Call the updateFirmwareBegin function to erase the flash on the device
// 2) Call firmwareUpdateProgressReset to initialize the progress bar and set
//    the file size
// 3) Loop reading firmware from the stream and writing it to the device, call
//    firmwareUpdateProgressCallback to update the progress bar
// 4) Call the updateFirmwareEnd function to complete the flash write operation
// 5) Display any error message
// 6) Return the flash update success status (true/false) to the flash update
//    routine
// 7) The flash update routine display the final flash update operation status
//
// The X20P differs because of the long time it takes to get through the auto-baud
// testing. This sequence involves two hardware resets and autobaud probing and can
// take 30+ seconds; opening the HTTPS GET first and leaving it idle that long risked
// the connection going stale (and a stalled TLS read blocking forever) before a
// single body byte was ever consumed.
// 1) The call to x20pFirmwareBegin is done in the x20pFirmwareUpdate routine instead
//    of in x20pStreamFirmware
// 2) x20pFirmwareUpdate calls otaFirmwareUpdate to perform the get the HTML link
//----------------------------------------
bool x20pStreamFirmware(const char * subsystem,
                        const char * chip,
                        NetworkClient * stream,
                        size_t fileBytes,
                        uint32_t expectedCrc,
                        uint8_t * buffer,
                        size_t packetBytes)
{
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
            systemPrintf("expectedCrc: 0x%08x\r\n", expectedCrc);
            systemPrintf("packetBytes: %d\r\n", packetBytes);
        }

        // Initialize the progress bar
        firmwareUpdateProgressReset(fileBytes);

        // Compute the CRC across the entire file
        uint32_t crc = 0;

        // Loop until all data has been transferred or another error occurs.
        // HTTPS conections remain open even after the data has been transferred
        // and HTTP connections close after data has been transferred but some
        // may still be available.  Only test the network connection when no
        // data is available.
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
                    systemPrintln("ERROR: Timed out waiting for data");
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
            if ((remainingBytes == validData) && (crc != expectedCrc))
            {
                systemPrintln("ERROR: File has changed, CRC does not match!");
                systemPrintf("Expected CRC: 0x%08x, File CRC: 0x%08x\r\n", expectedCrc, crc);
                break;
            }

            // Update this portion of the firmware
            if (x20pUpdateFirmware(buffer, validData) == false)
            {
                systemPrintln("ERROR: Failed during write");
                break;
            }

            // Display the progress
            firmwareUpdateProgressCallback(subsystem, chip, validData);

            // Account for this data
            remainingBytes -= validData;
            lastDataTime = millis();
            validData = 0;
        }
        if (remainingBytes)
            break;

        // Notify the bootloader that the flash image is uploaded
        if (x20pFirmwareUpdateEnd() == false)
            break;

        success = true;
    } while (0);

    // Display the number of bytes remaining
    if (remainingBytes && settings.debugFirmwareUpdate)
        systemPrintf("remainingBytes: %d\r\n", remainingBytes);

    // Reboot (fire-and-forget - device does not send a response)
    if (settings.debugFirmwareUpdate)
        systemPrintf("Rebooting %s (%s)...\r\n", subsystem, chip);
    firmwareUpdateStatusWebsocket("gnssOtaFirmwareStatus", "Waiting for device to reboot...");
    x20pSend(*serialGNSS, UBX_CLASS_UPD, 0x0E, nullptr, 0); // Reboot

    // Display the version number
    if (x20pDisplayVersion(subsystem, chip))
        firmwareUpdateStatusWebsocket("gnssOtaFirmwareStatus", "100");

    return success;
}

// Display the firmware version number
// Returns true if the module responded after reboot
bool x20pDisplayVersion(const char * subsystem, const char * chip)
{
    // Display the version number
    delay(2000);
    serialGNSS->updateBaudRate(38400);
    while (serialGNSS->available())
        serialGNSS->read();
    return x20pPrintVersion(subsystem, chip);
}

//----------------------------------------
// Update the X20P firmware
// Owns the full update sequence: enters bootloader mode, streams the image
// over WiFi, then verifies/reboots - callers only need to call this one
// function and do not need to know about Begin()/End().
//
// Standard Structure:
//   1. Verify the URL
//   2. Connect to the web server
//   3. Get the file size
//   4. Stream the file to the chip
//   5. Display the final firmware update status
//
// The X20P differs because of the long time it takes to get through the auto-baud
// testing. This sequence involves two hardware resets and autobaud probing and can
// take 30+ seconds; opening the HTTPS GET first and leaving it idle that long risked
// the connection going stale (and a stalled TLS read blocking forever) before a
// single body byte was ever consumed.
// 1) The call to x20pFirmwareBegin is done in the x20pFirmwareUpdate routine instead
//    of in x20pStreamFirmware
// 2) x20pFirmwareUpdate calls otaFirmwareUpdate to get the HTML file
//----------------------------------------
bool x20pFirmwareUpdate(const char * subsystem,
                        const char * chip,
                        const char * url,
                        const OTA_TARGET * target,
                        const OTA_SUBSYSTEM_INFO * subsystemInfo,
                        uint8_t * buffer,
                        size_t packetBytes)
{
        // Display the firmware update being attempted
        systemPrintf("Updating %s (%s)\r\n", subsystem, chip);

        // Enter the bootloader and erase flash before opening the GitHub connection.
        // This sequence involves two hardware resets and autobaud probing and can take
        // 30+ seconds; opening the HTTPS GET first and leaving it idle that long risked
        // the connection going stale (and a stalled TLS read blocking forever) before a
        // single body byte was ever consumed.
        systemPrintf("%s (%s) entering bootloader mode...\r\n", subsystem, chip);
        if (x20pFirmwareUpdateBegin() == false)
        {
            systemPrintf("%s (%s) failed to enter bootloader mode.\r\n", subsystem, chip);
            return false;
        }
        systemPrintf("%s (%s) is in bootloader mode.\r\n", subsystem, chip);

        return otaFirmwareUpdate(subsystem,
                                 chip,
                                 url,
                                 target,
                                 subsystemInfo,
                                 buffer,
                                 packetBytes);
}

//-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-
// End of X20P firmware update functions.

#endif // COMPILE_FIRMWARE_UPDATE
#endif // COMPILE_ZED
